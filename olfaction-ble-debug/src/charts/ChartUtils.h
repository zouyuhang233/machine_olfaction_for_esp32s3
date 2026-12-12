#pragma once

// 图表公用的小工具：刻度密度、等宽桶抽稀、数值格式化、悬停读数气泡。
// 单通道小图（ChannelPlot）和合图（CombinedPlot）都用这一份 —— 两边各写一套的话，
// 切视图时刻度档位、抽稀口径和气泡样式会对不上，同一段数据看着像两张图。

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
// x 轴该摆几个刻度：按"每秒约一格"给。
// 短窗口（1~2 秒）还硬摆 5 格会得到 1/1/2/2/2 这种重复标签；长窗口固定 5 格。
inline int tickCountForSpan(double span)
{
    if (span > 6.0)
        return 5;
    return qBound(2, qRound(span) + 1, 5);
}

// 等宽桶 min/max 抽稀：把 n 个点压到 maxPoints 以内，**保留波峰波谷**。
//
// 为什么不能用"每 k 个取一个"：那样一个孤立尖峰（采集偶发跳变）有 k-1 的概率
// 被整个丢掉，而用户恰恰要靠曲线看这种尖峰。min/max 包络保证每个桶里的最大值和
// 最小值一定进结果，形态逐像素保真；同时 yMin/yMax 与原始数据完全一致，
// 自适应 Y 轴量程不会因为抽稀而变。
inline QVector<QPointF> decimateMinMax(const QVector<QPointF> &pts, int maxPoints)
{
    const int n = pts.size();
    if (maxPoints < 4 || n <= maxPoints)
        return pts;

    const int buckets = qMax(2, maxPoints / 2); // 每桶最多产 2 个点（min + max）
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
            out.append(pts.at(iMin)); // 桶内是平的：一个点就够
            continue;
        }
        // 两个端点按时间先后排，折线才不会来回折
        if (iMin < iMax) {
            out.append(pts.at(iMin));
            out.append(pts.at(iMax));
        } else {
            out.append(pts.at(iMax));
            out.append(pts.at(iMin));
        }
    }

    // 末点必须保留：曲线要接到"最新"，否则右端会凭空缺一截
    if (!out.isEmpty() && out.last().x() != pts.last().x())
        out.append(pts.last());
    return out;
}

// 数值展示格式：量级越大留的小数越少（和右上角胶囊、CSV 的口径一致）
inline QString formatValue(double v)
{
    if (!qIsFinite(v))
        return QStringLiteral("--");
    const double a = qAbs(v);
    const int prec = a >= 1000.0 ? 0 : (a >= 100.0 ? 1 : (a >= 1.0 ? 2 : 3));
    return QString::number(v, 'f', prec);
}

// 悬停读数气泡：第一行是通道名（曲线色），第二行是「值 + 时间」。
// anchor 是鼠标位置（视口坐标），bounds 是视口大小（用来把气泡翻到不挡手的一侧）。
inline void paintHoverBubble(QPainter &p, const QPoint &anchor, const QSize &bounds,
                             const QString &title, const QColor &titleColor,
                             const QString &detail, const ChartTheme::Colors &colors)
{
    QFont titleFont(QStringLiteral("Microsoft YaHei UI"));
    titleFont.setPointSize(8);
    titleFont.setBold(true);
    QFont detailFont(QStringLiteral("Microsoft YaHei UI"));
    detailFont.setPointSize(8);

    const QFontMetrics titleMetrics(titleFont);
    const QFontMetrics detailMetrics(detailFont);

    const int padX = 9;
    const int padY = 6;
    const int w = qMax(titleMetrics.horizontalAdvance(title),
                       detailMetrics.horizontalAdvance(detail))
                  + padX * 2;
    const int h = titleMetrics.height() + detailMetrics.height() + padY * 2;

    QPoint topLeft = anchor + QPoint(14, 12);
    if (topLeft.x() + w > bounds.width() - 4)
        topLeft.setX(anchor.x() - 14 - w); // 右边放不下就翻到鼠标左侧
    if (topLeft.y() + h > bounds.height() - 4)
        topLeft.setY(anchor.y() - 12 - h); // 下面放不下就翻到上方
    topLeft.setX(qMax(4, topLeft.x()));
    topLeft.setY(qMax(4, topLeft.y()));

    const QRect box(topLeft, QSize(w, h));
    QColor bg = colors.panel;
    bg.setAlphaF(0.97);
    p.setPen(QPen(colors.border, 1.0));
    p.setBrush(bg);
    p.drawRoundedRect(box, 7.0, 7.0);

    p.setFont(titleFont);
    p.setPen(titleColor);
    p.drawText(QRect(box.left() + padX, box.top() + padY, w - padX * 2, titleMetrics.height()),
               Qt::AlignLeft | Qt::AlignVCenter, title);

    p.setFont(detailFont);
    p.setPen(colors.textMuted);
    p.drawText(QRect(box.left() + padX, box.top() + padY + titleMetrics.height(), w - padX * 2,
                     detailMetrics.height()),
               Qt::AlignLeft | Qt::AlignVCenter, detail);
}
} // namespace ChartUtils
