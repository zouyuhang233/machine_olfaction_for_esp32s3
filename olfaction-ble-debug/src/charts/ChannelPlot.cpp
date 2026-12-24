// 单通道曲线图：QSplineSeries + 两根 QValueAxis，包成 QChartView 当普通控件用。
// Y 轴有「自适应 / 大量程」两种模式，X 轴窗口从 1 秒起随数据增长且不丢历史点，
// 标记竖线用场景项而不是 series（原因见 ChannelPlot.h 里的 Marker 注释）。
#include "ChannelPlot.h"

#include "ChartUtils.h"

#include <QGraphicsLineItem>
#include <QGraphicsSimpleTextItem>
#include <QHideEvent>
#include <QLineF>
#include <QMouseEvent>
#include <QtCharts/QAreaSeries>
#include <QtCharts/QLineSeries>
#include <QtCharts/QSplineSeries>
#include <QtCharts/QXYSeries>
#include <QtCharts/QValueAxis>
#include <QFont>
#include <QLabel>
#include <QLinearGradient>
#include <QMargins>
#include <QPainter>
#include <QPen>
#include <QResizeEvent>
#include <algorithm>
#include <limits>

#include "ChartTheme.h"

namespace
{
// x 轴最少显示这么多秒。初始状态、清空曲线后都按它给量程：窗口从 1 秒起随数据增长，
// 初始刻度就只有 1、2 两个。
// 保留一个下限是必要的：没有它，头几个点会把窗口压成"零宽"、曲线缩成一条细线。
// 时间原点见 ChannelPlot::kTimeOriginSec —— 窗口实际是 [原点, 原点 + kMinWindowSec]。
constexpr double kMinWindowSec = 1.0;
} // namespace

// 组装图表：建 series、两根轴、右上角实时值胶囊；尺寸交给上层自适应布局控制
ChannelPlot::ChannelPlot(const QString &title, const QColor &color, QWidget *parent)
    : QChartView(parent)
    , m_color(color)
{
    m_chart = new QChart();
    m_chart->legend()->hide();
    m_chart->setTitle(title); // 内置标题（居中），颜色由 Theme 统一给
    m_chart->setMargins(QMargins(2, 4, 12, 8));
    m_chart->setBackgroundRoundness(0);
    m_chart->setBackgroundBrush(Qt::NoBrush);
    m_chart->setBackgroundPen(Qt::NoPen);

    setChart(m_chart);
    setRenderHint(QPainter::Antialiasing, true);
    setViewportUpdateMode(QGraphicsView::MinimalViewportUpdate);
    setOptimizationFlag(QGraphicsView::DontAdjustForAntialiasing, true);
    setMinimumSize(190, 110);
    // 尺寸完全交给 MonitorWidget 的曲线区自适应布局（按可用区域反推行列与格子大小）。
    // 不要再设 setMaximumWidth：自适应算出来的大图会被它截断，右边反而多出一块空白。

    // 直线和平滑两套 series 同时存在，切换只改可见性。
    // 直线严格按数据点连接；平滑使用 QSplineSeries，可能产生少量过冲。
    m_lineSeries = new QLineSeries();
    m_splineSeries = new QSplineSeries();
    m_lineArea = new QAreaSeries(m_lineSeries);
    m_splineArea = new QAreaSeries(m_splineSeries);
    m_chart->addSeries(m_lineArea);
    m_chart->addSeries(m_lineSeries);
    m_chart->addSeries(m_splineArea);
    m_chart->addSeries(m_splineSeries);
    m_series = m_lineSeries;
    m_area = m_lineArea;
    applySeriesStyle();

    m_axisX = new QValueAxis();
    m_axisX->setRange(kTimeOriginSec, kTimeOriginSec + kMinWindowSec);
    m_axisX->setLabelFormat(QStringLiteral("%.0fs"));
    m_axisX->setTickCount(ChartUtils::tickCountForSpan(kMinWindowSec)); // 初始只有 1、2 两个刻度
    m_axisX->setTitleText(QString()); // 单位省掉，横向更省空间

    m_axisY = new QValueAxis();
    m_axisY->setRange(0, 1);
    // 小数位由 applyYLabelFormat() 按量程跨度决定（大量程下 0~65535 用 "%.2f"
    // 会输出 65535.00 这种 8 字符标签，在窄图里吃掉半个纵轴）
    m_axisY->setLabelFormat(QStringLiteral("%.2f"));
    m_axisY->setTickCount(4);

    QFont tickFont(QStringLiteral("Microsoft YaHei UI"));
    tickFont.setPointSize(8);
    m_axisX->setLabelsFont(tickFont);
    m_axisY->setLabelsFont(tickFont);

    m_chart->addAxis(m_axisX, Qt::AlignBottom);
    m_chart->addAxis(m_axisY, Qt::AlignLeft);
    m_lineSeries->attachAxis(m_axisX);
    m_lineSeries->attachAxis(m_axisY);
    m_splineSeries->attachAxis(m_axisX);
    m_splineSeries->attachAxis(m_axisY);
    m_lineArea->attachAxis(m_axisX);
    m_lineArea->attachAxis(m_axisY);
    m_splineArea->attachAxis(m_axisX);
    m_splineArea->attachAxis(m_axisY);
    updateSeriesVisibility();
    applyChartStyle(); // 默认「渐变」档：网格密度 / 面积 / 线宽

    // 实时值覆盖层：挂在 viewport 上才画在场景之上
    m_valueLabel = new QLabel(QStringLiteral("--"), viewport());
    // 值标签只做显示，别把图表的鼠标事件吃掉
    m_valueLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_valueLabel->raise();

    // 悬停读数：要收没有按键的移动事件，view 和 viewport 都得开跟踪
    setMouseTracking(true);
    if (viewport())
        viewport()->setMouseTracking(true);

    applyTheme();
}

void ChannelPlot::appendPoint(double x, double y)
{
    if (!qIsFinite(y))
        return; // 坏值不落曲线：一旦进序列，rescale 的 min/max 会被带成 NaN

    // X 轴窗口有限时，m_raw 只保留“窗口 + 2% 余量”；更早的点在这里丢掉，
    // 以控制内存和抽稀扫描成本。CSV 由 CsvRecorder 独立写，不受影响。
    if (m_maxWindowSec > 0.0)
        pruneRawToWindow(x);

    // 送进 Qt Charts 的只是 m_raw 抽稀后的包络。
    // 为什么必须抽稀：实测 11 张图 / 25 万点，Qt Charts 重绘一次要 ~1.9 秒，
    // 窗口一拉就开始"卡的要死"。抽稀到"每像素 2 个点"后重绘降到几十毫秒，
    // 而画面（含尖峰）肉眼看不出差别。
    m_raw.append(QPointF(x, y));
    setValueText(true, y);

    const int limit = displayPointLimit();
    if (m_raw.size() <= limit) {
        // 还没到上限：直接追加，最省
        activeSeries()->append(x, y);
    } else {
        // 已超上限：**先追加，让曲线右端立刻长出来**，再按批重排。
        // 为什么不能每帧都整条 replace()：实测那样单帧要 ~28ms（11 通道合计），
        // 长跑时界面就是在等这个。改成"攒够 1/4 上限再重排一次"以后，
        // 重排从每帧一次降到每 ~125 帧一次，单帧成本掉到亚毫秒；
        // 代价是抽稀网格最多滞后 1/4 个上限的跨度 —— 肉眼看不出来。
        activeSeries()->append(x, y);
        const int batch = qMax(50, limit / 4);
        if (m_raw.size() - m_rawAtLastRebuild >= batch)
            rebuildDisplaySeries();
    }

    rescale();
}

// 整批设点：一次性换掉整条曲线，只重算一次量程（回放长文件的关键，
// 逐点 appendPoint 会因为每点一次的全量 points() 拷贝退化成 O(n²)）
void ChannelPlot::setPoints(const QVector<QPointF> &points)
{
    if (points.isEmpty()) {
        clearData();
        return;
    }

    // 坏值不落曲线：一旦进序列，rescale 的 min/max 会被带成 NaN（与 appendPoint 同口径）
    m_raw.clear();
    m_raw.reserve(points.size());
    for (const QPointF &p : points) {
        if (qIsFinite(p.x()) && qIsFinite(p.y()))
            m_raw.append(p);
    }
    if (m_raw.isEmpty()) {
        clearData();
        return;
    }

    setValueText(true, m_raw.last().y());
    rebuildDisplaySeries();
    rescale();
}

// 送进 Qt Charts 的点数上限：按当前绘图区宽度算，每像素 2 个点。
// 一个像素就那么宽，再多画也分辨不出来，纯属让 QPainter 白干。
int ChannelPlot::displayPointLimit() const
{

    const int w = viewport() ? viewport()->width() : width();
    return qBound(500, w * 2, 8000);
}

// 用 m_raw 重排一次"要画哪些点"，写进当前可见的那条 series。
// 另一条（直线/平滑里没在用的那条）直接清空 —— 切过去时 setSmooth() 会按需重建，
// 白白养两条几万点的线既费内存又费 append。
void ChannelPlot::rebuildDisplaySeries()
{
    if (m_raw.isEmpty())
        return;
    const int limit = displayPointLimit();
    m_lastLimit = limit;
    activeSeries()->replace(ChartUtils::decimateMinMax(m_raw, limit));
    inactiveSeries()->clear();
    m_rawAtLastRebuild = m_raw.size();
}

// 方案 B：窗口有限时丢弃窗口外的原始点，控制 m_raw 内存和抽稀扫描成本。
// 按“窗口 + 2% 余量”批量裁剪，避免每个采样点都 remove(0, n) 搬一次数组；
// 保留窗口左边界前的一个锚点，折线跨左边界时不会断。
// ⚠️ 只动图表自己的 m_raw，CSV 行在 CsvRecorder 里由 Poller 的 values 直接写，
// 不经过这里，所以 CSV/文件回放仍然是完整的。
void ChannelPlot::pruneRawToWindow(double xLast, bool force)
{
    if (m_maxWindowSec <= 0.0 || m_raw.size() < 2)
        return;

    const double keepFrom = xLast - m_maxWindowSec;
    const double margin = qMax(5.0, m_maxWindowSec * 0.02);
    if (!force && m_raw.first().x() >= keepFrom - margin)
        return;

    int drop = 0;
    while (drop < m_raw.size() && m_raw.at(drop).x() < keepFrom)
        ++drop;
    if (drop <= 1)
        return;

    --drop; // 留一个窗口左边界之前的锚点
    m_raw.remove(0, drop);
    m_rawAtLastRebuild = qMax(0, m_rawAtLastRebuild - drop);
    rebuildDisplaySeries();
}

QXYSeries *ChannelPlot::inactiveSeries() const
{
    return m_smooth ? static_cast<QXYSeries *>(m_lineSeries)
                    : static_cast<QXYSeries *>(m_splineSeries);
}

// 设定 x 轴左端的下界（回放页用 0，实时页不设）。已有数据时立刻按新下界重算
void ChannelPlot::setXAxisFloor(double floorSec)
{
    m_xFloorSec = floorSec;
    if (activeSeries()->count() > 0)
        rescale();
}

// 设定 X 轴最大显示窗口（秒）。<= 0 = 不限；已有数据时立刻按新窗口重算量程。
// 只改坐标轴范围，m_raw 里的全部历史点不受影响。
void ChannelPlot::setMaxWindowSec(double sec)
{
    const double next = sec > 0.0 ? sec : 0.0;
    if (m_maxWindowSec == next)
        return;
    m_maxWindowSec = next;
    // 切到有限窗口时立即按新窗口裁一次；切回不限窗口不会恢复已丢的点（方案 B 的约定）。
    if (m_maxWindowSec > 0.0 && !m_raw.isEmpty()) {
        const double xLast = m_raw.last().x();
        pruneRawToWindow(xLast, true);
        for (OverlaySeries &ov : m_overlays)
            pruneOverlayToWindow(ov, xLast, true);
    }
    if (activeSeries()->count() > 0)
        rescale();
}

// 加一条标记竖线：建好场景项后立刻按当前几何摆好
void ChannelPlot::addMarker(double x, const QString &label, const QColor &color)
{
    if (!qIsFinite(x) || !m_chart || !m_chart->scene())
        return;

    auto *item = new QGraphicsLineItem();
    item->setZValue(10); // 压在曲线之上
    item->setAcceptedMouseButtons(Qt::NoButton);
    m_chart->scene()->addItem(item);

    QGraphicsRectItem *bg = nullptr;
    QGraphicsSimpleTextItem *text = nullptr;
    if (!label.isEmpty()) {
        bg = new QGraphicsRectItem();
        bg->setZValue(11);
        bg->setAcceptedMouseButtons(Qt::NoButton);
        m_chart->scene()->addItem(bg);

        text = new QGraphicsSimpleTextItem(label);
        text->setZValue(12);
        text->setAcceptedMouseButtons(Qt::NoButton);
        QFont f;
        f.setPointSizeF(7.5);
        f.setBold(true);
        text->setFont(f);
        m_chart->scene()->addItem(text);
    }

    m_markers.append(Marker{x, color, item, bg, text});
    applyMarkerStyle();
    syncMarkers();
}

// 删除全部标记线的场景项并清空记录
void ChannelPlot::clearMarkers()
{
    for (const Marker &m : m_markers) {
        if (m_chart && m_chart->scene()) {
            m_chart->scene()->removeItem(m.item);
            if (m.bg)
                m_chart->scene()->removeItem(m.bg);
            if (m.text)
                m_chart->scene()->removeItem(m.text);
        }
        delete m.item;
        delete m.bg;
        delete m.text;
    }
    m_markers.clear();
}

// 标记线样式：支持自定义语义色，默认沿用 ChartTheme::current().mark；文字带微衬底提升可读性
void ChannelPlot::applyMarkerStyle()
{
    const ChartTheme::Colors tc = ChartTheme::current();
    QColor bgColor = tc.panel;
    bgColor.setAlpha(232);
    for (const Marker &m : m_markers) {
        const QColor color = m.color.isValid() ? m.color : tc.mark;
        QPen pen(color);
        pen.setWidthF(1.25);
        pen.setStyle(Qt::DashLine);
        m.item->setPen(pen);
        if (m.text)
            m.text->setBrush(QBrush(color));
        if (m.bg) {
            QColor border = color;
            border.setAlpha(90);
            m.bg->setBrush(QBrush(bgColor));
            m.bg->setPen(QPen(border, 0.8));
        }
    }
}

// 轴量程/绘图区尺寸每帧都可能变，标记线要按新几何重算两个端点。
// 滚出可视窗的标记**只隐藏、不删除**：X 轴最大窗口是可调的，用户把窗口调大后
// 之前滑出去的标记应该能重新出现；标记本身很轻，没必要为了省几个场景项把它删掉。
void ChannelPlot::syncMarkers()
{
    if (m_markers.isEmpty() || !m_chart)
        return;

    const double xMin = m_axisX->min();
    const double xMax = m_axisX->max();
    const double y0 = m_axisY->min();
    const double y1 = m_axisY->max();
    const QRectF area = m_chart->plotArea();

    // 记录已摆放文字的水平区间，两条标记太近时自动下错一行防重叠
    QVector<QRectF> placed;
    placed.reserve(m_markers.size());

    for (Marker &m : m_markers) {
        const bool visible = (m.x >= xMin && m.x <= xMax);
        m.item->setVisible(visible);
        if (m.bg)
            m.bg->setVisible(visible);
        if (m.text)
            m.text->setVisible(visible);
        if (!visible)
            continue;
        // 值坐标 -> 场景坐标。必须指定系列：只有它同时挂在 x/y 两根轴上
        const QPointF top = m_chart->mapToPosition(QPointF(m.x, y1), m_series);
        m.item->setLine(QLineF(m_chart->mapToPosition(QPointF(m.x, y0), m_series), top));
        if (m.text) {
            const QRectF br = m.text->boundingRect();
            const qreal padX = 3.5;
            const qreal padY = 1.0;
            const qreal boxW = br.width() + padX * 2.0;
            const qreal boxH = br.height() + padY * 2.0;

            qreal boxX = top.x() + 3.0;
            const qreal maxX = area.right() - boxW - 2.0;
            if (boxX > maxX)
                boxX = qMax(area.left() + 2.0, maxX);

            qreal boxY = area.top() + 3.0;
            for (int row = 0; row < 3; ++row) {
                const QRectF cand(boxX, boxY, boxW, boxH);
                bool overlap = false;
                for (const QRectF &p : placed) {
                    if (cand.intersects(p.adjusted(-2.0, -1.0, 2.0, 1.0))) {
                        overlap = true;
                        break;
                    }
                }
                if (!overlap)
                    break;
                boxY += boxH + 3.0;
            }
            const QRectF boxRect(boxX, boxY, boxW, boxH);
            placed.append(boxRect);
            if (m.bg)
                m.bg->setRect(boxRect);
            m.text->setPos(boxX + padX, boxY + padY);
        }
    }
}

// 清空曲线与标记线，X 轴回到最小窗口、Y 轴回到当前模式的应有位置
void ChannelPlot::clearData()
{
    clearMarkers();
    hideHover();
    m_lineSeries->clear();
    m_splineSeries->clear();
    m_raw.clear();
    m_lastLimit = 0;
    m_rawAtLastRebuild = 0;
    for (OverlaySeries &ov : m_overlays) {
        if (ov.line) ov.line->clear();
        if (ov.spline) ov.spline->clear();
        ov.raw.clear();
        ov.rawAtLastRebuild = 0;
    }
    m_axisX->setRange(kTimeOriginSec, kTimeOriginSec + kMinWindowSec);
    // 刻度数也要回到"小窗口"那一档，否则清空后范围缩回 1~2 秒、刻度数还留着
    // 采集时的 5 格，又会变成 1/1/2/2/2
    const int ticks = xTickCount(kMinWindowSec);
    if (m_axisX->tickCount() != ticks)
        m_axisX->setTickCount(ticks);
    // 大量程模式下清空后仍钉在满量程上，别退回 0~1（否则每清一次 Y 轴就"跳"一下）
    resetYRange();
    setValueText(false, 0.0);

    // ⚠️ 必须显式刷新一次。
    // 实测（2026-09-29）：`m_series->clear()` + 紧接着改轴范围之后，Qt Charts
    // **只会重绘坐标轴那块，series 的图形项留在 scene 里不刷新** ——
    // 现象就是"点了清空曲线，数据已经清了（series->count() 确实是 0），
    // 但画面上旧曲线还在"，暂停采集时尤其明显（没有新数据帮忙触发重绘）。
    // 逐个 update 到 scene 再刷视口，才把这块脏区域标出来。
    m_chart->update();
    if (m_chart->scene())
        m_chart->scene()->update();
    viewport()->update();
}

// 主题变化：坐标轴与背景交给 Theme，再重刷曲线、标记线、值标签三处用色
void ChannelPlot::applyTheme()
{
    ChartTheme::applyToChart(m_chart, m_axisX, m_axisY);
    applySeriesStyle();
    applyMarkerStyle();
    applyValueStyle();
}

// 尺寸变化：值标签重新贴到右上角，标记线端点按新几何重算
void ChannelPlot::resizeEvent(QResizeEvent *event)
{
    QChartView::resizeEvent(event);
    placeValueLabel();
    syncMarkers(); // 绘图区大小变了，标记线端点要按新几何重算
    // 高度变了，Y 网格条数要按新高度重算（小图不至于把刻度标签挤在一起）
    applyChartStyle();

    // 图变宽了就能多画一些点。上限变化超过 25% 才重排一次 ——
    // 否则拖窗口边缘时会一路重算，反而卡。
    const int limit = displayPointLimit();
    if (m_raw.size() > limit && m_lastLimit > 0
        && (limit > m_lastLimit * 5 / 4 || limit < m_lastLimit * 4 / 5)) {
        rebuildDisplaySeries();
        for (OverlaySeries &ov : m_overlays)
            rebuildOverlaySeries(ov);
        update();
    }
}

// 曲线笔样式：通道色、宽度随图表风格、圆头圆角连接
void ChannelPlot::applySeriesStyle()
{
    if (!m_lineSeries || !m_splineSeries)
        return;
    const double width = m_style == ChartStyle::Minimal   ? 1.8
                         : m_style == ChartStyle::Dense   ? 1.5
                                                          : 2.1;
    QPen pen(m_color);
    pen.setWidthF(width);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    m_lineSeries->setPen(pen);
    m_splineSeries->setPen(pen);

    for (const OverlaySeries &ov : m_overlays) {
        QPen ovPen(ov.color);
        ovPen.setWidthF(qMax(1.6, width - 0.15));
        ovPen.setCapStyle(Qt::RoundCap);
        ovPen.setJoinStyle(Qt::RoundJoin);
        if (ov.line) ov.line->setPen(ovPen);
        if (ov.spline) ov.spline->setPen(ovPen);
    }
}

QXYSeries *ChannelPlot::activeSeries() const
{
    return m_smooth ? static_cast<QXYSeries *>(m_splineSeries)
                    : static_cast<QXYSeries *>(m_lineSeries);
}

QAreaSeries *ChannelPlot::activeArea() const
{
    return m_smooth ? m_splineArea : m_lineArea;
}

void ChannelPlot::updateSeriesVisibility()
{
    const bool smooth = m_smooth;
    const bool wantArea = (m_style == ChartStyle::Gradient) && m_overlays.isEmpty();
    m_lineSeries->setVisible(!smooth);
    m_splineSeries->setVisible(smooth);
    m_lineArea->setVisible(!smooth && wantArea);
    m_splineArea->setVisible(smooth && wantArea);
    m_series = activeSeries();
    m_area = activeArea();
    for (const OverlaySeries &ov : m_overlays) {
        if (ov.line) ov.line->setVisible(!smooth);
        if (ov.spline) ov.spline->setVisible(smooth);
    }
}

void ChannelPlot::setSmooth(bool smooth)
{
    if (m_smooth == smooth)
        return;
    m_smooth = smooth;
    updateSeriesVisibility();
    applySeriesStyle();
    applyChartStyle();
    // 刚切过来的那条是空的（抽稀只喂当前可见的那条）→ 按当前宽度重建一次
    if (activeSeries()->count() == 0 && !m_raw.isEmpty())
        rebuildDisplaySeries();
    for (OverlaySeries &ov : m_overlays) {
        if (!ov.raw.isEmpty() && activeOverlaySeries(ov)->count() == 0)
            rebuildOverlaySeries(ov);
    }
    if (activeSeries()->count() == 0)
        resetYRange();
    else
        rescale();
    update();
}

// 切换图表风格：网格密度、面积填充、曲线粗细三处一起换，立即生效
void ChannelPlot::setChartStyle(ChartStyle style)
{
    if (m_style == style)
        return;
    m_style = style;
    applyChartStyle();
    applySeriesStyle();
    // x 轴刻度数也跟风格走（密集多两格），有数据就按新档位重算一次
    if (m_series && m_series->count() > 0)
        rescale();
    else
        m_axisX->setTickCount(xTickCount(kMinWindowSec));
}

// 把当前风格刷到图上。颜色仍然归 applyTheme 管，这里只管"怎么用"。
void ChannelPlot::applyChartStyle()
{
    if (!m_chart)
        return;

    // ---- Y 轴网格线数量：极简 4 / 渐变 5 / 密集 7 ----
    // 比原来各多一两条：浅色主题下白底面积太大，网格太稀会显得"空得刺眼"。
    // 上限按图表高度兜一下：小图只有一百多像素高，格子太密标签会挤在一起。
    int yTicks = m_style == ChartStyle::Minimal   ? 4
                 : m_style == ChartStyle::Dense   ? 7
                                                  : 5;
    const int plotHeight = m_chart->plotArea().height();
    if (plotHeight > 0)
        yTicks = qMin(yTicks, qMax(3, int(plotHeight / 22)));
    if (m_axisY && m_axisY->tickCount() != yTicks)
        m_axisY->setTickCount(yTicks);

    // ---- 竖向网格线：「密集」「渐变」两档开，极简保持干净 ----
    if (m_axisX)
        m_axisX->setGridLineVisible(m_style != ChartStyle::Minimal);

    // ---- 曲线下方的渐变面积：只有「渐变」档且无叠加曲线时显示，避免多曲线叠色发糊 ----
    if (!m_lineArea || !m_splineArea)
        return;
    const bool wantArea = (m_style == ChartStyle::Gradient) && m_overlays.isEmpty();
    if (!wantArea) {
        m_lineArea->setVisible(false);
        m_splineArea->setVisible(false);
        return;
    }

    const bool dark = ChartTheme::isDark();
    QLinearGradient grad(0.0, 0.0, 0.0, 1.0);
    grad.setCoordinateMode(QGradient::ObjectBoundingMode);
    QColor top = m_color;
    top.setAlphaF(dark ? 0.30 : 0.24);
    QColor mid = m_color;
    mid.setAlphaF(dark ? 0.10 : 0.07);
    QColor bottom = m_color;
    bottom.setAlphaF(0.0);
    grad.setColorAt(0.0, top);
    grad.setColorAt(0.58, mid);
    grad.setColorAt(1.0, bottom);

    QColor glow = m_color;
    glow.setAlpha(dark ? 68 : 48);
    QPen glowPen(glow);
    glowPen.setWidthF(5.2);
    glowPen.setCapStyle(Qt::RoundCap);
    glowPen.setJoinStyle(Qt::RoundJoin);

    for (QAreaSeries *area : {m_lineArea, m_splineArea}) {
        area->setBrush(QBrush(grad));
        area->setPen(glowPen);
    }

    m_lineArea->setVisible(!m_smooth);
    m_splineArea->setVisible(m_smooth);
    m_area = activeArea();
}

// x 轴刻度数：基础档位（按每秒一格）再按风格加减
int ChannelPlot::xTickCount(double span) const
{
    const int base = ChartUtils::tickCountForSpan(span);
    if (m_style == ChartStyle::Dense)
        return qMin(9, base + 2); // 密集：多两格，方便对齐时间
    if (m_style == ChartStyle::Minimal)
        return qMax(2, base - 1); // 极简：少一格，画面更空
    return base;
}

// 右上角实时值标签的字体与配色
void ChannelPlot::applyValueStyle()
{
    if (!m_valueLabel)
        return;
    QFont valueFont(QStringLiteral("Microsoft YaHei UI"));
    valueFont.setPointSize(10);
    valueFont.setBold(true);
    m_valueLabel->setFont(valueFont);
    // 曲线同色实心胶囊 + 白字：深浅色主题下对比度都够，且一眼能对上哪条线
    m_valueLabel->setStyleSheet(
        QStringLiteral("QLabel { color:#FFFFFF; background:%1; border-radius:7px;"
                       " padding:1px 8px; }")
            .arg(m_color.name()));
    placeValueLabel();
}

// 更新实时值文本：无效值显示 "--"
void ChannelPlot::setValueText(bool valid, double y)
{
    if (!m_valueLabel)
        return;
    m_valueLabel->setText(valid ? ChartUtils::formatValue(y) : QStringLiteral("--"));
    placeValueLabel();
}

// 右上角数值胶囊的显隐（回放页关掉它，见头文件说明）
void ChannelPlot::setValueLabelVisible(bool visible)
{
    m_valueVisible = visible;
    if (m_valueLabel)
        m_valueLabel->setVisible(visible);
}

// 值标签贴视口右上角：必须先 adjustSize 拿到实际宽度，否则位置会偏
void ChannelPlot::placeValueLabel()
{
    if (!m_valueLabel)
        return;
    if (!m_valueVisible)
        return; // 隐藏着就别白算位置了
    m_valueLabel->adjustSize();
    m_valueLabel->move(std::max(0, viewport()->width() - m_valueLabel->width() - 8), 4);
}

// 切换 Y 轴模式（立即生效）
void ChannelPlot::setYAxisMode(YAxisMode mode)
{
    if (m_yAxisMode == mode)
        return;
    m_yAxisMode = mode;
    // 有数据就按新模式重算；还没数据（rescale 会直接返回）也得把轴摆对，
    // 否则未采集时点这个按钮，界面上看不出任何变化
    if (activeSeries()->count() == 0)
        resetYRange();
    else
        rescale();
}

// 记录大量程模式要用的固定 Y 范围；只有当前恰好是大量程模式才立刻应用
void ChannelPlot::setFullScaleRange(double yMin, double yMax)
{
    if (yMax <= yMin)
        return; // 上层给反了/给空了就当没调，别把轴搞坏
    m_fullScaleMin = yMin;
    m_fullScaleMax = yMax;
    if (m_yAxisMode != YAxisMode::FullScale)
        return;
    if (activeSeries()->count() == 0)
        resetYRange();
    else
        rescale();
}

// 没有数据点时，把 Y 轴摆到当前模式的应有位置（自适应 0~1 / 大量程满量程）
void ChannelPlot::resetYRange()
{
    if (m_yAxisMode == YAxisMode::FullScale) {
        m_yMin = m_fullScaleMin;
        m_yMax = m_fullScaleMax;
    } else if (m_forceIntegerY) {
        // 强制整数刻度时 0~1 会被四舍五入成 1/1/1/0/0，这里给一个足够宽的空量程
        m_yMin = 0.0;
        m_yMax = 1000.0;
    } else {
        m_yMin = 0.0;
        m_yMax = 1.0;
    }
    m_axisY->setRange(m_yMin, m_yMax);
    applyYLabelFormat();
}

void ChannelPlot::setForceIntegerY(bool forceInt)
{
    m_forceIntegerY = forceInt;
    applyYLabelFormat();
    // 构造时先按默认（非整数）量程摆好轴，这里切到整数刻度后如果还没有数据，
    // 立刻重摆一次空量程，否则 0~1 会被 %.0f 显示成 1/1/1/0/0
    if (activeSeries()->count() == 0)
        resetYRange();
}

void ChannelPlot::setHoverMeta(const QString &name, const QString &unit)
{
    m_hoverName = name;
    m_hoverUnit = unit;
}

void ChannelPlot::setPrimaryColor(const QColor &color)
{
    if (!color.isValid() || m_color == color)
        return;
    m_color = color;
    applySeriesStyle();
    applyChartStyle();
    applyValueStyle();
    viewport()->update();
}

QXYSeries *ChannelPlot::activeOverlaySeries(const OverlaySeries &ov) const
{
    return m_smooth ? static_cast<QXYSeries *>(ov.spline)
                    : static_cast<QXYSeries *>(ov.line);
}

QXYSeries *ChannelPlot::inactiveOverlaySeries(const OverlaySeries &ov) const
{
    return m_smooth ? static_cast<QXYSeries *>(ov.line)
                    : static_cast<QXYSeries *>(ov.spline);
}

void ChannelPlot::rebuildOverlaySeries(OverlaySeries &ov)
{
    if (ov.raw.isEmpty()) {
        if (ov.line) ov.line->clear();
        if (ov.spline) ov.spline->clear();
        return;
    }
    const int limit = displayPointLimit();
    activeOverlaySeries(ov)->replace(ChartUtils::decimateMinMax(ov.raw, limit));
    inactiveOverlaySeries(ov)->clear();
    ov.rawAtLastRebuild = ov.raw.size();
}

void ChannelPlot::pruneOverlayToWindow(OverlaySeries &ov, double xLast, bool force)
{
    if (m_maxWindowSec <= 0.0 || ov.raw.size() < 2)
        return;
    const double keepFrom = xLast - m_maxWindowSec;
    const double margin = qMax(5.0, m_maxWindowSec * 0.02);
    if (!force && ov.raw.first().x() >= keepFrom - margin)
        return;
    int drop = 0;
    while (drop < ov.raw.size() && ov.raw.at(drop).x() < keepFrom)
        ++drop;
    if (drop <= 1)
        return;
    --drop;
    ov.raw.remove(0, drop);
    ov.rawAtLastRebuild = qMax(0, ov.rawAtLastRebuild - drop);
    rebuildOverlaySeries(ov);
}

void ChannelPlot::clearOverlays()
{
    if (m_overlays.isEmpty() && m_primaryLabel.isEmpty())
        return;
    for (OverlaySeries &ov : m_overlays) {
        if (m_chart) {
            if (ov.line) m_chart->removeSeries(ov.line);
            if (ov.spline) m_chart->removeSeries(ov.spline);
        }
        delete ov.line;
        delete ov.spline;
    }
    m_overlays.clear();
    m_primaryLabel.clear();
    updateSeriesVisibility();
    applyChartStyle();
    if (!m_raw.isEmpty())
        rescale();
    viewport()->update();
}

void ChannelPlot::setOverlayConfig(const QVector<QPair<QString, QColor>> &defs, const QString &primaryLabel)
{
    clearOverlays();
    m_primaryLabel = primaryLabel;
    for (const auto &def : defs) {
        OverlaySeries ov;
        ov.label = def.first;
        ov.color = def.second;
        ov.line = new QLineSeries();
        ov.spline = new QSplineSeries();
        m_chart->addSeries(ov.line);
        m_chart->addSeries(ov.spline);
        ov.line->attachAxis(m_axisX);
        ov.line->attachAxis(m_axisY);
        ov.spline->attachAxis(m_axisX);
        ov.spline->attachAxis(m_axisY);
        m_overlays.append(ov);
    }
    updateSeriesVisibility();
    applySeriesStyle();
    applyChartStyle();
}

void ChannelPlot::setOverlayPoints(int index, const QVector<QPointF> &points)
{
    if (index < 0 || index >= m_overlays.size())
        return;
    OverlaySeries &ov = m_overlays[index];
    ov.raw.clear();
    ov.raw.reserve(points.size());
    for (const QPointF &pt : points) {
        if (qIsFinite(pt.x()) && qIsFinite(pt.y()))
            ov.raw.append(pt);
    }
    rebuildOverlaySeries(ov);
    rescale();
}

void ChannelPlot::appendOverlayPoint(int index, double x, double y)
{
    if (index < 0 || index >= m_overlays.size() || !qIsFinite(y))
        return;
    OverlaySeries &ov = m_overlays[index];
    if (m_maxWindowSec > 0.0)
        pruneOverlayToWindow(ov, x);
    ov.raw.append(QPointF(x, y));
    const int limit = displayPointLimit();
    activeOverlaySeries(ov)->append(x, y);
    if (ov.raw.size() > limit) {
        const int batch = qMax(50, limit / 4);
        if (ov.raw.size() - ov.rawAtLastRebuild >= batch)
            rebuildOverlaySeries(ov);
    }
    rescale();
}

// 按 Y 量程跨度选小数位。原来的固定 "%.2f" 在大量程下会输出 65535.00 这种长标签，
// 小图（190px 宽）里纵轴标签一长，绘图区就被挤掉一大块。这里只在量程很大时收窄。
void ChannelPlot::applyYLabelFormat()
{
    if (m_forceIntegerY) {
        if (m_axisY->labelFormat() != QStringLiteral("%.0f"))
            m_axisY->setLabelFormat(QStringLiteral("%.0f"));
        return;
    }
    const double span = qAbs(m_axisY->max() - m_axisY->min());
    QString fmt;
    if (span >= 1000.0)
        fmt = QStringLiteral("%.0f");
    else if (span >= 100.0)
        fmt = QStringLiteral("%.1f");
    else
        fmt = QStringLiteral("%.2f"); // 小量程沿用原样，不改既有观感
    if (m_axisY->labelFormat() != fmt)
        m_axisY->setLabelFormat(fmt);
}

// 按当前模式重算 X/Y 量程并同步标记线。热路径：零堆拷贝直接扫描 m_raw，且仅在范围实际变化时更新坐标轴。
void ChannelPlot::rescale()
{
    if (m_raw.isEmpty())
        return;

    const double xFirst = m_raw.first().x();
    const double xLast = m_raw.last().x();
    const double span = qMax(0.0, xLast - xFirst);
    const double win = m_maxWindowSec > 0.0 ? qMax(m_maxWindowSec, kMinWindowSec) : 0.0;

    double xLo = 0.0;
    double xHi = 0.0;
    if (span < kMinWindowSec) {
        const double pad = kMinWindowSec * 0.02;
        xLo = xFirst - pad;
        xHi = xFirst + kMinWindowSec + pad;
    } else if (win > 0.0 && span > win) {
        const double pad = win * 0.02;
        xHi = xLast + pad;
        xLo = xHi - win;
    } else {
        const double pad = span * 0.02;
        xLo = xFirst - pad;
        xHi = xLast + pad;
    }
    xLo = std::max(m_xFloorSec, xLo);

    if (m_yAxisMode == YAxisMode::FullScale) {
        m_yMin = m_fullScaleMin;
        m_yMax = m_fullScaleMax;
    } else {
        double yMin = std::numeric_limits<double>::max();
        double yMax = std::numeric_limits<double>::lowest();
        // 只扫描当前可视 X 窗内的原始点（m_raw 按 x 单调递增，用二分定位起点）
        auto it = std::lower_bound(m_raw.cbegin(), m_raw.cend(), xLo,
                                   [](const QPointF &p, double v) { return p.x() < v; });
        if (it != m_raw.cbegin())
            --it;
        for (; it != m_raw.cend(); ++it) {
            const double y = it->y();
            if (!qIsFinite(y))
                continue;
            if (y < yMin) yMin = y;
            if (y > yMax) yMax = y;
        }
        // 叠加多曲线（如多温阶模式）同步纳入 Y 轴量程，避免顶部/底部曲线出界
        for (const OverlaySeries &ov : m_overlays) {
            if (ov.raw.isEmpty())
                continue;
            auto oit = std::lower_bound(ov.raw.cbegin(), ov.raw.cend(), xLo,
                                        [](const QPointF &p, double v) { return p.x() < v; });
            if (oit != ov.raw.cbegin())
                --oit;
            for (; oit != ov.raw.cend(); ++oit) {
                const double y = oit->y();
                if (!qIsFinite(y))
                    continue;
                if (y < yMin) yMin = y;
                if (y > yMax) yMax = y;
            }
        }
        if (yMin > yMax)
            return;

        if (qFuzzyCompare(yMin, yMax)) {
            yMin -= 1.0;
            yMax += 1.0;
        } else {
            const double margin = (yMax - yMin) * 0.16;
            yMin -= margin;
            yMax += margin;
        }

        if (m_forceIntegerY) {
            yMin = std::floor(yMin);
            yMax = std::ceil(yMax);
            const double needSpan = qMax(4, m_axisY->tickCount()) - 1.0;
            if (yMax - yMin < needSpan) {
                const double mid = (yMin + yMax) * 0.5;
                yMin = std::floor(mid - needSpan * 0.5);
                yMax = yMin + needSpan;
                if (yMin < 0.0) {
                    yMin = 0.0;
                    yMax = needSpan;
                }
            }
        } else {
            const double ticks = qMax(3.0, double(m_axisY->tickCount()));
            const double minSpan = 0.01 * (ticks - 1.0) * 1.5;
            if (yMax - yMin < minSpan) {
                const double mid = (yMin + yMax) * 0.5;
                yMin = mid - minSpan * 0.5;
                yMax = mid + minSpan * 0.5;
            }
        }

        m_yMin = yMin;
        m_yMax = yMax;
    }

    if (qAbs(m_axisY->min() - m_yMin) > 1e-9 || qAbs(m_axisY->max() - m_yMax) > 1e-9)
        m_axisY->setRange(m_yMin, m_yMax);
    applyYLabelFormat();

    if (qAbs(m_axisX->min() - xLo) > 1e-9 || qAbs(m_axisX->max() - xHi) > 1e-9)
        m_axisX->setRange(xLo, xHi);

    const int ticks = xTickCount(xHi - xLo);
    if (m_axisX->tickCount() != ticks)
        m_axisX->setTickCount(ticks);

    syncMarkers();
}

// ---- 专业十字准星悬停读数 ----

void ChannelPlot::hideHover()
{
    if (!m_hoverVisible)
        return;
    m_hoverVisible = false;
    viewport()->update();
}

void ChannelPlot::leaveEvent(QEvent *event)
{
    hideHover();
    QChartView::leaveEvent(event);
}

void ChannelPlot::hideEvent(QHideEvent *event)
{
    hideHover();
    QChartView::hideEvent(event);
}

// 光标进入绘图区任意位置即自动磁吸到最近真实采样点，呈现专业示波器级十字准星体验
void ChannelPlot::mouseMoveEvent(QMouseEvent *event)
{
    QChartView::mouseMoveEvent(event);

    if (!m_chart || !m_series || m_raw.isEmpty()) {
        hideHover();
        return;
    }

    const QPointF cursor = event->position();
    const QPointF scenePos = mapToScene(cursor.toPoint());
    if (!m_chart->plotArea().contains(scenePos)) {
        hideHover();
        return;
    }

    const double xValue = m_chart->mapToValue(scenePos, m_series).x();

    auto it = std::lower_bound(m_raw.cbegin(), m_raw.cend(), xValue,
                               [](const QPointF &p, double v) { return p.x() < v; });
    int idx = int(it - m_raw.cbegin());
    if (idx >= m_raw.size())
        idx = m_raw.size() - 1;

    int nearest = idx;
    if (idx > 0 && qAbs(m_raw.at(idx - 1).x() - xValue) <= qAbs(m_raw.at(idx).x() - xValue))
        nearest = idx - 1;

    m_hoverPoint = m_raw.at(nearest);
    m_hoverPixel = cursor.toPoint();
    m_hoverVisible = true;
    viewport()->update();
}

// 场景画完后叠加：1) 最新采样点发光圆环；2) 悬停垂直/水平十字准星 + 毛玻璃读数卡
void ChannelPlot::paintEvent(QPaintEvent *event)
{
    QChartView::paintEvent(event);

    if (!m_chart || !m_series || !viewport() || m_raw.isEmpty())
        return;

    const ChartTheme::Colors c = ChartTheme::current();
    const QRectF plotRect = m_chart->plotArea();
    if (plotRect.width() <= 4.0 || plotRect.height() <= 4.0)
        return;

    QPainter p(viewport());
    p.setRenderHint(QPainter::Antialiasing, true);

    // 1) 最新采样点实时发光节点（主曲线 + 多温阶叠加曲线）
    const auto drawLiveDot = [&](const QPointF &valPt, const QColor &col) {
        const QPointF lastScene = m_chart->mapToPosition(valPt, m_series);
        if (!plotRect.adjusted(-2, -2, 2, 2).contains(lastScene))
            return;
        const QPointF lastPt = mapFromScene(lastScene);
        QColor halo = col;
        halo.setAlpha(ChartTheme::isDark() ? 68 : 48);
        p.setPen(Qt::NoPen);
        p.setBrush(halo);
        p.drawEllipse(lastPt, 5.8, 5.8);

        p.setPen(QPen(c.panel, 1.6));
        p.setBrush(col);
        p.drawEllipse(lastPt, 3.2, 3.2);
    };
    for (const OverlaySeries &ov : m_overlays) {
        if (!ov.raw.isEmpty())
            drawLiveDot(ov.raw.last(), ov.color);
    }
    drawLiveDot(m_raw.last(), m_color);

    if (!m_hoverVisible)
        return;

    // 2) 专业十字准星 + 发光吸附节点 + 毛玻璃悬浮读数卡
    const QPointF dotScene = m_chart->mapToPosition(m_hoverPoint, m_series);
    const QPointF dot = mapFromScene(dotScene);
    const QPointF areaTopLeft = mapFromScene(plotRect.topLeft());
    const QPointF areaBottomRight = mapFromScene(plotRect.bottomRight());

    QColor crossColor = m_color;
    crossColor.setAlpha(ChartTheme::isDark() ? 135 : 115);
    QPen vPen(crossColor, 1.0, Qt::DashLine);
    p.setPen(vPen);
    p.drawLine(QPointF(dot.x(), areaTopLeft.y()), QPointF(dot.x(), areaBottomRight.y()));

    QColor hColor = c.textMuted;
    hColor.setAlpha(ChartTheme::isDark() ? 70 : 60);
    p.setPen(QPen(hColor, 1.0, Qt::DotLine));
    p.drawLine(QPointF(areaTopLeft.x(), dot.y()), QPointF(areaBottomRight.x(), dot.y()));

    // 双环发光定位点
    QColor ring = m_color;
    ring.setAlpha(ChartTheme::isDark() ? 88 : 64);
    p.setPen(Qt::NoPen);
    p.setBrush(ring);
    p.drawEllipse(dot, 8.0, 8.0);

    p.setPen(QPen(c.panel, 2.2));
    p.setBrush(m_color);
    p.drawEllipse(dot, 4.4, 4.4);

    if (!m_overlays.isEmpty()) {
        // 多温阶叠加模式：同时间点标出各温阶定位点并拼接紧凑读数
        QStringList segs;
        if (!m_primaryLabel.isEmpty()) {
            segs << QStringLiteral("%1 %2%3")
                        .arg(m_primaryLabel, QString::number(m_hoverPoint.y(), 'f', 1), m_hoverUnit);
        }
        for (const OverlaySeries &ov : m_overlays) {
            if (ov.raw.isEmpty())
                continue;
            auto it = std::lower_bound(ov.raw.cbegin(), ov.raw.cend(), m_hoverPoint.x(),
                                       [](const QPointF &pt, double v) { return pt.x() < v; });
            int idx = int(it - ov.raw.cbegin());
            if (idx >= ov.raw.size()) idx = ov.raw.size() - 1;
            if (idx > 0 && qAbs(ov.raw.at(idx - 1).x() - m_hoverPoint.x()) <= qAbs(ov.raw.at(idx).x() - m_hoverPoint.x()))
                --idx;
            const QPointF ovPt = ov.raw.at(idx);
            const QPointF ovDot = mapFromScene(m_chart->mapToPosition(ovPt, m_series));
            p.setPen(QPen(c.panel, 1.8));
            p.setBrush(ov.color);
            p.drawEllipse(ovDot, 3.8, 3.8);
            segs << QStringLiteral("%1 %2%3")
                        .arg(ov.label, QString::number(ovPt.y(), 'f', 1), m_hoverUnit);
        }
        const QString title = !m_hoverName.isEmpty() ? m_hoverName : QStringLiteral("温度调制多温阶");
        ChartUtils::paintHoverBubble(p, dot.toPoint(), viewport()->size(),
                                     QStringLiteral("%1  ·  t=%2 s")
                                         .arg(title, QString::number(m_hoverPoint.x(), 'f', 1)),
                                     m_color,
                                     segs.join(QStringLiteral("   ")),
                                     c);
        return;
    }

    const QString title = !m_hoverName.isEmpty() ? m_hoverName : m_chart->title();
    const QString valueStr = m_hoverUnit.isEmpty()
        ? ChartUtils::formatValue(m_hoverPoint.y())
        : QStringLiteral("%1 %2").arg(ChartUtils::formatValue(m_hoverPoint.y()), m_hoverUnit);

    ChartUtils::paintHoverBubble(p, dot.toPoint(), viewport()->size(),
                                 title, m_color,
                                 QStringLiteral("%1   ·   t=%2 s")
                                     .arg(valueStr, QString::number(m_hoverPoint.x(), 'f', 1)),
                                 c);
}
