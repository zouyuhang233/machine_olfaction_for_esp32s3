#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "app_settings.h"
#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MENU_ITEM_COUNT 8

/** 返回菜单风格的中文显示名称（卡片 / 轮播 / 列表）。 */
const char *menu_style_name(menu_style_t style);

/** 在菜单页面 Stage 上挂载/复用指定风格与主题的菜单视图，并隐藏旧网格卡片。 */
void menu_views_prepare(lv_obj_t *stage, bool light, menu_style_t style, int focus_index);

/** 更新菜单焦点，按 dir (-1/0/+1) 触发翻页、横滑或平滑滚动动效。 */
void menu_views_set_focus(bool light, int focus_index, int dir, bool animate);

/** 周期刷新菜单所有项的实时副标题与状态圆点（内部带去重，无变化零重绘）。 */
void menu_views_refresh(bool light);

/** 主动销毁并清空指定主题的菜单视图（通常在切风格或重置时调用）。 */
void menu_views_invalidate(bool light);

#ifdef __cplusplus
}
#endif
