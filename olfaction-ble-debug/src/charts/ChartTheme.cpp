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
        c.window = QColor(0x09, 0x09, 0x0B);
        c.panel = QColor(0x14, 0x14, 0x18);
        c.border = QColor(0x27, 0x27, 0x2A);
        c.text = QColor(0xFA, 0xFA, 0xFA);
        c.textMuted = QColor(0xA1, 0xA1, 0xAA);
        c.accent = QColor(0xF4, 0xF4, 0xF5);
        c.grid = QColor(0x22, 0x22, 0x28);
        c.mark = QColor(0xF5, 0x9E, 0x0B);
        c.markText = QColor(0x09, 0x09, 0x0B);
    } else {
        c.window = QColor(0xF6, 0xF7, 0xF9);
        c.panel = QColor(0xFF, 0xFF, 0xFF);
        c.border = QColor(0xE4, 0xE4, 0xE7);
        c.text = QColor(0x09, 0x09, 0x0B);
        c.textMuted = QColor(0x71, 0x71, 0x7A);
        c.accent = QColor(0x18, 0x18, 0x1B);
        c.grid = QColor(0xEC, 0xED, 0xF0);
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
