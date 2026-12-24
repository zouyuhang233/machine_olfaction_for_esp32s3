#include "lvgl_port.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lcd.h"
#include "lvgl.h"

#if LV_COLOR_DEPTH != 32
#error "The AiDoGUI project requires LV_COLOR_DEPTH=32 (XRGB8888)"
#endif

static const char *TAG = "lvgl_port";

/* LVGL 渲染任务与异步 DMA 刷屏任务均绑定到 Core 1，
 * 与 Core 0 上的 Wi-Fi / BLE 协议栈完全隔离，避免无线中断引起掉帧与闪烁。 */
#define LVGL_TASK_STACK        (12 * 1024)
#define LVGL_TASK_PRIO         5
#define LVGL_FLUSH_TASK_STACK  (3 * 1024)
#define LVGL_FLUSH_TASK_PRIO   6
#define LVGL_CORE_ID           1
#define LVGL_REFR_PERIOD_MS    16   /* 60 FPS 目标刷新周期 */
#define LVGL_TICK_PERIOD_US    1000

/* 双绘制缓冲：2 × (240 × 60 × 4 B = 57.6 KB) 放 8 MB Octal PSRAM，
 * 渲染下一块的同时后台任务异步通过内部 SRAM DMA 流水线发送上一块，
 * 渲染与 SPI 传输完全并行，且不抢占 BLE / Wi-Fi 的内部 SRAM。 */
#define DRAW_BUF_LINES         60
#define DRAW_BUF_FALLBACK_LN   40
#define DRAW_BUF_MAX_WIDTH     240
#define DRAW_BUF_BYTES_PER_PX  4
#define DRAW_BUF_BYTES         (DRAW_BUF_MAX_WIDTH * DRAW_BUF_LINES * DRAW_BUF_BYTES_PER_PX)

typedef struct {
    lv_display_t *disp;
    lv_area_t area;
    const uint32_t *pixels;
} flush_req_t;

static lv_display_t *s_display;
static uint8_t *s_draw_buf[2];
static uint32_t s_draw_buf_bytes;
static bool s_draw_buf_external;
static bool s_double_buffered;
static esp_timer_handle_t s_tick_timer;
static QueueHandle_t s_flush_queue;
static TaskHandle_t s_flush_task;

static void tick_cb(void *arg)
{
    (void)arg;
    lv_tick_inc(1);
}

static void lvgl_flush_task(void *arg)
{
    (void)arg;
    flush_req_t req;
    for (;;) {
        if (xQueueReceive(s_flush_queue, &req, portMAX_DELAY) == pdTRUE) {
            lcd_flush_area_rgb8888(req.area.x1, req.area.y1, req.area.x2, req.area.y2,
                                   req.pixels);
            lv_display_flush_ready(req.disp);
        }
    }
}

static void flush_cb(lv_display_t *disp, const lv_area_t *area, uint8_t *px_map)
{
    if (s_flush_queue != NULL && s_flush_task != NULL) {
        flush_req_t req = {
            .disp = disp,
            .area = *area,
            .pixels = (const uint32_t *)px_map,
        };
        if (xQueueSend(s_flush_queue, &req, portMAX_DELAY) == pdTRUE) {
            return;
        }
    }
    /* 兜底：异步队列不可用时回退同步发送 */
    lcd_flush_area_rgb8888(area->x1, area->y1, area->x2, area->y2,
                           (const uint32_t *)px_map);
    lv_display_flush_ready(disp);
}

static void lvgl_task(void *arg)
{
    (void)arg;
    uint32_t last_log_ms = 0;
    uint32_t start_ms = lv_tick_get();

    for (;;) {
        uint32_t next_ms = lv_timer_handler();
        if (next_ms < 1U) {
            next_ms = 1U;
        } else if (next_ms > 16U) {
            next_ms = 16U;
        }

        uint32_t now = lv_tick_get();
        uint32_t log_interval = (now - start_ms < 10000U) ? 2000U : 15000U;
        if ((now - last_log_ms) >= log_interval) {
            last_log_ms = now;
            ESP_LOGD(TAG, "LVGL 栈余量 %u B, 内部堆 %u B",
                     (unsigned)(uxTaskGetStackHighWaterMark(NULL) * sizeof(StackType_t)),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        }

        vTaskDelay(pdMS_TO_TICKS(next_ms));
    }
}

esp_err_t lvgl_port_init(void)
{
    lv_init();

    const int hor = lcd_width();
    const int ver = lcd_height();
    if (hor <= 0 || ver <= 0 || hor > DRAW_BUF_MAX_WIDTH || ver > 240) {
        ESP_LOGE(TAG, "屏幕尺寸无效: %dx%d", hor, ver);
        return ESP_ERR_INVALID_STATE;
    }

    s_display = lv_display_create(hor, ver);
    if (s_display == NULL) {
        ESP_LOGE(TAG, "LVGL 显示创建失败");
        return ESP_ERR_NO_MEM;
    }
    lv_display_set_default(s_display);
    lv_display_set_flush_cb(s_display, flush_cb);
    lv_display_set_color_format(s_display, LV_COLOR_FORMAT_XRGB8888);

    /* 优先在 8 MB Octal PSRAM 分配双缓冲，支持渲染与 SPI DMA 完全并行 */
    const uint32_t pref_bytes = (uint32_t)hor * DRAW_BUF_LINES * DRAW_BUF_BYTES_PER_PX;
    s_draw_buf[0] = heap_caps_malloc(pref_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_draw_buf[1] = heap_caps_malloc(pref_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_draw_buf[0] != NULL && s_draw_buf[1] != NULL) {
        s_draw_buf_bytes = pref_bytes;
        s_draw_buf_external = true;
        s_double_buffered = true;
    } else {
        if (s_draw_buf[1] != NULL) {
            heap_caps_free(s_draw_buf[1]);
            s_draw_buf[1] = NULL;
        }
        if (s_draw_buf[0] != NULL) {
            s_draw_buf_bytes = pref_bytes;
            s_draw_buf_external = true;
            s_double_buffered = false;
        } else {
            ESP_LOGW(TAG, "PSRAM 分配绘制缓冲失败，回退内部 SRAM 单缓冲");
            const uint32_t fb_bytes = (uint32_t)hor * DRAW_BUF_FALLBACK_LN * DRAW_BUF_BYTES_PER_PX;
            s_draw_buf[0] = heap_caps_malloc(fb_bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
            if (s_draw_buf[0] == NULL) {
                ESP_LOGE(TAG, "绘制缓冲分配失败（%u 字节）", (unsigned)fb_bytes);
                return ESP_ERR_NO_MEM;
            }
            s_draw_buf_bytes = fb_bytes;
            s_draw_buf_external = false;
            s_double_buffered = false;
        }
    }

    lv_display_set_buffers(s_display, s_draw_buf[0], s_draw_buf[1],
                           s_draw_buf_bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);

    lv_timer_t *refr = lv_display_get_refr_timer(s_display);
    if (refr != NULL) {
        lv_timer_set_period(refr, LVGL_REFR_PERIOD_MS);
    }

    s_flush_queue = xQueueCreate(2, sizeof(flush_req_t));
    if (s_flush_queue == NULL) {
        ESP_LOGE(TAG, "异步刷屏队列创建失败");
        return ESP_ERR_NO_MEM;
    }

    const esp_timer_create_args_t tick_args = {
        .callback = tick_cb,
        .name = "lvgl_tick",
    };
    ESP_ERROR_CHECK(esp_timer_create(&tick_args, &s_tick_timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(s_tick_timer, LVGL_TICK_PERIOD_US));

    ESP_LOGI(TAG, "LVGL %d.%d.%d 就绪: %dx%d, %s缓冲 %u 行 @%s, 刷新 %dms, 内部堆 %u B",
             LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR, LVGL_VERSION_PATCH,
             hor, ver,
             s_double_buffered ? "双" : "单",
             (unsigned)(s_draw_buf_bytes / ((uint32_t)hor * DRAW_BUF_BYTES_PER_PX)),
             s_draw_buf_external ? "PSRAM" : "内部SRAM",
             LVGL_REFR_PERIOD_MS,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    return ESP_OK;
}

esp_err_t lvgl_port_start(void)
{
    if (xTaskCreatePinnedToCore(lvgl_flush_task, "lvgl_flush", LVGL_FLUSH_TASK_STACK,
                                NULL, LVGL_FLUSH_TASK_PRIO, &s_flush_task,
                                LVGL_CORE_ID) != pdPASS) {
        ESP_LOGE(TAG, "LVGL 异步刷屏任务创建失败");
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreatePinnedToCore(lvgl_task, "lvgl", LVGL_TASK_STACK,
                                NULL, LVGL_TASK_PRIO, NULL,
                                LVGL_CORE_ID) != pdPASS) {
        ESP_LOGE(TAG, "LVGL 任务创建失败");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
