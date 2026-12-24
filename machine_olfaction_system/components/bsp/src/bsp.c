/*
 * bsp.c -- 板级实现：GPIO + SPI 总线 + 背光 + 风扇 PWM
 */
#include "bsp.h"

#include "board_pins.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "bsp";
static uint8_t s_fan_percent = 255;
static bool s_mq137_heater_on;

#define FAN_LEDC_TIMER     LEDC_TIMER_1
#define FAN_LEDC_CHANNEL   LEDC_CHANNEL_1

static void backlight_pwm_init(void)
{
    ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = 20000, /* 20 kHz 无频闪、无拍屏条纹、无电感啸叫 */
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));

    ledc_channel_config_t ch = {
        .gpio_num = BOARD_LCD_BL,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0, /* BLK active-high: 0% duty = backlight off */
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&ch));
}

static esp_err_t fan_pwm_init(void)
{
    ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = FAN_LEDC_TIMER,
        .freq_hz = BOARD_FAN_PWM_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    esp_err_t err = ledc_timer_config(&timer);
    if (err != ESP_OK) return err;

    ledc_channel_config_t ch = {
        .gpio_num = BOARD_FAN_PWM,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = FAN_LEDC_CHANNEL,
        .timer_sel = FAN_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    return ledc_channel_config(&ch);
}

esp_err_t bsp_init(void)
{
    /* DC / RST 两个普通输出脚；BL 高电平点亮，走 LEDC PWM */
    gpio_config_t out = {
        .pin_bit_mask = (1ULL << BOARD_LCD_DC) | (1ULL << BOARD_LCD_RST) |
                        (1ULL << BOARD_MQ137_HEATER_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&out);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GPIO 配置失败: %s", esp_err_to_name(err));
        return err;
    }
    backlight_pwm_init();
    bsp_backlight_set(0);
    err = fan_pwm_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "风扇 PWM 初始化失败: %s", esp_err_to_name(err));
        return err;
    }
    bsp_fan_set(0);
    bsp_mq137_heater_set(false);
    gpio_set_level(BOARD_LCD_RST, 1);
    gpio_set_level(BOARD_LCD_DC, 1);

    /* SPI2 总线：只写，无 MISO。
     * 必须开 DMA：单次最大连续传输 16 行 RGB565（240 * 16 * 2 = 7680 字节），
     * 配合双缓冲流水线大幅降低 SPI 事务开销，同时为 Wi-Fi/BLE 保留充足内部 SRAM。 */
    spi_bus_config_t bus = {
        .mosi_io_num = BOARD_LCD_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = BOARD_LCD_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = BOARD_LCD_WIDTH * 16 * 2,
    };
    err = spi_bus_initialize(BOARD_LCD_SPI_HOST, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SPI 总线初始化失败: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "就绪: SCLK=%d MOSI=%d CS=%d DC=%d RST=%d BL=%d FAN=%d MQ137_HEAT=%d, SPI %d Hz",
             BOARD_LCD_SCLK, BOARD_LCD_MOSI, BOARD_LCD_CS, BOARD_LCD_DC,
             BOARD_LCD_RST, BOARD_LCD_BL, BOARD_FAN_PWM,
             BOARD_MQ137_HEATER_GPIO, BOARD_LCD_SPI_HZ);
    return ESP_OK;
}

esp_err_t bsp_lcd_add_device(spi_device_handle_t *out_dev)
{
    if (out_dev == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    spi_device_interface_config_t dev = {
        .clock_speed_hz = BOARD_LCD_SPI_HZ,
        .mode = 0,                 /* CPOL=0, CPHA=0 */
        .spics_io_num = BOARD_LCD_CS,
        .queue_size = 4,
        .flags = SPI_DEVICE_NO_DUMMY,
    };
    return spi_bus_add_device(BOARD_LCD_SPI_HOST, &dev, out_dev);
}

void bsp_lcd_dc(bool data)
{
    gpio_set_level(BOARD_LCD_DC, data ? 1 : 0);
}

void bsp_lcd_reset(void)
{
    gpio_set_level(BOARD_LCD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(100));
    gpio_set_level(BOARD_LCD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(50));
}

void bsp_backlight(bool on)
{
    bsp_backlight_set(on ? 100 : 0);
}

void bsp_backlight_set(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    /* 模块 BLK 低电平关闭、高电平点亮。 */
    const uint32_t duty = (uint32_t)percent * 1023U / 100U;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

void bsp_fan_set(uint8_t percent)
{
    if (percent > 100) percent = 100;
    if (percent == s_fan_percent) return;
    const uint32_t duty = (uint32_t)percent * 1023U / 100U;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, FAN_LEDC_CHANNEL, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, FAN_LEDC_CHANNEL);
    s_fan_percent = percent;
    ESP_LOGI(TAG, "风扇 PWM=%u%%", (unsigned)percent);
}

void bsp_mq137_heater_set(bool on)
{
    const int active = BOARD_MQ137_HEATER_ACTIVE_LEVEL ? 1 : 0;
    gpio_set_level(BOARD_MQ137_HEATER_GPIO, on ? active : !active);
    if (s_mq137_heater_on != on) {
        ESP_LOGI(TAG, "MQ-137 加热 MOSFET %s (GPIO%d)",
                 on ? "ON" : "OFF", BOARD_MQ137_HEATER_GPIO);
        s_mq137_heater_on = on;
    }
}

bool bsp_mq137_heater_get(void)
{
    return s_mq137_heater_on;
}
