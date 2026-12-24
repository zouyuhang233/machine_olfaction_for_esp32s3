#include "menu_views.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "services.h"
#include "settings_store.h"
#include "ui.h"

typedef enum {
    ITEM_DOT_OFF = 0,
    ITEM_DOT_ACTIVE,
    ITEM_DOT_OK,
    ITEM_DOT_WARN,
} item_dot_state_t;

typedef struct {
    const char *title;
    const char *glyph;      /* NULL 表示矢量风扇图标 */
    bool use_history_font;  /* true = ui_font_history_24 */
    uint32_t dark_accent;
    uint32_t dark_badge_bg;
    uint32_t light_accent;
    uint32_t light_badge_bg;
} menu_item_meta_t;

static const menu_item_meta_t k_items[MENU_ITEM_COUNT] = {
    /* 0: 传感器 */
    {"传感器", "\xEE\xA7\x99", false, 0x22D3EE, 0x0B2D36, 0x0891B2, 0xDCF5F8},
    /* 1: 网络 */
    {"网络",   "\xEE\x9C\x81", false, 0x38BDF8, 0x0A2738, 0x0284C7, 0xDBEAFE},
    /* 2: 蓝牙 */
    {"蓝牙",   "\xEE\x9C\x82", false, 0x818CF8, 0x1A1F3D, 0x4F46E5, 0xE0E7FF},
    /* 3: 声音 */
    {"声音",   "\xEE\x9D\xA7", false, 0x34D399, 0x0B2D24, 0x059669, 0xD1FAE5},
    /* 4: 显示 */
    {"显示",   "\xEE\x9F\xB4", false, 0xFBBF24, 0x33260C, 0xD97706, 0xFEF3C7},
    /* 5: 风扇 (矢量三叶扇) */
    {"风扇",   NULL,           false, 0x2DD4BF, 0x0A2D2B, 0x0D9488, 0xCCFBF1},
    /* 6: 系统 */
    {"系统",   "\xEE\x9C\x93", false, 0x94A3B8, 0x1A2530, 0x475569, 0xE2E8F0},
    /* 7: 历史 */
    {"历史",   "\xEE\xA0\x9C", true,  0xF472B6, 0x331428, 0xDB2777, 0xFCE7F3},
};

typedef struct {
    lv_obj_t *stage;
    lv_obj_t *viewport;
    lv_obj_t *header_pill;
    lv_obj_t *header_label;
    menu_style_t style;
    bool light;
    int focus_index;
    int page_index;
    int list_scroll_top;

    /* 方案 C (2x2 双页卡片) */
    lv_obj_t *c_track;
    lv_obj_t *c_cards[MENU_ITEM_COUNT];
    lv_obj_t *c_dots[MENU_ITEM_COUNT];
    lv_obj_t *c_subs[MENU_ITEM_COUNT];
    lv_obj_t *c_page_dots[2];

    /* 方案 A (焦点大卡横滑轮播) */
    lv_obj_t *a_hero_card;
    lv_obj_t *a_accent_bar;
    lv_obj_t *a_icon_halo;
    lv_obj_t *a_hero_icon_lbl;
    lv_obj_t *a_hero_fan_icon;
    lv_obj_t *a_hero_dot;
    lv_obj_t *a_hero_title;
    lv_obj_t *a_hero_sub;
    lv_obj_t *a_left_peek;
    lv_obj_t *a_left_icon;
    lv_obj_t *a_left_fan;
    lv_obj_t *a_left_title;
    lv_obj_t *a_right_peek;
    lv_obj_t *a_right_icon;
    lv_obj_t *a_right_fan;
    lv_obj_t *a_right_title;
    lv_obj_t *a_dots[MENU_ITEM_COUNT];

    /* 方案 B (iOS 设置风彩色图标状态列表) */
    lv_obj_t *b_track;
    lv_obj_t *b_rows[MENU_ITEM_COUNT];
    lv_obj_t *b_bars[MENU_ITEM_COUNT];
    lv_obj_t *b_subs[MENU_ITEM_COUNT];
    lv_obj_t *b_arrows[MENU_ITEM_COUNT];
    lv_obj_t *b_scroll_thumb;
    lv_obj_t *b_footer_lbl;

    /* 缓存实时副标题与状态点，减少冗余重绘 */
    char cached_sub[MENU_ITEM_COUNT][32];
    item_dot_state_t cached_dot[MENU_ITEM_COUNT];
} menu_view_ctx_t;

static menu_view_ctx_t s_ctx[2]; /* 0 = dark, 1 = light */

static bool obj_ok(lv_obj_t *o)
{
    return o != NULL && lv_obj_is_valid(o);
}

static void set_lbl_if_changed(lv_obj_t *lbl, const char *txt)
{
    if (!obj_ok(lbl) || txt == NULL) return;
    const char *cur = lv_label_get_text(lbl);
    if (cur != NULL && strcmp(cur, txt) == 0) return;
    lv_label_set_text(lbl, txt);
}

const char *menu_style_name(menu_style_t style)
{
    switch (style) {
    case MENU_STYLE_CAROUSEL: return "轮播";
    case MENU_STYLE_LIST:     return "列表";
    case MENU_STYLE_CARDS:
    default:                  return "卡片";
    }
}

static lv_color_t dot_color_for(item_dot_state_t st, bool light)
{
    switch (st) {
    case ITEM_DOT_OK:     return light ? lv_color_hex(0x059669) : lv_color_hex(0x34D399);
    case ITEM_DOT_ACTIVE: return light ? lv_color_hex(0x0284C7) : lv_color_hex(0x38BDF8);
    case ITEM_DOT_WARN:   return light ? lv_color_hex(0xD97706) : lv_color_hex(0xFBBF24);
    case ITEM_DOT_OFF:
    default:              return light ? lv_color_hex(0xB8C7C4) : lv_color_hex(0x334B54);
    }
}

/* 生成每个菜单项的实时状态副标题；wide=true 用于方案 A 大卡（可容纳更丰富读数）。 */
static void compute_item_status(int idx, bool wide, char *buf, size_t buf_sz, item_dot_state_t *dot)
{
    *dot = ITEM_DOT_ACTIVE;
    buf[0] = '\0';

    switch (idx) {
    case 0: { /* 传感器 */
        sensor_data_t d;
        sensor_get(&d);
        aux_gas_data_t aux;
        aux_gas_get(&aux);
        bool rs_ok = d.gas_valid && d.heat_stable && isfinite(d.rs);
        bool co2_ok = aux.scd41.present && aux.scd41.valid;
        if (wide) {
            if (rs_ok && co2_ok) {
                snprintf(buf, buf_sz, "Rs %.1fk  CO2 %u", d.rs, (unsigned)aux.scd41.co2_ppm);
            } else if (rs_ok) {
                snprintf(buf, buf_sz, "Rs %.1fk  CO2 --", d.rs);
            } else if (co2_ok) {
                snprintf(buf, buf_sz, "CO2 %u ppm", (unsigned)aux.scd41.co2_ppm);
            } else {
                snprintf(buf, buf_sz, d.present ? "传感器预热中" : "传感器未连接");
            }
        } else {
            if (rs_ok) snprintf(buf, buf_sz, "Rs %.1fk", d.rs);
            else if (co2_ok) snprintf(buf, buf_sz, "CO2 %u", (unsigned)aux.scd41.co2_ppm);
            else snprintf(buf, buf_sz, "Rs --");
        }
        *dot = (rs_ok || co2_ok) ? ITEM_DOT_OK : (d.present ? ITEM_DOT_WARN : ITEM_DOT_OFF);
        break;
    }
    case 1: { /* 网络 */
        bool en = net_wifi_enabled();
        bool conn = net_wifi_connected();
        if (conn) {
            snprintf(buf, buf_sz, wide ? "Wi-Fi 已连接" : "已连接");
            *dot = ITEM_DOT_OK;
        } else if (en) {
            snprintf(buf, buf_sz, "连接中");
            *dot = ITEM_DOT_WARN;
        } else {
            snprintf(buf, buf_sz, "已关闭");
            *dot = ITEM_DOT_OFF;
        }
        break;
    }
    case 2: { /* 蓝牙 */
        bool en = net_ble_enabled();
        bool conn = net_ble_connected();
        if (conn) {
            snprintf(buf, buf_sz, wide ? "BLE 已连接" : "已连接");
            *dot = ITEM_DOT_OK;
        } else if (en) {
            snprintf(buf, buf_sz, "已开启");
            *dot = ITEM_DOT_ACTIVE;
        } else {
            snprintf(buf, buf_sz, "已关闭");
            *dot = ITEM_DOT_OFF;
        }
        break;
    }
    case 3: { /* 声音 */
        unsigned vol = audio_volume();
        if (wide) {
            snprintf(buf, buf_sz, "音量 %u%%  %s", vol, audio_prompt_enabled() ? "开启" : "关闭");
        } else {
            snprintf(buf, buf_sz, "%u%%", vol);
        }
        *dot = (vol > 0U) ? ITEM_DOT_OK : ITEM_DOT_OFF;
        break;
    }
    case 4: { /* 显示 */
        app_settings_t *cfg = settings_get();
        if (wide) {
            snprintf(buf, buf_sz, "%s  %u%%", cfg->light_theme ? "白天" : "黑夜", (unsigned)cfg->brightness);
        } else {
            snprintf(buf, buf_sz, "%s", cfg->light_theme ? "白天" : "黑夜");
        }
        *dot = ITEM_DOT_ACTIVE;
        break;
    }
    case 5: { /* 风扇 */
        app_settings_t *cfg = settings_get();
        if (cfg->fan_auto) {
            snprintf(buf, buf_sz, wide ? "自动调速" : "自动");
            *dot = ITEM_DOT_OK;
        } else {
            snprintf(buf, buf_sz, wide ? "手动 %u%%" : "%u%%", (unsigned)cfg->fan_speed);
            *dot = (cfg->fan_speed > 0U) ? ITEM_DOT_ACTIVE : ITEM_DOT_OFF;
        }
        break;
    }
    case 6: { /* 系统 */
        snprintf(buf, buf_sz, "%lu", (unsigned long)modbus_baud());
        *dot = ITEM_DOT_ACTIVE;
        break;
    }
    case 7: { /* 历史 */
        int cnt = history_count();
        if (cnt > 0) {
            snprintf(buf, buf_sz, wide ? "共 %d 条" : "%d条", cnt);
            *dot = ITEM_DOT_OK;
        } else {
            snprintf(buf, buf_sz, "暂无");
            *dot = ITEM_DOT_OFF;
        }
        break;
    }
    default:
        break;
    }
}

/* 创建三叶矢量风扇图标（用于索引 5 风扇项） */
static lv_obj_t *create_fan_glyph(lv_obj_t *parent, int size, lv_color_t color)
{
    lv_obj_t *wrap = lv_obj_create(parent);
    lv_obj_remove_style_all(wrap);
    lv_obj_set_size(wrap, size, size);
    lv_obj_center(wrap);
    lv_obj_remove_flag(wrap, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    int arc_sz = size - 2;
    int arc_w = size >= 26 ? 4 : 3;
    static const int16_t starts[3] = {15, 135, 255};
    for (int b = 0; b < 3; ++b) {
        lv_obj_t *blade = lv_arc_create(wrap);
        lv_obj_set_size(blade, arc_sz, arc_sz);
        lv_obj_center(blade);
        lv_obj_remove_flag(blade, LV_OBJ_FLAG_CLICKABLE);
        lv_arc_set_bg_angles(blade, starts[b], starts[b] + 66);
        lv_arc_set_value(blade, 0);
        lv_obj_set_style_bg_opa(blade, LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_border_width(blade, 0, LV_PART_MAIN);
        lv_obj_set_style_pad_all(blade, 0, LV_PART_MAIN);
        lv_obj_set_style_arc_width(blade, arc_w, LV_PART_MAIN);
        lv_obj_set_style_arc_color(blade, color, LV_PART_MAIN);
        lv_obj_set_style_arc_rounded(blade, true, LV_PART_MAIN);
        lv_obj_set_style_arc_opa(blade, LV_OPA_TRANSP, LV_PART_INDICATOR);
        lv_obj_remove_style(blade, NULL, LV_PART_KNOB);
    }

    int hub_sz = size >= 26 ? 6 : 4;
    lv_obj_t *hub = lv_obj_create(wrap);
    lv_obj_remove_style_all(hub);
    lv_obj_set_size(hub, hub_sz, hub_sz);
    lv_obj_center(hub);
    lv_obj_set_style_radius(hub, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(hub, color, 0);
    lv_obj_set_style_bg_opa(hub, LV_OPA_COVER, 0);
    return wrap;
}

static void create_item_icon(lv_obj_t *parent, int idx, bool light, int fan_size)
{
    const menu_item_meta_t *m = &k_items[idx];
    lv_color_t col = lv_color_hex(light ? m->light_accent : m->dark_accent);
    if (m->glyph == NULL) {
        create_fan_glyph(parent, fan_size, col);
        return;
    }
    lv_obj_t *lbl = lv_label_create(parent);
    lv_label_set_text(lbl, m->glyph);
    const lv_font_t *fnt = m->use_history_font
                               ? &ui_font_history_24
                               : &ui_font_ai_ai_font_a2efc8b8e51fbd031a7142a1_ttf_24;
    lv_obj_set_style_text_font(lbl, fnt, 0);
    lv_obj_set_style_text_color(lbl, col, 0);
    lv_obj_center(lbl);
}

static void viewport_deleted_cb(lv_event_t *e)
{
    int slot = (int)(intptr_t)lv_event_get_user_data(e);
    if (slot < 0 || slot > 1) return;
    lv_obj_t *target = lv_event_get_target(e);
    if (s_ctx[slot].viewport == target) {
        lv_obj_t *pill = s_ctx[slot].header_pill;
        memset(&s_ctx[slot], 0, sizeof(s_ctx[slot]));
        s_ctx[slot].focus_index = -1;
        s_ctx[slot].page_index = -1;
        /* 若 header_pill 仍单独存在，也一并清理 */
        if (obj_ok(pill)) lv_obj_del(pill);
    }
}

static void anim_x_cb(void *var, int32_t v)
{
    lv_obj_t *o = (lv_obj_t *)var;
    if (obj_ok(o)) lv_obj_set_x(o, v);
}

static void anim_y_cb(void *var, int32_t v)
{
    lv_obj_t *o = (lv_obj_t *)var;
    if (obj_ok(o)) lv_obj_set_y(o, v);
}

static void anim_opa_cb(void *var, int32_t v)
{
    lv_obj_t *o = (lv_obj_t *)var;
    if (obj_ok(o)) lv_obj_set_style_opa(o, (lv_opa_t)v, 0);
}

static void run_anim(lv_obj_t *obj, lv_anim_exec_xcb_t cb, int32_t from, int32_t to, uint32_t ms)
{
    if (!obj_ok(obj)) return;
    lv_anim_delete(obj, cb);
    if (from == to || ms == 0) {
        cb(obj, to);
        return;
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, obj);
    lv_anim_set_exec_cb(&a, cb);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

static void hide_legacy_menu_cards(bool light)
{
    lv_obj_t *legacy[6];
    if (light) {
        legacy[0] = aidogui_ui.menulight.LightSensor;
        legacy[1] = aidogui_ui.menulight.LightNetwork;
        legacy[2] = aidogui_ui.menulight.LightBle;
        legacy[3] = aidogui_ui.menulight.LightAudio;
        legacy[4] = aidogui_ui.menulight.LightDisplay;
        legacy[5] = aidogui_ui.menulight.LightSystem;
    } else {
        legacy[0] = aidogui_ui.menu.MenuSensor;
        legacy[1] = aidogui_ui.menu.MenuNetwork;
        legacy[2] = aidogui_ui.menu.MenuBle;
        legacy[3] = aidogui_ui.menu.MenuAudio;
        legacy[4] = aidogui_ui.menu.MenuDisplay;
        legacy[5] = aidogui_ui.menu.MenuSystem;
    }
    for (int i = 0; i < 6; ++i) {
        if (obj_ok(legacy[i])) {
            lv_obj_add_flag(legacy[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

/* ==================== 方案 C：紧凑 2×2 双页大卡片 ==================== */

static void build_plan_c(menu_view_ctx_t *ctx)
{
    const bool light = ctx->light;

    ctx->c_track = lv_obj_create(ctx->viewport);
    lv_obj_remove_style_all(ctx->c_track);
    lv_obj_set_size(ctx->c_track, 480, 186);
    lv_obj_set_pos(ctx->c_track, 0, 6);
    lv_obj_remove_flag(ctx->c_track, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    const lv_color_t card_bg = light ? lv_color_hex(0xFFFFFF) : lv_color_hex(0x0A161D);
    const lv_color_t card_bd = light ? lv_color_hex(0xCFE0DC) : lv_color_hex(0x16313B);
    const lv_color_t title_col = light ? lv_color_hex(0x132F35) : lv_color_hex(0xE6F4F7);
    const lv_color_t sub_col = light ? lv_color_hex(0x5A767B) : lv_color_hex(0x7DA1AA);

    for (int i = 0; i < MENU_ITEM_COUNT; ++i) {
        int page = i / 4;
        int local = i % 4;
        int col = local % 2;
        int row = local / 2;
        int cx = page * 240 + 12 + col * 112;
        int cy = 4 + row * 92;

        lv_obj_t *card = lv_obj_create(ctx->c_track);
        lv_obj_remove_style_all(card);
        lv_obj_set_size(card, 104, 84);
        lv_obj_set_pos(card, cx, cy);
        lv_obj_remove_flag(card, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(card, card_bg, 0);
        lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(card, 14, 0);
        lv_obj_set_style_border_width(card, 1, 0);
        lv_obj_set_style_border_color(card, card_bd, 0);
        lv_obj_set_style_border_opa(card, LV_OPA_COVER, 0);

        /* 左上角彩色圆形图标徽章 */
        lv_obj_t *badge = lv_obj_create(card);
        lv_obj_remove_style_all(badge);
        lv_obj_set_size(badge, 32, 32);
        lv_obj_set_pos(badge, 10, 9);
        lv_obj_remove_flag(badge, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(badge, lv_color_hex(light ? k_items[i].light_badge_bg : k_items[i].dark_badge_bg), 0);
        lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
        create_item_icon(badge, i, light, 20);

        /* 右上角状态圆点 */
        lv_obj_t *dot = lv_obj_create(card);
        lv_obj_remove_style_all(dot);
        lv_obj_set_size(dot, 7, 7);
        lv_obj_set_pos(dot, 87, 12);
        lv_obj_remove_flag(dot, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, dot_color_for(ITEM_DOT_OFF, light), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);

        /* 标题 */
        lv_obj_t *title = lv_label_create(card);
        lv_obj_set_width(title, 86);
        lv_obj_set_pos(title, 10, 45);
        lv_label_set_text(title, k_items[i].title);
        lv_obj_set_style_text_font(title, &ui_font_menu_cn_14, 0);
        lv_obj_set_style_text_color(title, title_col, 0);

        /* 实时状态副标题 */
        lv_obj_t *sub = lv_label_create(card);
        lv_obj_set_width(sub, 86);
        lv_obj_set_pos(sub, 10, 63);
        lv_label_set_long_mode(sub, LV_LABEL_LONG_CLIP);
        lv_label_set_text(sub, "--");
        lv_obj_set_style_text_font(sub, &ui_font_menu_cn_12, 0);
        lv_obj_set_style_text_color(sub, sub_col, 0);

        ctx->c_cards[i] = card;
        ctx->c_dots[i] = dot;
        ctx->c_subs[i] = sub;
    }

    /* 底部 2 页药丸指示器 */
    for (int p = 0; p < 2; ++p) {
        lv_obj_t *pd = lv_obj_create(ctx->viewport);
        lv_obj_remove_style_all(pd);
        lv_obj_set_size(pd, 10, 4);
        lv_obj_set_pos(pd, 102 + p * 22, 196);
        lv_obj_remove_flag(pd, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(pd, 2, 0);
        lv_obj_set_style_bg_opa(pd, LV_OPA_COVER, 0);
        ctx->c_page_dots[p] = pd;
    }
}

static void apply_plan_c_focus(menu_view_ctx_t *ctx, bool animate)
{
    const bool light = ctx->light;
    const int idx = ctx->focus_index;
    const int page = idx / 4;

    const lv_color_t normal_bg = light ? lv_color_hex(0xFFFFFF) : lv_color_hex(0x0A161D);
    const lv_color_t focus_bg  = light ? lv_color_hex(0xF6FDFC) : lv_color_hex(0x0E242E);
    const lv_color_t normal_bd = light ? lv_color_hex(0xCFE0DC) : lv_color_hex(0x16313B);
    const lv_color_t accent    = light ? lv_color_hex(0x0891B2) : lv_color_hex(0x22D3EE);
    const lv_color_t sub_norm  = light ? lv_color_hex(0x5A767B) : lv_color_hex(0x7DA1AA);
    const lv_color_t sub_foc   = light ? lv_color_hex(0x00798B) : lv_color_hex(0x67E8F9);

    for (int i = 0; i < MENU_ITEM_COUNT; ++i) {
        if (!obj_ok(ctx->c_cards[i])) continue;
        bool sel = (i == idx);
        lv_obj_set_style_bg_color(ctx->c_cards[i], sel ? focus_bg : normal_bg, 0);
        lv_obj_set_style_border_width(ctx->c_cards[i], sel ? 2 : 1, 0);
        lv_obj_set_style_border_color(ctx->c_cards[i], sel ? accent : normal_bd, 0);
        lv_obj_set_style_shadow_width(ctx->c_cards[i], sel ? 12 : 0, 0);
        lv_obj_set_style_shadow_color(ctx->c_cards[i], accent, 0);
        lv_obj_set_style_shadow_opa(ctx->c_cards[i], sel ? (light ? 45 : 65) : 0, 0);
        if (obj_ok(ctx->c_subs[i])) {
            lv_obj_set_style_text_color(ctx->c_subs[i], sel ? sub_foc : sub_norm, 0);
        }
    }

    int32_t target_x = -page * 240;
    if (animate && ctx->page_index >= 0 && ctx->page_index != page) {
        run_anim(ctx->c_track, anim_x_cb, lv_obj_get_x(ctx->c_track), target_x, 185);
    } else {
        lv_anim_delete(ctx->c_track, anim_x_cb);
        lv_obj_set_x(ctx->c_track, target_x);
    }
    ctx->page_index = page;

    /* 底部双页指示胶囊 */
    const lv_color_t dot_idle = light ? lv_color_hex(0xB9CECA) : lv_color_hex(0x1E3B46);
    if (obj_ok(ctx->c_page_dots[0]) && obj_ok(ctx->c_page_dots[1])) {
        if (page == 0) {
            lv_obj_set_size(ctx->c_page_dots[0], 22, 4);
            lv_obj_set_pos(ctx->c_page_dots[0], 102, 196);
            lv_obj_set_style_bg_color(ctx->c_page_dots[0], accent, 0);
            lv_obj_set_size(ctx->c_page_dots[1], 8, 4);
            lv_obj_set_pos(ctx->c_page_dots[1], 130, 196);
            lv_obj_set_style_bg_color(ctx->c_page_dots[1], dot_idle, 0);
        } else {
            lv_obj_set_size(ctx->c_page_dots[0], 8, 4);
            lv_obj_set_pos(ctx->c_page_dots[0], 102, 196);
            lv_obj_set_style_bg_color(ctx->c_page_dots[0], dot_idle, 0);
            lv_obj_set_size(ctx->c_page_dots[1], 22, 4);
            lv_obj_set_pos(ctx->c_page_dots[1], 116, 196);
            lv_obj_set_style_bg_color(ctx->c_page_dots[1], accent, 0);
        }
    }

    char pill[12];
    snprintf(pill, sizeof(pill), "%d/2", page + 1);
    set_lbl_if_changed(ctx->header_label, pill);
}

/* ==================== 方案 A：焦点大卡横滑轮播 ==================== */

static lv_obj_t *build_peek_card(lv_obj_t *parent, int x, bool is_left, bool light,
                                 lv_obj_t **out_icon, lv_obj_t **out_fan, lv_obj_t **out_title)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_remove_style_all(card);
    lv_obj_set_size(card, 72, 114);
    lv_obj_set_pos(card, x, 31);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(card, light ? lv_color_hex(0xE8F1EE) : lv_color_hex(0x071117), 0);
    lv_obj_set_style_bg_opa(card, 210, 0);
    lv_obj_set_style_radius(card, 14, 0);
    lv_obj_set_style_border_width(card, 1, 0);
    lv_obj_set_style_border_color(card, light ? lv_color_hex(0xC6D8D4) : lv_color_hex(0x132B34), 0);

    /* 将侧翼偷窥图标摆放在可见边缘内侧，避免被屏幕裁半 */
    int icon_x = is_left ? 44 : 4;

    lv_obj_t *icon = lv_label_create(card);
    lv_obj_set_size(icon, 24, 26);
    lv_obj_set_pos(icon, icon_x, 44);
    lv_obj_set_style_text_align(icon, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(icon, &ui_font_ai_ai_font_a2efc8b8e51fbd031a7142a1_ttf_24, 0);
    lv_obj_set_style_text_color(icon, light ? lv_color_hex(0x6D8C91) : lv_color_hex(0x4E6E78), 0);

    lv_obj_t *fan_wrap = lv_obj_create(card);
    lv_obj_remove_style_all(fan_wrap);
    lv_obj_set_size(fan_wrap, 24, 24);
    lv_obj_set_pos(fan_wrap, icon_x, 45);
    lv_obj_remove_flag(fan_wrap, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    create_fan_glyph(fan_wrap, 20, light ? lv_color_hex(0x6D8C91) : lv_color_hex(0x4E6E78));
    lv_obj_add_flag(fan_wrap, LV_OBJ_FLAG_HIDDEN);

    *out_icon = icon;
    *out_fan = fan_wrap;
    *out_title = NULL;
    return card;
}

static void build_plan_a(menu_view_ctx_t *ctx)
{
    const bool light = ctx->light;

    ctx->a_left_peek = build_peek_card(ctx->viewport, -40, true, light,
                                       &ctx->a_left_icon, &ctx->a_left_fan, &ctx->a_left_title);
    ctx->a_right_peek = build_peek_card(ctx->viewport, 208, false, light,
                                        &ctx->a_right_icon, &ctx->a_right_fan, &ctx->a_right_title);

    /* 中央发光主大卡 */
    lv_obj_t *hero = lv_obj_create(ctx->viewport);
    lv_obj_remove_style_all(hero);
    lv_obj_set_size(hero, 158, 152);
    lv_obj_set_pos(hero, 41, 12);
    lv_obj_remove_flag(hero, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(hero, light ? lv_color_hex(0xFFFFFF) : lv_color_hex(0x0B1A22), 0);
    lv_obj_set_style_bg_grad_color(hero, light ? lv_color_hex(0xF1F9F7) : lv_color_hex(0x071016), 0);
    lv_obj_set_style_bg_grad_dir(hero, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(hero, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(hero, 18, 0);
    lv_obj_set_style_border_width(hero, 2, 0);
    lv_obj_set_style_border_color(hero, light ? lv_color_hex(0x0891B2) : lv_color_hex(0x22D3EE), 0);
    lv_obj_set_style_shadow_width(hero, 16, 0);
    lv_obj_set_style_shadow_color(hero, light ? lv_color_hex(0x0891B2) : lv_color_hex(0x22D3EE), 0);
    lv_obj_set_style_shadow_opa(hero, light ? 48 : 72, 0);
    ctx->a_hero_card = hero;

    /* 顶部彩色指示条 */
    ctx->a_accent_bar = lv_obj_create(hero);
    lv_obj_remove_style_all(ctx->a_accent_bar);
    lv_obj_set_size(ctx->a_accent_bar, 40, 3);
    lv_obj_set_pos(ctx->a_accent_bar, 59, 9);
    lv_obj_set_style_radius(ctx->a_accent_bar, 2, 0);
    lv_obj_set_style_bg_opa(ctx->a_accent_bar, LV_OPA_COVER, 0);

    /* 中央图标光环 */
    ctx->a_icon_halo = lv_obj_create(hero);
    lv_obj_remove_style_all(ctx->a_icon_halo);
    lv_obj_set_size(ctx->a_icon_halo, 56, 56);
    lv_obj_set_pos(ctx->a_icon_halo, 51, 22);
    lv_obj_remove_flag(ctx->a_icon_halo, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(ctx->a_icon_halo, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(ctx->a_icon_halo, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ctx->a_icon_halo, 1, 0);

    ctx->a_hero_icon_lbl = lv_label_create(ctx->a_icon_halo);
    lv_obj_set_style_text_font(ctx->a_hero_icon_lbl, &ui_font_ai_ai_font_a2efc8b8e51fbd031a7142a1_ttf_24, 0);
    lv_obj_center(ctx->a_hero_icon_lbl);

    ctx->a_hero_fan_icon = lv_obj_create(ctx->a_icon_halo);
    lv_obj_remove_style_all(ctx->a_hero_fan_icon);
    lv_obj_set_size(ctx->a_hero_fan_icon, 30, 30);
    lv_obj_center(ctx->a_hero_fan_icon);
    lv_obj_remove_flag(ctx->a_hero_fan_icon, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    create_fan_glyph(ctx->a_hero_fan_icon, 28,
                     lv_color_hex(light ? k_items[5].light_accent : k_items[5].dark_accent));
    lv_obj_add_flag(ctx->a_hero_fan_icon, LV_OBJ_FLAG_HIDDEN);

    /* 状态圆点（大卡右上角） */
    ctx->a_hero_dot = lv_obj_create(hero);
    lv_obj_remove_style_all(ctx->a_hero_dot);
    lv_obj_set_size(ctx->a_hero_dot, 8, 8);
    lv_obj_set_pos(ctx->a_hero_dot, 136, 14);
    lv_obj_set_style_radius(ctx->a_hero_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(ctx->a_hero_dot, LV_OPA_COVER, 0);

    /* 主标题 */
    ctx->a_hero_title = lv_label_create(hero);
    lv_obj_set_width(ctx->a_hero_title, 140);
    lv_obj_set_pos(ctx->a_hero_title, 9, 88);
    lv_obj_set_style_text_align(ctx->a_hero_title, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(ctx->a_hero_title, &ui_font_menu_cn_16, 0);
    lv_obj_set_style_text_color(ctx->a_hero_title, light ? lv_color_hex(0x132F35) : lv_color_hex(0xECF7F9), 0);

    /* 实时状态副标题 */
    ctx->a_hero_sub = lv_label_create(hero);
    lv_obj_set_width(ctx->a_hero_sub, 146);
    lv_obj_set_pos(ctx->a_hero_sub, 6, 114);
    lv_obj_set_style_text_align(ctx->a_hero_sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(ctx->a_hero_sub, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_font(ctx->a_hero_sub, &ui_font_menu_cn_12, 0);

    /* 底部 8 点指示器 */
    for (int i = 0; i < MENU_ITEM_COUNT; ++i) {
        lv_obj_t *d = lv_obj_create(ctx->viewport);
        lv_obj_remove_style_all(d);
        lv_obj_set_size(d, 5, 5);
        lv_obj_set_pos(d, 68 + i * 13, 186);
        lv_obj_remove_flag(d, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(d, 3, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        ctx->a_dots[i] = d;
    }
}

static void update_peek_item(int idx, lv_obj_t *icon_lbl, lv_obj_t *fan_wrap, lv_obj_t *title_lbl)
{
    const menu_item_meta_t *m = &k_items[idx];
    if (m->glyph == NULL) {
        if (obj_ok(icon_lbl)) lv_obj_add_flag(icon_lbl, LV_OBJ_FLAG_HIDDEN);
        if (obj_ok(fan_wrap)) lv_obj_remove_flag(fan_wrap, LV_OBJ_FLAG_HIDDEN);
    } else {
        if (obj_ok(fan_wrap)) lv_obj_add_flag(fan_wrap, LV_OBJ_FLAG_HIDDEN);
        if (obj_ok(icon_lbl)) {
            lv_obj_remove_flag(icon_lbl, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_text_font(icon_lbl,
                                       m->use_history_font ? &ui_font_history_24
                                                           : &ui_font_ai_ai_font_a2efc8b8e51fbd031a7142a1_ttf_24,
                                       0);
            set_lbl_if_changed(icon_lbl, m->glyph);
        }
    }
    set_lbl_if_changed(title_lbl, m->title);
}

static void apply_plan_a_focus(menu_view_ctx_t *ctx, int dir, bool animate)
{
    const bool light = ctx->light;
    const int idx = ctx->focus_index;
    const int prev = (idx + MENU_ITEM_COUNT - 1) % MENU_ITEM_COUNT;
    const int next = (idx + 1) % MENU_ITEM_COUNT;
    const menu_item_meta_t *m = &k_items[idx];

    lv_color_t accent = lv_color_hex(light ? m->light_accent : m->dark_accent);
    lv_color_t badge_bg = lv_color_hex(light ? m->light_badge_bg : m->dark_badge_bg);

    lv_obj_set_style_border_color(ctx->a_hero_card, accent, 0);
    lv_obj_set_style_shadow_color(ctx->a_hero_card, accent, 0);
    lv_obj_set_style_bg_color(ctx->a_accent_bar, accent, 0);
    lv_obj_set_style_bg_color(ctx->a_icon_halo, badge_bg, 0);
    lv_obj_set_style_border_color(ctx->a_icon_halo, accent, 0);
    lv_obj_set_style_text_color(ctx->a_hero_sub, accent, 0);

    if (m->glyph == NULL) {
        lv_obj_add_flag(ctx->a_hero_icon_lbl, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(ctx->a_hero_fan_icon, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(ctx->a_hero_fan_icon, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(ctx->a_hero_icon_lbl, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_text_font(ctx->a_hero_icon_lbl,
                                   m->use_history_font ? &ui_font_history_24
                                                       : &ui_font_ai_ai_font_a2efc8b8e51fbd031a7142a1_ttf_24,
                                   0);
        lv_obj_set_style_text_color(ctx->a_hero_icon_lbl, accent, 0);
        set_lbl_if_changed(ctx->a_hero_icon_lbl, m->glyph);
    }

    set_lbl_if_changed(ctx->a_hero_title, m->title);
    char sub[32];
    item_dot_state_t dot = ITEM_DOT_OFF;
    compute_item_status(idx, true, sub, sizeof(sub), &dot);
    set_lbl_if_changed(ctx->a_hero_sub, sub);
    lv_obj_set_style_bg_color(ctx->a_hero_dot, dot_color_for(dot, light), 0);

    update_peek_item(prev, ctx->a_left_icon, ctx->a_left_fan, ctx->a_left_title);
    update_peek_item(next, ctx->a_right_icon, ctx->a_right_fan, ctx->a_right_title);

    /* 底部 8 点圆点胶囊动态排布 */
    const lv_color_t idle_col = light ? lv_color_hex(0xB9CECA) : lv_color_hex(0x1E3B46);
    int cur_x = 67;
    for (int i = 0; i < MENU_ITEM_COUNT; ++i) {
        if (!obj_ok(ctx->a_dots[i])) continue;
        bool sel = (i == idx);
        int w = sel ? 16 : 5;
        lv_obj_set_size(ctx->a_dots[i], w, 5);
        lv_obj_set_pos(ctx->a_dots[i], cur_x, 186);
        lv_obj_set_style_bg_color(ctx->a_dots[i], sel ? accent : idle_col, 0);
        cur_x += w + 8;
    }

    /* 方向入场微滑动效 */
    if (animate && dir != 0) {
        int32_t offset = dir > 0 ? 22 : -22;
        run_anim(ctx->a_hero_card, anim_x_cb, 41 + offset, 41, 150);
        run_anim(ctx->a_hero_card, anim_opa_cb, 150, LV_OPA_COVER, 150);
    } else {
        lv_anim_delete(ctx->a_hero_card, anim_x_cb);
        lv_anim_delete(ctx->a_hero_card, anim_opa_cb);
        lv_obj_set_x(ctx->a_hero_card, 41);
        lv_obj_set_style_opa(ctx->a_hero_card, LV_OPA_COVER, 0);
    }

    char pill[12];
    snprintf(pill, sizeof(pill), "0%d/0%d", idx + 1, MENU_ITEM_COUNT);
    set_lbl_if_changed(ctx->header_label, pill);
}

/* ==================== 方案 B：iOS 设置风彩色图标状态列表 ==================== */

static void build_plan_b(menu_view_ctx_t *ctx)
{
    const bool light = ctx->light;

    /* 4 行剪裁视窗：4*40 + 3*6 = 178px，上下留 3px 呼吸 */
    lv_obj_t *clip = lv_obj_create(ctx->viewport);
    lv_obj_remove_style_all(clip);
    lv_obj_set_size(clip, 214, 184);
    lv_obj_set_pos(clip, 10, 5);
    lv_obj_remove_flag(clip, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    ctx->b_track = lv_obj_create(clip);
    lv_obj_remove_style_all(ctx->b_track);
    lv_obj_set_size(ctx->b_track, 214, MENU_ITEM_COUNT * 46);
    lv_obj_set_pos(ctx->b_track, 0, 2);
    lv_obj_remove_flag(ctx->b_track, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

    const lv_color_t row_bg    = light ? lv_color_hex(0xFFFFFF) : lv_color_hex(0x0A161D);
    const lv_color_t row_bd    = light ? lv_color_hex(0xD0E0DC) : lv_color_hex(0x16313B);
    const lv_color_t title_col = light ? lv_color_hex(0x132F35) : lv_color_hex(0xE6F4F7);
    const lv_color_t sub_col   = light ? lv_color_hex(0x5A767B) : lv_color_hex(0x7DA1AA);
    const lv_color_t arrow_col = light ? lv_color_hex(0x8FA9AD) : lv_color_hex(0x46636C);

    for (int i = 0; i < MENU_ITEM_COUNT; ++i) {
        lv_obj_t *row = lv_obj_create(ctx->b_track);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, 210, 40);
        lv_obj_set_pos(row, 2, i * 46);
        lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(row, row_bg, 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(row, 11, 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, row_bd, 0);

        /* 左侧焦点竖条 */
        lv_obj_t *bar = lv_obj_create(row);
        lv_obj_remove_style_all(bar);
        lv_obj_set_size(bar, 3, 20);
        lv_obj_set_pos(bar, 4, 10);
        lv_obj_set_style_radius(bar, 2, 0);
        lv_obj_set_style_bg_color(bar, lv_color_hex(light ? k_items[i].light_accent : k_items[i].dark_accent), 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_TRANSP, 0);

        /* 彩色圆形图标徽章 */
        lv_obj_t *badge = lv_obj_create(row);
        lv_obj_remove_style_all(badge);
        lv_obj_set_size(badge, 30, 30);
        lv_obj_set_pos(badge, 11, 5);
        lv_obj_remove_flag(badge, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(badge, lv_color_hex(light ? k_items[i].light_badge_bg : k_items[i].dark_badge_bg), 0);
        lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
        create_item_icon(badge, i, light, 20);

        /* 标题 */
        lv_obj_t *title = lv_label_create(row);
        lv_obj_set_width(title, 62);
        lv_obj_set_pos(title, 47, 11);
        lv_label_set_text(title, k_items[i].title);
        lv_obj_set_style_text_font(title, &ui_font_menu_cn_14, 0);
        lv_obj_set_style_text_color(title, title_col, 0);

        /* 右侧实时状态 */
        lv_obj_t *sub = lv_label_create(row);
        lv_obj_set_width(sub, 78);
        lv_obj_set_pos(sub, 108, 12);
        lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_RIGHT, 0);
        lv_label_set_long_mode(sub, LV_LABEL_LONG_CLIP);
        lv_label_set_text(sub, "--");
        lv_obj_set_style_text_font(sub, &ui_font_menu_cn_12, 0);
        lv_obj_set_style_text_color(sub, sub_col, 0);

        /* 右侧箭头 */
        lv_obj_t *arrow = lv_label_create(row);
        lv_obj_set_pos(arrow, 193, 12);
        lv_label_set_text(arrow, ">");
        lv_obj_set_style_text_font(arrow, &ui_font_menu_cn_12, 0);
        lv_obj_set_style_text_color(arrow, arrow_col, 0);

        ctx->b_rows[i] = row;
        ctx->b_bars[i] = bar;
        ctx->b_subs[i] = sub;
        ctx->b_arrows[i] = arrow;
    }

    /* 右侧细滚动槽与滑块 */
    lv_obj_t *scroll_track = lv_obj_create(ctx->viewport);
    lv_obj_remove_style_all(scroll_track);
    lv_obj_set_size(scroll_track, 3, 174);
    lv_obj_set_pos(scroll_track, 229, 9);
    lv_obj_set_style_radius(scroll_track, 2, 0);
    lv_obj_set_style_bg_color(scroll_track, light ? lv_color_hex(0xCFE0DC) : lv_color_hex(0x142A33), 0);
    lv_obj_set_style_bg_opa(scroll_track, LV_OPA_COVER, 0);

    ctx->b_scroll_thumb = lv_obj_create(scroll_track);
    lv_obj_remove_style_all(ctx->b_scroll_thumb);
    lv_obj_set_size(ctx->b_scroll_thumb, 3, 86);
    lv_obj_set_pos(ctx->b_scroll_thumb, 0, 0);
    lv_obj_set_style_radius(ctx->b_scroll_thumb, 2, 0);
    lv_obj_set_style_bg_color(ctx->b_scroll_thumb, light ? lv_color_hex(0x0891B2) : lv_color_hex(0x22D3EE), 0);
    lv_obj_set_style_bg_opa(ctx->b_scroll_thumb, LV_OPA_COVER, 0);

    /* 底部位置提示 */
    ctx->b_footer_lbl = lv_label_create(ctx->viewport);
    lv_obj_set_width(ctx->b_footer_lbl, 80);
    lv_obj_set_pos(ctx->b_footer_lbl, 80, 191);
    lv_obj_set_style_text_align(ctx->b_footer_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(ctx->b_footer_lbl, &ui_font_menu_cn_12, 0);
    lv_obj_set_style_text_color(ctx->b_footer_lbl, light ? lv_color_hex(0x69858A) : lv_color_hex(0x5B7B85), 0);
}

static void apply_plan_b_focus(menu_view_ctx_t *ctx, bool animate)
{
    const bool light = ctx->light;
    const int idx = ctx->focus_index;

    /* 保持焦点在 4 行可见视窗内 */
    if (idx < ctx->list_scroll_top) ctx->list_scroll_top = idx;
    if (idx > ctx->list_scroll_top + 3) ctx->list_scroll_top = idx - 3;
    if (ctx->list_scroll_top < 0) ctx->list_scroll_top = 0;
    if (ctx->list_scroll_top > MENU_ITEM_COUNT - 4) ctx->list_scroll_top = MENU_ITEM_COUNT - 4;

    const lv_color_t normal_bg = light ? lv_color_hex(0xFFFFFF) : lv_color_hex(0x0A161D);
    const lv_color_t focus_bg  = light ? lv_color_hex(0xEEFBF9) : lv_color_hex(0x0F2630);
    const lv_color_t normal_bd = light ? lv_color_hex(0xD0E0DC) : lv_color_hex(0x16313B);
    const lv_color_t accent    = light ? lv_color_hex(0x0891B2) : lv_color_hex(0x22D3EE);
    const lv_color_t arrow_n   = light ? lv_color_hex(0x8FA9AD) : lv_color_hex(0x46636C);

    for (int i = 0; i < MENU_ITEM_COUNT; ++i) {
        if (!obj_ok(ctx->b_rows[i])) continue;
        bool sel = (i == idx);
        lv_obj_set_style_bg_color(ctx->b_rows[i], sel ? focus_bg : normal_bg, 0);
        lv_obj_set_style_border_width(ctx->b_rows[i], sel ? 2 : 1, 0);
        lv_obj_set_style_border_color(ctx->b_rows[i], sel ? accent : normal_bd, 0);
        if (obj_ok(ctx->b_bars[i])) {
            lv_obj_set_style_bg_opa(ctx->b_bars[i], sel ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        }
        if (obj_ok(ctx->b_arrows[i])) {
            lv_obj_set_style_text_color(ctx->b_arrows[i], sel ? accent : arrow_n, 0);
        }
    }

    int32_t target_y = 2 - ctx->list_scroll_top * 46;
    int32_t thumb_y = (ctx->list_scroll_top * 88) / (MENU_ITEM_COUNT - 4);
    if (animate) {
        run_anim(ctx->b_track, anim_y_cb, lv_obj_get_y(ctx->b_track), target_y, 155);
        run_anim(ctx->b_scroll_thumb, anim_y_cb, lv_obj_get_y(ctx->b_scroll_thumb), thumb_y, 155);
    } else {
        lv_anim_delete(ctx->b_track, anim_y_cb);
        lv_anim_delete(ctx->b_scroll_thumb, anim_y_cb);
        lv_obj_set_y(ctx->b_track, target_y);
        lv_obj_set_y(ctx->b_scroll_thumb, thumb_y);
    }

    char pill[12];
    snprintf(pill, sizeof(pill), "%d/%d", idx + 1, MENU_ITEM_COUNT);
    set_lbl_if_changed(ctx->header_label, pill);

    char foot[12];
    snprintf(foot, sizeof(foot), "%d / 2", (idx < 4) ? 1 : 2);
    set_lbl_if_changed(ctx->b_footer_lbl, foot);
}

/* ==================== 公共接口 ==================== */

void menu_views_invalidate(bool light)
{
    int slot = light ? 1 : 0;
    lv_obj_t *vp = s_ctx[slot].viewport;
    lv_obj_t *pill = s_ctx[slot].header_pill;
    memset(&s_ctx[slot], 0, sizeof(s_ctx[slot]));
    s_ctx[slot].focus_index = -1;
    s_ctx[slot].page_index = -1;
    if (obj_ok(vp)) lv_obj_del(vp);
    if (obj_ok(pill)) lv_obj_del(pill);
}

void menu_views_prepare(lv_obj_t *stage, bool light, menu_style_t style, int focus_index)
{
    if (!obj_ok(stage)) return;
    if (style >= MENU_STYLE_COUNT) style = MENU_STYLE_CARDS;
    if (focus_index < 0 || focus_index >= MENU_ITEM_COUNT) focus_index = 0;

    hide_legacy_menu_cards(light);

    int slot = light ? 1 : 0;
    menu_view_ctx_t *ctx = &s_ctx[slot];

    if (obj_ok(ctx->viewport) && lv_obj_get_parent(ctx->viewport) == stage && ctx->style == style) {
        ctx->focus_index = focus_index;
        menu_views_refresh(light);
        menu_views_set_focus(light, focus_index, 0, false);
        return;
    }

    /* 风格变更或屏幕已重建，清理旧节点 */
    menu_views_invalidate(light);

    ctx->stage = stage;
    ctx->light = light;
    ctx->style = style;
    ctx->focus_index = focus_index;
    ctx->page_index = -1;
    ctx->list_scroll_top = (focus_index > 3) ? (focus_index - 3) : 0;

    /* 顶栏序号/页码小胶囊（置于 MenuTitle 右侧、状态图标左侧） */
    ctx->header_pill = lv_obj_create(stage);
    lv_obj_remove_style_all(ctx->header_pill);
    lv_obj_set_size(ctx->header_pill, 46, 18);
    lv_obj_set_pos(ctx->header_pill, 78, 6);
    lv_obj_remove_flag(ctx->header_pill, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(ctx->header_pill, 9, 0);
    lv_obj_set_style_bg_color(ctx->header_pill, light ? lv_color_hex(0xDCEAE7) : lv_color_hex(0x0D222B), 0);
    lv_obj_set_style_bg_opa(ctx->header_pill, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ctx->header_pill, 1, 0);
    lv_obj_set_style_border_color(ctx->header_pill, light ? lv_color_hex(0xB8D0CB) : lv_color_hex(0x1B3E4A), 0);

    ctx->header_label = lv_label_create(ctx->header_pill);
    lv_label_set_text(ctx->header_label, "1/2");
    lv_obj_set_style_text_font(ctx->header_label, &ui_font_menu_cn_12, 0);
    lv_obj_set_style_text_color(ctx->header_label, light ? lv_color_hex(0x0891B2) : lv_color_hex(0x67E8F9), 0);
    lv_obj_center(ctx->header_label);

    /* 主内容视窗（y = 32..240） */
    ctx->viewport = lv_obj_create(stage);
    lv_obj_remove_style_all(ctx->viewport);
    lv_obj_set_size(ctx->viewport, 240, 208);
    lv_obj_set_pos(ctx->viewport, 0, 32);
    lv_obj_remove_flag(ctx->viewport, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(ctx->viewport, viewport_deleted_cb, LV_EVENT_DELETE, (void *)(intptr_t)slot);

    switch (style) {
    case MENU_STYLE_CAROUSEL:
        build_plan_a(ctx);
        break;
    case MENU_STYLE_LIST:
        build_plan_b(ctx);
        break;
    case MENU_STYLE_CARDS:
    default:
        build_plan_c(ctx);
        break;
    }

    menu_views_refresh(light);
    menu_views_set_focus(light, focus_index, 0, false);
}

void menu_views_set_focus(bool light, int focus_index, int dir, bool animate)
{
    int slot = light ? 1 : 0;
    menu_view_ctx_t *ctx = &s_ctx[slot];
    if (!obj_ok(ctx->viewport)) return;
    if (focus_index < 0) focus_index = 0;
    if (focus_index >= MENU_ITEM_COUNT) focus_index = MENU_ITEM_COUNT - 1;
    ctx->focus_index = focus_index;

    switch (ctx->style) {
    case MENU_STYLE_CAROUSEL:
        apply_plan_a_focus(ctx, dir, animate);
        break;
    case MENU_STYLE_LIST:
        apply_plan_b_focus(ctx, animate);
        break;
    case MENU_STYLE_CARDS:
    default:
        apply_plan_c_focus(ctx, animate);
        break;
    }
}

void menu_views_refresh(bool light)
{
    int slot = light ? 1 : 0;
    menu_view_ctx_t *ctx = &s_ctx[slot];
    if (!obj_ok(ctx->viewport)) return;

    if (ctx->style == MENU_STYLE_CAROUSEL) {
        int idx = ctx->focus_index;
        if (idx < 0 || idx >= MENU_ITEM_COUNT) idx = 0;
        char sub[32];
        item_dot_state_t dot = ITEM_DOT_OFF;
        compute_item_status(idx, true, sub, sizeof(sub), &dot);
        set_lbl_if_changed(ctx->a_hero_sub, sub);
        if (obj_ok(ctx->a_hero_dot)) {
            lv_obj_set_style_bg_color(ctx->a_hero_dot, dot_color_for(dot, light), 0);
        }
        return;
    }

    for (int i = 0; i < MENU_ITEM_COUNT; ++i) {
        char sub[32];
        item_dot_state_t dot = ITEM_DOT_OFF;
        compute_item_status(i, false, sub, sizeof(sub), &dot);

        bool sub_changed = (strcmp(ctx->cached_sub[i], sub) != 0);
        bool dot_changed = (ctx->cached_dot[i] != dot);
        if (!sub_changed && !dot_changed) continue;

        snprintf(ctx->cached_sub[i], sizeof(ctx->cached_sub[i]), "%s", sub);
        ctx->cached_dot[i] = dot;

        if (ctx->style == MENU_STYLE_CARDS) {
            if (obj_ok(ctx->c_subs[i])) set_lbl_if_changed(ctx->c_subs[i], sub);
            if (obj_ok(ctx->c_dots[i])) {
                lv_obj_set_style_bg_color(ctx->c_dots[i], dot_color_for(dot, light), 0);
            }
        } else if (ctx->style == MENU_STYLE_LIST) {
            if (obj_ok(ctx->b_subs[i])) {
                set_lbl_if_changed(ctx->b_subs[i], sub);
                lv_color_t col = (dot == ITEM_DOT_OK)
                                     ? (light ? lv_color_hex(0x059669) : lv_color_hex(0x34D399))
                                     : ((dot == ITEM_DOT_ACTIVE)
                                            ? (light ? lv_color_hex(0x00798B) : lv_color_hex(0x67E8F9))
                                            : (light ? lv_color_hex(0x5A767B) : lv_color_hex(0x7DA1AA)));
                lv_obj_set_style_text_color(ctx->b_subs[i], col, 0);
            }
        }
    }
}
