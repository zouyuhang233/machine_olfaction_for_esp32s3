/*
 * buttons_sim.c -- 4 键的 PC 实现（键盘映射）
 *
 * 实机是 4 个轻触键（左 / 右 / 确认 / 返回），按下拉低 + 消抖 + 左右键按住连发。
 * 仿真用键盘顶替，时序参数与固件 buttons 组件保持一致：
 *   首次按住 400ms 后开始连发，之后每 120ms 一次。
 *
 * 键位：
 *   A / ←        LEFT
 *   D / →        RIGHT
 *   W / Enter    OK
 *   S / Esc      BACK
 *
 * 只认前台窗口，避免在别的程序里打字时误触发。
 */
#include "buttons.h"

#include <string.h>
#include <windows.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "sim_input.h"

#define REPEAT_DELAY_MS   400
#define REPEAT_PERIOD_MS  120
#define QUEUE_LEN         16

typedef struct {
    int vk1;
    int vk2;
    button_id_t id;
    bool can_repeat;
} key_map_t;

static const key_map_t s_map[] = {
    {VK_LEFT,   'A',        BTN_LEFT,  true },
    {VK_RIGHT,  'D',        BTN_RIGHT, true },
    {VK_RETURN, 'W',        BTN_OK,    false},
    {VK_ESCAPE, 'S',        BTN_BACK,  false},
};
#define MAP_LEN ((int)(sizeof(s_map) / sizeof(s_map[0])))

static HWND s_hwnd;
static bool s_down[sizeof(s_map) / sizeof(s_map[0])];
static int64_t s_next_repeat_us[sizeof(s_map) / sizeof(s_map[0])];

static button_event_t s_queue[QUEUE_LEN];
static int s_head, s_tail;

static void push(button_id_t id, bool repeat)
{
    int next = (s_head + 1) % QUEUE_LEN;
    if (next == s_tail) {
        return; /* 队列满：丢弃，和实机轮询漏读等价 */
    }
    s_queue[s_head].id = id;
    s_queue[s_head].repeat = repeat;
    s_head = next;
    ESP_LOGI("btn_sim", "key id=%d repeat=%d", (int)id, (int)repeat);
}

static bool pop(button_event_t *out)
{
    if (s_tail == s_head) {
        return false;
    }
    *out = s_queue[s_tail];
    s_tail = (s_tail + 1) % QUEUE_LEN;
    return true;
}

static bool foreground_ok(void)
{
    if (s_hwnd == NULL) {
        return true;
    }
    /* LVGL 的显示窗口可能是顶层窗口的子窗口，直接比 HWND 会不相等。
       改成比"前台窗口是不是本进程的窗口"，更稳。 */
    HWND fg = GetForegroundWindow();
    if (fg == NULL) {
        return false;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

void sim_buttons_attach_window(void *hwnd)
{
    s_hwnd = (HWND)hwnd;
}

void buttons_init(void)
{
    memset(s_down, 0, sizeof(s_down));
    memset(s_next_repeat_us, 0, sizeof(s_next_repeat_us));
    s_head = s_tail = 0;
}

void buttons_cancel_repeat(void)
{
    /* 与固件一致：清掉连发计时，但保留"当前仍按住"的状态，
       这样唤醒后不会立刻滚一格。 */
    for (int i = 0; i < MAP_LEN; i++) {
        if (s_down[i]) {
            s_next_repeat_us[i] = esp_timer_get_time() + (int64_t)REPEAT_DELAY_MS * 1000;
        }
    }
}

bool buttons_poll_event(button_event_t *out)
{
    if (out == NULL) {
        return false;
    }

    const int64_t now = esp_timer_get_time();
    const bool active = foreground_ok();

#ifdef SIM_INPUT_DEBUG
    static int64_t s_dbg_us;
    if (now - s_dbg_us > 500000) {
        s_dbg_us = now;
        HWND fg = GetForegroundWindow();
        DWORD fpid = 0;
        if (fg) GetWindowThreadProcessId(fg, &fpid);
        ESP_LOGI("btn_sim", "active=%d fg=%p fpid=%lu mypid=%lu enter=0x%04x right=0x%04x",
                 (int)active, (void *)fg, (unsigned long)fpid,
                 (unsigned long)GetCurrentProcessId(),
                 (unsigned)(short)GetAsyncKeyState(VK_RETURN),
                 (unsigned)(short)GetAsyncKeyState(VK_RIGHT));
    }
#endif

    for (int i = 0; i < MAP_LEN; i++) {
        const short st1 = GetAsyncKeyState(s_map[i].vk1);
        const short st2 = GetAsyncKeyState(s_map[i].vk2);
        const unsigned st = (unsigned short)st1 | (unsigned short)st2;

        /* 0x8000 = 当前按住；0x0001 = 距上次查询之间被按下过。
           只看 0x8000 会漏掉极短的敲击（脚本发键、快速轻点），
           所以两个位一起用，等价于实机的边沿检测 + 消抖。 */
        const bool held = active && ((st & 0x8000u) != 0);
        const bool tapped = active && ((st & 0x0001u) != 0);

        if (!s_down[i] && (held || tapped)) {
            s_down[i] = true;
            s_next_repeat_us[i] = now + (int64_t)REPEAT_DELAY_MS * 1000;
            push(s_map[i].id, false);
        } else if (s_down[i] && !held) {
            s_down[i] = false;
        } else if (s_down[i] && held && s_map[i].can_repeat && now >= s_next_repeat_us[i]) {
            s_next_repeat_us[i] = now + (int64_t)REPEAT_PERIOD_MS * 1000;
            push(s_map[i].id, true);
        }
    }

    return pop(out);
}

bool buttons_poll(button_id_t *out)
{
    button_event_t ev;
    if (!buttons_poll_event(&ev)) {
        return false;
    }
    if (out) {
        *out = ev.id;
    }
    return true;
}

bool buttons_inject(button_id_t id)
{
    if ((unsigned)id >= (unsigned)BTN_COUNT) {
        return false;
    }
    push(id, false);
    return true;
}