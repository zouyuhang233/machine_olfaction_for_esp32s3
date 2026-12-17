#pragma once

// 图表公用的小工具：刻度密度、等宽桶抽稀、数值格式化、专业毛玻璃悬停读数卡。

#include <QColor>
#include <QFont>
#include <QFontMetrics>
#include <QPainter>
#include <QPen>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QSize>
#include <QString>
#include <QVector>
#include <QtGlobal>

#include "ChartTheme.h"

namespace ChartUtils
{
inline int tickCountForSpan(double span)
{
    if (span > 6.0)
        return 5;
    return qBound(2, qRound(span) + 1, 5);
}

// 等宽桶 min/max 抽稀：保留波峰波谷，形态逐像素保真
inline QVector<QPointF> decimateMinMax(const QVector<QPointF> &pts, int maxPoints)
{
    const int n = pts.size();
    if (maxPoints < 4 || n <= maxPoints)
        return pts;

    const int buckets = qMax(2, maxPoints / 2);
    QVector<QPointF> out;
    out.reserve(buckets * 2 + 2);

    for (int b = 0; b < buckets; ++b) {
        const int from = int(qint64(b) * n / buckets);
        const int to = int(qint64(b + 1) * n / buckets);
        if (from >= to)
            continue;
        int iMin = from;
        int iMax = from;
        for (int i = from + 1; i < to; ++i) {
            if (pts.at(i).y() < pts.at(iMin).y())
                iMin = i;
            if (pts.at(i).y() > pts.at(iMax).y())
                iMax = i;
        }
        if (iMin == iMax) {
            out.append(pts.at(iMin));
            continue;
        }
        if (iMin < iMax) {
            out.append(pts.at(iMin));
            out.append(pts.at(iMax));
        } else {
            out.append(pts.at(iMax));
            out.append(pts.at(iMin));
        }
    }

    if (!out.isEmpty() && out.last().x() != pts.last().x())
        out.append(pts.last());
    return out;
}

inline QString formatValue(double v)
{
    if (!qIsFinite(v))
        return QStringLiteral("--");
    const double a = qAbs(v);
    const int prec = a >= 1000.0 ? 0 : (a >= 100.0 ? 1 : (a >= 1.0 ? 2 : 3));
    return QString::number(v, 'f', prec);
}

// 旗舰级悬浮读数卡：带柔和阴影、左侧主题色光条、清晰数值与时间戳
inline void paintHoverBubble(QPainter &p, const QPoint &anchor, const QSize &bounds,
                             const QString &title, const QColor &titleColor,
                             const QString &detail, const ChartTheme::Colors &colors)
{
    QFont titleFont;
    titleFont.setFamilies({QStringLiteral("Inter"), QStringLiteral("HarmonyOS Sans SC"),
                           QStringLiteral("Microsoft YaHei UI")});
    titleFont.setPointSizeF(8.5);
    titleFont.setWeight(QFont::DemiBold);
    titleFont.setHintingPreference(QFont::PreferNoHinting);

    QFont detailFont;
    detailFont.setFamilies({QStringLiteral("Inter"), QStringLiteral("Cascadia Mono"),
                            QStringLiteral("Consolas")});
    detailFont.setPointSizeF(8.5);
    detailFont.setWeight(QFont::Medium);
    detailFont.setHintingPreference(QFont::PreferNoHinting);
    detailFont.setFeature(QFont::Tag("tnum"), 1);

    const QFontMetrics titleMetrics(titleFont);
    const QFontMetrics detailMetrics(detailFont);

    const bool hasTitle = !title.isEmpty();
    const int accentStrip = 3;
    const int padLeft = 10 + accentStrip + 6;
    const int padRight = 11;
    const int padY = 7;

    const int textW = qMax(hasTitle ? titleMetrics.horizontalAdvance(title) : 0,
                           detailMetrics.horizontalAdvance(detail));
    const int w = textW + padLeft + padRight;
    const int h = (hasTitle ? titleMetrics.height() + 2 : 0) + detailMetrics.height() + padY * 2;

    QPoint topLeft = anchor + QPoint(14, -h / 2);
    if (topLeft.x() + w > bounds.width() - 6)
        topLeft.setX(anchor.x() - 14 - w);
    if (topLeft.y() + h > bounds.height() - 6)
        topLeft.setY(bounds.height() - 6 - h);
    topLeft.setX(qMax(6, topLeft.x()));
    topLeft.setY(qMax(6, topLeft.y()));

    const QRectF box(topLeft, QSize(w, h));
    const bool dark = ChartTheme::isDark();

    // 柔和多层投影
    p.setPen(Qt::NoPen);
    p.setBrush(dark ? QColor(0, 0, 0, 95) : QColor(15, 23, 42, 26));
    p.drawRoundedRect(box.translated(0, 3), 9.0, 9.0);

    // 玻璃卡片本体
    QColor bg = dark ? QColor(18, 24, 36, 242) : QColor(255, 255, 255, 246);
    QColor edge = dark ? QColor(255, 255, 255, 34) : QColor(15, 23, 42, 24);
    p.setPen(QPen(edge, 1.0));
    p.setBrush(bg);
    p.drawRoundedRect(box, 9.0, 9.0);

    // 左侧通道主题色微光竖条
    p.setPen(Qt::NoPen);
    p.setBrush(titleColor);
    p.drawRoundedRect(QRectF(box.left() + 6.0, box.top() + 7.0, accentStrip, box.height() - 14.0),
                      1.5, 1.5);

    int yCursor = int(box.top()) + padY;
    if (hasTitle) {
        p.setFont(titleFont);
        p.setPen(titleColor);
        p.drawText(QRect(int(box.left()) + padLeft, yCursor, textW, titleMetrics.height()),
                   Qt::AlignLeft | Qt::AlignVCenter, title);
        yCursor += titleMetrics.height() + 2;
    }

    p.setFont(detailFont);
    p.setPen(colors.text);
    p.drawText(QRect(int(box.left()) + padLeft, yCursor, textW, detailMetrics.height()),
               Qt::AlignLeft | Qt::AlignVCenter, detail);
}
} // namespace ChartUtils
