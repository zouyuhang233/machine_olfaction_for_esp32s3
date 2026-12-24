#pragma once

class QComboBox;
class QWidget;

namespace ModernCombo {

// 为单个 QComboBox 安装现代化圆角下拉弹窗（无虚线框 / 悬停胶囊 / 右侧勾选 / 展开淡入）
void install(QComboBox *combo);

// 为 root 下所有 QComboBox 批量安装并同步深浅主题（幂等，可在 applyTheme 中反复调用）
void applyThemeAll(QWidget *root, bool dark);

// 更新全局深浅主题标志并刷新指定 combo 样式
void setDark(bool dark);
bool isDark();
void applyTheme(QComboBox *combo, bool dark);

} // namespace ModernCombo
