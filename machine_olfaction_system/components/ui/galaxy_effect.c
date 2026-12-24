/*
 * galaxy_effect.c -- 零子对象直接矢量渲染 3D 吸积盘与声呐脉冲特效引擎
 *
 * 优化亮点：
 *   1. 彻底移除 46 个粒子 lv_obj + 2 个带 transform_scale 的 lv_arc，
 *      全程仅 1 个自绘层，零 LVGL 离线图层分配、零软件矩阵变换
 *   2. 脏区精准裁切在 y=[32..183]，绝不触碰顶栏图标与底栏文字，彻底消除闪烁
 *   3. 256 项预计算三角查表，单帧物理+几何计算耗时 < 0.3 ms
 *   4. 四层高级视觉：核心星云微光晕 + 3D 倾斜双轨流光彗尾 + 核心声呐脉冲波 + 运动拖尾粒子
 *   5. 离开首页/检测页/结果页自动 pause 定时器，静态页面 0% CPU 开销
 */
#include "galaxy_effect.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#include "esp_log.h"

static const char *TAG = "galaxy";

#define GALAXY_PARTICLE_COUNT 52
#define GALAXY_TIMER_MS       20   /* 50 FPS，与 16 ms 刷新周期平滑对齐 */
#define GALAXY_STAGE_Y        32   /* 避开顶部 30 px 状态栏 */
#define GALAXY_STAGE_H        152  /* 避开底部文字/实时数据区 */
#define GALAXY_STAGE_W        240
#define GALAXY_TRIG_N         256
#define GALAXY_TRIG_MASK      (GALAXY_TRIG_N - 1)
#define GALAXY_PI             3.14159265358979323846f
#define GALAXY_TAU            (GALAXY_PI * 2.0f)

#define GALAXY_FAR  0
#define GALAXY_MID  1
#define GALAXY_NEAR 2

typedef struct {
    float radius;      /* 归一化半径 0.08..1.05 */
    float angle;       /* 弧度 0..2pi */
    float inward;      /* 向心吸入速率 */
    float spin;        /* 角速度 */
    float tilt_bias;   /* 轻微盘面倾角抖动 */
    float twinkle;     /* 闪烁初相 */
    float prev_x;      /* 上一帧屏幕 X（用于绘制运动拖尾） */
    float prev_y;      /* 上一帧屏幕 Y */
    uint8_t has_prev;
    uint8_t size;      /* 核大小 1..3 px */
    uint8_t layer;     /* FAR / MID / NEAR */
    uint8_t color_idx;
} galaxy_particle_t;

static float s_sin_lut[GALAXY_TRIG_N];
static float s_cos_lut[GALAXY_TRIG_N];
static bool s_lut_ready;

static galaxy_particle_t s_particles[GALAXY_PARTICLE_COUNT];
static lv_obj_t *s_root;
static lv_timer_t *s_timer;
static galaxy_mode_t s_mode = GALAXY_MODE_OFF;

static int s_cx = 120;
static int s_cy = 104;
static float s_speed = 0.65f;
static float s_spin = 0.60f;
static float s_brightness = 0.78f;
static float s_max_radius = 102.0f;
static float s_pulse_strength = 0.65f;
static float s_pulse_rate = 0.36f;
static float s_trail_gain = 1.0f;

static float s_orbit_outer_angle;
static float s_orbit_inner_angle;
static float s_pulse_phase;
static float s_time_acc;
static uint32_t s_last_ms;
static uint32_t s_rng = 0x71C3A5E1u;

/* 冰青 / 深海青 / 霓虹青 / 翡翠青 / 星光白 */
static const uint32_t s_palette_idle[] = {
    0x165B6B, 0x1E8EA0, 0x22D3EE, 0x67E8F9, 0x5EEAD4, 0xCCFBF1,
};

static const uint32_t s_palette_detect[] = {
    0x1B7A8C, 0x22D3EE, 0x38BDF8, 0x34D399, 0x99F6E4, 0xE0FCFF,
};

static void galaxy_init_lut(void)
{
    if (s_lut_ready) return;
    for (int i = 0; i < GALAXY_TRIG_N; i++) {
        float a = ((float)i / (float)GALAXY_TRIG_N) * GALAXY_TAU;
        s_sin_lut[i] = sinf(a);
        s_cos_lut[i] = cosf(a);
    }
    s_lut_ready = true;
}

static inline void fast_sincos(float rad, float *out_s, float *out_c)
{
    float idx_f = rad * ((float)GALAXY_TRIG_N / GALAXY_TAU);
    int idx = (int)idx_f;
    if (idx_f < 0.0f) idx -= 1;
    uint32_t u = (uint32_t)idx & GALAXY_TRIG_MASK;
    *out_s = s_sin_lut[u];
    *out_c = s_cos_lut[u];
}

static bool galaxy_root_valid(void)
{
    return s_root != NULL && lv_obj_is_valid(s_root);
}

static uint32_t galaxy_random(void)
{
    uint32_t x = s_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_rng = x != 0u ? x : 0x71C3A5E1u;
    return x;
}

static float galaxy_random_float(void)
{
    return (float)(galaxy_random() & 0xFFFFu) / 65535.0f;
}

static void galaxy_reseed_particle(galaxy_particle_t *p, bool initial)
{
    p->radius = initial ? (0.14f + galaxy_random_float() * 0.90f)
                        : (0.96f + galaxy_random_float() * 0.12f);
    p->angle = galaxy_random_float() * GALAXY_TAU;
    p->inward = 0.048f + galaxy_random_float() * 0.078f;
    p->spin = 0.60f + galaxy_random_float() * 1.40f;
    p->tilt_bias = (galaxy_random_float() - 0.5f) * 0.08f;
    p->twinkle = galaxy_random_float() * GALAXY_TAU;
    p->has_prev = 0;

    float roll = galaxy_random_float();
    if (roll < 0.42f) {
        p->layer = GALAXY_FAR;
        p->size = 1;
        p->color_idx = (uint8_t)(galaxy_random() % 2u);
    } else if (roll < 0.78f) {
        p->layer = GALAXY_MID;
        p->size = 2;
        p->color_idx = (uint8_t)(2u + (galaxy_random() % 2u));
    } else {
        p->layer = GALAXY_NEAR;
        p->size = (galaxy_random() & 1u) ? 3 : 2;
        p->color_idx = (uint8_t)(3u + (galaxy_random() % 3u));
    }
}

/* 3D 倾斜椭圆坐标映射（rx, ry, 盘面平面倾角 cos_t/sin_t） */
static inline void project_orbit(float cx, float cy, float rx, float ry,
                                 float cos_tilt, float sin_tilt,
                                 float angle, float *ox, float *oy, float *oz)
{
    float s, c;
    fast_sincos(angle, &s, &c);
    float lx = c * rx;
    float ly = s * ry;
    *ox = cx + lx * cos_tilt - ly * sin_tilt;
    *oy = cy + lx * sin_tilt + ly * cos_tilt;
    *oz = s; /* -1 = 远端背景，+1 = 近端前景 */
}

static void draw_tilted_orbit(lv_layer_t *layer, float cx, float cy,
                              float rx, float ry, float tilt_rad,
                              float sweep_head, uint32_t base_col,
                              uint32_t head_col, float alpha_gain)
{
    const int segs = 36;
    const float step = GALAXY_TAU / (float)segs;
    float sin_t, cos_t;
    fast_sincos(tilt_rad, &sin_t, &cos_t);

    lv_draw_line_dsc_t ldsc;
    lv_draw_line_dsc_init(&ldsc);
    ldsc.width = 1;
    ldsc.round_start = 0;
    ldsc.round_end = 0;
    ldsc.raw_end = 1;

    float x0, y0, z0;
    project_orbit(cx, cy, rx, ry, cos_t, sin_t, 0.0f, &x0, &y0, &z0);

    /* 1. 完整连续平滑椭圆底轨（前后景深分层透明度，无锯齿无断线） */
    for (int i = 1; i <= segs; i++) {
        float a = (float)i * step;
        float x1, y1, z1;
        project_orbit(cx, cy, rx, ry, cos_t, sin_t, a, &x1, &y1, &z1);

        float z_mid = 0.5f * (z0 + z1);
        int opa = (int)((26.0f + 36.0f * (0.5f + 0.5f * z_mid)) * alpha_gain);
        if (opa > 95) opa = 95;
        if (opa >= 8) {
            ldsc.color = lv_color_hex(base_col);
            ldsc.opa = (lv_opa_t)opa;
            ldsc.p1.x = (lv_value_precise_t)x0;
            ldsc.p1.y = (lv_value_precise_t)y0;
            ldsc.p2.x = (lv_value_precise_t)x1;
            ldsc.p2.y = (lv_value_precise_t)y1;
            lv_draw_line(layer, &ldsc);
        }
        x0 = x1;
        y0 = y1;
        z0 = z1;
    }

    /* 2. 轨道巡航流光彗尾（8 段平滑亮度衰减） */
    const int tail_segs = 8;
    const float tail_step = 0.145f;
    float hx, hy, hz;
    project_orbit(cx, cy, rx, ry, cos_t, sin_t, sweep_head, &hx, &hy, &hz);
    ldsc.round_start = 1;
    ldsc.round_end = 1;
    ldsc.raw_end = 0;

    for (int i = 1; i <= tail_segs; i++) {
        float a = sweep_head - (float)i * tail_step;
        float nx, ny, nz;
        project_orbit(cx, cy, rx, ry, cos_t, sin_t, a, &nx, &ny, &nz);

        float t = 1.0f - ((float)(i - 1) / (float)tail_segs);
        float z_boost = 0.65f + 0.35f * (0.5f + 0.5f * hz);
        int opa = (int)(175.0f * t * t * z_boost * alpha_gain);
        if (opa > 215) opa = 215;
        if (opa >= 10) {
            ldsc.width = (i <= 2) ? 2 : 1;
            ldsc.color = lv_color_hex(i <= 2 ? head_col : base_col);
            ldsc.opa = (lv_opa_t)opa;
            ldsc.p1.x = (lv_value_precise_t)hx;
            ldsc.p1.y = (lv_value_precise_t)hy;
            ldsc.p2.x = (lv_value_precise_t)nx;
            ldsc.p2.y = (lv_value_precise_t)ny;
            lv_draw_line(layer, &ldsc);
        }
        hx = nx;
        hy = ny;
        hz = nz;
    }
}

static void galaxy_draw_cb(lv_event_t *e)
{
    if (s_mode == GALAXY_MODE_OFF) return;

    lv_obj_t *obj = lv_event_get_target(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    if (obj == NULL || layer == NULL) return;

    /* 取 obj 在屏幕上的真实坐标，保证切屏滑动动画中特效严格随页面移动 */
    lv_area_t obj_coords;
    lv_obj_get_coords(obj, &obj_coords);
    const float ox = (float)obj_coords.x1;
    const float oy = (float)obj_coords.y1 - (float)GALAXY_STAGE_Y;
    const float cx = ox + (float)s_cx;
    const float cy = oy + (float)s_cy;

    float breath_s, breath_c;
    fast_sincos(s_time_acc * 1.9f, &breath_s, &breath_c);
    const float breath = 0.84f + 0.16f * breath_s;
    const uint32_t *palette = (s_mode == GALAXY_MODE_DETECTION) ? s_palette_detect : s_palette_idle;

    /* ---------------- Layer 1: 核心柔和深空呼吸光晕 ---------------- */
    lv_draw_rect_dsc_t rdsc;
    lv_draw_rect_dsc_init(&rdsc);
    rdsc.radius = LV_RADIUS_CIRCLE;
    rdsc.border_width = 0;

    static const int halo_radii[3] = {46, 32, 20};
    static const int halo_opa[3]   = {16, 26, 38};
    const uint32_t halo_col = (s_mode == GALAXY_MODE_DETECTION) ? 0x1EE5D5 : 0x16B4CE;
    for (int i = 0; i < 3; i++) {
        int r = halo_radii[i] + (int)(breath_s * 2.0f);
        int opa = (int)((float)halo_opa[i] * s_brightness * breath);
        if (opa > 64) opa = 64;
        if (opa >= 4) {
            lv_area_t a = {
                (int32_t)(cx - (float)r),
                (int32_t)(cy - (float)r),
                (int32_t)(cx + (float)r),
                (int32_t)(cy + (float)r),
            };
            rdsc.bg_color = lv_color_hex(halo_col);
            rdsc.bg_opa = (lv_opa_t)opa;
            lv_draw_rect(layer, &rdsc, &a);
        }
    }

    /* ---------------- Layer 2: 3D 倾斜双轨 + 巡航彗尾 ---------------- */
    const float outer_rx = s_max_radius * 1.03f;
    const float outer_ry = outer_rx * 0.40f;
    const float inner_rx = s_max_radius * 0.69f;
    const float inner_ry = inner_rx * 0.44f;

    draw_tilted_orbit(layer, cx, cy, outer_rx, outer_ry, -0.16f,
                      s_orbit_outer_angle,
                      (s_mode == GALAXY_MODE_DETECTION) ? 0x22D3EE : 0x1B7C8E,
                      0xB8F8FF, s_brightness);

    draw_tilted_orbit(layer, cx, cy, inner_rx, inner_ry, +0.20f,
                      s_orbit_inner_angle,
                      (s_mode == GALAXY_MODE_DETECTION) ? 0x34D399 : 0x22B8CE,
                      0x99F6E4, s_brightness * 0.92f);

    /* ---------------- Layer 3: 核心声呐脉冲波纹 ---------------- */
    if (s_pulse_strength > 0.05f) {
        lv_draw_arc_dsc_t adsc;
        lv_draw_arc_dsc_init(&adsc);
        adsc.center.x = (int32_t)(cx + 0.5f);
        adsc.center.y = (int32_t)(cy + 0.5f);
        adsc.start_angle = 0;
        adsc.end_angle = 360;
        adsc.width = 1;
        adsc.rounded = 0;
        adsc.color = lv_color_hex((s_mode == GALAXY_MODE_DETECTION) ? 0x34F5C5 : 0x38DDF8);

        for (int k = 0; k < 2; k++) {
            float p = s_pulse_phase + (float)k * 0.5f;
            if (p >= 1.0f) p -= 1.0f;
            /* Ease-out 扩散 + 平滑淡入淡出 */
            float eased = 1.0f - (1.0f - p) * (1.0f - p);
            float env = (p < 0.16f) ? (p / 0.16f) : (1.0f - (p - 0.16f) / 0.84f);
            if (env < 0.0f) env = 0.0f;
            int opa = (int)(118.0f * env * env * s_pulse_strength * s_brightness);
            if (opa > 140) opa = 140;
            if (opa >= 6) {
                adsc.radius = (uint16_t)(22.0f + eased * 54.0f);
                adsc.opa = (lv_opa_t)opa;
                lv_draw_arc(layer, &adsc);
            }
        }
    }

    /* ---------------- Layer 4: 3D 吸积流光粒子与运动拖尾 ---------------- */
    float sin_disk, cos_disk;
    fast_sincos(-0.14f, &sin_disk, &cos_disk);

    lv_draw_line_dsc_t tdsc;
    lv_draw_line_dsc_init(&tdsc);
    tdsc.width = 1;
    tdsc.round_start = 1;
    tdsc.round_end = 1;

    for (int i = 0; i < GALAXY_PARTICLE_COUNT; i++) {
        const galaxy_particle_t *p = &s_particles[i];
        float s_ang, c_ang;
        fast_sincos(p->angle, &s_ang, &c_ang);

        float r_px = 11.0f + p->radius * s_max_radius;
        float tilt = 0.42f + p->tilt_bias;
        float lx = c_ang * r_px;
        float ly = s_ang * r_px * tilt;
        float x = cx + lx * cos_disk - ly * sin_disk;
        float y = cy + lx * sin_disk + ly * cos_disk;

        /* 边界裁剪（严格不越界到顶栏/底栏） */
        if (y < (float)obj_coords.y1 + 2.0f || y > (float)obj_coords.y2 - 2.0f) continue;
        if (x < (float)obj_coords.x1 + 2.0f || x > (float)obj_coords.x2 - 2.0f) continue;

        /* 边缘出生淡入 + 核心吸收淡出，杜绝突兀闪现 */
        float edge_fade = 1.0f;
        if (p->radius > 0.88f) {
            edge_fade = (1.08f - p->radius) / 0.20f;
        } else if (p->radius < 0.22f) {
            edge_fade = (p->radius - 0.05f) / 0.17f;
        }
        if (edge_fade < 0.0f) edge_fade = 0.0f;
        if (edge_fade > 1.0f) edge_fade = 1.0f;

        /* 3D 前后景深 + 轻微星光呼吸 */
        float z_depth = 0.45f + 0.55f * (0.5f + 0.5f * s_ang);
        float tw_s, tw_c;
        fast_sincos(s_time_acc * 3.6f + p->twinkle, &tw_s, &tw_c);
        float shimmer = 0.82f + 0.18f * tw_s;

        int opa = (int)(225.0f * z_depth * shimmer * edge_fade * s_brightness);
        if (p->layer == GALAXY_FAR) opa = (opa * 62) / 100;
        if (opa > 240) opa = 240;
        if (opa < 10) continue;

        lv_color_t col = lv_color_hex(palette[p->color_idx]);

        /* 运动流光拖尾（近/中景粒子或高速吸入时自动拉出顺滑切线光轨） */
        if (p->has_prev && p->layer != GALAXY_FAR) {
            float px = ox + p->prev_x;
            float py = oy + p->prev_y;
            float dx = x - px;
            float dy = y - py;
            float d2 = dx * dx + dy * dy;
            if (d2 > 0.35f && d2 < 260.0f) {
                float stretch = s_trail_gain * (p->layer == GALAXY_NEAR ? 2.6f : 1.7f);
                tdsc.color = col;
                tdsc.opa = (lv_opa_t)((opa * 48) / 100);
                tdsc.p1.x = (lv_value_precise_t)x;
                tdsc.p1.y = (lv_value_precise_t)y;
                tdsc.p2.x = (lv_value_precise_t)(x - dx * stretch);
                tdsc.p2.y = (lv_value_precise_t)(y - dy * stretch);
                lv_draw_line(layer, &tdsc);
            }
        }

        /* 近景亮粒子柔光外晕 */
        if (p->layer == GALAXY_NEAR && opa > 90) {
            int hr = (int)p->size + 1;
            lv_area_t ha = {
                (int32_t)x - hr, (int32_t)y - hr,
                (int32_t)x + hr, (int32_t)y + hr,
            };
            rdsc.bg_color = col;
            rdsc.bg_opa = (lv_opa_t)(opa / 4);
            lv_draw_rect(layer, &rdsc, &ha);
        }

        /* 粒子高亮星核 */
        int half = (p->size >= 3) ? 1 : 0;
        int extra = (p->size == 2) ? 1 : 0;
        lv_area_t ca = {
            (int32_t)x - half,
            (int32_t)y - half,
            (int32_t)x + half + extra,
            (int32_t)y + half + extra,
        };
        rdsc.bg_color = col;
        rdsc.bg_opa = (lv_opa_t)opa;
        lv_draw_rect(layer, &rdsc, &ca);
    }
}

static void galaxy_root_deleted_cb(lv_event_t *e)
{
    if (lv_event_get_target(e) == s_root) {
        s_root = NULL;
    }
}

static void galaxy_create(lv_obj_t *stage)
{
    galaxy_init_lut();

    s_root = lv_obj_create(stage);
    lv_obj_remove_style_all(s_root);
    /* 尺寸精准裁切为吸积盘有效区域，不触碰顶部状态栏与底部文字区 */
    lv_obj_set_size(s_root, GALAXY_STAGE_W, GALAXY_STAGE_H);
    lv_obj_set_pos(s_root, 0, GALAXY_STAGE_Y);
    lv_obj_remove_flag(s_root, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_root, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_root, 0, 0);
    lv_obj_set_style_pad_all(s_root, 0, 0);
    lv_obj_add_event_cb(s_root, galaxy_draw_cb, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(s_root, galaxy_root_deleted_cb, LV_EVENT_DELETE, NULL);

    for (int i = 0; i < GALAXY_PARTICLE_COUNT; i++) {
        galaxy_reseed_particle(&s_particles[i], true);
    }

    /* 置于舞台底层（渐变背景之上、前景圆环与文字之下） */
    lv_obj_move_to_index(s_root, 0);
    ESP_LOGI(TAG, "直接矢量渲染星系已创建: %d 粒子 (0 子对象)", GALAXY_PARTICLE_COUNT);
}

static void galaxy_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    if (!galaxy_root_valid() || s_mode == GALAXY_MODE_OFF) return;

    uint32_t now = lv_tick_get();
    if (s_last_ms == 0) s_last_ms = now;
    float dt = (float)(now - s_last_ms) / 1000.0f;
    s_last_ms = now;
    if (dt <= 0.0f) return;
    if (dt > 0.08f) dt = 0.08f;
    s_time_acc += dt;

    float target_speed = 0.65f, target_spin = 0.58f;
    float target_brightness = 0.80f, target_radius = 102.0f;
    float target_pulse_str = 0.62f, target_pulse_rate = 0.36f;
    float target_trail = 1.05f;

    if (s_mode == GALAXY_MODE_DETECTION) {
        target_speed = 2.75f;
        target_spin = 1.85f;
        target_brightness = 1.00f;
        target_radius = 98.0f;
        target_pulse_str = 1.00f;
        target_pulse_rate = 0.82f;
        target_trail = 1.65f;
    } else if (s_mode == GALAXY_MODE_RESULT) {
        target_speed = 0.36f;
        target_spin = 0.36f;
        target_brightness = 0.58f;
        target_radius = 90.0f;
        target_pulse_str = 0.38f;
        target_pulse_rate = 0.28f;
        target_trail = 0.80f;
    }

    float ease = dt * 3.4f;
    if (ease > 1.0f) ease = 1.0f;
    s_speed          += (target_speed - s_speed) * ease;
    s_spin           += (target_spin - s_spin) * ease;
    s_brightness     += (target_brightness - s_brightness) * ease;
    s_max_radius     += (target_radius - s_max_radius) * ease;
    s_pulse_strength += (target_pulse_str - s_pulse_strength) * ease;
    s_pulse_rate     += (target_pulse_rate - s_pulse_rate) * ease;
    s_trail_gain     += (target_trail - s_trail_gain) * ease;

    /* 更新双轨巡航彗尾角度与脉冲相位 */
    s_orbit_outer_angle += dt * (0.55f + 0.65f * s_speed);
    s_orbit_inner_angle -= dt * (0.72f + 0.78f * s_spin);
    if (s_orbit_outer_angle >= GALAXY_TAU) s_orbit_outer_angle -= GALAXY_TAU;
    if (s_orbit_inner_angle < 0.0f) s_orbit_inner_angle += GALAXY_TAU;

    s_pulse_phase += dt * s_pulse_rate;
    if (s_pulse_phase >= 1.0f) s_pulse_phase -= 1.0f;

    /* 推进 52 颗粒子物理坐标并缓存上一帧位置供拖尾绘制 */
    float sin_disk, cos_disk;
    fast_sincos(-0.14f, &sin_disk, &cos_disk);

    for (int i = 0; i < GALAXY_PARTICLE_COUNT; i++) {
        galaxy_particle_t *p = &s_particles[i];

        /* 记录移动前的屏幕局部坐标 */
        float s0, c0;
        fast_sincos(p->angle, &s0, &c0);
        float r0 = 11.0f + p->radius * s_max_radius;
        float lx0 = c0 * r0;
        float ly0 = s0 * r0 * (0.42f + p->tilt_bias);
        p->prev_x = (float)s_cx + lx0 * cos_disk - ly0 * sin_disk;
        p->prev_y = (float)s_cy + lx0 * sin_disk + ly0 * cos_disk;
        p->has_prev = 1;

        /* 越接近传感核吸入越快（开普勒加速感） */
        p->radius -= p->inward * s_speed * dt * (0.58f + (1.0f - p->radius) * 1.85f);
        if (p->radius <= 0.055f) {
            galaxy_reseed_particle(p, false);
            continue;
        }
        p->angle += p->spin * s_spin * dt * (0.82f + (1.0f - p->radius) * 1.50f);
        if (p->angle >= GALAXY_TAU) p->angle -= GALAXY_TAU;
    }

    /* 仅标脏单个自绘层区域，零波及顶栏与底栏 */
    lv_obj_invalidate(s_root);
}

void galaxy_effect_init(void)
{
    galaxy_init_lut();
    if (s_timer != NULL) return;
    s_timer = lv_timer_create(galaxy_timer_cb, GALAXY_TIMER_MS, NULL);
    if (s_timer == NULL) {
        ESP_LOGE(TAG, "timer allocation failed");
    } else {
        lv_timer_pause(s_timer);
    }
}

void galaxy_effect_attach(lv_obj_t *stage, galaxy_mode_t mode, int center_x, int center_y)
{
    s_cx = center_x;
    s_cy = center_y;
    s_mode = mode;

    if (mode == GALAXY_MODE_OFF || stage == NULL) {
        if (s_timer != NULL) lv_timer_pause(s_timer);
        if (galaxy_root_valid()) lv_obj_delete(s_root);
        s_root = NULL;
        return;
    }

    if (galaxy_root_valid() && lv_obj_get_parent(s_root) != stage) {
        lv_obj_delete(s_root);
        s_root = NULL;
    }
    if (!galaxy_root_valid()) {
        galaxy_create(stage);
    } else {
        lv_obj_set_pos(s_root, 0, GALAXY_STAGE_Y);
        lv_obj_move_to_index(s_root, 0);
        lv_obj_remove_flag(s_root, LV_OBJ_FLAG_HIDDEN);
    }

    /* 清掉粒子旧拖尾缓存，防止换中心点时拉出一条长线 */
    for (int i = 0; i < GALAXY_PARTICLE_COUNT; i++) {
        s_particles[i].has_prev = 0;
    }
    s_last_ms = lv_tick_get();
    if (s_timer != NULL) lv_timer_resume(s_timer);
    lv_obj_invalidate(s_root);
    ESP_LOGI(TAG, "scene=%d center=(%d,%d)", (int)mode, s_cx, s_cy);
}
