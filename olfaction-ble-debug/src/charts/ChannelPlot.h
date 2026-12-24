#pragma once

// 单通道小图表：一个通道一张图，网格排列时用

#include <QtCharts/QChartView>
#include <QPoint>
#include <QPointF>
#include <QVector>
#include <limits>

#include "ChartStyle.h"

class QLabel;
class QGraphicsLineItem;
class QGraphicsRectItem;
class QGraphicsSimpleTextItem;
class QLineSeries;
class QSplineSeries;
class QXYSeries;
class QAreaSeries;
class QValueAxis;

class ChannelPlot : public QChartView
{
    Q_OBJECT
public:
    // x 轴的时间原点是 1 秒：第 1 个采样点落在 t=1s（不是 0s）。
    // 这样初始量程 1~61 的 5 个刻度天然是 1/16/31/46/61，读起来就是"第几秒"，
    // 也不会出现 0 秒这种"还没开始就有数据"的刻度。
    // ⚠️ MonitorWidget 换算采样点 x 时用的是同一个常量，两边必须一致，否则标记线会错位。
    static constexpr double kTimeOriginSec = 1.0;

    // Y 轴模式：
    //   Auto      —— 按窗口内数据的 min/max 缩放（默认，看细节）
    //   FullScale —— 钉在"通道数据类型的满量程"上（看整体、各通道之间可比）
    enum class YAxisMode
    {
        Auto = 0,
        FullScale = 1
    };

    explicit ChannelPlot(const QString &title, const QColor &color, QWidget *parent = nullptr);

    // 切换 Y 轴模式，立即生效（FullScale 还要先有 setFullScaleRange 给的范围）。无返回值。
    void setYAxisMode(YAxisMode mode);
    // 当前 Y 轴模式。
    YAxisMode yAxisMode() const { return m_yAxisMode; }
    // 设定"大量程"模式下用的固定 Y 范围。由上层按通道数据类型算好传进来
    // （本类不认识 DataType，避免为了一对数字把 ChannelModel 拖进来）。无返回值。
    void setFullScaleRange(double yMin, double yMax);

    void appendPoint(double x, double y);

    // x 轴左端不允许低于 floorSec。默认不限制（-inf），实时页保持原样；
    // 「文件回放」把它设成 0 —— 文件的时间列本来就是从 0 秒开始的，
    // 而 2% 的留边会把左端推到 -16 这种负数刻度上，看着像"时间能是负的"。
    // 无返回值。
    void setXAxisFloor(double floorSec);

    // X 轴最大显示窗口（秒）：> 0 时只显示最近这么多秒，曲线像"滚动窗口"一样左移；
    // <= 0 表示不限（保留原来的"从第一帧一直拉长"行为）。
    // 只影响坐标轴显示范围，m_raw 里的历史点一个不丢。
    // 立即生效；无返回值。
    void setMaxWindowSec(double sec);
    // 当前 X 轴最大窗口（秒），<= 0 表示不限。
    double maxWindowSec() const { return m_maxWindowSec; }

    // 一次性灌入整条曲线（「文件回放」把录好的文件铺开时用）。
    // 为什么需要它：appendPoint() 每加一个点都会走 rescale()，而 rescale 里
    // `m_series->points()` 是**全量拷贝** —— 逐点灌 n 个点就是 O(n²)，
    // 几千行的记录文件会卡到没法用。这里整批塞进去，最后只重算一次量程。
    // 非有限值照旧丢掉（与 appendPoint 同一口径）。无返回值。
    void setPoints(const QVector<QPointF> &points);

    // 标记线（x = 自采集起点的秒数）：手动打点或阶段切换用，画一条贯穿绘图区的竖虚线；
    // label 非空时在竖线顶部显示一段带微衬底的小字（如「基线」「暴露」「恢复」）。
    // color 无效时沿用 ChartTheme::current().mark。
    void addMarker(double x, const QString &label = QString(), const QColor &color = QColor());
    void clearMarkers();

    void clearData();
    void applyTheme();

    // 线条模式：false = 直线（严格按数据点连接），true = 平滑（QSplineSeries，可能有过冲）。
    void setSmooth(bool smooth);
    bool smooth() const { return m_smooth; }

    // 图表风格（极简 / 渐变 / 密集）：改的是网格密度、面积填充与曲线粗细，
    // 颜色仍然由「外观主题」决定。立即生效，无返回值。
    void setChartStyle(ChartStyle style);
    // 当前图表风格。
    ChartStyle chartStyle() const { return m_style; }

    // 右上角那个数值胶囊的显隐。默认显示（实时页要用，一眼看到当前值）；
    // 「文件回放」页把它关掉 —— 回放看的是整条曲线，右上角挂着"最后一个点的值"
    // 既没意义、导出图片时又碍事。
    void setValueLabelVisible(bool visible);

    // 强制 Y 轴刻度按整数显示（例如 CO2 ppm）。
    void setForceIntegerY(bool forceInt);

    // 悬停读数卡展示的通道名与单位（即使图表内置 title 为空也能完整显示）
    void setHoverMeta(const QString &name, const QString &unit);
    // 动态切换主曲线主题色（如在多温阶气体卡片中切换 200°C / 260°C / 320°C / 380°C）
    void setPrimaryColor(const QColor &color);

    // 多温阶叠加曲线接口（用于多步温度调制同屏多曲线展示）：
    // 主曲线仍作为第 0 条（通过 setPoints/appendPoint 驱动），此处传入其余叠加曲线定义。
    void setOverlayConfig(const QVector<QPair<QString, QColor>> &defs, const QString &primaryLabel = QString());
    void setOverlayPoints(int index, const QVector<QPointF> &points);
    void appendOverlayPoint(int index, double x, double y);
    void clearOverlays();
    bool hasOverlays() const { return !m_overlays.isEmpty(); }

    double minWidth() const { return 210.0; }
    double minHeight() const { return 150.0; }

protected:
    void resizeEvent(QResizeEvent *event) override;
    // 悬停读数：鼠标移到曲线上时高亮采样点，并在旁边画一个「值 / 时间」气泡
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    // 一条标记竖线。用场景里的 QGraphicsLineItem 而不是 QLineSeries：
    // 两点等 x 的折线 boundingRect 退化成零宽，Qt Charts 会额外渲染出一条横向虚线
    // （实测见 README 坑 18）。场景项没这个毛病，位置自己按 mapToPosition 反算。
    struct Marker
    {
        double x = 0.0;
        QColor color;
        QGraphicsLineItem *item = nullptr;
        QGraphicsRectItem *bg = nullptr;
        QGraphicsSimpleTextItem *text = nullptr;
    };

    void rescale();
    // 把 Y 轴摆到"当前模式下的应有位置"（自适应 → 0~1，大量程 → 满量程）。
    // 没有数据点时用；有数据点时走 rescale()，那边要按数据算。
    void resetYRange();
    // 按当前图表风格把网格密度 / 面积填充 / 线宽刷一遍（颜色交给 applyTheme）
    void applyChartStyle();
    // x 轴该摆几个刻度：基础档位再按图表风格加减（密集多两格、极简少一格）
    int xTickCount(double span) const;
    void applySeriesStyle();
    QXYSeries *activeSeries() const;
    QXYSeries *inactiveSeries() const;
    QAreaSeries *activeArea() const;
    // 送进 Qt Charts 的点数上限（按绘图区宽度算，每像素 2 个点）。无返回值。
    int displayPointLimit() const;
    // 用 m_raw 重排一次抽稀结果，写进当前可见的 series，另一条清空。无返回值。
    void rebuildDisplaySeries();
    // 方案 B：X 轴窗口有限时，把窗口外的 m_raw 原始点丢弃，控制内存/抽稀扫描。
    // 会保留窗口左边界前的一个锚点，曲线在左边缘不会断；CSV/文件回放不受影响。
    // force=true 用于切换窗口值时立即裁剪。无返回值。
    void pruneRawToWindow(double xLast, bool force = false);
    void updateSeriesVisibility();
    void applyMarkerStyle();
    void syncMarkers();
    void applyValueStyle();
    // 按当前 Y 量程跨度选刻度小数位：大量程下 "65535.00" 这种 8 字符标签
    // 会在窄图里吃掉半个纵轴。
    void applyYLabelFormat();
    void setValueText(bool valid, double y);
    void placeValueLabel();
    void hideHover();

    struct OverlaySeries
    {
        QString label;
        QColor color;
        QLineSeries *line = nullptr;
        QSplineSeries *spline = nullptr;
        QVector<QPointF> raw;
        int rawAtLastRebuild = 0;
    };

    void rebuildOverlaySeries(OverlaySeries &ov);
    void pruneOverlayToWindow(OverlaySeries &ov, double xLast, bool force = false);
    QXYSeries *activeOverlaySeries(const OverlaySeries &ov) const;
    QXYSeries *inactiveOverlaySeries(const OverlaySeries &ov) const;

    // 悬停状态：m_hoverVisible=false 时不画气泡
    bool m_hoverVisible = false;
    bool m_forceIntegerY = false;
    QPointF m_hoverPoint; // 命中的采样点（x=秒，y=值）
    QPoint m_hoverPixel;  // 鼠标位置（视口坐标）
    QString m_hoverName;
    QString m_hoverUnit;
    QString m_primaryLabel;
    QVector<OverlaySeries> m_overlays;

    QChart *m_chart = nullptr;
    QXYSeries *m_series = nullptr;      // 当前可见的 series（直线或平滑）
    QLineSeries *m_lineSeries = nullptr;
    QSplineSeries *m_splineSeries = nullptr;
    // 曲线下方的渐变面积（"渐变"风格才显示），直线和平滑各一条。
    QAreaSeries *m_area = nullptr;      // 当前可见的面积 series
    QAreaSeries *m_lineArea = nullptr;
    QAreaSeries *m_splineArea = nullptr;
    bool m_smooth = false;              // 默认直线，避免样条过冲
    QValueAxis *m_axisX = nullptr;
    QValueAxis *m_axisY = nullptr;
    QVector<Marker> m_markers;
    // 全部历史点（一个不丢）。**只有送进 series 的那份是抽稀过的**，
    // 这样"曲线保留全部历史"和"别画到几万点卡死"可以同时成立。
    QVector<QPointF> m_raw;
    int m_lastLimit = 0; // 上次抽稀时用的点数上限（resize 时判断要不要重排）
    int m_rawAtLastRebuild = 0; // 上次重排抽稀时的 m_raw 点数（攒够一批再重排，别每帧 replace）
    QLabel *m_valueLabel = nullptr; // 右上角实时值胶囊
    bool m_valueVisible = true;     // 见 setValueLabelVisible()
    QColor m_color;
    ChartStyle m_style = ChartStyle::Gradient; // 默认给观感最好的一档
    double m_yMin = 0.0;
    double m_yMax = 1.0;
    YAxisMode m_yAxisMode = YAxisMode::Auto;
    double m_fullScaleMin = 0.0;   // "大量程"模式下钉住的 Y 范围
    double m_fullScaleMax = 4095.0;
    double m_xFloorSec = -std::numeric_limits<double>::infinity(); // x 轴左端下界（见 setXAxisFloor）
    // X 轴最大显示窗口（秒）。0 / 负数 = 不限；> 0 = 只显示最近这么多秒。
    // 只改显示范围，m_raw 仍保留全部历史点。
    double m_maxWindowSec = 0.0;
};
