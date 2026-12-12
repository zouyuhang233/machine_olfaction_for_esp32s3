#include "ChartTheme.h"

#include <QAbstractAxis>
#include <QBrush>
#include <QChart>
#include <QLegend>
#include <QPen>

namespace ChartTheme
{
namespace
{
bool g_dark = false;
}

Colors colors(bool dark)
{
    Colors c;
    if (dark) {
        c.window = QColor(0x0D, 0x12, 0x1B);
        c.panel = QColor(0x14, 0x19, 0x22);
        c.border = QColor(0x29, 0x31, 0x3D);
        c.text = QColor(0xF5, 0xF7, 0xFA);
        c.textMuted = QColor(0x98, 0xA2, 0xB3);
        c.accent = QColor(0x71, 0x86, 0xFF);
        c.grid = QColor(0x1F, 0x27, 0x33);
        c.mark = QColor(0xFD, 0xB0, 0x22);
        c.markText = QColor(0x10, 0x18, 0x28);
    } else {
        c.window = QColor(0xF7, 0xF9, 0xFC);
        c.panel = QColor(0xFF, 0xFF, 0xFF);
        c.border = QColor(0xE3, 0xE8, 0xEF);
        c.text = QColor(0x10, 0x18, 0x28);
        c.textMuted = QColor(0x66, 0x70, 0x85);
        c.accent = QColor(0x4F, 0x6B, 0xFF);
        c.grid = QColor(0xEA, 0xEF, 0xF5);
        c.mark = QColor(0xF7, 0x90, 0x09);
        c.markText = QColor(0xFF, 0xFF, 0xFF);
    }
    return c;
}

void setDark(bool dark)
{
    g_dark = dark;
}

bool isDark()
{
    return g_dark;
}

Colors current()
{
    return colors(g_dark);
}

void applyToChart(QChart *chart, QAbstractAxis *axisX, QAbstractAxis *axisY)
{
    if (!chart)
        return;

    const Colors c = current();

    chart->setBackgroundBrush(QBrush(c.panel));
    chart->setBackgroundPen(QPen(c.border));
    chart->setTitleBrush(QBrush(c.text));

    if (chart->legend()) {
        chart->legend()->setLabelColor(c.text);
        chart->legend()->setBrush(QBrush(c.panel));
        chart->legend()->setPen(QPen(c.border));
    }

    for (QAbstractAxis *axis : {axisX, axisY}) {
        if (!axis)
            continue;
        axis->setLabelsBrush(QBrush(c.textMuted));
        axis->setTitleBrush(QBrush(c.textMuted));
        axis->setGridLineColor(c.grid);
        axis->setLinePen(QPen(c.border));
    }
}
} // namespace ChartTheme
