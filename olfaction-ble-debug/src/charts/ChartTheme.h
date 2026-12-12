#pragma once

// 图表配色：移植自 olfaction-host 的 Theme，只保留图表用得到的那部分。
// 主题由 MainWindow::applyTheme() 调用 setDark() 切换，曲线/坐标轴/气泡跟着走。

#include <QColor>

class QChart;
class QAbstractAxis;

namespace ChartTheme
{
struct Colors
{
    QColor window;    // 窗口底色
    QColor panel;     // 卡片/图表底
    QColor border;    // 边框
    QColor text;      // 主文字
    QColor textMuted; // 次要文字（刻度、气泡第二行）
    QColor accent;    // 主色
    QColor grid;      // 网格线
    QColor mark;      // 标记竖线
    QColor markText;  // 标记色上的文字
};

Colors colors(bool dark);
void setDark(bool dark);
bool isDark();
Colors current();

// 把主题刷到一张 QChart 上：底色、边框、标题、图例、两条坐标轴的刻度与网格
void applyToChart(QChart *chart, QAbstractAxis *axisX, QAbstractAxis *axisY);
} // namespace ChartTheme
