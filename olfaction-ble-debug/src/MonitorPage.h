#pragma once

#include <QColor>
#include <QFrame>
#include <QString>
#include <QVector>
#include <QWidget>
#include <QtGlobal>
#include <QtMath>

#include "charts/ChannelPlot.h"

class QHBoxLayout;
class QPaintEvent;
class QPropertyAnimation;
class QPushButton;
class QResizeEvent;
class QShowEvent;
class PillBadge;
class SlidingTabBar;

// 单步温度调制采样点（对应固件 tm_steps 数组中的元素）
struct TmStepPoint
{
    int tempC = 0;
    double rs = qQNaN(); // 该温阶气体阻值 kΩ（无效或未稳定为 NaN）
    bool ok = false;
};

// 一帧采样：对应当前 BME690（单点/多步温度调制）+ SCD41 双路 JSON 协议，无效值为 NaN
struct SensorPoint
{
    qint64 ms = 0;
    double gas = qQNaN();       // BME690 主通道气体电阻 kΩ（heat_stable=false 时置 NaN）
    double co2 = qQNaN();       // SCD41 CO2 ppm
    double temp = qQNaN();      // BME690 温度 °C
    double humidity = qQNaN();  // BME690 湿度 %RH
    double pressure = qQNaN();  // BME690 气压 hPa
    QString heaterProfile;      // 加热调制策略名（如 tm_4step_200_260_320_380）
    QVector<TmStepPoint> tmSteps; // 多步温度调制各温阶阻值（单点模式为空）
};

// 环形历史：保留最近 kMaxPoints 帧（1 Hz 约 1 小时）
class SensorHistory
{
public:
    void append(const SensorPoint &point);
    void clear();

    int count() const { return m_points.size(); }
    const SensorPoint &at(int index) const { return m_points.at(index); }
    double secondsAt(int index) const;
    double lastSeconds() const;
    const QVector<SensorPoint> &points() const { return m_points; }

private:
    QVector<SensorPoint> m_points;
    qint64 m_t0 = 0;
    static constexpr int kMaxPoints = 3600;
};

// 自绘全圆角药丸徽标：QPainter 抗锯齿绘制，永不退化为直角方框、零 QSS 重解析开销
class PillBadge : public QWidget
{
public:
    explicit PillBadge(const QString &text = QString(), QWidget *parent = nullptr);

    void setText(const QString &text);
    QString text() const { return m_text; }
    void setColors(const QColor &bg, const QColor &fg, const QColor &border = Qt::transparent);
    void setFontPointSize(qreal pt, QFont::Weight weight = QFont::DemiBold);
    void setPadding(int padX, int padY);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_text;
    QColor m_bg{0, 0, 0, 14};
    QColor m_fg{0x52, 0x52, 0x5B};
    QColor m_border{Qt::transparent};
    int m_padX = 9;
    int m_padY = 3;
};

// 带丝滑弹性滑动底托的分段胶囊 Tab 栏（支持纯单选模式与工具切换模式）
class SlidingTabBar : public QFrame
{
    Q_OBJECT

public:
    explicit SlidingTabBar(const QStringList &labels, QWidget *parent = nullptr);

    void setCurrentIndex(int index, bool animate = true);
    int currentIndex() const { return m_currentIndex; }
    void setButtonText(int index, const QString &text);
    void setButtonToolTip(int index, const QString &tip);
    void setActiveDot(int index, bool active);
    void setCompact(bool compact);
    void applyTheme(bool dark);

signals:
    void tabClicked(int index);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void updateIndicator(bool animate);
    void refreshButtonStyles();

    QFrame *m_indicator = nullptr;
    QPropertyAnimation *m_anim = nullptr;
    QVector<QPushButton *> m_buttons;
    QVector<bool> m_activeDots;
    int m_currentIndex = 0;
    bool m_dark = false;
};

// 单通道精密仪表卡片：顶部主题色微光条 + 色点 + 全圆角药丸徽标 + 等宽读数 + 趋势药丸 + 示波曲线
class ChannelCard : public QFrame
{
    Q_OBJECT
public:
    ChannelCard(const QString &title, const QString &unit, const QString &defaultBadge,
                const QColor &color, int decimals, bool primary, QWidget *parent = nullptr);

    void setWindowSeconds(double seconds);
    void applyTheme(bool dark);
    void setPoints(const QVector<QPointF> &points);
    void appendPoint(double x, double y);
    void clearData();
    void setReadout(double value, double delta, double minValue, double avgValue, double maxValue);
    void setStatusBadge(const QString &text, bool ok, bool warn = false);
    void setUnitText(const QString &unit);
    void setAccentColor(const QColor &color);
    void setTmStepsConfig(const QVector<int> &temps, int defaultIndex = 0);
    int tmStepIndex() const { return m_tmStepIndex; } // 当前选中的温阶索引 (0..N-1)
    ChannelPlot *plot() const { return m_plot; }

signals:
    void tmStepChanged(int stepIndex);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString formatNum(double value) const;
    void refreshBadgeStyle();
    void refreshDeltaStyle(int sign);
    void refreshUnitStyle();

    QLabel *m_dot = nullptr;
    PillBadge *m_badge = nullptr;
    PillBadge *m_unitBadge = nullptr;
    PillBadge *m_delta = nullptr;
    QLabel *m_value = nullptr;
    QLabel *m_range = nullptr;
    QHBoxLayout *m_tmTabsHost = nullptr;
    SlidingTabBar *m_tmTabs = nullptr;
    QVector<int> m_tmTemps;
    int m_tmStepIndex = 0;
    ChannelPlot *m_plot = nullptr;
    QColor m_color;
    int m_decimals = 2;
    bool m_primary = false;
    bool m_dark = false;
    bool m_badgeOk = false;
    bool m_badgeWarn = false;
    QString m_badgeText;
    int m_lastDeltaSign = 99;
};

class MonitorPage : public QWidget
{
    Q_OBJECT

public:
    explicit MonitorPage(SensorHistory *history, QWidget *parent = nullptr);

    void appendSample();
    void rebuild();
    void applyTheme(bool dark);
    void updateSensorBadges(const QString &bmeEnvText, bool bmeEnvOk,
                            const QString &bmeGasText, bool bmeGasOk, bool bmeGasWarn,
                            const QString &scdText, bool scdOk, bool scdWarn);
    void resetBadges();
    void addPhaseMarker(const QString &label, const QString &phase);

protected:
    void showEvent(QShowEvent *event) override;

private slots:
    void onWindowSecondsSelected(double seconds);
    void onActionTabClicked(int index);
    void clearHistory();

private:
    void refreshReadouts();
    void refreshSummaryStyle();
    void syncGasTmConfig();
    void rebuildGasCard();
    void appendGasSample(double x, const SensorPoint &point);
    void syncPhaseMarkers();

    struct PhaseMarker
    {
        double x = 0.0;
        QString label;
        QString phase;
    };

    SensorHistory *m_history = nullptr;
    QVector<ChannelCard *> m_cards; // 0:Rs, 1:CO2, 2:Temp, 3:Humi, 4:Press
    QVector<int> m_tmTemps;
    QVector<PhaseMarker> m_phaseMarkers;
    PillBadge *m_summary = nullptr;
    SlidingTabBar *m_windowTabs = nullptr;
    SlidingTabBar *m_actionTabs = nullptr;
    double m_windowSeconds = 300.0;
    bool m_dark = false;
    bool m_smooth = false;
    bool m_paused = false;
    bool m_dirty = false;
};
