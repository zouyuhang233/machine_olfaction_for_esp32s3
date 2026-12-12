#include "i2c_bus.h"

#include <string.h>

#include "board_pins.h"
#include "driver/i2c.h"
#include "esp_log.h"
#include "freertos/semphr.h"

static const char *TAG = "i2c_bus";
static const i2c_port_t PORT = (i2c_port_t)BOARD_I2C_PORT;

static SemaphoreHandle_t s_lock;
static bool s_ready;

static esp_err_t bus_take(TickType_t timeout)
{
    if (s_lock == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    return xSemaphoreTake(s_lock, timeout) == pdTRUE ? ESP_OK : ESP_ERR_TIMEOUT;
}

static void bus_give(void)
{
    if (s_lock != NULL) {
        xSemaphoreGive(s_lock);
    }
}

esp_err_t i2c_bus_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
        if (s_lock == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }

    esp_err_t err = bus_take(pdMS_TO_TICKS(500));
    if (err != ESP_OK) {
        return err;
    }

    i2c_config_t cfg = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = BOARD_I2C_SDA,
        .scl_io_num = BOARD_I2C_SCL,
        .sda_pullup_en = GPIO_PULLUP_DISABLE, /* BME690 扩展板已有 4.7k 上拉 */
        .scl_pullup_en = GPIO_PULLUP_DISABLE,
        .master.clk_speed = BOARD_I2C_HZ,
        .clk_flags = 0,
    };

    err = i2c_param_config(PORT, &cfg);
    if (err == ESP_OK) {
        err = i2c_driver_install(PORT, I2C_MODE_MASTER, 0, 0, 0);
        if (err == ESP_ERR_INVALID_STATE) {
            ESP_LOGW(TAG, "I²C%d 已安装，沿用现有驱动", (int)PORT);
            err = ESP_OK;
        }
    }

    if (err == ESP_OK) {
        s_ready = true;
        ESP_LOGI(TAG, "共享 I²C 就绪: SDA=GPIO%d SCL=GPIO%d %d Hz",
                 BOARD_I2C_SDA, BOARD_I2C_SCL, BOARD_I2C_HZ);
    } else {
        ESP_LOGE(TAG, "共享 I²C 初始化失败: %s", esp_err_to_name(err));
    }

    bus_give();
    return err;
}

bool i2c_bus_ready(void)
{
    return s_ready;
}

esp_err_t i2c_bus_write(uint8_t addr, const uint8_t *data, size_t len, TickType_t timeout)
{
    if (data == NULL || len == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = i2c_bus_init();
    if (err != ESP_OK) {
        return err;
    }
    err = bus_take(timeout);
    if (err != ESP_OK) {
        return err;
    }

    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    if (cmd == NULL) {
        bus_give();
        return ESP_ERR_NO_MEM;
    }

    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (addr << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write(cmd, data, len, true);
    i2c_master_stop(cmd);
    err = i2c_master_cmd_begin(PORT, cmd, timeout);
    i2c_cmd_link_delete(cmd);
    bus_give();
    return err;
}

esp_err_t i2c_bus_read(uint8_t addr, uint8_t *data, size_t len, TickType_t timeout)
{
    if (data == NULL || len == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = i2c_bus_init();
    if (err != ESP_OK) {
        return err;
    }
    err = bus_take(timeout);
    if (err != ESP_OK) {
        return err;
    }

    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    if (cmd == NULL) {
        bus_give();
        return ESP_ERR_NO_MEM;
    }

    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (addr << 1) | I2C_MASTER_READ, true);
    if (len > 1) {
        i2c_master_read(cmd, data, len - 1, I2C_MASTER_ACK);
    }
    i2c_master_read_byte(cmd, data + len - 1, I2C_MASTER_NACK);
    i2c_master_stop(cmd);
    err = i2c_master_cmd_begin(PORT, cmd, timeout);
    i2c_cmd_link_delete(cmd);
    bus_give();
    return err;
}

esp_err_t i2c_bus_write_read(uint8_t addr,
                             const uint8_t *write_data, size_t write_len,
                             uint8_t *read_data, size_t read_len,
                             TickType_t timeout)
{
    if (write_data == NULL || write_len == 0 || read_data == NULL || read_len == 0) {
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = i2c_bus_init();
    if (err != ESP_OK) {
        return err;
    }
    err = bus_take(timeout);
    if (err != ESP_OK) {
        return err;
    }

    err = i2c_master_write_read_device(PORT, addr,
                                       write_data, write_len,
                                       read_data, read_len, timeout);
    bus_give();
    return err;
}

esp_err_t i2c_bus_write_reg(uint8_t addr, uint8_t reg,
                            const uint8_t *data, size_t len,
                            TickType_t timeout)
{
    esp_err_t err = i2c_bus_init();
    if (err != ESP_OK) {
        return err;
    }
    err = bus_take(timeout);
    if (err != ESP_OK) {
        return err;
    }

    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    if (cmd == NULL) {
        bus_give();
        return ESP_ERR_NO_MEM;
    }

    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (addr << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, reg, true);
    if (data != NULL && len > 0) {
        i2c_master_write(cmd, data, len, true);
    }
    i2c_master_stop(cmd);
    err = i2c_master_cmd_begin(PORT, cmd, timeout);
    i2c_cmd_link_delete(cmd);
    bus_give();
    return err;
}

esp_err_t i2c_bus_read_reg(uint8_t addr, uint8_t reg,
                           uint8_t *data, size_t len,
                           TickType_t timeout)
{
    return i2c_bus_write_read(addr, &reg, 1, data, len, timeout);
}

esp_err_t i2c_bus_scan(uint8_t *addrs, size_t max, size_t *count)
{
    if (count == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *count = 0;

    esp_err_t err = i2c_bus_init();
    if (err != ESP_OK) {
        return err;
    }
    err = bus_take(pdMS_TO_TICKS(2000));
    if (err != ESP_OK) {
        return err;
    }

    for (uint8_t addr = 0x08; addr < 0x78; ++addr) {
        i2c_cmd_handle_t cmd = i2c_cmd_link_create();
        if (cmd == NULL) {
            err = ESP_ERR_NO_MEM;
            break;
        }
        i2c_master_start(cmd);
        i2c_master_write_byte(cmd, (addr << 1) | I2C_MASTER_WRITE, true);
        i2c_master_stop(cmd);
        const esp_err_t probe = i2c_master_cmd_begin(PORT, cmd, pdMS_TO_TICKS(20));
        i2c_cmd_link_delete(cmd);

        if (probe == ESP_OK && addrs != NULL && *count < max) {
            addrs[(*count)++] = addr;
        }
    }

    bus_give();
    return err;
}
