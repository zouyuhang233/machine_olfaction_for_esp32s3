#pragma once

#include <QColor>
#include <QFrame>
#include <QString>
#include <QVector>
#include <QWidget>
#include <QtGlobal>
#include <QtMath>

#include "charts/ChannelPlot.h"

class QButtonGroup;
class QComboBox;
class QLabel;
class QPaintEvent;
class QPushButton;
class QShowEvent;

// 一帧采样：对应当前 BME690 + SCD41 双路 JSON 协议，无效值为 NaN（曲线断线、卡片显示 --）
struct SensorPoint
{
    qint64 ms = 0;
    double gas = qQNaN();       // BME690 气体电阻 kΩ（heat_stable=false 时置 NaN）
    double co2 = qQNaN();       // SCD41 CO2 ppm
    double temp = qQNaN();      // BME690 温度 °C
    double humidity = qQNaN();  // BME690 湿度 %RH
    double pressure = qQNaN();  // BME690 气压 hPa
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

// 单通道精密仪表卡片：顶部极光微光条 + 色点 + 状态胶囊 + 等宽读数 + 趋势徽标 + 统计 + 示波曲线
class ChannelCard : public QFrame
{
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
    ChannelPlot *plot() const { return m_plot; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString formatNum(double value) const;
    void refreshBadgeStyle();
    void refreshDeltaStyle(int sign);

    QLabel *m_badge = nullptr;
    QLabel *m_value = nullptr;
    QLabel *m_delta = nullptr;
    QLabel *m_range = nullptr;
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

protected:
    void showEvent(QShowEvent *event) override;

private slots:
    void onWindowSecondsSelected(double seconds);
    void clearHistory();

private:
    void refreshReadouts();

    SensorHistory *m_history = nullptr;
    QVector<ChannelCard *> m_cards; // 0:Rs, 1:CO2, 2:Temp, 3:Humi, 4:Press
    QLabel *m_summary = nullptr;
    QButtonGroup *m_windowGroup = nullptr;
    QPushButton *m_smoothToggle = nullptr;
    QPushButton *m_pauseToggle = nullptr;
    double m_windowSeconds = 300.0;
    bool m_dark = false;
    bool m_paused = false;
    bool m_dirty = false;
};
