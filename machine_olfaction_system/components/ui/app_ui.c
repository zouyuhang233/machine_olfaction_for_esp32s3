#include "app_ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "bsp.h"
#include "buttons.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "lcd.h"
#include "cloud_relay.h"
#include "services.h"
#include "settings_store.h"
#include "ui.h"
#include "galaxy_effect.h"
#include "menu_views.h"


static const char *TAG = "app_ui";

#define UI_WIDTH 240
#define UI_HEIGHT 240
#define FOCUS_ANIM_MS 165
#define FOCUS_FADE_MS 140
/* 略大于切屏动画时长（180/210 ms），避免快速连按导致动画排队卡顿。 */
#define SCREEN_LOCK_MS 220

typedef enum {
    SCR_NONE = 0,
    SCR_HOME,
    SCR_DETECTION,
    SCR_RESULT,
    SCR_MENU_DARK,
    SCR_MENU_LIGHT,
    SCR_SENSOR_DARK,
    SCR_SENSOR_LIGHT,
    SCR_NETWORK_DARK,
    SCR_NETWORK_LIGHT,
    SCR_BLE_DARK,
    SCR_BLE_LIGHT,
    SCR_AUDIO_DARK,
    SCR_AUDIO_LIGHT,
    SCR_DISPLAY_DARK,
    SCR_DISPLAY_LIGHT,
    SCR_SYSTEM_DARK,
    SCR_SYSTEM_LIGHT,
    SCR_FAN,
    SCR_MONITOR,
    SCR_COUNT,
} ui_screen_id_t;

typedef enum {
    EDIT_NONE = 0,
    EDIT_VOLUME,
    EDIT_BRIGHTNESS,
    EDIT_FAN_SPEED,
} edit_mode_t;

typedef enum {
    CONFIRM_NONE = 0,
    CONFIRM_REBOOT,
    CONFIRM_RESET,
} confirm_mode_t;

typedef enum {
    RADIO_OFF = 0,
    RADIO_CONNECTING,
    RADIO_CONNECTED,
} radio_state_t;

static ui_screen_id_t s_screen_id;
static int s_focus_index;
static int s_focus_memory[SCR_COUNT];
static lv_obj_t *s_focus_target;
static lv_obj_t *s_focus_ring;
/* 焦点框每 8 ms 被 input_timer 调一次；位置没变就别再 set_pos/set_size，
 * 否则会持续触发两个控件的重绘。 */
static bool s_focus_ring_placed;
static int32_t s_focus_ring_cache[4];
static uint32_t s_input_lock_until;
static bool s_screen_off;
static bool s_light_theme;
static bool s_fan_is_light;

static edit_mode_t s_edit_mode;
static bool s_audio_dirty;
static bool s_brightness_dirty;
static uint8_t s_edit_audio_backup;
static uint8_t s_edit_brightness_backup;
static uint8_t s_edit_fan_speed_backup;
static bool s_fan_speed_dirty;

static lv_obj_t *s_toast;
static lv_timer_t *s_toast_timer;
static lv_timer_t *s_measure_timer;
static uint32_t s_measure_start_ms;
static uint32_t s_measure_duration_ms = 3200U;
static char s_measure_origin[16] = "device";

static confirm_mode_t s_confirm_mode;
static int s_confirm_choice;
static lv_obj_t *s_confirm_overlay;
static lv_obj_t *s_confirm_buttons[2];
static lv_obj_t *s_confirm_labels[2];

static lv_timer_t *s_input_timer;
static lv_timer_t *s_value_timer;

#define MONITOR_POINTS 32
static lv_obj_t *s_monitor_root;
static lv_obj_t *s_monitor_stage;
static lv_obj_t *s_monitor_chart;
static lv_chart_series_t *s_monitor_rs_series;
static lv_obj_t *s_monitor_legend;
static lv_obj_t *s_monitor_values1;
static lv_obj_t *s_monitor_values2;
static lv_obj_t *s_monitor_values3;
static lv_obj_t *s_monitor_axis_top;
static lv_obj_t *s_monitor_axis_bottom;
static lv_obj_t *s_monitor_axis_unit;
static int s_monitor_axis_min = 0;
static int s_monitor_axis_max = 100;
static int s_monitor_channel = 0; /* 0 = 气阻 Rs(kΩ), 1 = CO2(ppm) */
static int32_t s_monitor_hist_rs[MONITOR_POINTS];
static int32_t s_monitor_hist_co2[MONITOR_POINTS];
static int s_monitor_hist_len = 0;
static uint32_t s_monitor_last_sample_count;
static bool s_monitor_has_sample;
static lv_obj_t *s_monitor_status_wifi;
static lv_obj_t *s_monitor_status_bt;

static lv_obj_t *s_fan_root;
static lv_obj_t *s_fan_stage;
static lv_obj_t *s_fan_arc;
static lv_obj_t *s_fan_percent_label;
static lv_obj_t *s_fan_caption_label;
static lv_obj_t *s_fan_title;
static lv_obj_t *s_fan_rule;
static lv_obj_t *s_fan_status_wifi;
static lv_obj_t *s_fan_status_bt;
static lv_obj_t *s_fan_status_bat;
static lv_obj_t *s_fan_mode_row;
static lv_obj_t *s_fan_mode_label;
static lv_obj_t *s_fan_mode_value;
static lv_obj_t *s_fan_speed_row;
static lv_obj_t *s_fan_speed_label;
static lv_obj_t *s_fan_speed_value;

static lv_obj_t *s_display_menu_row_dark;
static lv_obj_t *s_display_menu_val_dark;
static lv_obj_t *s_display_menu_row_light;
static lv_obj_t *s_display_menu_val_light;
static lv_obj_t *s_history_overlay;
static lv_obj_t *s_history_counter;
static lv_obj_t *s_history_detail;
static int s_history_index;

#ifndef APP_UI_SELF_TEST
#define APP_UI_SELF_TEST 0
#endif

static bool object_ok(lv_obj_t *obj)
{
    return obj != NULL && lv_obj_is_valid(obj);
}

/* 切屏时 clear_page 会整屏删除控件（菜单滚动容器、风扇/历史按钮、toast、
 * 确认框与历史弹层都是静态指针）。不在这里同步置空，下一帧 refresh_* 就会
 * 拿悬空指针做 lv_obj_is_valid / set_text，系统页最容易卡在这上面。 */
static void _app_ui_object_deleted(lv_event_t *e)
{
    lv_obj_t *obj = lv_event_get_target(e);
    if (obj == NULL) return;
    if (obj == s_toast) { s_toast = NULL; return; }
    if (obj == s_confirm_overlay) {
        s_confirm_overlay = NULL;
        s_confirm_buttons[0] = NULL;
        s_confirm_buttons[1] = NULL;
        s_confirm_labels[0] = NULL;
        s_confirm_labels[1] = NULL;
        return;
    }
    if (obj == s_history_overlay) {
        s_history_overlay = NULL;
        s_history_counter = NULL;
        s_history_detail = NULL;
        return;
    }
    if (obj == s_display_menu_row_dark) {
        s_display_menu_row_dark = NULL;
        s_display_menu_val_dark = NULL;
        return;
    }
    if (obj == s_display_menu_row_light) {
        s_display_menu_row_light = NULL;
        s_display_menu_val_light = NULL;
        return;
    }
}

static void bind_delete_guard(lv_obj_t *obj)
{
    if (!object_ok(obj)) return;
    lv_obj_remove_event_cb(obj, _app_ui_object_deleted);
    lv_obj_add_event_cb(obj, _app_ui_object_deleted, LV_EVENT_DELETE, NULL);
}

static void set_label_text(lv_obj_t *obj, const char *text)
{
    if (!object_ok(obj) || text == NULL) return;
    /* 500 ms 刷新周期里大量文本其实没变；重复 set_text 会释放再分配文本
     * 并让整行重绘，系统页多控件叠加时明显吃 CPU/内部堆。 */
    const char *cur = lv_label_get_text(obj);
    if (cur != NULL && strcmp(cur, text) == 0) return;
    lv_label_set_text(obj, text);
}

static void set_switch_checked(lv_obj_t *obj, bool checked)
{
    if (!object_ok(obj)) return;
    bool cur = lv_obj_has_state(obj, LV_STATE_CHECKED);
    if (cur == checked) return;
    if (checked) lv_obj_add_state(obj, LV_STATE_CHECKED);
    else lv_obj_remove_state(obj, LV_STATE_CHECKED);
}

static void set_slider_value(lv_obj_t *obj, int32_t value)
{
    if (!object_ok(obj)) return;
    if (lv_slider_get_value(obj) == value) return;
    lv_slider_set_value(obj, value, LV_ANIM_OFF);
}

static bool screen_uses_light(ui_screen_id_t id)
{
    switch (id) {
    case SCR_MENU_LIGHT:
    case SCR_SENSOR_LIGHT:
    case SCR_NETWORK_LIGHT:
    case SCR_BLE_LIGHT:
    case SCR_AUDIO_LIGHT:
    case SCR_DISPLAY_LIGHT:
    case SCR_SYSTEM_LIGHT:
        return true;
    case SCR_FAN:
        return s_fan_is_light;
    default:
        return false;
    }
}

static bool screen_sets_dark_theme(ui_screen_id_t id)
{
    switch (id) {
    case SCR_MENU_DARK:
    case SCR_SENSOR_DARK:
    case SCR_NETWORK_DARK:
    case SCR_BLE_DARK:
    case SCR_AUDIO_DARK:
    case SCR_DISPLAY_DARK:
    case SCR_SYSTEM_DARK:
        return true;
    case SCR_FAN:
        return !s_fan_is_light;
    default:
        return false;
    }
}


static ui_screen_id_t active_screen_id(void)
{
    lv_obj_t *scr = lv_screen_active();
    if (scr == aidogui_ui.screen1.root) return SCR_HOME;
    if (scr == aidogui_ui.detection.root) return SCR_DETECTION;
    if (scr == aidogui_ui.result.root) return SCR_RESULT;
    if (scr == aidogui_ui.menu.root) return SCR_MENU_DARK;
    if (scr == aidogui_ui.menulight.root) return SCR_MENU_LIGHT;
    if (scr == aidogui_ui.sensordark.root) return SCR_SENSOR_DARK;
    if (scr == aidogui_ui.sensorlight.root) return SCR_SENSOR_LIGHT;
    if (scr == aidogui_ui.networkdark.root) return SCR_NETWORK_DARK;
    if (scr == aidogui_ui.networklight.root) return SCR_NETWORK_LIGHT;
    if (scr == aidogui_ui.bledark.root) return SCR_BLE_DARK;
    if (scr == aidogui_ui.blelight.root) return SCR_BLE_LIGHT;
    if (scr == aidogui_ui.audiodark.root) return SCR_AUDIO_DARK;
    if (scr == aidogui_ui.audiolight.root) return SCR_AUDIO_LIGHT;
    if (scr == aidogui_ui.displaydark.root) return SCR_DISPLAY_DARK;
    if (scr == aidogui_ui.displaylight.root) return SCR_DISPLAY_LIGHT;
    if (scr == aidogui_ui.systemdark.root) return SCR_SYSTEM_DARK;
    if (scr == aidogui_ui.systemlight.root) return SCR_SYSTEM_LIGHT;
    if (scr == s_fan_root) return SCR_FAN;
    if (scr == s_monitor_root) return SCR_MONITOR;
    return SCR_NONE;
}

static int focus_count_for(ui_screen_id_t id)
{
    switch (id) {
    case SCR_HOME:
        return 0;
    case SCR_RESULT:
        return 1;
    case SCR_MENU_DARK:
    case SCR_MENU_LIGHT:
        return MENU_ITEM_COUNT;
    case SCR_NETWORK_DARK:
    case SCR_NETWORK_LIGHT:
    case SCR_BLE_DARK:
    case SCR_BLE_LIGHT:
        return 1;
    case SCR_AUDIO_DARK:
    case SCR_AUDIO_LIGHT:
        return 3;
    case SCR_DISPLAY_DARK:
    case SCR_DISPLAY_LIGHT:
        return 5;
    case SCR_SYSTEM_DARK:
    case SCR_SYSTEM_LIGHT:
        return 3;
    case SCR_FAN:
        return 2;
    default:
        return 0;
    }
}

static int default_focus_for(ui_screen_id_t id)
{
    (void)id;
    return 0;
}

static lv_obj_t *display_menu_style_row_ensure(bool light)
{
    lv_obj_t **row_slot = light ? &s_display_menu_row_light : &s_display_menu_row_dark;
    lv_obj_t **val_slot = light ? &s_display_menu_val_light : &s_display_menu_val_dark;
    lv_obj_t *stage = light ? aidogui_ui.displaylight.PageStage : aidogui_ui.displaydark.PageStage;
    if (!object_ok(stage)) return NULL;

    if (object_ok(*row_slot) && lv_obj_get_parent(*row_slot) == stage) {
        return *row_slot;
    }
    *row_slot = NULL;
    *val_slot = NULL;

    lv_obj_t *row = lv_obj_create(stage);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, 208, 32);
    lv_obj_set_pos(row, 16, 79);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(row, light ? lv_color_hex(0xFFFFFF) : lv_color_hex(0x081217), 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(row, 10, 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, light ? lv_color_hex(0xC5D7D3) : lv_color_hex(0x17323A), 0);

    lv_obj_t *lbl = lv_label_create(row);
    lv_obj_set_width(lbl, 86);
    lv_obj_set_height(lbl, 18);
    lv_obj_set_pos(lbl, 12, 8);
    lv_label_set_text(lbl, "菜单风格");
    lv_obj_set_style_text_font(lbl, &ui_font_menu_cn_12, 0);
    lv_obj_set_style_text_color(lbl, light ? lv_color_hex(0x5B757A) : lv_color_hex(0x71868E), 0);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_LEFT, 0);

    lv_obj_t *val = lv_label_create(row);
    lv_obj_set_width(val, 96);
    lv_obj_set_height(val, 20);
    lv_obj_set_pos(val, 98, 6);
    lv_label_set_text(val, menu_style_name((menu_style_t)settings_get()->menu_style));
    lv_obj_set_style_text_font(val, &ui_font_menu_cn_14, 0);
    lv_obj_set_style_text_color(val, light ? lv_color_hex(0x00798B) : lv_color_hex(0x22D3EE), 0);
    lv_obj_set_style_text_align(val, LV_TEXT_ALIGN_RIGHT, 0);

    *row_slot = row;
    *val_slot = val;
    bind_delete_guard(row);
    return row;
}

static lv_obj_t *focus_target_for(ui_screen_id_t id, int index)
{
    switch (id) {
    case SCR_HOME: return aidogui_ui.screen1.RingConfirm;
    case SCR_RESULT: return aidogui_ui.result.ResultConfirm;
    case SCR_MENU_DARK:
    case SCR_MENU_LIGHT:
        /* 三种菜单风格均自带原生高亮卡片与光晕边框，不叠加外置焦点环 */
        return NULL;
    case SCR_FAN:
        return index == 0 ? s_fan_mode_row : s_fan_speed_row;
    case SCR_NETWORK_DARK: return aidogui_ui.networkdark.WifiRow;
    case SCR_NETWORK_LIGHT: return aidogui_ui.networklight.WifiRow;
    case SCR_BLE_DARK: return aidogui_ui.bledark.BleRow;
    case SCR_BLE_LIGHT: return aidogui_ui.blelight.BleRow;
    case SCR_AUDIO_DARK:
        switch (index) {
        case 0: return aidogui_ui.audiodark.VolumeSlider;
        case 1: return aidogui_ui.audiodark.PromptRow;
        case 2: return aidogui_ui.audiodark.TestPlayButton;
        default: return NULL;
        }
    case SCR_AUDIO_LIGHT:
        switch (index) {
        case 0: return aidogui_ui.audiolight.VolumeSlider;
        case 1: return aidogui_ui.audiolight.PromptRow;
        case 2: return aidogui_ui.audiolight.TestPlayButton;
        default: return NULL;
        }
    case SCR_DISPLAY_DARK:
        switch (index) {
        case 0: return aidogui_ui.displaydark.NightButton;
        case 1: return display_menu_style_row_ensure(false);
        case 2: return aidogui_ui.displaydark.Row100;
        case 3: return aidogui_ui.displaydark.BacklightSlider;
        case 4: return aidogui_ui.displaydark.SleepRow;
        default: return NULL;
        }
    case SCR_DISPLAY_LIGHT:
        switch (index) {
        case 0: return aidogui_ui.displaylight.DayButton;
        case 1: return display_menu_style_row_ensure(true);
        case 2: return aidogui_ui.displaylight.Row100;
        case 3: return aidogui_ui.displaylight.BacklightSlider;
        case 4: return aidogui_ui.displaylight.SleepRow;
        default: return NULL;
        }
    case SCR_SYSTEM_DARK:
        switch (index) {
        case 0: return aidogui_ui.systemdark.Row148;
        case 1: return aidogui_ui.systemdark.RebootButton;
        case 2: return aidogui_ui.systemdark.ResetButton;
        default: return NULL;
        }
    case SCR_SYSTEM_LIGHT:
        switch (index) {
        case 0: return aidogui_ui.systemlight.Row148;
        case 1: return aidogui_ui.systemlight.RebootButton;
        case 2: return aidogui_ui.systemlight.ResetButton;
        default: return NULL;
        }
    default: return NULL;
    }
}

static lv_obj_t *screen_root_for(ui_screen_id_t id)
{
    switch (id) {
    case SCR_HOME: return aidogui_ui.screen1.root;
    case SCR_DETECTION: return aidogui_ui.detection.root;
    case SCR_RESULT: return aidogui_ui.result.root;
    case SCR_MENU_DARK: return aidogui_ui.menu.root;
    case SCR_MENU_LIGHT: return aidogui_ui.menulight.root;
    case SCR_SENSOR_DARK: return aidogui_ui.sensordark.root;
    case SCR_SENSOR_LIGHT: return aidogui_ui.sensorlight.root;
    case SCR_NETWORK_DARK: return aidogui_ui.networkdark.root;
    case SCR_NETWORK_LIGHT: return aidogui_ui.networklight.root;
    case SCR_BLE_DARK: return aidogui_ui.bledark.root;
    case SCR_BLE_LIGHT: return aidogui_ui.blelight.root;
    case SCR_AUDIO_DARK: return aidogui_ui.audiodark.root;
    case SCR_AUDIO_LIGHT: return aidogui_ui.audiolight.root;
    case SCR_DISPLAY_DARK: return aidogui_ui.displaydark.root;
    case SCR_DISPLAY_LIGHT: return aidogui_ui.displaylight.root;
    case SCR_SYSTEM_DARK: return aidogui_ui.systemdark.root;
    case SCR_SYSTEM_LIGHT: return aidogui_ui.systemlight.root;
    case SCR_FAN: return s_fan_root;
    case SCR_MONITOR: return s_monitor_root;
    default: return NULL;
    }
}

static lv_obj_t *screen_stage_for(ui_screen_id_t id)
{
    switch (id) {
    case SCR_HOME: return aidogui_ui.screen1.HomeStage;
    case SCR_DETECTION: return aidogui_ui.detection.DetectionStage;
    case SCR_RESULT: return aidogui_ui.result.ResultStage;
    case SCR_MENU_DARK: return aidogui_ui.menu.MenuStage;
    case SCR_MENU_LIGHT: return aidogui_ui.menulight.MenuLightStage;
    case SCR_SENSOR_DARK: return aidogui_ui.sensordark.PageStage;
    case SCR_SENSOR_LIGHT: return aidogui_ui.sensorlight.PageStage;
    case SCR_NETWORK_DARK: return aidogui_ui.networkdark.PageStage;
    case SCR_NETWORK_LIGHT: return aidogui_ui.networklight.PageStage;
    case SCR_BLE_DARK: return aidogui_ui.bledark.PageStage;
    case SCR_BLE_LIGHT: return aidogui_ui.blelight.PageStage;
    case SCR_AUDIO_DARK: return aidogui_ui.audiodark.PageStage;
    case SCR_AUDIO_LIGHT: return aidogui_ui.audiolight.PageStage;
    case SCR_DISPLAY_DARK: return aidogui_ui.displaydark.PageStage;
    case SCR_DISPLAY_LIGHT: return aidogui_ui.displaylight.PageStage;
    case SCR_SYSTEM_DARK: return aidogui_ui.systemdark.PageStage;
    case SCR_SYSTEM_LIGHT: return aidogui_ui.systemlight.PageStage;
    case SCR_FAN: return s_fan_stage;
    case SCR_MONITOR: return s_monitor_stage;
    default: return NULL;
    }
}

static void refresh_values_for(ui_screen_id_t id);
static void navigate_to(ui_screen_id_t target, int animation);
static bool font_can_render_utf8(const lv_font_t *font, const char *s);

static lv_obj_t *monitor_status_label(lv_obj_t *parent, int x, const char *glyph, lv_color_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_size(label, 20, 22);
    lv_obj_set_pos(label, x, 2);
    lv_label_set_text(label, glyph);
    lv_obj_set_style_text_font(label, &ui_font_ai_ai_font_a2efc8b8e51fbd031a7142a1_ttf_20, 0);
    lv_obj_set_style_text_color(label, color, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    return label;
}

static void monitor_screen_init(void)
{
    if (object_ok(s_monitor_root)) return;

    s_monitor_root = lv_obj_create(NULL);
    lv_obj_remove_flag(s_monitor_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_monitor_root, UI_WIDTH, UI_HEIGHT);

    s_monitor_stage = lv_obj_create(s_monitor_root);
    lv_obj_remove_style_all(s_monitor_stage);
    lv_obj_set_size(s_monitor_stage, UI_WIDTH, UI_HEIGHT);
    lv_obj_set_pos(s_monitor_stage, 0, 0);
    lv_obj_remove_flag(s_monitor_stage, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_monitor_stage, lv_color_hex(0x05080C), 0);
    lv_obj_set_style_bg_opa(s_monitor_stage, LV_OPA_COVER, 0);

    lv_obj_t *brand_ring = lv_obj_create(s_monitor_stage);
    lv_obj_remove_style_all(brand_ring);
    lv_obj_set_size(brand_ring, 16, 16);
    lv_obj_set_pos(brand_ring, 12, 6);
    lv_obj_set_style_radius(brand_ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(brand_ring, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(brand_ring, 1, 0);
    lv_obj_set_style_border_color(brand_ring, lv_color_hex(0x2B5A65), 0);

    lv_obj_t *brand_core = lv_obj_create(s_monitor_stage);
    lv_obj_remove_style_all(brand_core);
    lv_obj_set_size(brand_core, 6, 6);
    lv_obj_set_pos(brand_core, 17, 11);
    lv_obj_set_style_radius(brand_core, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(brand_core, lv_color_hex(0x22D3EE), 0);
    lv_obj_set_style_bg_opa(brand_core, LV_OPA_COVER, 0);

    lv_obj_t *title = lv_label_create(s_monitor_stage);
    lv_obj_set_size(title, 130, 24);
    lv_obj_set_pos(title, 34, 2);
    lv_label_set_text(title, "监测数据");
    lv_obj_set_style_text_font(title, &ui_font_prompt_cn_20, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(0xD7E8EB), 0);

    s_monitor_status_wifi = monitor_status_label(s_monitor_stage, 174, "\xEE\x9C\x81", lv_color_hex(0x73C9FF));
    s_monitor_status_bt = monitor_status_label(s_monitor_stage, 196, "\xEE\x9C\x82", lv_color_hex(0x69D6E7));
    monitor_status_label(s_monitor_stage, 218, "\xEE\xA1\x96", lv_color_hex(0x8BEFD2));

    lv_obj_t *top_rule = lv_obj_create(s_monitor_stage);
    lv_obj_remove_style_all(top_rule);
    lv_obj_set_size(top_rule, 216, 1);
    lv_obj_set_pos(top_rule, 12, 30);
    lv_obj_set_style_bg_color(top_rule, lv_color_hex(0x17323A), 0);
    lv_obj_set_style_bg_opa(top_rule, LV_OPA_COVER, 0);

    lv_obj_t *panel = lv_obj_create(s_monitor_stage);
    lv_obj_remove_style_all(panel);
    lv_obj_set_size(panel, 216, 124);
    lv_obj_set_pos(panel, 12, 36);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0x081217), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel, 8, 0);
    lv_obj_set_style_border_width(panel, 1, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(0x17323A), 0);

    s_monitor_legend = lv_label_create(panel);
    lv_obj_set_size(s_monitor_legend, 196, 16);
    lv_obj_set_pos(s_monitor_legend, 8, 3);
    lv_label_set_text(s_monitor_legend, "气阻 Rs (kΩ)  [OK]");
    lv_obj_set_style_text_font(s_monitor_legend, &ui_font_prompt_cn_12, 0);
    lv_obj_set_style_text_color(s_monitor_legend, lv_color_hex(0x34D399), 0);

    s_monitor_axis_top = lv_label_create(panel);
    lv_obj_set_size(s_monitor_axis_top, 30, 14);
    lv_obj_set_pos(s_monitor_axis_top, -4, 19);
    lv_obj_set_style_text_align(s_monitor_axis_top, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_text(s_monitor_axis_top, "100");
    lv_obj_set_style_text_font(s_monitor_axis_top, &ui_font_prompt_cn_12, 0);
    lv_obj_set_style_text_color(s_monitor_axis_top, lv_color_hex(0x607780), 0);

    s_monitor_axis_bottom = lv_label_create(panel);
    lv_obj_set_size(s_monitor_axis_bottom, 30, 14);
    lv_obj_set_pos(s_monitor_axis_bottom, -4, 92);
    lv_obj_set_style_text_align(s_monitor_axis_bottom, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_text(s_monitor_axis_bottom, "0");
    lv_obj_set_style_text_font(s_monitor_axis_bottom, &ui_font_prompt_cn_12, 0);
    lv_obj_set_style_text_color(s_monitor_axis_bottom, lv_color_hex(0x607780), 0);

    s_monitor_axis_unit = lv_label_create(panel);
    lv_obj_set_pos(s_monitor_axis_unit, 2, 50);
    lv_label_set_text(s_monitor_axis_unit, "kΩ");
    lv_obj_set_style_text_font(s_monitor_axis_unit, &ui_font_prompt_cn_12, 0);
    lv_obj_set_style_text_color(s_monitor_axis_unit, lv_color_hex(0x607780), 0);

    lv_obj_t *axis_time = lv_label_create(panel);
    lv_obj_set_size(axis_time, 56, 14);
    lv_obj_set_pos(axis_time, 80, 106);
    lv_obj_set_style_text_align(axis_time, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(axis_time, "时间(s)");
    lv_obj_set_style_text_font(axis_time, &ui_font_prompt_cn_12, 0);
    lv_obj_set_style_text_color(axis_time, lv_color_hex(0x607780), 0);

    lv_obj_t *y_axis = lv_obj_create(panel);
    lv_obj_remove_style_all(y_axis);
    lv_obj_set_size(y_axis, 1, 84);
    lv_obj_set_pos(y_axis, 26, 20);
    lv_obj_set_style_bg_color(y_axis, lv_color_hex(0x607780), 0);
    lv_obj_set_style_bg_opa(y_axis, LV_OPA_COVER, 0);

    lv_obj_t *x_axis = lv_obj_create(panel);
    lv_obj_remove_style_all(x_axis);
    lv_obj_set_size(x_axis, 182, 1);
    lv_obj_set_pos(x_axis, 26, 104);
    lv_obj_set_style_bg_color(x_axis, lv_color_hex(0x607780), 0);
    lv_obj_set_style_bg_opa(x_axis, LV_OPA_COVER, 0);

    s_monitor_chart = lv_chart_create(panel);
    lv_obj_set_size(s_monitor_chart, 178, 84);
    lv_obj_set_pos(s_monitor_chart, 28, 20);
    lv_obj_set_style_bg_color(s_monitor_chart, lv_color_hex(0x081217), 0);
    lv_obj_set_style_bg_opa(s_monitor_chart, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(s_monitor_chart, 0, 0);
    lv_obj_set_style_pad_all(s_monitor_chart, 0, 0);
    lv_obj_set_style_line_width(s_monitor_chart, 1, LV_PART_MAIN);
    lv_obj_set_style_line_color(s_monitor_chart, lv_color_hex(0x17323A), LV_PART_MAIN);
    lv_obj_set_style_line_width(s_monitor_chart, 2, LV_PART_ITEMS);
    lv_obj_set_style_width(s_monitor_chart, 2, LV_PART_INDICATOR);
    lv_obj_set_style_height(s_monitor_chart, 2, LV_PART_INDICATOR);
    lv_obj_set_style_radius(s_monitor_chart, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
    lv_chart_set_type(s_monitor_chart, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(s_monitor_chart, MONITOR_POINTS);
    lv_chart_set_div_line_count(s_monitor_chart, 4, 6);
    lv_chart_set_axis_range(s_monitor_chart, LV_CHART_AXIS_PRIMARY_Y, 0, 100);
    s_monitor_rs_series = lv_chart_add_series(s_monitor_chart, lv_color_hex(0x34D399), LV_CHART_AXIS_PRIMARY_Y);
    lv_chart_set_all_values(s_monitor_chart, s_monitor_rs_series, 0);

    s_monitor_values1 = lv_label_create(s_monitor_stage);
    lv_obj_set_size(s_monitor_values1, 216, 16);
    lv_obj_set_pos(s_monitor_values1, 16, 164);
    lv_obj_set_style_text_font(s_monitor_values1, &ui_font_prompt_cn_12, 0);
    lv_obj_set_style_text_color(s_monitor_values1, lv_color_hex(0xD7E8EB), 0);
    lv_obj_set_style_text_align(s_monitor_values1, LV_TEXT_ALIGN_LEFT, 0);

    s_monitor_values2 = lv_label_create(s_monitor_stage);
    lv_obj_set_size(s_monitor_values2, 216, 16);
    lv_obj_set_pos(s_monitor_values2, 16, 182);
    lv_obj_set_style_text_font(s_monitor_values2, &ui_font_prompt_cn_12, 0);
    lv_obj_set_style_text_color(s_monitor_values2, lv_color_hex(0xB8CDD2), 0);
    lv_obj_set_style_text_align(s_monitor_values2, LV_TEXT_ALIGN_LEFT, 0);

    s_monitor_values3 = lv_label_create(s_monitor_stage);
    lv_obj_set_size(s_monitor_values3, 216, 16);
    lv_obj_set_pos(s_monitor_values3, 16, 200);
    lv_obj_set_style_text_font(s_monitor_values3, &ui_font_prompt_cn_12, 0);
    lv_obj_set_style_text_color(s_monitor_values3, lv_color_hex(0xB8CDD2), 0);
    lv_obj_set_style_text_align(s_monitor_values3, LV_TEXT_ALIGN_LEFT, 0);

    s_monitor_last_sample_count = 0;
    s_monitor_has_sample = false;
    refresh_values_for(SCR_MONITOR);
}

static uint8_t fan_manual_speed(void)
{
    return settings_get()->fan_speed;
}

static void fan_apply_idle(void)
{
    bsp_fan_set(settings_get()->fan_auto ? 30 : fan_manual_speed());
}

static void fan_apply_detection(void)
{
    bsp_fan_set(settings_get()->fan_auto ? 100 : fan_manual_speed());
}

static void fan_apply_result(void)
{
    bsp_fan_set(settings_get()->fan_auto ? 35 : fan_manual_speed());
}

static lv_obj_t *fan_row_create(lv_obj_t *parent, int y)
{
    lv_obj_t *row = lv_obj_create(parent);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, 208, 28);
    lv_obj_set_pos(row, 16, y);
    lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(row, 9, 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_pad_all(row, 0, 0);
    return row;
}

static void fan_screen_init(void)
{
    if (object_ok(s_fan_root)) return;

    s_fan_root = lv_obj_create(NULL);
    lv_obj_remove_flag(s_fan_root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_fan_root, UI_WIDTH, UI_HEIGHT);

    s_fan_stage = lv_obj_create(s_fan_root);
    lv_obj_remove_style_all(s_fan_stage);
    lv_obj_set_size(s_fan_stage, UI_WIDTH, UI_HEIGHT);
    lv_obj_set_pos(s_fan_stage, 0, 0);
    lv_obj_remove_flag(s_fan_stage, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    s_fan_title = lv_label_create(s_fan_stage);
    lv_obj_set_pos(s_fan_title, 16, 2);
    lv_obj_set_size(s_fan_title, 150, 26);
    lv_label_set_text(s_fan_title, "风扇控制");
    lv_obj_set_style_text_font(s_fan_title, &ui_font_fan_cn_20, 0);

    s_fan_status_wifi = monitor_status_label(s_fan_stage, 174, "\xEE\x9C\x81", lv_color_hex(0x73C9FF));
    s_fan_status_bt = monitor_status_label(s_fan_stage, 196, "\xEE\x9C\x82", lv_color_hex(0x69D6E7));
    s_fan_status_bat = monitor_status_label(s_fan_stage, 218, "\xEE\xA1\x96", lv_color_hex(0x8BEFD2));

    s_fan_rule = lv_obj_create(s_fan_stage);
    lv_obj_remove_style_all(s_fan_rule);
    lv_obj_set_size(s_fan_rule, 216, 1);
    lv_obj_set_pos(s_fan_rule, 12, 29);

    s_fan_arc = lv_arc_create(s_fan_stage);
    lv_obj_set_size(s_fan_arc, 132, 132);
    lv_obj_set_pos(s_fan_arc, 54, 34);
    lv_obj_remove_flag(s_fan_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_arc_set_mode(s_fan_arc, LV_ARC_MODE_NORMAL);
    lv_arc_set_range(s_fan_arc, 0, 100);
    lv_arc_set_bg_angles(s_fan_arc, 135, 405);
    lv_arc_set_value(s_fan_arc, 0);
    lv_obj_set_style_bg_opa(s_fan_arc, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(s_fan_arc, 0, LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_fan_arc, 0, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_fan_arc, 11, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(s_fan_arc, true, LV_PART_MAIN);
    lv_obj_set_style_arc_width(s_fan_arc, 11, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(s_fan_arc, true, LV_PART_INDICATOR);
    lv_obj_remove_style(s_fan_arc, NULL, LV_PART_KNOB);

    s_fan_percent_label = lv_label_create(s_fan_stage);
    lv_obj_set_size(s_fan_percent_label, 132, 34);
    lv_obj_set_pos(s_fan_percent_label, 54, 78);
    lv_label_set_text(s_fan_percent_label, "0%");
    lv_obj_set_style_text_font(s_fan_percent_label, &ui_font_fan_cn_20, 0);
    lv_obj_set_style_text_align(s_fan_percent_label, LV_TEXT_ALIGN_CENTER, 0);

    s_fan_caption_label = lv_label_create(s_fan_stage);
    lv_obj_set_size(s_fan_caption_label, 132, 20);
    lv_obj_set_pos(s_fan_caption_label, 54, 111);
    lv_label_set_text(s_fan_caption_label, "当前转速");
    lv_obj_set_style_text_font(s_fan_caption_label, &ui_font_fan_cn_14, 0);
    lv_obj_set_style_text_align(s_fan_caption_label, LV_TEXT_ALIGN_CENTER, 0);

    s_fan_mode_row = fan_row_create(s_fan_stage, 174);
    s_fan_mode_label = lv_label_create(s_fan_mode_row);
    lv_obj_set_pos(s_fan_mode_label, 10, 6);
    lv_label_set_text(s_fan_mode_label, "模式");
    lv_obj_set_style_text_font(s_fan_mode_label, &ui_font_fan_cn_14, 0);

    s_fan_mode_value = lv_label_create(s_fan_mode_row);
    lv_obj_set_size(s_fan_mode_value, 100, 20);
    lv_obj_set_pos(s_fan_mode_value, 98, 4);
    lv_label_set_text(s_fan_mode_value, "自动");
    lv_obj_set_style_text_font(s_fan_mode_value, &ui_font_fan_cn_16, 0);
    lv_obj_set_style_text_align(s_fan_mode_value, LV_TEXT_ALIGN_RIGHT, 0);

    s_fan_speed_row = fan_row_create(s_fan_stage, 206);
    s_fan_speed_label = lv_label_create(s_fan_speed_row);
    lv_obj_set_pos(s_fan_speed_label, 10, 6);
    lv_label_set_text(s_fan_speed_label, "转速");
    lv_obj_set_style_text_font(s_fan_speed_label, &ui_font_fan_cn_14, 0);

    s_fan_speed_value = lv_label_create(s_fan_speed_row);
    lv_obj_set_size(s_fan_speed_value, 120, 20);
    lv_obj_set_pos(s_fan_speed_value, 78, 4);
    lv_label_set_text(s_fan_speed_value, "自动");
    lv_obj_set_style_text_font(s_fan_speed_value, &ui_font_fan_cn_16, 0);
    lv_obj_set_style_text_align(s_fan_speed_value, LV_TEXT_ALIGN_RIGHT, 0);
}

static void refresh_fan_page(void)
{
    if (!object_ok(s_fan_stage)) return;
    const bool light = s_fan_is_light;
    const lv_color_t accent = light ? lv_color_hex(0x00798B) : lv_color_hex(0x22D3EE);
    const lv_color_t text = light ? lv_color_hex(0x17373D) : lv_color_hex(0xD7E8EB);
    const lv_color_t muted = light ? lv_color_hex(0x587277) : lv_color_hex(0x91AAB0);
    const lv_color_t panel = light ? lv_color_hex(0xFFFFFF) : lv_color_hex(0x081217);
    const lv_color_t border = light ? lv_color_hex(0xB8CCC7) : lv_color_hex(0x17323A);

    lv_obj_set_style_text_color(s_fan_title, accent, 0);
    if (object_ok(s_fan_status_bat)) {
        lv_obj_set_style_text_color(s_fan_status_bat, light ? lv_color_hex(0x007A5A) : lv_color_hex(0x8BEFD2), 0);
    }
    lv_obj_set_style_bg_color(s_fan_rule, border, 0);
    lv_obj_set_style_bg_opa(s_fan_rule, LV_OPA_COVER, 0);
    lv_obj_set_style_arc_color(s_fan_arc, border, LV_PART_MAIN);
    lv_obj_set_style_arc_color(s_fan_arc, accent, LV_PART_INDICATOR);
    lv_obj_set_style_text_color(s_fan_percent_label, text, 0);
    lv_obj_set_style_text_color(s_fan_caption_label, muted, 0);

    lv_obj_t *rows[] = {s_fan_mode_row, s_fan_speed_row};
    for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i) {
        lv_obj_set_style_bg_color(rows[i], panel, 0);
        lv_obj_set_style_bg_opa(rows[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(rows[i], border, 0);
    }
    lv_obj_set_style_text_color(s_fan_mode_label, muted, 0);
    lv_obj_set_style_text_color(s_fan_speed_label, muted, 0);
    lv_obj_set_style_text_color(s_fan_mode_value, text, 0);
    lv_obj_set_style_text_color(s_fan_speed_value, accent, 0);

    app_settings_t *cfg = settings_get();
    int actual = cfg->fan_auto ? 30 : cfg->fan_speed;
    if (s_edit_mode == EDIT_FAN_SPEED) actual = cfg->fan_speed;
    if (actual < 0) actual = 0;
    if (actual > 100) actual = 100;
    lv_arc_set_value(s_fan_arc, actual);

    char percent[8];
    snprintf(percent, sizeof(percent), "%d%%", actual);
    set_label_text(s_fan_percent_label, percent);
    set_label_text(s_fan_mode_value, cfg->fan_auto ? "自动" : "手动");
    if (s_edit_mode == EDIT_FAN_SPEED) {
        char speed[18];
        snprintf(speed, sizeof(speed), "调节 %d%%", cfg->fan_speed);
        set_label_text(s_fan_speed_value, speed);
    } else if (cfg->fan_auto) {
        char speed[18];
        snprintf(speed, sizeof(speed), "自动 %d%%", actual);
        set_label_text(s_fan_speed_value, speed);
    } else {
        char speed[12];
        snprintf(speed, sizeof(speed), "%d%%", cfg->fan_speed);
        set_label_text(s_fan_speed_value, speed);
    }
}

static void open_fan_page(bool light)
{
    s_fan_is_light = light;
    fan_apply_idle();
    navigate_to(SCR_FAN, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT);
}

static void init_screen_for(ui_screen_id_t id)
{
    switch (id) {
    case SCR_HOME: ui_screen1_screen_init(); break;
    case SCR_DETECTION: ui_detection_screen_init(); break;
    case SCR_RESULT: ui_result_screen_init(); break;
    case SCR_MENU_DARK: ui_menu_screen_init(); break;
    case SCR_MENU_LIGHT: ui_menulight_screen_init(); break;
    case SCR_SENSOR_DARK: ui_sensordark_screen_init(); break;
    case SCR_SENSOR_LIGHT: ui_sensorlight_screen_init(); break;
    case SCR_NETWORK_DARK: ui_networkdark_screen_init(); break;
    case SCR_NETWORK_LIGHT: ui_networklight_screen_init(); break;
    case SCR_BLE_DARK: ui_bledark_screen_init(); break;
    case SCR_BLE_LIGHT: ui_blelight_screen_init(); break;
    case SCR_AUDIO_DARK: ui_audiodark_screen_init(); break;
    case SCR_AUDIO_LIGHT: ui_audiolight_screen_init(); break;
    case SCR_DISPLAY_DARK: ui_displaydark_screen_init(); break;
    case SCR_DISPLAY_LIGHT: ui_displaylight_screen_init(); break;
    case SCR_SYSTEM_DARK: ui_systemdark_screen_init(); break;
    case SCR_SYSTEM_LIGHT: ui_systemlight_screen_init(); break;
    case SCR_FAN: fan_screen_init(); refresh_fan_page(); break;
    case SCR_MONITOR: monitor_screen_init(); break;
    default: break;
    }
}

static void style_switch_widget(lv_obj_t *sw, bool light)
{
    if (!object_ok(sw)) return;
    const lv_color_t off_bg = light ? lv_color_hex(0xCBD7D4) : lv_color_hex(0x1E333B);
    const lv_color_t on_bg  = light ? lv_color_hex(0x008A9B) : lv_color_hex(0x22D3EE);
    lv_obj_set_style_bg_color(sw, off_bg, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(sw, 1, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_color(sw, light ? lv_color_hex(0xB3C5C0) : lv_color_hex(0x2B4A54),
                                  LV_PART_MAIN | LV_STATE_DEFAULT);

    /* LVGL 9 中 switch 的 INDICATOR 覆盖整个轨道，必须同时指定 DEFAULT 与 CHECKED */
    lv_obj_set_style_bg_color(sw, off_bg, LV_PART_INDICATOR | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_INDICATOR | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(sw, on_bg, LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(sw, lv_color_white(), LV_PART_KNOB | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(sw, LV_OPA_COVER, LV_PART_KNOB | LV_STATE_DEFAULT);
}

static void style_slider_widget(lv_obj_t *slider)
{
    if (!object_ok(slider)) return;
    lv_obj_set_width(slider, 200);
    lv_obj_set_x(slider, 20);
    lv_obj_set_style_pad_all(slider, 3, LV_PART_KNOB | LV_STATE_DEFAULT);
}

static void style_info_pill(lv_obj_t *btn, bool light, bool active, const char *text)
{
    if (!object_ok(btn)) return;
    lv_obj_set_width(btn, 168);
    lv_obj_set_height(btn, 28);
    lv_obj_set_x(btn, 36);
    lv_obj_set_style_radius(btn, 14, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(btn, 1, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_shadow_width(btn, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    if (active) {
        lv_obj_set_style_bg_color(btn, light ? lv_color_hex(0xDFF4EE) : lv_color_hex(0x0C2A2A),
                                  LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_color(btn, light ? lv_color_hex(0x0A8F73) : lv_color_hex(0x55F2B6),
                                      LV_PART_MAIN | LV_STATE_DEFAULT);
    } else {
        lv_obj_set_style_bg_color(btn, light ? lv_color_hex(0xF3F8F6) : lv_color_hex(0x0A161C),
                                  LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_color(btn, light ? lv_color_hex(0xBDD0CB) : lv_color_hex(0x1D3942),
                                      LV_PART_MAIN | LV_STATE_DEFAULT);
    }
    lv_obj_t *lbl = lv_obj_get_child(btn, 0);
    if (object_ok(lbl)) {
        lv_label_set_text(lbl, text);
        lv_obj_set_style_text_font(lbl, &ui_font_prompt_cn_14, 0);
        lv_obj_set_style_text_color(lbl,
            active ? (light ? lv_color_hex(0x066E58) : lv_color_hex(0x8BEFD2))
                   : (light ? lv_color_hex(0x526D72) : lv_color_hex(0x8CA6AC)), 0);
        lv_obj_center(lbl);
    }
}

static void polish_sleep_row(lv_obj_t *row, lv_obj_t *sw, bool light)
{
    if (object_ok(sw)) {
        lv_obj_add_flag(sw, LV_OBJ_FLAG_HIDDEN);
    }
    if (!object_ok(row)) return;
    lv_obj_t *hint = NULL;
    uint32_t cnt = lv_obj_get_child_count(row);
    for (uint32_t i = 0; i < cnt; ++i) {
        lv_obj_t *c = lv_obj_get_child(row, i);
        if (c != NULL && lv_obj_get_user_data(c) == (void *)(uintptr_t)0x51EEU) {
            hint = c;
            break;
        }
    }
    if (!object_ok(hint)) {
        hint = lv_label_create(row);
        lv_obj_set_user_data(hint, (void *)(uintptr_t)0x51EEU);
        lv_obj_set_width(hint, 96);
        lv_obj_set_height(hint, 20);
        lv_obj_set_align(hint, LV_ALIGN_RIGHT_MID);
        lv_obj_set_x(hint, -12);
        lv_obj_set_y(hint, 0);
        lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_style_text_font(hint, &ui_font_prompt_cn_14, 0);
        lv_label_set_text(hint, "确认关闭");
    }
    lv_obj_set_style_text_color(hint, light ? lv_color_hex(0x00798B) : lv_color_hex(0x69D6E7), 0);
}

static void polish_network_labels(lv_obj_t *wifi_label, lv_obj_t *ip_label)
{
    /* WifiLabel 原来只有 100 px，遇到 "优选家7楼 62%" 这种会折行/裁切；
     * 放到 138 px（x=12，右侧 WifiSwitch 在 x=158，不会重叠）并用省略号。 */
    if (object_ok(wifi_label)) {
        lv_obj_set_x(wifi_label, 12);
        lv_obj_set_width(wifi_label, 138);
        lv_label_set_long_mode(wifi_label, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_font(wifi_label, &ui_font_prompt_cn_14, 0);
    }
    /* IP 最长 255.255.255.255（15 字符），132 px 右对齐确保绝不截断。 */
    if (object_ok(ip_label)) {
        lv_obj_set_x(ip_label, 64);
        lv_obj_set_width(ip_label, 132);
        lv_obj_set_style_text_align(ip_label, LV_TEXT_ALIGN_RIGHT, 0);
        lv_obj_set_style_text_font(ip_label, &ui_font_prompt_cn_14, 0);
    }
}

static void polish_screen_widgets(ui_screen_id_t id)
{
    const bool light = screen_uses_light(id);
    switch (id) {
    case SCR_DETECTION:
        if (object_ok(aidogui_ui.detection.CapResp)) {
            lv_label_set_text(aidogui_ui.detection.CapResp, "CO2");
            lv_obj_set_style_text_font(aidogui_ui.detection.CapResp, &ui_font_prompt_cn_12, 0);
            lv_obj_set_y(aidogui_ui.detection.CapResp, 206);
            lv_obj_set_height(aidogui_ui.detection.CapResp, 14);
        }
        if (object_ok(aidogui_ui.detection.ValTemp)) lv_obj_set_style_text_font(aidogui_ui.detection.ValTemp, &ui_font_prompt_cn_12, 0);
        if (object_ok(aidogui_ui.detection.ValHumi)) lv_obj_set_style_text_font(aidogui_ui.detection.ValHumi, &ui_font_prompt_cn_12, 0);
        if (object_ok(aidogui_ui.detection.ValRs))   lv_obj_set_style_text_font(aidogui_ui.detection.ValRs,   &ui_font_prompt_cn_12, 0);
        if (object_ok(aidogui_ui.detection.ValResp)) lv_obj_set_style_text_font(aidogui_ui.detection.ValResp, &ui_font_prompt_cn_12, 0);
        break;
    case SCR_SENSOR_DARK:
        /* 适配三路融合新布局：顶排 3 格紧凑环境条用 12px，主卡气阻用 16px，CO2 与 MQ-137 全宽保留设计器坐标 */
        if (object_ok(aidogui_ui.sensordark.MetricVal1)) lv_obj_set_style_text_font(aidogui_ui.sensordark.MetricVal1, &ui_font_prompt_cn_12, 0);
        if (object_ok(aidogui_ui.sensordark.MetricVal2)) lv_obj_set_style_text_font(aidogui_ui.sensordark.MetricVal2, &ui_font_prompt_cn_12, 0);
        if (object_ok(aidogui_ui.sensordark.MetricVal3)) lv_obj_set_style_text_font(aidogui_ui.sensordark.MetricVal3, &ui_font_prompt_cn_12, 0);
        if (object_ok(aidogui_ui.sensordark.MetricVal4)) lv_obj_set_style_text_font(aidogui_ui.sensordark.MetricVal4, &ui_font_prompt_cn_16, 0);
        if (object_ok(aidogui_ui.sensordark.RespLabel)) {
            lv_obj_set_width(aidogui_ui.sensordark.RespLabel, 216);
            lv_obj_set_style_text_font(aidogui_ui.sensordark.RespLabel, &ui_font_prompt_cn_12, 0);
        }
        if (object_ok(aidogui_ui.sensordark.Mq137Val)) {
            lv_obj_set_style_text_font(aidogui_ui.sensordark.Mq137Val, &ui_font_prompt_cn_12, 0);
        }
        break;
    case SCR_SENSOR_LIGHT:
        if (object_ok(aidogui_ui.sensorlight.MetricVal1)) lv_obj_set_style_text_font(aidogui_ui.sensorlight.MetricVal1, &ui_font_prompt_cn_12, 0);
        if (object_ok(aidogui_ui.sensorlight.MetricVal2)) lv_obj_set_style_text_font(aidogui_ui.sensorlight.MetricVal2, &ui_font_prompt_cn_12, 0);
        if (object_ok(aidogui_ui.sensorlight.MetricVal3)) lv_obj_set_style_text_font(aidogui_ui.sensorlight.MetricVal3, &ui_font_prompt_cn_12, 0);
        if (object_ok(aidogui_ui.sensorlight.MetricVal4)) lv_obj_set_style_text_font(aidogui_ui.sensorlight.MetricVal4, &ui_font_prompt_cn_16, 0);
        if (object_ok(aidogui_ui.sensorlight.RespLabel)) {
            lv_obj_set_width(aidogui_ui.sensorlight.RespLabel, 216);
            lv_obj_set_style_text_font(aidogui_ui.sensorlight.RespLabel, &ui_font_prompt_cn_12, 0);
        }
        if (object_ok(aidogui_ui.sensorlight.Mq137Val)) {
            lv_obj_set_style_text_font(aidogui_ui.sensorlight.Mq137Val, &ui_font_prompt_cn_12, 0);
        }
        break;
    case SCR_NETWORK_DARK:
        style_switch_widget(aidogui_ui.networkdark.WifiSwitch, false);
        polish_network_labels(aidogui_ui.networkdark.WifiLabel, aidogui_ui.networkdark.Value148);
        break;
    case SCR_NETWORK_LIGHT:
        style_switch_widget(aidogui_ui.networklight.WifiSwitch, true);
        polish_network_labels(aidogui_ui.networklight.WifiLabel, aidogui_ui.networklight.Value148);
        break;
    case SCR_BLE_DARK:
        style_switch_widget(aidogui_ui.bledark.BleSwitch, false);
        if (object_ok(aidogui_ui.bledark.Value148)) lv_obj_set_style_text_font(aidogui_ui.bledark.Value148, &ui_font_prompt_cn_14, 0);
        break;
    case SCR_BLE_LIGHT:
        style_switch_widget(aidogui_ui.blelight.BleSwitch, true);
        if (object_ok(aidogui_ui.blelight.Value148)) lv_obj_set_style_text_font(aidogui_ui.blelight.Value148, &ui_font_prompt_cn_14, 0);
        break;
    case SCR_AUDIO_DARK:
        style_switch_widget(aidogui_ui.audiodark.PromptSwitch, false);
        style_slider_widget(aidogui_ui.audiodark.VolumeSlider);
        if (object_ok(aidogui_ui.audiodark.VolumeValue)) lv_obj_set_style_text_font(aidogui_ui.audiodark.VolumeValue, &ui_font_prompt_cn_14, 0);
        break;
    case SCR_AUDIO_LIGHT:
        style_switch_widget(aidogui_ui.audiolight.PromptSwitch, true);
        style_slider_widget(aidogui_ui.audiolight.VolumeSlider);
        if (object_ok(aidogui_ui.audiolight.VolumeValue)) lv_obj_set_style_text_font(aidogui_ui.audiolight.VolumeValue, &ui_font_prompt_cn_14, 0);
        break;
    case SCR_DISPLAY_DARK:
        display_menu_style_row_ensure(false);
        if (object_ok(aidogui_ui.displaydark.ThemeLabel)) lv_obj_set_y(aidogui_ui.displaydark.ThemeLabel, 50);
        if (object_ok(aidogui_ui.displaydark.DayButton)) lv_obj_set_y(aidogui_ui.displaydark.DayButton, 46);
        if (object_ok(aidogui_ui.displaydark.NightButton)) lv_obj_set_y(aidogui_ui.displaydark.NightButton, 46);
        if (object_ok(aidogui_ui.displaydark.Row100)) {
            lv_obj_set_y(aidogui_ui.displaydark.Row100, 117);
            lv_obj_set_height(aidogui_ui.displaydark.Row100, 32);
        }
        if (object_ok(aidogui_ui.displaydark.Label100)) lv_obj_set_y(aidogui_ui.displaydark.Label100, 7);
        if (object_ok(aidogui_ui.displaydark.Value100)) {
            lv_obj_set_y(aidogui_ui.displaydark.Value100, 6);
            lv_obj_set_style_text_font(aidogui_ui.displaydark.Value100, &ui_font_prompt_cn_14, 0);
        }
        if (object_ok(aidogui_ui.displaydark.BacklightLabel)) lv_obj_set_y(aidogui_ui.displaydark.BacklightLabel, 155);
        if (object_ok(aidogui_ui.displaydark.BacklightValue)) {
            lv_obj_set_y(aidogui_ui.displaydark.BacklightValue, 155);
            lv_obj_set_style_text_font(aidogui_ui.displaydark.BacklightValue, &ui_font_prompt_cn_14, 0);
        }
        if (object_ok(aidogui_ui.displaydark.BacklightSlider)) lv_obj_set_y(aidogui_ui.displaydark.BacklightSlider, 178);
        style_slider_widget(aidogui_ui.displaydark.BacklightSlider);
        if (object_ok(aidogui_ui.displaydark.SleepRow)) {
            lv_obj_set_y(aidogui_ui.displaydark.SleepRow, 198);
            lv_obj_set_height(aidogui_ui.displaydark.SleepRow, 32);
        }
        if (object_ok(aidogui_ui.displaydark.SleepLabel)) lv_obj_set_y(aidogui_ui.displaydark.SleepLabel, 7);
        polish_sleep_row(aidogui_ui.displaydark.SleepRow, aidogui_ui.displaydark.SleepSwitch, false);
        break;
    case SCR_DISPLAY_LIGHT:
        display_menu_style_row_ensure(true);
        if (object_ok(aidogui_ui.displaylight.ThemeLabel)) lv_obj_set_y(aidogui_ui.displaylight.ThemeLabel, 50);
        if (object_ok(aidogui_ui.displaylight.DayButton)) lv_obj_set_y(aidogui_ui.displaylight.DayButton, 46);
        if (object_ok(aidogui_ui.displaylight.NightButton)) lv_obj_set_y(aidogui_ui.displaylight.NightButton, 46);
        if (object_ok(aidogui_ui.displaylight.Row100)) {
            lv_obj_set_y(aidogui_ui.displaylight.Row100, 117);
            lv_obj_set_height(aidogui_ui.displaylight.Row100, 32);
        }
        if (object_ok(aidogui_ui.displaylight.Label100)) lv_obj_set_y(aidogui_ui.displaylight.Label100, 7);
        if (object_ok(aidogui_ui.displaylight.Value100)) {
            lv_obj_set_y(aidogui_ui.displaylight.Value100, 6);
            lv_obj_set_style_text_font(aidogui_ui.displaylight.Value100, &ui_font_prompt_cn_14, 0);
        }
        if (object_ok(aidogui_ui.displaylight.BacklightLabel)) lv_obj_set_y(aidogui_ui.displaylight.BacklightLabel, 155);
        if (object_ok(aidogui_ui.displaylight.BacklightValue)) {
            lv_obj_set_y(aidogui_ui.displaylight.BacklightValue, 155);
            lv_obj_set_style_text_font(aidogui_ui.displaylight.BacklightValue, &ui_font_prompt_cn_14, 0);
        }
        if (object_ok(aidogui_ui.displaylight.BacklightSlider)) lv_obj_set_y(aidogui_ui.displaylight.BacklightSlider, 178);
        style_slider_widget(aidogui_ui.displaylight.BacklightSlider);
        if (object_ok(aidogui_ui.displaylight.SleepRow)) {
            lv_obj_set_y(aidogui_ui.displaylight.SleepRow, 198);
            lv_obj_set_height(aidogui_ui.displaylight.SleepRow, 32);
        }
        if (object_ok(aidogui_ui.displaylight.SleepLabel)) lv_obj_set_y(aidogui_ui.displaylight.SleepLabel, 7);
        polish_sleep_row(aidogui_ui.displaylight.SleepRow, aidogui_ui.displaylight.SleepSwitch, true);
        break;
    case SCR_SYSTEM_DARK:
        if (object_ok(aidogui_ui.systemdark.Value52))  lv_obj_set_style_text_font(aidogui_ui.systemdark.Value52,  &ui_font_prompt_cn_14, 0);
        if (object_ok(aidogui_ui.systemdark.Value100)) lv_obj_set_style_text_font(aidogui_ui.systemdark.Value100, &ui_font_prompt_cn_14, 0);
        if (object_ok(aidogui_ui.systemdark.Value148)) lv_obj_set_style_text_font(aidogui_ui.systemdark.Value148, &ui_font_prompt_cn_14, 0);
        break;
    case SCR_SYSTEM_LIGHT:
        if (object_ok(aidogui_ui.systemlight.Value52))  lv_obj_set_style_text_font(aidogui_ui.systemlight.Value52,  &ui_font_prompt_cn_14, 0);
        if (object_ok(aidogui_ui.systemlight.Value100)) lv_obj_set_style_text_font(aidogui_ui.systemlight.Value100, &ui_font_prompt_cn_14, 0);
        if (object_ok(aidogui_ui.systemlight.Value148)) lv_obj_set_style_text_font(aidogui_ui.systemlight.Value148, &ui_font_prompt_cn_14, 0);
        break;
    default:
        (void)light;
        break;
    }
}

static void prepare_screen_for_display(ui_screen_id_t id)
{
    lv_obj_t *root = screen_root_for(id);
    lv_obj_t *stage = screen_stage_for(id);
    if (!object_ok(root) || !object_ok(stage)) return;

    const bool light = screen_uses_light(id);
    lv_obj_set_size(root, UI_WIDTH, UI_HEIGHT);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(root, light ? lv_color_hex(0xEAF1EF) : lv_color_hex(0x05080C), 0);
    lv_obj_set_style_bg_grad_color(root, light ? lv_color_hex(0xE1ECE8) : lv_color_hex(0x091117), 0);
    lv_obj_set_style_bg_grad_dir(root, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_stop(root, 0, 0);
    lv_obj_set_style_bg_grad_stop(root, 255, 0);
    lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(root, 0, 0);
    lv_obj_set_style_radius(root, 0, 0);
    lv_obj_set_style_pad_all(root, 0, 0);

    if (lv_obj_get_parent(stage) != root) return;

    if (id == SCR_MENU_DARK || id == SCR_MENU_LIGHT) {
        int focus = s_focus_memory[id] >= 0 ? s_focus_memory[id] : 0;
        if (focus >= MENU_ITEM_COUNT) focus = 0;
        menu_views_prepare(stage, id == SCR_MENU_LIGHT,
                           (menu_style_t)settings_get()->menu_style, focus);
    }
    polish_screen_widgets(id);
    lv_obj_set_size(stage, UI_WIDTH, UI_HEIGHT);
    lv_obj_set_pos(stage, 0, 0);
    lv_obj_update_layout(root);
}

static lv_color_t focus_accent(void)
{
    if (s_edit_mode != EDIT_NONE) {
        return screen_uses_light(s_screen_id) ? lv_color_hex(0xD97706) : lv_color_hex(0xF59E0B);
    }
    return screen_uses_light(s_screen_id) ? lv_color_hex(0x00798B) : lv_color_hex(0x22D3EE);
}

static void focus_ring_apply_theme(void)
{
    if (!object_ok(s_focus_ring)) return;
    lv_color_t accent = focus_accent();
    lv_obj_set_style_border_color(s_focus_ring, accent, 0);
    lv_obj_set_style_shadow_color(s_focus_ring, accent, 0);
}

static void focus_anim_x_cb(void *var, int32_t v) { lv_obj_set_x((lv_obj_t *)var, v); }
static void focus_anim_y_cb(void *var, int32_t v) { lv_obj_set_y((lv_obj_t *)var, v); }
static void focus_anim_w_cb(void *var, int32_t v) { lv_obj_set_width((lv_obj_t *)var, v); }
static void focus_anim_h_cb(void *var, int32_t v) { lv_obj_set_height((lv_obj_t *)var, v); }

static void focus_ring_animate_prop(lv_anim_exec_xcb_t exec_cb, int32_t start, int32_t end)
{
    if (start == end) {
        exec_cb(s_focus_ring, end);
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_focus_ring);
    lv_anim_set_exec_cb(&a, exec_cb);
    lv_anim_set_values(&a, start, end);
    lv_anim_set_duration(&a, FOCUS_ANIM_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

static void focus_ring_hide(void)
{
    if (object_ok(s_focus_ring)) {
        lv_anim_delete(s_focus_ring, NULL);
        lv_obj_add_flag(s_focus_ring, LV_OBJ_FLAG_HIDDEN);
    }
    s_focus_target = NULL;
    s_focus_ring_placed = false;
}

static void focus_ring_move_to(bool glide)
{
    if (!object_ok(s_focus_ring) || !object_ok(s_focus_target) || s_confirm_mode != CONFIRM_NONE) return;

    lv_area_t area;
    lv_obj_get_coords(s_focus_target, &area);
    int32_t w = lv_area_get_width(&area) + 4;
    int32_t h = lv_area_get_height(&area) + 4;
    if (w <= 4 || h <= 4 || w > UI_WIDTH || h > UI_HEIGHT) return;

    int32_t x = area.x1 - 2;
    int32_t y = area.y1 - 2;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x + w > UI_WIDTH) x = UI_WIDTH - w;
    if (y + h > UI_HEIGHT) y = UI_HEIGHT - h;

    if (s_focus_ring_placed && s_focus_ring_cache[0] == x && s_focus_ring_cache[1] == y &&
        s_focus_ring_cache[2] == w && s_focus_ring_cache[3] == h) {
        return;
    }

    /* 动态贴合目标控件圆角：全圆角药丸/圆形按钮配全圆角焦点框，卡片配 radius+2，彻底消除四角露缝 */
    int32_t target_rad = lv_obj_get_style_radius(s_focus_target, LV_PART_MAIN);
    int32_t min_half = (w < h ? w : h) / 2;
    int32_t ring_rad = (target_rad >= min_half || target_rad >= 100)
                           ? LV_RADIUS_CIRCLE
                           : (target_rad > 4 ? target_rad + 2 : 6);
    lv_obj_set_style_radius(s_focus_ring, ring_rad, 0);

    if (glide && s_focus_ring_placed && !lv_obj_has_flag(s_focus_ring, LV_OBJ_FLAG_HIDDEN)) {
        lv_anim_delete(s_focus_ring, focus_anim_x_cb);
        lv_anim_delete(s_focus_ring, focus_anim_y_cb);
        lv_anim_delete(s_focus_ring, focus_anim_w_cb);
        lv_anim_delete(s_focus_ring, focus_anim_h_cb);
        focus_ring_animate_prop(focus_anim_x_cb, lv_obj_get_x(s_focus_ring), x);
        focus_ring_animate_prop(focus_anim_y_cb, lv_obj_get_y(s_focus_ring), y);
        focus_ring_animate_prop(focus_anim_w_cb, lv_obj_get_width(s_focus_ring), w);
        focus_ring_animate_prop(focus_anim_h_cb, lv_obj_get_height(s_focus_ring), h);
    } else {
        lv_anim_delete(s_focus_ring, focus_anim_x_cb);
        lv_anim_delete(s_focus_ring, focus_anim_y_cb);
        lv_anim_delete(s_focus_ring, focus_anim_w_cb);
        lv_anim_delete(s_focus_ring, focus_anim_h_cb);
        lv_obj_set_pos(s_focus_ring, x, y);
        lv_obj_set_size(s_focus_ring, w, h);
    }

    s_focus_ring_cache[0] = x;
    s_focus_ring_cache[1] = y;
    s_focus_ring_cache[2] = w;
    s_focus_ring_cache[3] = h;
    s_focus_ring_placed = true;
}

static void focus_ring_position(void)
{
    focus_ring_move_to(false);
}

static void focus_update(bool animate)
{
    if (!object_ok(s_focus_ring) || s_confirm_mode != CONFIRM_NONE) {
        focus_ring_hide();
        return;
    }
    int count = focus_count_for(s_screen_id);
    if (count <= 0) {
        focus_ring_hide();
        return;
    }
    if (s_focus_index < 0) s_focus_index = 0;
    if (s_focus_index >= count) s_focus_index = count - 1;
    if (s_screen_id == SCR_MENU_DARK || s_screen_id == SCR_MENU_LIGHT) {
        focus_ring_hide();
        menu_views_set_focus(s_screen_id == SCR_MENU_LIGHT, s_focus_index, 0, animate);
        return;
    }
    lv_obj_t *target = focus_target_for(s_screen_id, s_focus_index);
    if (!object_ok(target)) {
        focus_ring_hide();
        return;
    }
    bool was_placed = s_focus_ring_placed && !lv_obj_has_flag(s_focus_ring, LV_OBJ_FLAG_HIDDEN);
    bool changed = target != s_focus_target;
    s_focus_target = target;
    focus_ring_apply_theme();
    lv_obj_remove_flag(s_focus_ring, LV_OBJ_FLAG_HIDDEN);
    lv_obj_scroll_to_view(target, LV_ANIM_OFF);
    lv_obj_update_layout(target);

    if (was_placed && changed && animate) {
        /* 同屏移动焦点：保持常亮不闪灭，丝滑弹性滑行到新选项 */
        lv_obj_set_style_opa(s_focus_ring, LV_OPA_COVER, 0);
        focus_ring_move_to(true);
    } else {
        /* 首次出现或切屏首落位：直接落位并轻柔淡入 */
        focus_ring_move_to(false);
        if (!was_placed && animate) {
            lv_anim_delete(s_focus_ring, NULL);
            lv_obj_set_style_opa(s_focus_ring, LV_OPA_TRANSP, 0);
            lv_obj_fade_in(s_focus_ring, FOCUS_FADE_MS, 0);
        } else {
            lv_obj_set_style_opa(s_focus_ring, LV_OPA_COVER, 0);
        }
    }
}

static void focus_move(int delta)
{
    int count = focus_count_for(s_screen_id);
    if (count <= 1) return;
    s_focus_index = (s_focus_index + delta + count) % count;
    s_focus_memory[s_screen_id] = s_focus_index;
    if (s_screen_id == SCR_MENU_DARK || s_screen_id == SCR_MENU_LIGHT) {
        focus_ring_hide();
        menu_views_set_focus(s_screen_id == SCR_MENU_LIGHT, s_focus_index, delta, true);
        return;
    }
    focus_update(true);
}

static void refresh_values_for(ui_screen_id_t id);

static void status_icons_for(ui_screen_id_t id, lv_obj_t **wifi, lv_obj_t **ble)
{
    *wifi = NULL;
    *ble = NULL;
    switch (id) {
    case SCR_HOME:
        *wifi = aidogui_ui.screen1.StatusWifi;
        *ble = aidogui_ui.screen1.StatusBluetooth;
        break;
    case SCR_DETECTION:
        *wifi = aidogui_ui.detection.StatusWifi;
        *ble = aidogui_ui.detection.StatusBluetooth;
        break;
    case SCR_RESULT:
        *wifi = aidogui_ui.result.StatusWifi;
        *ble = aidogui_ui.result.StatusBluetooth;
        break;
    case SCR_MENU_DARK:
        *wifi = aidogui_ui.menu.StatusWifi;
        *ble = aidogui_ui.menu.StatusBluetooth;
        break;
    case SCR_MENU_LIGHT:
        *wifi = aidogui_ui.menulight.StatusWifi;
        *ble = aidogui_ui.menulight.StatusBluetooth;
        break;
    case SCR_SENSOR_DARK:
        *wifi = aidogui_ui.sensordark.StatusWifi;
        *ble = aidogui_ui.sensordark.StatusBluetooth;
        break;
    case SCR_SENSOR_LIGHT:
        *wifi = aidogui_ui.sensorlight.StatusWifi;
        *ble = aidogui_ui.sensorlight.StatusBluetooth;
        break;
    case SCR_NETWORK_DARK:
        *wifi = aidogui_ui.networkdark.StatusWifi;
        *ble = aidogui_ui.networkdark.StatusBluetooth;
        break;
    case SCR_NETWORK_LIGHT:
        *wifi = aidogui_ui.networklight.StatusWifi;
        *ble = aidogui_ui.networklight.StatusBluetooth;
        break;
    case SCR_BLE_DARK:
        *wifi = aidogui_ui.bledark.StatusWifi;
        *ble = aidogui_ui.bledark.StatusBluetooth;
        break;
    case SCR_BLE_LIGHT:
        *wifi = aidogui_ui.blelight.StatusWifi;
        *ble = aidogui_ui.blelight.StatusBluetooth;
        break;
    case SCR_AUDIO_DARK:
        *wifi = aidogui_ui.audiodark.StatusWifi;
        *ble = aidogui_ui.audiodark.StatusBluetooth;
        break;
    case SCR_AUDIO_LIGHT:
        *wifi = aidogui_ui.audiolight.StatusWifi;
        *ble = aidogui_ui.audiolight.StatusBluetooth;
        break;
    case SCR_DISPLAY_DARK:
        *wifi = aidogui_ui.displaydark.StatusWifi;
        *ble = aidogui_ui.displaydark.StatusBluetooth;
        break;
    case SCR_DISPLAY_LIGHT:
        *wifi = aidogui_ui.displaylight.StatusWifi;
        *ble = aidogui_ui.displaylight.StatusBluetooth;
        break;
    case SCR_SYSTEM_DARK:
        *wifi = aidogui_ui.systemdark.StatusWifi;
        *ble = aidogui_ui.systemdark.StatusBluetooth;
        break;
    case SCR_SYSTEM_LIGHT:
        *wifi = aidogui_ui.systemlight.StatusWifi;
        *ble = aidogui_ui.systemlight.StatusBluetooth;
        break;
    case SCR_MONITOR:
        *wifi = s_monitor_status_wifi;
        *ble = s_monitor_status_bt;
        break;
    case SCR_FAN:
        *wifi = s_fan_status_wifi;
        *ble = s_fan_status_bt;
        break;
    default:
        break;
    }
}

static lv_obj_t *status_badge_ensure(lv_obj_t *icon)
{
    if (!object_ok(icon)) return NULL;

    lv_obj_t *dot = lv_obj_get_child(icon, 0);
    if (object_ok(dot)) return dot;

    dot = lv_obj_create(icon);
    lv_obj_remove_style_all(dot);
    lv_obj_set_size(dot, 9, 9);
    lv_obj_align(dot, LV_ALIGN_BOTTOM_RIGHT, 1, 1);
    lv_obj_remove_flag(dot, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(dot, 1, 0);

    lv_obj_t *check = lv_label_create(dot);
    lv_label_set_text(check, "\xEE\x9C\xBE");
    lv_obj_set_style_text_font(check, &ui_font_status_badge_9, 0);
    lv_obj_set_style_text_color(check, lv_color_white(), 0);
    lv_obj_center(check);
    return dot;
}

static void apply_status_icon(lv_obj_t *icon, bool enabled, bool connected,
                              bool light, const char *name)
{
    if (!object_ok(icon)) return;

    radio_state_t state = !enabled ? RADIO_OFF
                                   : (connected ? RADIO_CONNECTED : RADIO_CONNECTING);
    /* 把 (state, light, 已初始化标志) 编码进 user_data，未变化时直接跳过，
     * 避免 value_timer 每 500 ms 无条件标脏顶栏导致周期性重绘与闪烁。 */
    uintptr_t packed = 0x80u | ((uintptr_t)state & 0x0Fu) | (light ? 0x10u : 0u);
    uintptr_t prev_packed = (uintptr_t)lv_obj_get_user_data(icon);
    if (prev_packed == packed) return;

    radio_state_t previous = (prev_packed & 0x80u)
                                 ? (radio_state_t)(prev_packed & 0x0Fu)
                                 : RADIO_OFF;
    lv_obj_set_user_data(icon, (void *)packed);

    if (!enabled) {
        lv_obj_add_flag(icon, LV_OBJ_FLAG_HIDDEN);
        return;
    }

    lv_obj_remove_flag(icon, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(icon, LV_OBJ_FLAG_OVERFLOW_VISIBLE);

    lv_color_t color = connected
        ? (light ? lv_color_hex(0x007A5A) : lv_color_hex(0x55F2B6))
        : (light ? lv_color_hex(0xB86B00) : lv_color_hex(0xFFB74D));

    lv_obj_set_style_text_color(icon, color, 0);
    lv_obj_set_style_text_opa(icon, LV_OPA_COVER, 0);

    lv_obj_t *dot = status_badge_ensure(icon);
    if (!object_ok(dot)) return;
    lv_obj_t *check = lv_obj_get_child(dot, 0);
    lv_obj_set_style_bg_color(dot, color, 0);
    lv_obj_set_style_border_color(dot, light ? lv_color_white() : lv_color_hex(0x081217), 0);

    if (object_ok(check)) {
        if (connected) lv_obj_remove_flag(check, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(check, LV_OBJ_FLAG_HIDDEN);
    }

    if (previous != state) {
        lv_anim_delete(dot, NULL);
        lv_obj_set_style_opa(dot, LV_OPA_TRANSP, 0);
        lv_obj_fade_in(dot, 200, 0);
        ESP_LOGI(TAG, "%s 状态图标: %s", name, connected ? "已连接" : "连接中");
    }
}

static void refresh_top_status(ui_screen_id_t id)
{
    lv_obj_t *wifi = NULL;
    lv_obj_t *ble = NULL;
    status_icons_for(id, &wifi, &ble);
    bool light = screen_uses_light(id);
    apply_status_icon(wifi, net_wifi_enabled(), net_wifi_connected(), light, "WiFi");
    apply_status_icon(ble, net_ble_enabled(), net_ble_connected(), light, "蓝牙");
}

static void toast_opa_cb(void *var, int32_t v)
{
    lv_obj_t *obj = (lv_obj_t *)var;
    if (object_ok(obj)) lv_obj_set_style_opa(obj, (lv_opa_t)v, 0);
}

static void toast_y_cb(void *var, int32_t v)
{
    lv_obj_t *obj = (lv_obj_t *)var;
    if (object_ok(obj)) lv_obj_set_y(obj, v);
}

static void toast_fade_done_cb(lv_anim_t *a)
{
    lv_obj_t *obj = (lv_obj_t *)a->var;
    if (object_ok(obj)) lv_obj_del(obj);
    if (s_toast == obj) s_toast = NULL;
}

static void toast_delete(void)
{
    if (s_toast_timer != NULL) {
        lv_timer_del(s_toast_timer);
        s_toast_timer = NULL;
    }
    if (object_ok(s_toast)) {
        lv_anim_delete(s_toast, NULL);
        lv_obj_del(s_toast);
    }
    s_toast = NULL;
}

static void toast_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    s_toast_timer = NULL;
    if (!object_ok(s_toast)) {
        s_toast = NULL;
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_toast);
    lv_anim_set_exec_cb(&a, toast_opa_cb);
    lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_TRANSP);
    lv_anim_set_duration(&a, 150);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in);
    lv_anim_set_completed_cb(&a, toast_fade_done_cb);
    lv_anim_start(&a);
}

static void show_toast_theme(const char *text, bool light)
{
    if (text == NULL) return;
    toast_delete();
    s_toast = lv_obj_create(lv_layer_top());
    bind_delete_guard(s_toast);
    lv_obj_remove_style_all(s_toast);
    lv_obj_set_size(s_toast, 212, 30);
    lv_obj_align(s_toast, LV_ALIGN_BOTTOM_MID, 0, -10);
    lv_obj_remove_flag(s_toast, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_toast, light ? lv_color_white() : lv_color_hex(0x0B1A22), 0);
    lv_obj_set_style_bg_opa(s_toast, 245, 0);
    lv_obj_set_style_radius(s_toast, 10, 0);
    lv_obj_set_style_border_width(s_toast, 1, 0);
    lv_obj_set_style_border_color(s_toast, focus_accent(), 0);
    lv_obj_set_style_shadow_width(s_toast, 10, 0);
    lv_obj_set_style_shadow_color(s_toast, lv_color_black(), 0);
    lv_obj_set_style_shadow_opa(s_toast, light ? 40 : 90, 0);

    lv_obj_t *label = lv_label_create(s_toast);
    lv_label_set_text(label, text);
    const lv_font_t *toast_font = &ui_font_prompt_cn_16;
    if (s_screen_id == SCR_FAN) {
        toast_font = &ui_font_fan_cn_16;
    } else if (!font_can_render_utf8(&ui_font_prompt_cn_16, text) &&
               font_can_render_utf8(&ui_font_menu_cn_16, text)) {
        toast_font = &ui_font_menu_cn_16;
    }
    lv_obj_set_style_text_font(label, toast_font, 0);
    lv_obj_set_style_text_color(label, light ? lv_color_hex(0x17373D) : lv_color_hex(0xD7E8EB), 0);
    lv_obj_center(label);

    /* 轻盈上浮 + 淡入，告别生硬弹出与突然闪没 */
    lv_obj_set_style_opa(s_toast, LV_OPA_TRANSP, 0);
    lv_anim_t ao;
    lv_anim_init(&ao);
    lv_anim_set_var(&ao, s_toast);
    lv_anim_set_exec_cb(&ao, toast_opa_cb);
    lv_anim_set_values(&ao, LV_OPA_TRANSP, LV_OPA_COVER);
    lv_anim_set_duration(&ao, 150);
    lv_anim_set_path_cb(&ao, lv_anim_path_ease_out);
    lv_anim_start(&ao);

    lv_anim_t ay;
    lv_anim_init(&ay);
    lv_anim_set_var(&ay, s_toast);
    lv_anim_set_exec_cb(&ay, toast_y_cb);
    lv_anim_set_values(&ay, -2, -10);
    lv_anim_set_duration(&ay, 170);
    lv_anim_set_path_cb(&ay, lv_anim_path_ease_out);
    lv_anim_start(&ay);

    s_toast_timer = lv_timer_create(toast_timer_cb, 1450, NULL);
    lv_timer_set_repeat_count(s_toast_timer, 1);
}

static void show_toast(const char *text)
{
    show_toast_theme(text, screen_uses_light(s_screen_id));
}

static void finish_edit_mode(bool commit)
{
    bool need_save = false;
    bool need_refresh = false;
    bool saved = false;

    if (s_audio_dirty) {
        if (commit) {
            need_save = true;
        } else {
            settings_get()->volume = s_edit_audio_backup;
            need_refresh = true;
        }
        s_audio_dirty = false;
    }
    if (s_brightness_dirty) {
        if (commit) {
            need_save = true;
        } else {
            settings_get()->brightness = s_edit_brightness_backup;
            bsp_backlight_set(s_edit_brightness_backup);
            need_refresh = true;
        }
        s_brightness_dirty = false;
    }
    if (s_fan_speed_dirty) {
        if (commit) {
            need_save = true;
        } else {
            settings_get()->fan_speed = s_edit_fan_speed_backup;
            bsp_fan_set(fan_manual_speed());
            need_refresh = true;
        }
        s_fan_speed_dirty = false;
    }
    if (need_save) {
        settings_save();
        saved = true;
    }
    s_edit_mode = EDIT_NONE;
    focus_ring_apply_theme();
    if (need_refresh) refresh_values_for(s_screen_id);
    if (saved) audio_prompt_play(AUDIO_PROMPT_SETTINGS_SAVED);
}

static void close_confirm(void)
{
    if (object_ok(s_confirm_overlay)) lv_obj_del(s_confirm_overlay);
    s_confirm_overlay = NULL;
    s_confirm_buttons[0] = NULL;
    s_confirm_buttons[1] = NULL;
    s_confirm_labels[0] = NULL;
    s_confirm_labels[1] = NULL;
    s_confirm_mode = CONFIRM_NONE;
    focus_update(true);
}

static void update_confirm_visual(void)
{
    bool light = screen_uses_light(s_screen_id);
    for (int i = 0; i < 2; i++) {
        if (!object_ok(s_confirm_buttons[i])) continue;
        bool selected = (s_confirm_choice == i);
        lv_obj_set_style_bg_color(s_confirm_buttons[i],
                                  selected ? focus_accent() : (light ? lv_color_white() : lv_color_hex(0x0A1A20)), 0);
        lv_obj_set_style_bg_opa(s_confirm_buttons[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(s_confirm_buttons[i], selected ? 0 : 1, 0);
        lv_obj_set_style_border_color(s_confirm_buttons[i],
                                      light ? lv_color_hex(0xC3D4D0) : lv_color_hex(0x17323A), 0);
        lv_obj_set_style_text_color(s_confirm_labels[i],
                                    selected ? (light ? lv_color_white() : lv_color_hex(0x05080C))
                                             : (light ? lv_color_hex(0x17373D) : lv_color_hex(0xD7E8EB)), 0);
    }
}

static void confirm_execute(void)
{
    confirm_mode_t action = s_confirm_mode;
    close_confirm();
    if (action == CONFIRM_RESET) {
        settings_reset_defaults();
        const app_settings_t *s = settings_get();
        /* 恢复默认后要把主题、联网开关、风扇状态一起落回硬件与界面，
         * 否则界面还停在旧主题/旧开关上，与 NVS 内容对不上。 */
        s_light_theme = s->light_theme;
        s_fan_is_light = s->light_theme;
        menu_views_invalidate(false);
        menu_views_invalidate(true);
        net_wifi_set_enabled(s->wifi_enabled);
        net_ble_set_enabled(s->ble_enabled);
        fan_apply_idle();
        audio_prompt_play(AUDIO_PROMPT_SETTINGS_SAVED);
        bsp_backlight_set(s->brightness);
        lcd_set_rotation(s->rotation);
        lv_obj_invalidate(lv_screen_active());
        lv_obj_invalidate(lv_layer_top());
        refresh_values_for(s_screen_id);
        /* 默认主题可能和当前系统页相反，先切到目标主题页，再按目标主题弹 toast，
         * 避免浅色页切深色后 toast 仍是浅色配色。 */
        ui_screen_id_t theme_target = s_screen_id;
        if (s_screen_id == SCR_SYSTEM_LIGHT && !s_light_theme) {
            theme_target = SCR_SYSTEM_DARK;
        } else if (s_screen_id == SCR_SYSTEM_DARK && s_light_theme) {
            theme_target = SCR_SYSTEM_LIGHT;
        }
        if (theme_target != s_screen_id) {
            navigate_to(theme_target, LV_SCREEN_LOAD_ANIM_NONE);
        }
        show_toast_theme("已恢复默认", s_light_theme);
    } else if (action == CONFIRM_REBOOT) {
        esp_restart();
    }
}

static void open_confirm(confirm_mode_t mode)
{
    if (mode == CONFIRM_NONE || s_confirm_mode != CONFIRM_NONE) return;
    toast_delete();
    s_confirm_mode = mode;
    s_confirm_choice = 0;
    bool light = screen_uses_light(s_screen_id);
    focus_ring_hide();

    s_confirm_overlay = lv_obj_create(lv_layer_top());
    bind_delete_guard(s_confirm_overlay);
    lv_obj_remove_style_all(s_confirm_overlay);
    lv_obj_set_size(s_confirm_overlay, UI_WIDTH, UI_HEIGHT);
    lv_obj_set_pos(s_confirm_overlay, 0, 0);
    lv_obj_remove_flag(s_confirm_overlay, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_confirm_overlay, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_confirm_overlay, 165, 0);

    lv_obj_t *panel = lv_obj_create(s_confirm_overlay);
    lv_obj_remove_style_all(panel);
    lv_obj_set_size(panel, 210, 112);
    lv_obj_center(panel);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(panel, light ? lv_color_white() : lv_color_hex(0x081217), 0);
    lv_obj_set_style_bg_opa(panel, 255, 0);
    lv_obj_set_style_radius(panel, 6, 0);
    lv_obj_set_style_border_width(panel, 1, 0);
    lv_obj_set_style_border_color(panel, focus_accent(), 0);
    lv_obj_set_style_shadow_width(panel, 12, 0);
    lv_obj_set_style_shadow_color(panel, lv_color_black(), 0);
    lv_obj_set_style_shadow_opa(panel, 80, 0);

    lv_obj_t *title = lv_label_create(panel);
    lv_label_set_text(title, mode == CONFIRM_REBOOT ? "重启设备" : "恢复默认?");
    lv_obj_set_style_text_font(title, &ui_font_prompt_cn_20, 0);
    lv_obj_set_style_text_color(title, light ? lv_color_hex(0x17373D) : lv_color_hex(0xD7E8EB), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 10);

    static const char *button_text[2] = {"取消", "确定"};
    for (int i = 0; i < 2; i++) {
        s_confirm_buttons[i] = lv_obj_create(panel);
        lv_obj_remove_style_all(s_confirm_buttons[i]);
        lv_obj_set_size(s_confirm_buttons[i], 68, 28);
        lv_obj_align(s_confirm_buttons[i], LV_ALIGN_TOP_LEFT, 34 + i * 74, 46);
        lv_obj_remove_flag(s_confirm_buttons[i], LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(s_confirm_buttons[i], 4, 0);
        s_confirm_labels[i] = lv_label_create(s_confirm_buttons[i]);
        lv_label_set_text(s_confirm_labels[i], button_text[i]);
        lv_obj_set_style_text_font(s_confirm_labels[i], &ui_font_prompt_cn_16, 0);
        lv_obj_center(s_confirm_labels[i]);
    }

    lv_obj_t *hint = lv_label_create(panel);
    lv_label_set_text(hint, "方向键选择  确认 / 返回");
    lv_obj_set_style_text_font(hint, &ui_font_prompt_cn_14, 0);
    lv_obj_set_style_text_color(hint, light ? lv_color_hex(0x5A7276) : lv_color_hex(0x91AAB0), 0);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -8);
    update_confirm_visual();
    lv_obj_set_style_opa(s_confirm_overlay, LV_OPA_TRANSP, 0);
    lv_obj_fade_in(s_confirm_overlay, 120, 0);
}

static void history_overlay_update(void)
{
    int count = history_count();
    if (count <= 0) {
        s_history_index = 0;
        set_label_text(s_history_counter, "暂无检测记录");
        set_label_text(s_history_detail, "完成一次检测后\n自动保存传感器数据");
        return;
    }
    if (s_history_index < 0) s_history_index = count - 1;
    if (s_history_index >= count) s_history_index = 0;

    history_record_t rec;
    if (!history_get(s_history_index, &rec)) return;

    char counter[64];
    char temp[24], humi[24], press[24], rs[24], co2[24];
    snprintf(counter, sizeof(counter), "记录  %d / %d", s_history_index + 1, count);
    if (rec.valid && isfinite(rec.temp_c)) snprintf(temp, sizeof(temp), "温度 %.1f°C", rec.temp_c);
    else snprintf(temp, sizeof(temp), "温度 --");
    if (rec.valid && isfinite(rec.humi_pct)) snprintf(humi, sizeof(humi), "湿度 %.0f%%", rec.humi_pct);
    else snprintf(humi, sizeof(humi), "湿度 --");
    if (rec.valid && isfinite(rec.pressure_hpa)) snprintf(press, sizeof(press), "气压 %.0f hPa", rec.pressure_hpa);
    else snprintf(press, sizeof(press), "气压 --");
    if (rec.gas_valid && isfinite(rec.rs_kohm)) snprintf(rs, sizeof(rs), "气阻 %.1f kΩ", rec.rs_kohm);
    else snprintf(rs, sizeof(rs), "气阻 --");
    if (rec.co2_valid) snprintf(co2, sizeof(co2), "CO2 %u ppm", (unsigned)rec.co2_ppm);
    else snprintf(co2, sizeof(co2), "CO2 --");

    char detail[256];
    snprintf(detail, sizeof(detail), "序号 #%lu\n%s  %s\n%s\n%s\n%s\n结果 待检测",
             (unsigned long)rec.sequence, temp, humi, press, rs, co2);
    set_label_text(s_history_counter, counter);
    set_label_text(s_history_detail, detail);
}

static void close_history_overlay(void)
{
    if (object_ok(s_history_overlay)) lv_obj_del(s_history_overlay);
    s_history_overlay = NULL;
    s_history_counter = NULL;
    s_history_detail = NULL;
    focus_update(true);
}

static void open_history_overlay(void)
{
    if (object_ok(s_history_overlay)) return;
    toast_delete();
    focus_ring_hide();
    s_history_index = 0;

    const bool light = screen_uses_light(s_screen_id);
    const lv_color_t bg = light ? lv_color_hex(0xEAF1EF) : lv_color_hex(0x05080C);
    const lv_color_t card = light ? lv_color_hex(0xFFFFFF) : lv_color_hex(0x081217);
    const lv_color_t border = light ? lv_color_hex(0xB8CCC7) : lv_color_hex(0x17323A);
    const lv_color_t ink = light ? lv_color_hex(0x17373D) : lv_color_hex(0xD7E8EB);
    const lv_color_t muted = light ? lv_color_hex(0x587277) : lv_color_hex(0x91AAB0);
    const lv_color_t accent = light ? lv_color_hex(0x00798B) : lv_color_hex(0x55F2B6);

    s_history_overlay = lv_obj_create(lv_layer_top());
    bind_delete_guard(s_history_overlay);
    lv_obj_remove_style_all(s_history_overlay);
    lv_obj_set_size(s_history_overlay, UI_WIDTH, UI_HEIGHT);
    lv_obj_set_pos(s_history_overlay, 0, 0);
    lv_obj_remove_flag(s_history_overlay, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(s_history_overlay, bg, 0);
    lv_obj_set_style_bg_opa(s_history_overlay, LV_OPA_COVER, 0);

    lv_obj_t *title = lv_label_create(s_history_overlay);
    lv_label_set_text(title, "历史检测记录");
    lv_obj_set_style_text_font(title, &ui_font_prompt_cn_20, 0);
    lv_obj_set_style_text_color(title, ink, 0);
    lv_obj_align(title, LV_ALIGN_TOP_LEFT, 16, 8);

    lv_obj_t *panel = lv_obj_create(s_history_overlay);
    lv_obj_remove_style_all(panel);
    lv_obj_set_size(panel, 208, 164);
    lv_obj_align(panel, LV_ALIGN_TOP_MID, 0, 40);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(panel, card, 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel, 10, 0);
    lv_obj_set_style_border_width(panel, 1, 0);
    lv_obj_set_style_border_color(panel, border, 0);

    s_history_counter = lv_label_create(panel);
    lv_obj_set_style_text_font(s_history_counter, &ui_font_prompt_cn_16, 0);
    lv_obj_set_style_text_color(s_history_counter, accent, 0);
    lv_obj_align(s_history_counter, LV_ALIGN_TOP_LEFT, 12, 8);

    s_history_detail = lv_label_create(panel);
    lv_obj_set_width(s_history_detail, 184);
    lv_obj_set_style_text_font(s_history_detail, &ui_font_prompt_cn_14, 0);
    lv_obj_set_style_text_color(s_history_detail, ink, 0);
    lv_obj_set_style_text_line_space(s_history_detail, 4, 0);
    lv_obj_align(s_history_detail, LV_ALIGN_TOP_LEFT, 12, 34);

    lv_obj_t *hint = lv_label_create(s_history_overlay);
    lv_label_set_text(hint, "左右翻记录  返回关闭");
    lv_obj_set_style_text_font(hint, &ui_font_prompt_cn_14, 0);
    lv_obj_set_style_text_color(hint, muted, 0);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -8);

    history_overlay_update();
    lv_obj_set_style_opa(s_history_overlay, LV_OPA_TRANSP, 0);
    lv_obj_fade_in(s_history_overlay, 140, 0);
}

static void handle_history_key(button_id_t key, bool repeat)
{
    (void)repeat;
    int count = history_count();
    if (key == BTN_LEFT && count > 0) {
        s_history_index--;
        history_overlay_update();
    } else if (key == BTN_RIGHT && count > 0) {
        s_history_index++;
        history_overlay_update();
    } else if (key == BTN_BACK || key == BTN_OK) {
        close_history_overlay();
    }
}

static void navigate_home(void)
{
    galaxy_effect_attach(NULL, GALAXY_MODE_OFF, 120, 120);
    focus_ring_hide();
    fan_apply_idle();
    finish_edit_mode(true);
    init_screen_for(SCR_HOME);
    prepare_screen_for_display(SCR_HOME);
    _ui_screen_change_ex(&aidogui_ui.screen1.root, LV_SCREEN_LOAD_ANIM_FADE_IN, 190, 0, false, true);
    s_input_lock_until = lv_tick_get() + SCREEN_LOCK_MS;
}

static void navigate_to(ui_screen_id_t target, int animation)
{
    galaxy_effect_attach(NULL, GALAXY_MODE_OFF, 120, 120);
    focus_ring_hide();
    finish_edit_mode(true);
    init_screen_for(target);
    prepare_screen_for_display(target);
    switch (target) {
    case SCR_HOME:
        _ui_screen_change_ex(&aidogui_ui.screen1.root, animation, 190, 0, false, true);
        break;
    case SCR_MONITOR:
        _ui_screen_change_ex(&s_monitor_root, animation, 210, 0, false, true);
        break;
    case SCR_MENU_DARK:
        _ui_screen_change_ex(&aidogui_ui.menu.root, animation, 190, 0, false, true);
        break;
    case SCR_MENU_LIGHT:
        _ui_screen_change_ex(&aidogui_ui.menulight.root, animation, 190, 0, false, true);
        break;
    case SCR_SENSOR_DARK:
        _ui_screen_change_ex(&aidogui_ui.sensordark.root, animation, 190, 0, false, true);
        break;
    case SCR_SENSOR_LIGHT:
        _ui_screen_change_ex(&aidogui_ui.sensorlight.root, animation, 190, 0, false, true);
        break;
    case SCR_NETWORK_DARK:
        _ui_screen_change_ex(&aidogui_ui.networkdark.root, animation, 190, 0, false, true);
        break;
    case SCR_NETWORK_LIGHT:
        _ui_screen_change_ex(&aidogui_ui.networklight.root, animation, 190, 0, false, true);
        break;
    case SCR_BLE_DARK:
        _ui_screen_change_ex(&aidogui_ui.bledark.root, animation, 190, 0, false, true);
        break;
    case SCR_BLE_LIGHT:
        _ui_screen_change_ex(&aidogui_ui.blelight.root, animation, 190, 0, false, true);
        break;
    case SCR_AUDIO_DARK:
        _ui_screen_change_ex(&aidogui_ui.audiodark.root, animation, 190, 0, false, true);
        break;
    case SCR_AUDIO_LIGHT:
        _ui_screen_change_ex(&aidogui_ui.audiolight.root, animation, 190, 0, false, true);
        break;
    case SCR_DISPLAY_DARK:
        _ui_screen_change_ex(&aidogui_ui.displaydark.root, animation, 200, 0, false, true);
        break;
    case SCR_DISPLAY_LIGHT:
        _ui_screen_change_ex(&aidogui_ui.displaylight.root, animation, 200, 0, false, true);
        break;
    case SCR_SYSTEM_DARK:
        _ui_screen_change_ex(&aidogui_ui.systemdark.root, animation, 190, 0, false, true);
        break;
    case SCR_SYSTEM_LIGHT:
        _ui_screen_change_ex(&aidogui_ui.systemlight.root, animation, 190, 0, false, true);
        break;
    case SCR_FAN:
        _ui_screen_change_ex(&s_fan_root, animation, 190, 0, false, true);
        break;
    default:
        break;
    }
    lv_obj_t *target_root = screen_root_for(target);
    if (object_ok(target_root)) {
        lv_obj_update_layout(target_root);
    }
    s_input_lock_until = lv_tick_get() + SCREEN_LOCK_MS;
}

static void navigate_menu(void)
{
    finish_edit_mode(true);
    navigate_to(s_light_theme ? SCR_MENU_LIGHT : SCR_MENU_DARK,
                LV_SCREEN_LOAD_ANIM_FADE_IN);
}

static void cancel_measure_timer(void)
{
    if (s_measure_timer != NULL) {
        lv_timer_del(s_measure_timer);
        s_measure_timer = NULL;
    }
}

static void show_result(void)
{
    galaxy_effect_attach(NULL, GALAXY_MODE_OFF, 120, 120);
    focus_ring_hide();
    fan_apply_result();
    cancel_measure_timer();
    bool saved = history_capture_current();
    cloud_relay_notify_detect_finish(s_measure_duration_ms, s_measure_origin);
    sensor_data_t d;
    sensor_get(&d);
    init_screen_for(SCR_RESULT);
    prepare_screen_for_display(SCR_RESULT);
    _ui_screen_change_ex(&aidogui_ui.result.root, LV_SCREEN_LOAD_ANIM_FADE_IN, 220, 0, false, true);
    s_input_lock_until = lv_tick_get() + SCREEN_LOCK_MS;
    if (!d.valid) {
        audio_prompt_play(AUDIO_PROMPT_SENSOR_ERROR);
    } else if (saved) {
        audio_prompt_play(AUDIO_PROMPT_DETECTION_DONE);
    } else {
        audio_prompt_play(AUDIO_PROMPT_SAVE_ERROR);
    }
}

static void measure_tick_cb(lv_timer_t *timer)
{
    (void)timer;
    if (lv_screen_active() != aidogui_ui.detection.root) {
        cancel_measure_timer();
        return;
    }
    const uint32_t total_ms = s_measure_duration_ms >= 1000U ? s_measure_duration_ms : 3200U;
    uint32_t elapsed = lv_tick_elaps(s_measure_start_ms);
    if (elapsed >= total_ms) {
        cancel_measure_timer();
        show_result();
        return;
    }
    uint32_t pct = (elapsed * 100U) / total_ms;
    if (pct > 99U) pct = 99U;
    const char *stage = (pct < 35U) ? "01/03 · PURGE"
                      : (pct < 78U) ? "02/03 · SAMPLING"
                                    : "03/03 · ANALYZE";
    lv_color_t col = (pct < 35U) ? lv_color_hex(0x67E8F9)
                   : (pct < 78U) ? lv_color_hex(0x5EEAD4)
                                 : lv_color_hex(0x34D399);
    if (object_ok(aidogui_ui.detection.StageHint)) {
        char buf[36];
        snprintf(buf, sizeof(buf), "%s · %u%%", stage, (unsigned)pct);
        set_label_text(aidogui_ui.detection.StageHint, buf);
        lv_obj_set_style_text_color(aidogui_ui.detection.StageHint, col, 0);
    }
}

static void start_measurement_ex(uint32_t duration_ms, const char *origin, bool emit_started)
{
    if (duration_ms < 1000U) duration_ms = 3200U;
    if (duration_ms > 30000U) duration_ms = 30000U;
    s_measure_duration_ms = duration_ms;
    snprintf(s_measure_origin, sizeof(s_measure_origin), "%s",
             (origin != NULL && origin[0] != '\0') ? origin : "device");

    cloud_relay_notify_detect_start(duration_ms, s_measure_origin, emit_started);

    if (object_ok(s_history_overlay)) close_history_overlay();
    if (s_confirm_mode != CONFIRM_NONE) close_confirm();

    galaxy_effect_attach(NULL, GALAXY_MODE_OFF, 120, 120);
    focus_ring_hide();
    fan_apply_detection();
    finish_edit_mode(true);
    init_screen_for(SCR_DETECTION);
    prepare_screen_for_display(SCR_DETECTION);
    if (object_ok(aidogui_ui.detection.StageHint)) {
        set_label_text(aidogui_ui.detection.StageHint, "01/03 · PURGE · 0%");
    }
    _ui_screen_change_ex(&aidogui_ui.detection.root, LV_SCREEN_LOAD_ANIM_FADE_IN, 190, 0, false, true);
    s_input_lock_until = lv_tick_get() + SCREEN_LOCK_MS;
    cancel_measure_timer();
    s_measure_start_ms = lv_tick_get();
    s_measure_timer = lv_timer_create(measure_tick_cb, 120, NULL);
    audio_prompt_play(AUDIO_PROMPT_START_DETECTION);
}

static void start_measurement(void)
{
    start_measurement_ex(3200U, "device", true);
}

static void cancel_measurement_ex(bool emit_cancel)
{
    cancel_measure_timer();
    if (emit_cancel) {
        cloud_relay_notify_detect_cancel(s_measure_origin);
    }
    audio_prompt_play(AUDIO_PROMPT_DETECTION_CANCELLED);
    navigate_home();
}

static void cancel_measurement(void)
{
    cancel_measurement_ex(true);
}

/* ------------------------- UTF-8 文本安全处理 ------------------------- */

/* 解出一个 UTF-8 码点，*cursor 前进到下一个字符。
 * 返回 0 表示字符串结束，UTF8_INVALID_CP 表示字节序列非法。 */
#define UTF8_INVALID_CP 0xFFFFFFFFu

static uint32_t utf8_next_codepoint(const char **cursor)
{
    const unsigned char *p = (const unsigned char *)*cursor;
    if (p == NULL || *p == '\0') return 0U;

    uint32_t cp;
    int len;
    if (*p < 0x80) { cp = *p; len = 1; }
    else if ((*p & 0xE0) == 0xC0) { cp = (uint32_t)(*p & 0x1F); len = 2; }
    else if ((*p & 0xF0) == 0xE0) { cp = (uint32_t)(*p & 0x0F); len = 3; }
    else if ((*p & 0xF8) == 0xF0) { cp = (uint32_t)(*p & 0x07); len = 4; }
    else { *cursor += 1; return UTF8_INVALID_CP; }

    for (int i = 1; i < len; ++i) {
        if ((p[i] & 0xC0) != 0x80) { *cursor += 1; return UTF8_INVALID_CP; }
        cp = (cp << 6) | (uint32_t)(p[i] & 0x3F);
    }
    *cursor += len;
    return cp;
}

/* 是否每个字符都在该字库里（缺字会显示豆腐块，例如任意中文热点名）。
 * 非法 UTF-8（例如 GBK 编码的热点名）一律视为不可渲染。 */
static bool font_can_render_utf8(const lv_font_t *font, const char *s)
{
    if (font == NULL || s == NULL || s[0] == '\0') return false;

    const char *p = s;
    lv_font_glyph_dsc_t dsc;
    uint32_t cp;
    while ((cp = utf8_next_codepoint(&p)) != 0U) {
        if (cp == UTF8_INVALID_CP) return false;
        memset(&dsc, 0, sizeof(dsc));
        if (!lv_font_get_glyph_dsc(font, &dsc, cp, 0)) return false;
        if (dsc.is_placeholder) return false;
    }
    return true;
}

/* 按 UTF-8 字符边界截断（绝不劈开多字节字符）。 */
static void utf8_truncate_copy(char *dst, size_t dst_size, const char *src, size_t max_chars)
{
    if (dst == NULL || dst_size == 0) return;
    dst[0] = '\0';
    if (src == NULL || max_chars == 0) return;

    size_t used = 0;
    size_t chars = 0;
    const char *p = src;
    while (*p != '\0' && chars < max_chars) {
        const char *next = p;
        const uint32_t cp = utf8_next_codepoint(&next);
        if (cp == 0U || cp == UTF8_INVALID_CP) break;
        const size_t len = (size_t)(next - p);
        if (used + len + 1 > dst_size) break;
        memcpy(dst + used, p, len);
        used += len;
        chars++;
        p = next;
    }
    dst[used] = '\0';
}

static bool utf8_is_ascii(const char *s)
{
    if (s == NULL) return false;
    for (const unsigned char *p = (const unsigned char *)s; *p != '\0'; ++p) {
        if (*p >= 0x80) return false;
    }
    return true;
}

static void refresh_network(ui_screen_id_t id)
{
    bool enabled = net_wifi_enabled();
    bool connected = net_wifi_connected();
    bool light = id == SCR_NETWORK_LIGHT;
    const char *status = net_wifi_status_text();
    const char *ssid = net_wifi_ssid();
    const bool has_ssid = (ssid != NULL && ssid[0] != '\0');
    const unsigned signal = (unsigned)net_wifi_signal();
    char network_name[48];
    if (connected) {
        /* 热点名先按码点截断（不能再拿 %.14s 劈断多字节 UTF-8），
         * 再用字库校验：像 "优选家7楼" 这类未收录中文会显示豆腐块，
         * 这种情况统一降级成字库 100% 覆盖的 "无线网络 XX%"。 */
        bool use_ssid = has_ssid && font_can_render_utf8(&ui_font_prompt_cn_14, ssid);
        if (use_ssid) {
            char ssid_safe[40];
            /* 138 px 宽、14 px 字库：ASCII 约 7 px/字符 → 12 个字符，
             * 中文字符约 14 px → 7 个字符，都给 " XX%" 留出位置。 */
            const size_t budget = utf8_is_ascii(ssid) ? 12U : 7U;
            utf8_truncate_copy(ssid_safe, sizeof(ssid_safe), ssid, budget);
            snprintf(network_name, sizeof(network_name), "%s %u%%", ssid_safe, signal);
            if (!font_can_render_utf8(&ui_font_prompt_cn_14, network_name)) use_ssid = false;
        }
        if (!use_ssid) {
            snprintf(network_name, sizeof(network_name), "无线网络 %u%%", signal);
        }
    } else if (enabled) {
        snprintf(network_name, sizeof(network_name), "%s", has_ssid ? "Wi-Fi 连接中" : "Wi-Fi 未配网");
    } else {
        snprintf(network_name, sizeof(network_name), "Wi-Fi 已关闭");
    }
    const char *pill_text = !enabled ? "Wi-Fi 已关闭" : (connected ? "网络已连接" : "蓝牙/串口配网");
    lv_color_t status_color = connected ? (light ? lv_color_hex(0x08745D) : lv_color_hex(0x8BEFD2))
                                        : (enabled ? (light ? lv_color_hex(0x8A5A00) : lv_color_hex(0xFBBF24))
                                                   : (light ? lv_color_hex(0x5A7276) : lv_color_hex(0x91AAB0)));
    if (id == SCR_NETWORK_DARK) {
        set_label_text(aidogui_ui.networkdark.Value52, status);
        set_label_text(aidogui_ui.networkdark.Value148, net_ip());
        set_label_text(aidogui_ui.networkdark.WifiLabel, network_name);
        set_switch_checked(aidogui_ui.networkdark.WifiSwitch, enabled);
        style_info_pill(aidogui_ui.networkdark.ProvisionButton, false, connected, pill_text);
        if (object_ok(aidogui_ui.networkdark.WifiLabel)) {
            lv_obj_set_style_text_font(aidogui_ui.networkdark.WifiLabel, &ui_font_prompt_cn_14, 0);
        }
        if (object_ok(aidogui_ui.networkdark.Value52)) {
            lv_obj_set_style_text_color(aidogui_ui.networkdark.Value52, status_color, 0);
            lv_obj_set_style_text_font(aidogui_ui.networkdark.Value52, &ui_font_prompt_cn_16, 0);
        }
    } else if (id == SCR_NETWORK_LIGHT) {
        set_label_text(aidogui_ui.networklight.Value52, status);
        set_label_text(aidogui_ui.networklight.Value148, net_ip());
        set_label_text(aidogui_ui.networklight.WifiLabel, network_name);
        set_switch_checked(aidogui_ui.networklight.WifiSwitch, enabled);
        style_info_pill(aidogui_ui.networklight.ProvisionButton, true, connected, pill_text);
        if (object_ok(aidogui_ui.networklight.WifiLabel)) {
            lv_obj_set_style_text_font(aidogui_ui.networklight.WifiLabel, &ui_font_prompt_cn_14, 0);
        }
        if (object_ok(aidogui_ui.networklight.Value52)) {
            lv_obj_set_style_text_color(aidogui_ui.networklight.Value52, status_color, 0);
            lv_obj_set_style_text_font(aidogui_ui.networklight.Value52, &ui_font_prompt_cn_16, 0);
        }
    }
}

static void refresh_ble(ui_screen_id_t id)
{
    bool enabled = net_ble_enabled();
    bool connected = net_ble_connected();
    bool light = id == SCR_BLE_LIGHT;
    const char *status = net_ble_status_text();
    const char *pill_text = !enabled ? "蓝牙已关闭" : (connected ? "蓝牙已连接" : "等待连接");
    lv_color_t color = connected ? (light ? lv_color_hex(0x007A5A) : lv_color_hex(0x55F2B6))
                                 : (enabled ? (light ? lv_color_hex(0x00798B) : lv_color_hex(0x69D6E7))
                                            : (light ? lv_color_hex(0x5A7276) : lv_color_hex(0x91AAB0)));
    if (id == SCR_BLE_DARK) {
        set_label_text(aidogui_ui.bledark.Value100, status);
        set_label_text(aidogui_ui.bledark.Value148, net_ble_name());
        set_switch_checked(aidogui_ui.bledark.BleSwitch, enabled);
        style_info_pill(aidogui_ui.bledark.PairButton, false, connected, pill_text);
        if (object_ok(aidogui_ui.bledark.Value100)) {
            lv_obj_set_style_text_color(aidogui_ui.bledark.Value100, color, 0);
            lv_obj_set_style_text_font(aidogui_ui.bledark.Value100, &ui_font_prompt_cn_16, 0);
        }
    } else if (id == SCR_BLE_LIGHT) {
        set_label_text(aidogui_ui.blelight.Value100, status);
        set_label_text(aidogui_ui.blelight.Value148, net_ble_name());
        set_switch_checked(aidogui_ui.blelight.BleSwitch, enabled);
        style_info_pill(aidogui_ui.blelight.PairButton, true, connected, pill_text);
        if (object_ok(aidogui_ui.blelight.Value100)) {
            lv_obj_set_style_text_color(aidogui_ui.blelight.Value100, color, 0);
            lv_obj_set_style_text_font(aidogui_ui.blelight.Value100, &ui_font_prompt_cn_16, 0);
        }
    }
}

static void refresh_audio(ui_screen_id_t id)
{
    char buf[12];
    snprintf(buf, sizeof(buf), "%u%%", audio_volume());
    if (id == SCR_AUDIO_DARK) {
        set_label_text(aidogui_ui.audiodark.VolumeValue, buf);
        set_slider_value(aidogui_ui.audiodark.VolumeSlider, audio_volume());
        set_switch_checked(aidogui_ui.audiodark.PromptSwitch, audio_prompt_enabled());
    } else if (id == SCR_AUDIO_LIGHT) {
        set_label_text(aidogui_ui.audiolight.VolumeValue, buf);
        set_slider_value(aidogui_ui.audiolight.VolumeSlider, audio_volume());
        set_switch_checked(aidogui_ui.audiolight.PromptSwitch, audio_prompt_enabled());
    }
}

static void refresh_display(ui_screen_id_t id)
{
    char buf[12], dir[12];
    const app_settings_t *cfg = settings_get();
    snprintf(buf, sizeof(buf), "%u%%", cfg->brightness);
    snprintf(dir, sizeof(dir), "%u°", (unsigned)(cfg->rotation & 3) * 90U);
    const char *style_txt = menu_style_name((menu_style_t)cfg->menu_style);
    if (id == SCR_DISPLAY_DARK) {
        set_label_text(aidogui_ui.displaydark.BacklightValue, buf);
        set_slider_value(aidogui_ui.displaydark.BacklightSlider, cfg->brightness);
        set_label_text(aidogui_ui.displaydark.Value100, dir);
        set_label_text(s_display_menu_val_dark, style_txt);
    } else if (id == SCR_DISPLAY_LIGHT) {
        set_label_text(aidogui_ui.displaylight.BacklightValue, buf);
        set_slider_value(aidogui_ui.displaylight.BacklightSlider, cfg->brightness);
        set_label_text(aidogui_ui.displaylight.Value100, dir);
        set_label_text(s_display_menu_val_light, style_txt);
    }
}

static void refresh_system(ui_screen_id_t id)
{
    char baud[16];
    char mac[20];
    char device_id[16] = "OLF------";
    char firmware[16];
    snprintf(baud, sizeof(baud), "%lu", (unsigned long)modbus_baud());
    services_device_id(mac, sizeof(mac));
    if (strlen(mac) >= 17) {
        snprintf(device_id, sizeof(device_id), "OLF-%c%c%c%c%c%c",
                 mac[9], mac[10], mac[12], mac[13], mac[15], mac[16]);
    }
    snprintf(firmware, sizeof(firmware), "%.11s", esp_app_get_description()->version);

    if (id == SCR_SYSTEM_DARK) {
        set_label_text(aidogui_ui.systemdark.Value52, device_id);
        set_label_text(aidogui_ui.systemdark.Value100, firmware);
        set_label_text(aidogui_ui.systemdark.Value148, baud);
    } else if (id == SCR_SYSTEM_LIGHT) {
        set_label_text(aidogui_ui.systemlight.Value52, device_id);
        set_label_text(aidogui_ui.systemlight.Value100, firmware);
        set_label_text(aidogui_ui.systemlight.Value148, baud);
    }
}

static void refresh_result(void)
{
    set_label_text(aidogui_ui.result.Confidence, "--");
    set_label_text(aidogui_ui.result.FoodValue, "待接入");
    set_label_text(aidogui_ui.result.FreshnessValue, "待检测");
    if (object_ok(aidogui_ui.result.FoodValue)) {
        lv_obj_set_style_text_font(aidogui_ui.result.FoodValue, &ui_font_prompt_cn_16, 0);
    }
    if (object_ok(aidogui_ui.result.FreshnessValue)) {
        lv_obj_set_style_text_font(aidogui_ui.result.FreshnessValue, &ui_font_prompt_cn_16, 0);
    }
}

static void monitor_redraw_series(void)
{
    if (!object_ok(s_monitor_chart) || s_monitor_rs_series == NULL) return;
    const int32_t *src = (s_monitor_channel == 0) ? s_monitor_hist_rs : s_monitor_hist_co2;
    const lv_color_t line_col = (s_monitor_channel == 0)
                                    ? lv_color_hex(0x34D399)
                                    : lv_color_hex(0x22D3EE);
    lv_chart_set_series_color(s_monitor_chart, s_monitor_rs_series, line_col);

    if (object_ok(s_monitor_legend)) {
        set_label_text(s_monitor_legend,
                       s_monitor_channel == 0 ? "气阻 Rs (kΩ)  [OK]"
                                              : "CO2 (ppm)  [OK]");
        lv_obj_set_style_text_color(s_monitor_legend, line_col, 0);
    }
    if (object_ok(s_monitor_axis_unit)) {
        set_label_text(s_monitor_axis_unit, s_monitor_channel == 0 ? "kΩ" : "ppm");
    }

    if (s_monitor_hist_len <= 0) {
        lv_chart_set_all_values(s_monitor_chart, s_monitor_rs_series, 0);
        return;
    }

    int32_t vmin = src[0];
    int32_t vmax = src[0];
    for (int i = 1; i < s_monitor_hist_len; i++) {
        if (src[i] < vmin) vmin = src[i];
        if (src[i] > vmax) vmax = src[i];
    }

    /* 窗口自适应纵轴：加 20% 呼吸留白且保证最小跨度，让微小气体变化也能清晰跃动 */
    int32_t span = vmax - vmin;
    int32_t min_span = (s_monitor_channel == 0) ? 8 : 80;
    int32_t pad = span > 0 ? (span / 4 + 1) : (min_span / 2);
    if (span + pad * 2 < min_span) pad = (min_span - span + 1) / 2;
    int axis_min = (int)(vmin - pad);
    int axis_max = (int)(vmax + pad);
    if (axis_min < 0) {
        axis_min = 0;
        if (axis_max < min_span) axis_max = min_span;
    }

    if (axis_min != s_monitor_axis_min || axis_max != s_monitor_axis_max) {
        s_monitor_axis_min = axis_min;
        s_monitor_axis_max = axis_max;
        lv_chart_set_axis_range(s_monitor_chart, LV_CHART_AXIS_PRIMARY_Y, axis_min, axis_max);
        char txt[12];
        if (object_ok(s_monitor_axis_top)) {
            snprintf(txt, sizeof(txt), "%d", axis_max);
            set_label_text(s_monitor_axis_top, txt);
        }
        if (object_ok(s_monitor_axis_bottom)) {
            snprintf(txt, sizeof(txt), "%d", axis_min);
            set_label_text(s_monitor_axis_bottom, txt);
        }
    }

    /* 将历史窗口回填到 32 点折线 */
    int32_t fill_head = src[0];
    int pad_count = MONITOR_POINTS - s_monitor_hist_len;
    for (int i = 0; i < pad_count; i++) {
        lv_chart_set_value_by_id(s_monitor_chart, s_monitor_rs_series, (uint32_t)i, fill_head);
    }
    for (int i = 0; i < s_monitor_hist_len; i++) {
        lv_chart_set_value_by_id(s_monitor_chart, s_monitor_rs_series,
                                 (uint32_t)(pad_count + i), src[i]);
    }
    lv_chart_refresh(s_monitor_chart);
}

static void refresh_monitor(void)
{
    sensor_data_t d;
    sensor_get(&d);
    aux_gas_data_t aux;
    aux_gas_get(&aux);

    bool rs_valid = d.gas_valid && d.heat_stable && isfinite(d.rs);
    int32_t rs_value = rs_valid ? (int32_t)(d.rs + 0.5f) : 0;
    int32_t co2_value = (aux.scd41.present && aux.scd41.valid) ? (int32_t)aux.scd41.co2_ppm : 400;

    if (object_ok(s_monitor_chart) && rs_valid &&
        (!s_monitor_has_sample || d.sample_count != s_monitor_last_sample_count)) {
        if (s_monitor_hist_len < MONITOR_POINTS) {
            s_monitor_hist_rs[s_monitor_hist_len] = rs_value;
            s_monitor_hist_co2[s_monitor_hist_len] = co2_value;
            s_monitor_hist_len++;
        } else {
            memmove(s_monitor_hist_rs, s_monitor_hist_rs + 1, sizeof(int32_t) * (MONITOR_POINTS - 1));
            memmove(s_monitor_hist_co2, s_monitor_hist_co2 + 1, sizeof(int32_t) * (MONITOR_POINTS - 1));
            s_monitor_hist_rs[MONITOR_POINTS - 1] = rs_value;
            s_monitor_hist_co2[MONITOR_POINTS - 1] = co2_value;
        }
        s_monitor_last_sample_count = d.sample_count;
        s_monitor_has_sample = true;
        monitor_redraw_series();
    }

    char line1[64], line2[64], line3[64];
    if (d.valid && isfinite(d.temp) && isfinite(d.humi)) {
        snprintf(line1, sizeof(line1), "温度 %.1f°C    湿度 %.0f%%", d.temp, d.humi);
    } else {
        snprintf(line1, sizeof(line1), "温度 --    湿度 --");
    }
    if (d.valid && isfinite(d.press) && rs_valid) {
        snprintf(line2, sizeof(line2), "气压 %.0f hPa    气阻 %.1f kΩ", d.press, d.rs);
    } else if (d.valid && isfinite(d.press)) {
        snprintf(line2, sizeof(line2), "气压 %.0f hPa    气阻 --", d.press);
    } else {
        snprintf(line2, sizeof(line2), "气压 --    气阻 --");
    }
    const char *state_str = rs_valid ? "正常" : (d.present ? "采集中" : "未找到");
    if (aux.scd41.present && aux.scd41.valid) {
        snprintf(line3, sizeof(line3), "CO2 %u ppm    状态 %s", (unsigned)aux.scd41.co2_ppm, state_str);
    } else {
        snprintf(line3, sizeof(line3), "CO2 -- ppm    状态 %s", state_str);
    }
    set_label_text(s_monitor_values1, line1);
    set_label_text(s_monitor_values2, line2);
    set_label_text(s_monitor_values3, line3);
}

static void refresh_sensor(ui_screen_id_t id)
{
    sensor_data_t d;
    sensor_get(&d);
    aux_gas_data_t aux;
    aux_gas_get(&aux);

    char temp[12], humi[8], press[12], rs[12], co2_lbl[24];
    if (d.valid && isfinite(d.temp)) {
        snprintf(temp, sizeof(temp), "%.1f°C", d.temp);
    } else {
        snprintf(temp, sizeof(temp), "--");
    }
    if (d.valid && isfinite(d.humi)) {
        snprintf(humi, sizeof(humi), "%.0f%%", d.humi);
    } else {
        snprintf(humi, sizeof(humi), "--");
    }
    if (d.valid && isfinite(d.press)) {
        snprintf(press, sizeof(press), "%.0fhPa", d.press);
    } else {
        snprintf(press, sizeof(press), "--");
    }
    if (d.gas_valid && d.heat_stable && isfinite(d.rs)) {
        snprintf(rs, sizeof(rs), "%.1fk", d.rs);
    } else {
        snprintf(rs, sizeof(rs), "--");
    }

    int co2_pct = 0;
    const bool light = (id == SCR_SENSOR_LIGHT);
    lv_color_t bar_col = light ? lv_color_hex(0x0891B2) : lv_color_hex(0x22D3EE);
    if (aux.scd41.present && aux.scd41.valid) {
        snprintf(co2_lbl, sizeof(co2_lbl), "CO2  %u ppm", (unsigned)aux.scd41.co2_ppm);
        int ppm = (int)aux.scd41.co2_ppm;
        co2_pct = (ppm - 400) * 100 / 2100;
        if (co2_pct < 5) co2_pct = 5;
        if (co2_pct > 100) co2_pct = 100;
        if (ppm >= 1800) bar_col = light ? lv_color_hex(0xDC2626) : lv_color_hex(0xF87171);
        else if (ppm >= 1000) bar_col = light ? lv_color_hex(0xD97706) : lv_color_hex(0xFBBF24);
        else bar_col = light ? lv_color_hex(0x059669) : lv_color_hex(0x34D399);
    } else {
        snprintf(co2_lbl, sizeof(co2_lbl), "CO2  -- ppm");
    }

    char nh3_val[16];
    if (aux.mq137.ads1115_present && aux.mq137.valid && isfinite(aux.mq137.rs_kohm)) {
        snprintf(nh3_val, sizeof(nh3_val), "%.1f kΩ", aux.mq137.rs_kohm);
    } else if (aux.mq137.ads1115_present && aux.mq137.warmup_remaining_ms > 0U) {
        snprintf(nh3_val, sizeof(nh3_val), "预热 %us", (unsigned)(aux.mq137.warmup_remaining_ms / 1000U));
    } else {
        snprintf(nh3_val, sizeof(nh3_val), "-- ppm");
    }

    if (id == SCR_SENSOR_DARK) {
        set_label_text(aidogui_ui.sensordark.MetricVal1, temp);
        set_label_text(aidogui_ui.sensordark.MetricVal2, humi);
        set_label_text(aidogui_ui.sensordark.MetricVal3, press);
        set_label_text(aidogui_ui.sensordark.MetricVal4, rs);
        set_label_text(aidogui_ui.sensordark.RespLabel, co2_lbl);
        set_label_text(aidogui_ui.sensordark.Mq137Val, nh3_val);
        if (object_ok(aidogui_ui.sensordark.RespBar)) {
            lv_obj_set_style_bg_color(aidogui_ui.sensordark.RespBar, bar_col, LV_PART_INDICATOR | LV_STATE_DEFAULT);
            lv_bar_set_value(aidogui_ui.sensordark.RespBar, co2_pct, LV_ANIM_ON);
        }
    } else if (id == SCR_SENSOR_LIGHT) {
        set_label_text(aidogui_ui.sensorlight.MetricVal1, temp);
        set_label_text(aidogui_ui.sensorlight.MetricVal2, humi);
        set_label_text(aidogui_ui.sensorlight.MetricVal3, press);
        set_label_text(aidogui_ui.sensorlight.MetricVal4, rs);
        set_label_text(aidogui_ui.sensorlight.RespLabel, co2_lbl);
        set_label_text(aidogui_ui.sensorlight.Mq137Val, nh3_val);
        if (object_ok(aidogui_ui.sensorlight.RespBar)) {
            lv_obj_set_style_bg_color(aidogui_ui.sensorlight.RespBar, bar_col, LV_PART_INDICATOR | LV_STATE_DEFAULT);
            lv_bar_set_value(aidogui_ui.sensorlight.RespBar, co2_pct, LV_ANIM_ON);
        }
    }
}

static void refresh_detection(void)
{
    sensor_data_t d;
    sensor_get(&d);
    aux_gas_data_t aux;
    aux_gas_get(&aux);

    char temp[12], humi[8], rs[12], co2[12];
    if (d.valid && isfinite(d.temp)) {
        snprintf(temp, sizeof(temp), "%.1f°C", d.temp);
    } else {
        snprintf(temp, sizeof(temp), "--");
    }
    if (d.valid && isfinite(d.humi)) {
        snprintf(humi, sizeof(humi), "%.0f%%", d.humi);
    } else {
        snprintf(humi, sizeof(humi), "--");
    }
    if (d.gas_valid && d.heat_stable && isfinite(d.rs)) {
        snprintf(rs, sizeof(rs), "%.1fk", d.rs);
    } else {
        snprintf(rs, sizeof(rs), "--");
    }
    if (aux.scd41.present && aux.scd41.valid) {
        snprintf(co2, sizeof(co2), "%u", (unsigned)aux.scd41.co2_ppm);
    } else {
        snprintf(co2, sizeof(co2), "--");
    }

    set_label_text(aidogui_ui.detection.ValTemp, temp);
    set_label_text(aidogui_ui.detection.ValHumi, humi);
    set_label_text(aidogui_ui.detection.ValRs, rs);
    set_label_text(aidogui_ui.detection.ValResp, co2);
}

static void refresh_values_for(ui_screen_id_t id)
{
    refresh_top_status(id);
    switch (id) {
    case SCR_DETECTION: refresh_detection(); break;
    case SCR_RESULT: refresh_result(); break;
    case SCR_MONITOR: refresh_monitor(); break;
    case SCR_MENU_DARK:
    case SCR_MENU_LIGHT: menu_views_refresh(id == SCR_MENU_LIGHT); break;
    case SCR_SENSOR_DARK:
    case SCR_SENSOR_LIGHT: refresh_sensor(id); break;
    case SCR_NETWORK_DARK:
    case SCR_NETWORK_LIGHT: refresh_network(id); break;
    case SCR_BLE_DARK:
    case SCR_BLE_LIGHT: refresh_ble(id); break;
    case SCR_AUDIO_DARK:
    case SCR_AUDIO_LIGHT: refresh_audio(id); break;
    case SCR_DISPLAY_DARK:
    case SCR_DISPLAY_LIGHT: refresh_display(id); break;
    case SCR_SYSTEM_DARK:
    case SCR_SYSTEM_LIGHT: refresh_system(id); break;
    case SCR_FAN: refresh_fan_page(); break;
    default: break;
    }
}

static void sync_screen(void)
{
    ui_screen_id_t next = active_screen_id();
    if (next == SCR_NONE || next == s_screen_id) return;
    finish_edit_mode(true);
    int old_screen = s_screen_id;
    if (old_screen > SCR_NONE && old_screen < SCR_COUNT && focus_count_for((ui_screen_id_t)old_screen) > 0) {
        s_focus_memory[old_screen] = s_focus_index;
    }
    s_screen_id = next;
    prepare_screen_for_display(next);

    switch (next) {
    case SCR_HOME:
        galaxy_effect_attach(aidogui_ui.screen1.HomeStage, GALAXY_MODE_HOME, 120, 104);
        break;
    case SCR_DETECTION:
        galaxy_effect_attach(aidogui_ui.detection.DetectionStage, GALAXY_MODE_DETECTION, 120, 110);
        break;
    case SCR_RESULT:
        galaxy_effect_attach(aidogui_ui.result.ResultStage, GALAXY_MODE_RESULT, 120, 108);
        break;
    default:
        galaxy_effect_attach(NULL, GALAXY_MODE_OFF, 120, 120);
        break;
    }

    if (screen_uses_light(next)) s_light_theme = true;
    else if (screen_sets_dark_theme(next)) s_light_theme = false;

    int count = focus_count_for(next);
    s_focus_index = s_focus_memory[next] >= 0 ? s_focus_memory[next] : default_focus_for(next);
    if (count > 0) {
        if (s_focus_index < 0) s_focus_index = 0;
        if (s_focus_index >= count) s_focus_index = count - 1;
    }
    s_focus_target = NULL;
    s_focus_ring_placed = false;
    uint32_t min_lock = lv_tick_get() + SCREEN_LOCK_MS;
    if (s_input_lock_until < min_lock) s_input_lock_until = min_lock;
    refresh_values_for(next);
    focus_update(true);
    ESP_LOGI(TAG, "screen=%d focus=%d light=%d heap_int=%u psram=%u",
             (int)next, s_focus_index, s_light_theme,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

static void toggle_wifi(void)
{
    net_wifi_set_enabled(!net_wifi_enabled());
    audio_prompt_play(net_wifi_enabled() ? AUDIO_PROMPT_FEATURE_ON : AUDIO_PROMPT_FEATURE_OFF);
    refresh_network(s_screen_id);
    refresh_top_status(s_screen_id);
    show_toast(net_wifi_enabled() ? "无线网络已开启" : "无线网络已关闭");
}

static void toggle_ble(void)
{
    net_ble_set_enabled(!net_ble_enabled());
    audio_prompt_play(net_ble_enabled() ? AUDIO_PROMPT_FEATURE_ON : AUDIO_PROMPT_FEATURE_OFF);
    refresh_ble(s_screen_id);
    refresh_top_status(s_screen_id);
    show_toast(net_ble_enabled() ? "蓝牙已开启" : "蓝牙已关闭");
}

static void audio_adjust(int delta)
{
    int volume = (int)audio_volume() + delta;
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;
    settings_get()->volume = (uint8_t)volume;
    s_audio_dirty = true;
    refresh_audio(s_screen_id);
}

static void brightness_adjust(int delta)
{
    int value = (int)settings_get()->brightness + delta;
    if (value < 10) value = 10;
    if (value > 100) value = 100;
    settings_get()->brightness = (uint8_t)value;
    bsp_backlight_set((uint8_t)value);
    s_brightness_dirty = true;
    refresh_display(s_screen_id);
}

static void fan_speed_adjust(int delta)
{
    int value = (int)settings_get()->fan_speed + delta;
    if (value < 0) value = 0;
    if (value > 100) value = 100;
    settings_get()->fan_speed = (uint8_t)value;
    s_fan_speed_dirty = true;
    if (!settings_get()->fan_auto) bsp_fan_set((uint8_t)value);
    refresh_fan_page();
}

static void rotate_display(int direction)
{
    app_settings_t *cfg = settings_get();
    int step = direction < 0 ? 3 : 1;
    cfg->rotation = (cfg->rotation + step) & 3;
    settings_save();
    lcd_set_rotation(cfg->rotation);
    lv_obj_invalidate(lv_screen_active());
    lv_obj_invalidate(lv_layer_top());
    refresh_display(s_screen_id);
    audio_prompt_play(AUDIO_PROMPT_SETTINGS_SAVED);
    show_toast("屏幕已旋转");
}

static void cycle_baud(int direction)
{
    static const uint32_t bauds[] = {9600, 19200, 38400, 57600, 115200};
    const int count = (int)(sizeof(bauds) / sizeof(bauds[0]));
    uint32_t current = modbus_baud();
    int next = 0;
    for (int i = 0; i < count; i++) {
        if (bauds[i] == current) {
            next = (i + direction + count) % count;
            break;
        }
    }
    modbus_set_baud(bauds[next]);
    refresh_system(s_screen_id);
    audio_prompt_play(AUDIO_PROMPT_SETTINGS_SAVED);
    char text[24];
    snprintf(text, sizeof(text), "波特率 %lu", (unsigned long)bauds[next]);
    show_toast(text);
}

static void handle_confirm_key(button_id_t key, bool repeat)
{
    if (key == BTN_LEFT || key == BTN_RIGHT) {
        if (!repeat) {
            s_confirm_choice ^= 1;
            update_confirm_visual();
        }
    } else if (key == BTN_OK) {
        if (s_confirm_choice == 0) close_confirm();
        else confirm_execute();
    } else if (key == BTN_BACK) {
        close_confirm();
    }
}

static void handle_menu_key(button_id_t key)
{
    bool light = screen_uses_light(s_screen_id);
    if (key == BTN_LEFT) {
        focus_move(-1);
    } else if (key == BTN_RIGHT) {
        focus_move(1);
    } else if (key == BTN_OK) {
        switch (s_focus_index) {
        case 0:
            navigate_to(light ? SCR_SENSOR_LIGHT : SCR_SENSOR_DARK,
                        LV_SCREEN_LOAD_ANIM_MOVE_RIGHT);
            break;
        case 1:
            navigate_to(light ? SCR_NETWORK_LIGHT : SCR_NETWORK_DARK,
                        LV_SCREEN_LOAD_ANIM_MOVE_RIGHT);
            break;
        case 2:
            navigate_to(light ? SCR_BLE_LIGHT : SCR_BLE_DARK,
                        LV_SCREEN_LOAD_ANIM_MOVE_RIGHT);
            break;
        case 3:
            navigate_to(light ? SCR_AUDIO_LIGHT : SCR_AUDIO_DARK,
                        LV_SCREEN_LOAD_ANIM_MOVE_RIGHT);
            break;
        case 4:
            navigate_to(light ? SCR_DISPLAY_LIGHT : SCR_DISPLAY_DARK,
                        LV_SCREEN_LOAD_ANIM_MOVE_RIGHT);
            break;
        case 5:
            open_fan_page(light);
            break;
        case 6:
            navigate_to(light ? SCR_SYSTEM_LIGHT : SCR_SYSTEM_DARK,
                        LV_SCREEN_LOAD_ANIM_MOVE_RIGHT);
            break;
        case 7:
            open_history_overlay();
            break;
        default:
            break;
        }
    } else if (key == BTN_BACK) {
        navigate_home();
    }
}

static void handle_audio_key(button_id_t key, bool repeat)
{
    (void)repeat;
    if (s_edit_mode == EDIT_VOLUME) {
        if (key == BTN_RIGHT) audio_adjust(5);
        else if (key == BTN_LEFT) audio_adjust(-5);
        else if (key == BTN_OK) finish_edit_mode(true);
        else if (key == BTN_BACK) finish_edit_mode(false);
        return;
    }
    if (key == BTN_LEFT) {
        focus_move(-1);
    } else if (key == BTN_RIGHT) {
        focus_move(1);
    } else if (key == BTN_OK) {
        if (s_focus_index == 0) {
            s_edit_audio_backup = audio_volume();
            s_edit_mode = EDIT_VOLUME;
            focus_ring_apply_theme();
            show_toast("左右调节  确认保存  返回取消");
        } else if (s_focus_index == 1) {
            bool enable = !audio_prompt_enabled();
            if (!enable) audio_prompt_play(AUDIO_PROMPT_FEATURE_OFF);
            audio_set_prompt_enabled(enable);
            if (enable) audio_prompt_play(AUDIO_PROMPT_FEATURE_ON);
            refresh_audio(s_screen_id);
            show_toast(audio_prompt_enabled() ? "提示音已开启" : "提示音已关闭");
        } else if (s_focus_index == 2) {
            audio_play_test();
            show_toast("正在播放测试音");
        }
    } else if (key == BTN_BACK) {
        navigate_to(screen_uses_light(s_screen_id) ? SCR_MENU_LIGHT : SCR_MENU_DARK,
                    LV_SCREEN_LOAD_ANIM_MOVE_LEFT);
    }
}

static void handle_fan_key(button_id_t key, bool repeat)
{
    (void)repeat;
    app_settings_t *cfg = settings_get();
    if (s_edit_mode == EDIT_FAN_SPEED) {
        if (key == BTN_RIGHT) fan_speed_adjust(5);
        else if (key == BTN_LEFT) fan_speed_adjust(-5);
        else if (key == BTN_OK) finish_edit_mode(true);
        else if (key == BTN_BACK) finish_edit_mode(false);
        return;
    }
    if (key == BTN_LEFT) {
        focus_move(-1);
    } else if (key == BTN_RIGHT) {
        focus_move(1);
    } else if (key == BTN_OK) {
        if (s_focus_index == 0) {
            cfg->fan_auto = !cfg->fan_auto;
            settings_save();
            fan_apply_idle();
            refresh_fan_page();
            show_toast(cfg->fan_auto ? "自动模式" : "手动模式");
        } else if (s_focus_index == 1) {
            cfg->fan_auto = false;
            settings_save();
            s_edit_fan_speed_backup = cfg->fan_speed;
            s_fan_speed_dirty = false;
            s_edit_mode = EDIT_FAN_SPEED;
            focus_ring_apply_theme();
            bsp_fan_set(cfg->fan_speed);
            refresh_fan_page();
            show_toast("调节转速");
        }
    } else if (key == BTN_BACK) {
        navigate_to(s_fan_is_light ? SCR_MENU_LIGHT : SCR_MENU_DARK,
                    LV_SCREEN_LOAD_ANIM_MOVE_LEFT);
    }
}

static void handle_display_key(button_id_t key, bool repeat)
{
    (void)repeat;
    if (s_edit_mode == EDIT_BRIGHTNESS) {
        if (key == BTN_RIGHT) brightness_adjust(10);
        else if (key == BTN_LEFT) brightness_adjust(-10);
        else if (key == BTN_OK) finish_edit_mode(true);
        else if (key == BTN_BACK) finish_edit_mode(false);
        return;
    }
    if (key == BTN_LEFT) {
        focus_move(-1);
    } else if (key == BTN_RIGHT) {
        focus_move(1);
    } else if (key == BTN_OK) {
        if (s_focus_index == 0) {
            bool light = screen_uses_light(s_screen_id);
            s_light_theme = !light;
            settings_get()->light_theme = s_light_theme;
            settings_save();
            int menu_focus = s_focus_memory[light ? SCR_MENU_LIGHT : SCR_MENU_DARK];
            if (menu_focus < 0) menu_focus = 4;
            s_focus_memory[s_light_theme ? SCR_MENU_LIGHT : SCR_MENU_DARK] = menu_focus;
            s_focus_memory[light ? SCR_DISPLAY_DARK : SCR_DISPLAY_LIGHT] = 0;
            navigate_to(light ? SCR_DISPLAY_DARK : SCR_DISPLAY_LIGHT,
                        LV_SCREEN_LOAD_ANIM_FADE_IN);
        } else if (s_focus_index == 1) {
            app_settings_t *cfg = settings_get();
            cfg->menu_style = (uint8_t)((cfg->menu_style + 1U) % MENU_STYLE_COUNT);
            settings_save();
            menu_views_invalidate(false);
            menu_views_invalidate(true);
            refresh_display(s_screen_id);
            audio_prompt_play(AUDIO_PROMPT_SETTINGS_SAVED);
            char toast[28];
            snprintf(toast, sizeof(toast), "菜单风格 %s", menu_style_name((menu_style_t)cfg->menu_style));
            show_toast(toast);
        } else if (s_focus_index == 2) {
            rotate_display(1);
        } else if (s_focus_index == 3) {
            s_edit_brightness_backup = settings_get()->brightness;
            s_edit_mode = EDIT_BRIGHTNESS;
            focus_ring_apply_theme();
            show_toast("左右调节  确认保存  返回取消");
        } else if (s_focus_index == 4) {
            app_ui_screen_off();
        }
    } else if (key == BTN_BACK) {
        navigate_to(screen_uses_light(s_screen_id) ? SCR_MENU_LIGHT : SCR_MENU_DARK,
                    LV_SCREEN_LOAD_ANIM_MOVE_LEFT);
    }
}

static void handle_system_key(button_id_t key)
{
    if (key == BTN_LEFT) {
        focus_move(-1);
    } else if (key == BTN_RIGHT) {
        focus_move(1);
    } else if (key == BTN_OK) {
        if (s_focus_index == 0) cycle_baud(1);
        else if (s_focus_index == 1) open_confirm(CONFIRM_REBOOT);
        else if (s_focus_index == 2) open_confirm(CONFIRM_RESET);
    } else if (key == BTN_BACK) {
        navigate_to(screen_uses_light(s_screen_id) ? SCR_MENU_LIGHT : SCR_MENU_DARK,
                    LV_SCREEN_LOAD_ANIM_MOVE_LEFT);
    }
}

static void handle_key(button_id_t key, bool repeat)
{
    if (object_ok(s_history_overlay)) {
        handle_history_key(key, repeat);
        return;
    }
    if (s_confirm_mode != CONFIRM_NONE) {
        handle_confirm_key(key, repeat);
        return;
    }
    if (lv_tick_get() < s_input_lock_until) return;

    switch (s_screen_id) {
    case SCR_HOME:
        if (key == BTN_OK) start_measurement();
        else if (key == BTN_RIGHT) navigate_to(SCR_MONITOR, LV_SCREEN_LOAD_ANIM_MOVE_LEFT);
        else if (key == BTN_BACK) navigate_menu();
        break;
    case SCR_MONITOR:
        if (key == BTN_OK) {
            s_monitor_channel ^= 1;
            monitor_redraw_series();
            show_toast(s_monitor_channel == 0 ? "气阻 Rs (kΩ)" : "CO2 (ppm)");
        } else if (key == BTN_LEFT || key == BTN_BACK) {
            navigate_to(SCR_HOME, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT);
        }
        break;
    case SCR_DETECTION:
        if (key == BTN_OK) show_result();
        else if (key == BTN_BACK) cancel_measurement();
        break;
    case SCR_RESULT:
        if (key == BTN_OK) navigate_menu();
        else if (key == BTN_BACK) navigate_home();
        break;
    case SCR_MENU_DARK:
    case SCR_MENU_LIGHT:
        handle_menu_key(key);
        break;
    case SCR_SENSOR_DARK:
        if (key == BTN_BACK) navigate_to(SCR_MENU_DARK, LV_SCREEN_LOAD_ANIM_MOVE_LEFT);
        break;
    case SCR_SENSOR_LIGHT:
        if (key == BTN_BACK) navigate_to(SCR_MENU_LIGHT, LV_SCREEN_LOAD_ANIM_MOVE_LEFT);
        break;
    case SCR_NETWORK_DARK:
    case SCR_NETWORK_LIGHT:
        if (key == BTN_OK) toggle_wifi();
        else if (key == BTN_BACK) {
            navigate_to(s_screen_id == SCR_NETWORK_DARK ? SCR_MENU_DARK : SCR_MENU_LIGHT,
                        LV_SCREEN_LOAD_ANIM_MOVE_LEFT);
        }
        break;
    case SCR_BLE_DARK:
    case SCR_BLE_LIGHT:
        if (key == BTN_OK) toggle_ble();
        else if (key == BTN_BACK) {
            navigate_to(s_screen_id == SCR_BLE_DARK ? SCR_MENU_DARK : SCR_MENU_LIGHT,
                        LV_SCREEN_LOAD_ANIM_MOVE_LEFT);
        }
        break;
    case SCR_AUDIO_DARK:
    case SCR_AUDIO_LIGHT:
        handle_audio_key(key, repeat);
        break;
    case SCR_FAN:
        handle_fan_key(key, repeat);
        break;
    case SCR_DISPLAY_DARK:
    case SCR_DISPLAY_LIGHT:
        handle_display_key(key, repeat);
        break;
    case SCR_SYSTEM_DARK:
    case SCR_SYSTEM_LIGHT:
        handle_system_key(key);
        break;
    default:
        break;
    }
}

static void input_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    sync_screen();

    /* 响应来自官网 3D / 手机 H5 的远程扫描指令（LVGL 线程安全执行） */
    cloud_detect_req_t req;
    if (cloud_relay_poll_detect_req(&req)) {
        if (req.cmd == CLOUD_DETECT_CMD_START) {
            if (s_screen_off) {
                s_screen_off = false;
                bsp_backlight_set(settings_get()->brightness);
            }
            ESP_LOGI(TAG, "远程触发端侧嗅觉扫描: origin=%s duration=%u ms",
                     req.origin, (unsigned)req.duration_ms);
            start_measurement_ex(req.duration_ms, req.origin, false);
        } else if (req.cmd == CLOUD_DETECT_CMD_CANCEL) {
            if (s_screen_id == SCR_DETECTION || s_measure_timer != NULL) {
                ESP_LOGI(TAG, "远程取消端侧嗅觉扫描: origin=%s", req.origin);
                cancel_measurement_ex(false);
            }
        }
    }

    button_event_t event;
    while (buttons_poll_event(&event)) {
        if (s_screen_off) {
            s_screen_off = false;
            bsp_backlight_set(settings_get()->brightness);
            fan_apply_idle();
            buttons_cancel_repeat();
            continue;
        }
        handle_key(event.id, event.repeat);
    }
    sync_screen();
    if (s_confirm_mode == CONFIRM_NONE) focus_ring_position();
}

static void value_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    /* 兜底：切屏状态机若因动画事件丢失卡住，这里强制恢复，避免整机卡死。 */
    _ui_screen_transition_watchdog();
    services_update();
    refresh_values_for(s_screen_id);
}

static void create_focus_ring(void)
{
    s_focus_ring = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_focus_ring);
    lv_obj_remove_flag(s_focus_ring, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_focus_ring, LV_OBJ_FLAG_IGNORE_LAYOUT | LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_bg_opa(s_focus_ring, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(s_focus_ring, 6, 0);
    lv_obj_set_style_border_width(s_focus_ring, 2, 0);
    lv_obj_set_style_border_opa(s_focus_ring, 255, 0);
    lv_obj_set_style_shadow_width(s_focus_ring, 8, 0);
    lv_obj_set_style_shadow_opa(s_focus_ring, 60, 0);
    lv_obj_set_style_shadow_offset_y(s_focus_ring, 0, 0);
    focus_ring_apply_theme();
}

#if APP_UI_SELF_TEST
static void selftest_timer_cb(lv_timer_t *timer)
{
    static int step;
    static int cycle;
    const int steps = 32;
    bool light = true;
    switch (step) {
    case 0: s_light_theme = false; navigate_menu(); break;
    case 1: navigate_to(SCR_SENSOR_DARK, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT); break;
    case 2: navigate_to(SCR_MENU_DARK, LV_SCREEN_LOAD_ANIM_MOVE_LEFT); break;
    case 3: navigate_to(SCR_NETWORK_DARK, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT); break;
    case 4: navigate_to(SCR_MENU_DARK, LV_SCREEN_LOAD_ANIM_MOVE_LEFT); break;
    case 5: navigate_to(SCR_BLE_DARK, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT); break;
    case 6: navigate_to(SCR_MENU_DARK, LV_SCREEN_LOAD_ANIM_MOVE_LEFT); break;
    case 7: navigate_to(SCR_AUDIO_DARK, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT); break;
    case 8: navigate_to(SCR_MENU_DARK, LV_SCREEN_LOAD_ANIM_MOVE_LEFT); break;
    case 9: navigate_to(SCR_DISPLAY_DARK, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT); break;
    case 10: navigate_to(SCR_MENU_DARK, LV_SCREEN_LOAD_ANIM_MOVE_LEFT); break;
    case 11: navigate_to(SCR_SYSTEM_DARK, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT); break;
    case 12: navigate_to(SCR_MENU_DARK, LV_SCREEN_LOAD_ANIM_MOVE_LEFT); break;
    case 13: s_light_theme = light; navigate_menu(); break;
    case 14: navigate_to(SCR_SENSOR_LIGHT, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT); break;
    case 15: navigate_to(SCR_MENU_LIGHT, LV_SCREEN_LOAD_ANIM_MOVE_LEFT); break;
    case 16: navigate_to(SCR_NETWORK_LIGHT, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT); break;
    case 17: navigate_to(SCR_MENU_LIGHT, LV_SCREEN_LOAD_ANIM_MOVE_LEFT); break;
    case 18: navigate_to(SCR_BLE_LIGHT, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT); break;
    case 19: navigate_to(SCR_MENU_LIGHT, LV_SCREEN_LOAD_ANIM_MOVE_LEFT); break;
    case 20: navigate_to(SCR_AUDIO_LIGHT, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT); break;
    case 21: navigate_to(SCR_MENU_LIGHT, LV_SCREEN_LOAD_ANIM_MOVE_LEFT); break;
    case 22: navigate_to(SCR_DISPLAY_LIGHT, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT); break;
    case 23: navigate_to(SCR_MENU_LIGHT, LV_SCREEN_LOAD_ANIM_MOVE_LEFT); break;
    case 24: navigate_to(SCR_SYSTEM_LIGHT, LV_SCREEN_LOAD_ANIM_MOVE_RIGHT); break;
    case 25: navigate_to(SCR_MENU_LIGHT, LV_SCREEN_LOAD_ANIM_MOVE_LEFT); break;
    case 26: s_light_theme = false; navigate_menu(); break;
    case 27: navigate_home(); break;
    case 28: start_measurement(); break;
    case 29: break;
    case 30: break;
    case 31: navigate_home(); break;
    default: break;
    }
    ESP_LOGI(TAG, "SELFTEST cycle=%d step=%d heap_int=%u", cycle, step,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    step++;
    if (step >= steps) {
        step = 0;
        cycle++;
        if (cycle >= 1) {
            lv_timer_del(timer);
            ESP_LOGI(TAG, "SELFTEST COMPLETE heap_int=%u psram=%u",
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        }
    }
}
#endif

esp_err_t app_ui_init(void)
{
    for (int i = 0; i < SCR_COUNT; i++) s_focus_memory[i] = -1;
    s_screen_id = SCR_NONE;
    s_focus_index = 0;
    s_focus_target = NULL;
    s_edit_mode = EDIT_NONE;
    s_light_theme = settings_get()->light_theme;
    s_input_lock_until = 0;
    s_screen_off = false;

    buttons_init();
    aidogui_init();
    if (!object_ok(aidogui_ui.screen1.root)) {
        ESP_LOGE(TAG, "AiDoGUI 初始化失败");
        return ESP_FAIL;
    }

    galaxy_effect_init();
    create_focus_ring();
    sync_screen();
    show_toast("方向键选择  确认 / 返回");

    s_input_timer = lv_timer_create(input_timer_cb, 8, NULL);
    s_value_timer = lv_timer_create(value_timer_cb, 500, NULL);
    if (s_input_timer == NULL || s_value_timer == NULL) {
        ESP_LOGE(TAG, "UI 定时器创建失败");
        return ESP_ERR_NO_MEM;
    }
#if APP_UI_SELF_TEST
    lv_timer_create(selftest_timer_cb, 900, NULL);
#endif
    fan_apply_idle();
    ESP_LOGI(TAG, "AiDoGUI UI + 4 键适配已启动");
    return ESP_OK;
}

void app_ui_preview_fan_page(void)
{
    open_fan_page(s_light_theme);
}

void app_ui_screen_off(void)
{
    s_screen_off = true;
    bsp_fan_set(0);
    bsp_backlight(false);
}

#ifdef APP_UI_SIM_HOOKS
/* 仅 PC 仿真器使用：直接跳到指定屏幕，便于自动截图验收。 */
void app_ui_sim_show_screen(int id)
{
    if (id <= SCR_NONE || id >= SCR_COUNT) return;
    navigate_to((ui_screen_id_t)id, LV_SCREEN_LOAD_ANIM_NONE);
}

void app_ui_sim_set_menu_style(int style)
{
    if (style < 0 || style >= MENU_STYLE_COUNT) return;
    settings_get()->menu_style = (uint8_t)style;
    menu_views_invalidate(false);
    menu_views_invalidate(true);
}
#endif
