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
        c.window = QColor(0x09, 0x0C, 0x12);
        c.panel = QColor(0x11, 0x16, 0x22);
        c.border = QColor(0x23, 0x2B, 0x3B);
        c.text = QColor(0xF1, 0xF5, 0xF9);
        c.textMuted = QColor(0x8E, 0x9B, 0xB0);
        c.accent = QColor(0x10, 0xB9, 0x81);
        c.grid = QColor(0x1C, 0x24, 0x34);
        c.mark = QColor(0xF5, 0x9E, 0x0B);
        c.markText = QColor(0x09, 0x0C, 0x12);
    } else {
        c.window = QColor(0xF4, 0xF7, 0xFB);
        c.panel = QColor(0xFF, 0xFF, 0xFF);
        c.border = QColor(0xE2, 0xE8, 0xF0);
        c.text = QColor(0x0F, 0x17, 0x2A);
        c.textMuted = QColor(0x64, 0x74, 0x8B);
        c.accent = QColor(0x05, 0x96, 0x69);
        c.grid = QColor(0xEB, 0xF0, 0xF6);
        c.mark = QColor(0xEA, 0x58, 0x0C);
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

    chart->setBackgroundBrush(Qt::NoBrush);
    chart->setBackgroundPen(Qt::NoPen);
    chart->setTitleBrush(QBrush(c.text));

    if (chart->legend()) {
        chart->legend()->setLabelColor(c.text);
        chart->legend()->setBrush(QBrush(c.panel));
        chart->legend()->setPen(QPen(c.border));
    }

    QPen gridPen(c.grid);
    gridPen.setWidthF(1.0);
    gridPen.setStyle(Qt::DashLine);

    QPen axisPen(c.border);
    axisPen.setWidthF(1.0);

    for (QAbstractAxis *axis : {axisX, axisY}) {
        if (!axis)
            continue;
        axis->setLabelsBrush(QBrush(c.textMuted));
        axis->setTitleBrush(QBrush(c.textMuted));
        axis->setGridLinePen(gridPen);
        axis->setLinePen(axisPen);
    }
}
} // namespace ChartTheme
