#include "MonitorPage.h"

#include "charts/ChartStyle.h"
#include "charts/ChartTheme.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QShowEvent>
#include <QVBoxLayout>
#include <cmath>

namespace {

QString formatClock(double seconds)
{
    const int total = qMax(0, qRound(seconds));
    return QStringLiteral("%1:%2")
        .arg(total / 60, 2, 10, QLatin1Char('0'))
        .arg(total % 60, 2, 10, QLatin1Char('0'));
}

double channelValue(const SensorPoint &p, int channel)
{
    switch (channel) {
    case 0: return p.gas;
    case 1: return p.co2;
    case 2: return p.temp;
    case 3: return p.humidity;
    default: return p.pressure;
    }
}

} // namespace

// ---------------------------------------------------------------- 历史缓冲

void SensorHistory::append(const SensorPoint &point)
{
    if (!m_points.isEmpty()) {
        const qint64 delta = point.ms - m_points.last().ms;
        if (delta < 0 || delta > 600000) {
            m_points.clear();
            m_t0 = point.ms;
        }
    }
    if (m_points.isEmpty())
        m_t0 = point.ms;
    m_points.append(point);
    if (m_points.size() > kMaxPoints)
        m_points.remove(0, m_points.size() - kMaxPoints);
}

void SensorHistory::clear()
{
    m_points.clear();
    m_t0 = 0;
}

double SensorHistory::secondsAt(int index) const
{
    if (index < 0 || index >= m_points.size())
        return 0.0;
    return double(m_points.at(index).ms - m_t0) / 1000.0;
}

double SensorHistory::lastSeconds() const
{
    if (m_points.isEmpty())
        return 0.0;
    return secondsAt(m_points.size() - 1);
}

// ---------------------------------------------------------------- 精密通道卡片

ChannelCard::ChannelCard(const QString &title, const QString &unit, const QString &defaultBadge,
                         const QColor &color, int decimals, bool primary, QWidget *parent)
    : QFrame(parent)
    , m_color(color)
    , m_decimals(decimals)
    , m_primary(primary)
    , m_badgeText(defaultBadge)
{
    setObjectName(QStringLiteral("panel"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 15, 18, 12);
    layout->setSpacing(6);

    // 标题栏：色点 + 名称 + 状态胶囊 + 右侧单位芯片
    auto *head = new QHBoxLayout;
    head->setContentsMargins(0, 0, 0, 0);
    head->setSpacing(8);

    auto *dot = new QLabel(this);
    dot->setFixedSize(8, 8);
    dot->setStyleSheet(QStringLiteral("background:%1;border-radius:4px;").arg(color.name()));
    head->addWidget(dot, 0, Qt::AlignVCenter);

    auto *titleLabel = new QLabel(title, this);
    titleLabel->setObjectName(QStringLiteral("monitorCardTitle"));
    head->addWidget(titleLabel, 0, Qt::AlignVCenter);

    m_badge = new QLabel(defaultBadge, this);
    m_badge->setObjectName(QStringLiteral("sensorBadge"));
    head->addWidget(m_badge, 0, Qt::AlignVCenter);

    head->addStretch();

    auto *unitLabel = new QLabel(unit, this);
    unitLabel->setObjectName(QStringLiteral("unitChip"));
    head->addWidget(unitLabel, 0, Qt::AlignVCenter);
    layout->addLayout(head);

    // 数值行：主读数 + 趋势徽标 + 最小/均值/最大统计
    auto *readout = new QHBoxLayout;
    readout->setContentsMargins(0, 2, 0, 2);
    readout->setSpacing(10);

    m_value = new QLabel(QStringLiteral("--"), this);
    m_value->setObjectName(QStringLiteral("monitorCardValue"));
    QFont valueFont(QStringLiteral("Bahnschrift"));
    if (!valueFont.exactMatch())
        valueFont = QFont(QStringLiteral("Segoe UI Variable Display"));
    valueFont.setPointSizeF(primary ? 24.0 : 20.0);
    valueFont.setWeight(QFont::DemiBold);
    valueFont.setStyleStrategy(QFont::PreferAntialias);
    m_value->setFont(valueFont);
    m_value->setStyleSheet(QStringLiteral("color:%1;background:transparent;").arg(color.name()));
    m_value->setTextInteractionFlags(Qt::TextSelectableByMouse);
    readout->addWidget(m_value, 0, Qt::AlignBaseline);

    m_delta = new QLabel(QStringLiteral("—"), this);
    m_delta->setObjectName(QStringLiteral("deltaBadge"));
    readout->addWidget(m_delta, 0, Qt::AlignVCenter);

    readout->addStretch();

    m_range = new QLabel(primary ? QStringLiteral("最小 --  ·  均值 --  ·  最大 --")
                                 : QStringLiteral("-- ~ --"),
                         this);
    m_range->setObjectName(QStringLiteral("fieldCaption"));
    readout->addWidget(m_range, 0, Qt::AlignVCenter);
    layout->addLayout(readout);

    // 示波曲线区
    m_plot = new ChannelPlot(QString(), color, this);
    m_plot->setHoverMeta(title, unit);
    m_plot->setValueLabelVisible(false);
    m_plot->setChartStyle(ChartStyle::Gradient);
    m_plot->setXAxisFloor(0.0);
    if (decimals == 0)
        m_plot->setForceIntegerY(true);
    m_plot->setFrameShape(QFrame::NoFrame);
    m_plot->setStyleSheet(QStringLiteral("background:transparent;"));
    m_plot->chart()->setBackgroundPen(Qt::NoPen);
    m_plot->setMinimumHeight(primary ? 172 : 146);
    layout->addWidget(m_plot, 1);

    refreshBadgeStyle();
    refreshDeltaStyle(0);
}

void ChannelCard::paintEvent(QPaintEvent *event)
{
    QFrame::paintEvent(event);

    // 卡片顶部极细极光强调线条（柔和淡入淡出，呈现精密实验仪器辨识度）
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const qreal marginX = 22.0;
    const qreal barW = qMax(0.0, width() - marginX * 2.0);
    if (barW <= 20.0)
        return;

    QLinearGradient lineGrad(marginX, 0.0, marginX + barW, 0.0);
    QColor edge = m_color;
    edge.setAlpha(0);
    QColor core = m_color;
    core.setAlpha(m_dark ? 200 : 170);
    lineGrad.setColorAt(0.0, edge);
    lineGrad.setColorAt(0.18, core);
    lineGrad.setColorAt(0.82, core);
    lineGrad.setColorAt(1.0, edge);

    p.setPen(Qt::NoPen);
    p.setBrush(lineGrad);
    p.drawRoundedRect(QRectF(marginX, 1.0, barW, 2.2), 1.1, 1.1);
}

QString ChannelCard::formatNum(double value) const
{
    if (!std::isfinite(value))
        return QStringLiteral("--");
    if (m_decimals <= 0)
        return QString::number(qRound(value));
    return QString::number(value, 'f', m_decimals);
}

void ChannelCard::refreshBadgeStyle()
{
    if (!m_badge)
        return;

    QString bg;
    QString fg;
    QString bd;
    if (m_badgeOk) {
        bg = m_dark ? QStringLiteral("rgba(16, 185, 129, 0.16)")
                    : QStringLiteral("rgba(16, 185, 129, 0.10)");
        fg = m_dark ? QStringLiteral("#34D399") : QStringLiteral("#047857");
        bd = m_dark ? QStringLiteral("rgba(16, 185, 129, 0.30)")
                    : QStringLiteral("rgba(16, 185, 129, 0.24)");
    } else if (m_badgeWarn) {
        bg = m_dark ? QStringLiteral("rgba(245, 158, 11, 0.16)")
                    : QStringLiteral("rgba(245, 158, 11, 0.11)");
        fg = m_dark ? QStringLiteral("#FBBF24") : QStringLiteral("#B45309");
        bd = m_dark ? QStringLiteral("rgba(245, 158, 11, 0.32)")
                    : QStringLiteral("rgba(245, 158, 11, 0.26)");
    } else {
        bg = m_dark ? QStringLiteral("rgba(148, 163, 184, 0.12)")
                    : QStringLiteral("rgba(100, 116, 139, 0.08)");
        fg = m_dark ? QStringLiteral("#94A3B8") : QStringLiteral("#64748B");
        bd = m_dark ? QStringLiteral("rgba(148, 163, 184, 0.18)")
                    : QStringLiteral("rgba(100, 116, 139, 0.16)");
    }
    m_badge->setStyleSheet(
        QStringLiteral("background:%1;color:%2;border:1px solid %3;border-radius:9px;padding:1px 8px;font-size:10px;font-weight:600;")
            .arg(bg, fg, bd));
}

void ChannelCard::refreshDeltaStyle(int sign)
{
    if (!m_delta || m_lastDeltaSign == sign)
        return;
    m_lastDeltaSign = sign;

    QString bg;
    QString fg;
    if (sign > 0) {
        bg = m_dark ? QStringLiteral("rgba(16, 185, 129, 0.14)") : QStringLiteral("rgba(16, 185, 129, 0.10)");
        fg = m_dark ? QStringLiteral("#34D399") : QStringLiteral("#047857");
    } else if (sign < 0) {
        bg = m_dark ? QStringLiteral("rgba(244, 63, 94, 0.15)") : QStringLiteral("rgba(244, 63, 94, 0.10)");
        fg = m_dark ? QStringLiteral("#FB7185") : QStringLiteral("#BE123C");
    } else {
        bg = m_dark ? QStringLiteral("rgba(148, 163, 184, 0.10)") : QStringLiteral("rgba(100, 116, 139, 0.08)");
        fg = m_dark ? QStringLiteral("#94A3B8") : QStringLiteral("#64748B");
    }
    m_delta->setStyleSheet(
        QStringLiteral("background:%1;color:%2;border-radius:7px;padding:2px 7px;font-size:10px;font-weight:600;")
            .arg(bg, fg));
}

void ChannelCard::setStatusBadge(const QString &text, bool ok, bool warn)
{
    // 去重缓存：文字和状态都未变时零开销返回，避免每帧触发 Qt 样式重解析
    if (m_badgeText == text && m_badgeOk == ok && m_badgeWarn == warn)
        return;
    const bool styleChanged = (m_badgeOk != ok || m_badgeWarn != warn);
    m_badgeText = text;
    m_badgeOk = ok;
    m_badgeWarn = warn;
    if (m_badge)
        m_badge->setText(text);
    if (styleChanged)
        refreshBadgeStyle();
}

void ChannelCard::setWindowSeconds(double seconds)
{
    if (m_plot)
        m_plot->setMaxWindowSec(seconds);
}

void ChannelCard::applyTheme(bool dark)
{
    m_dark = dark;
    m_lastDeltaSign = 99;
    refreshBadgeStyle();
    refreshDeltaStyle(0);
    update();
    if (!m_plot)
        return;
    m_plot->applyTheme();
    m_plot->chart()->setBackgroundPen(Qt::NoPen);
}

void ChannelCard::setPoints(const QVector<QPointF> &points)
{
    if (m_plot)
        m_plot->setPoints(points);
}

void ChannelCard::appendPoint(double x, double y)
{
    if (m_plot)
        m_plot->appendPoint(x, y);
}

void ChannelCard::clearData()
{
    if (m_plot)
        m_plot->clearData();
}

void ChannelCard::setReadout(double value, double delta, double minValue, double avgValue, double maxValue)
{
    m_value->setText(formatNum(value));

    if (!std::isfinite(delta)) {
        m_delta->setText(QStringLiteral("—"));
        refreshDeltaStyle(0);
    } else {
        const double threshold = m_decimals <= 0 ? 0.5 : 0.005;
        if (delta > threshold) {
            m_delta->setText(QStringLiteral("▲ +%1").arg(formatNum(delta)));
            refreshDeltaStyle(1);
        } else if (delta < -threshold) {
            m_delta->setText(QStringLiteral("▼ -%1").arg(formatNum(qAbs(delta))));
            refreshDeltaStyle(-1);
        } else {
            m_delta->setText(QStringLiteral("• 稳定"));
            refreshDeltaStyle(0);
        }
    }

    const QString fullTip = std::isfinite(avgValue)
        ? QStringLiteral("最小 %1  ·  均值 %2  ·  最大 %3")
              .arg(formatNum(minValue), formatNum(avgValue), formatNum(maxValue))
        : QStringLiteral("最小 %1  ·  最大 %2").arg(formatNum(minValue), formatNum(maxValue));

    if (m_primary) {
        m_range->setText(fullTip);
    } else {
        m_range->setText(QStringLiteral("%1 ~ %2").arg(formatNum(minValue), formatNum(maxValue)));
    }
    m_range->setToolTip(fullTip);
}

// ---------------------------------------------------------------- 页面

MonitorPage::MonitorPage(SensorHistory *history, QWidget *parent)
    : QWidget(parent)
    , m_history(history)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 2, 0);
    layout->setSpacing(12);

    // 顶部示波控制台工具栏
    auto *head = new QHBoxLayout;
    head->setContentsMargins(2, 0, 2, 2);
    head->setSpacing(10);

    auto *title = new QLabel(QStringLiteral("多通道实时波形"), this);
    title->setObjectName(QStringLiteral("sectionTitle"));
    head->addWidget(title);

    m_summary = new QLabel(QStringLiteral("等待设备数据…"), this);
    m_summary->setObjectName(QStringLiteral("summaryChip"));
    head->addWidget(m_summary);
    head->addStretch();

    // 分段胶囊时间窗控制器（1m | 5m | 15m | 全部）
    auto *windowSeg = new QFrame(this);
    windowSeg->setObjectName(QStringLiteral("segBar"));
    auto *windowLayout = new QHBoxLayout(windowSeg);
    windowLayout->setContentsMargins(3, 3, 3, 3);
    windowLayout->setSpacing(2);

    m_windowGroup = new QButtonGroup(this);
    m_windowGroup->setExclusive(true);
    const QList<QPair<QString, double>> windows{
        {QStringLiteral("1m"), 60.0},
        {QStringLiteral("5m"), 300.0},
        {QStringLiteral("15m"), 900.0},
        {QStringLiteral("全部"), 0.0},
    };
    for (int i = 0; i < windows.size(); ++i) {
        auto *btn = new QPushButton(windows.at(i).first, windowSeg);
        btn->setObjectName(QStringLiteral("segItem"));
        btn->setCheckable(true);
        btn->setChecked(i == 1);
        btn->setFixedHeight(26);
        btn->setCursor(Qt::PointingHandCursor);
        const double sec = windows.at(i).second;
        connect(btn, &QPushButton::clicked, this, [this, sec]() {
            onWindowSecondsSelected(sec);
        });
        m_windowGroup->addButton(btn, i);
        windowLayout->addWidget(btn);
    }
    head->addWidget(windowSeg);

    auto *styleCombo = new QComboBox(this);
    styleCombo->setObjectName(QStringLiteral("deviceCombo"));
    styleCombo->addItem(QStringLiteral("极简线"));
    styleCombo->addItem(QStringLiteral("渐变域"));
    styleCombo->addItem(QStringLiteral("密集格"));
    styleCombo->setCurrentIndex(int(ChartStyle::Gradient));
    styleCombo->setFixedHeight(32);
    styleCombo->setMinimumWidth(84);
    connect(styleCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        for (ChannelCard *card : m_cards) {
            if (card->plot())
                card->plot()->setChartStyle(ChartStyle(index));
        }
    });
    head->addWidget(styleCombo);

    m_smoothToggle = new QPushButton(QStringLiteral("平滑"), this);
    m_smoothToggle->setObjectName(QStringLiteral("toggleButton"));
    m_smoothToggle->setCheckable(true);
    m_smoothToggle->setChecked(false);
    m_smoothToggle->setFixedHeight(32);
    m_smoothToggle->setCursor(Qt::PointingHandCursor);
    connect(m_smoothToggle, &QPushButton::toggled, this, [this](bool smooth) {
        for (ChannelCard *card : m_cards) {
            if (card->plot())
                card->plot()->setSmooth(smooth);
        }
    });
    head->addWidget(m_smoothToggle);

    m_pauseToggle = new QPushButton(QStringLiteral("定格"), this);
    m_pauseToggle->setObjectName(QStringLiteral("toggleButton"));
    m_pauseToggle->setCheckable(true);
    m_pauseToggle->setChecked(false);
    m_pauseToggle->setFixedHeight(32);
    m_pauseToggle->setCursor(Qt::PointingHandCursor);
    m_pauseToggle->setToolTip(QStringLiteral("定格当前波形便于查看细节，后台照常记录新数据"));
    connect(m_pauseToggle, &QPushButton::toggled, this, [this](bool paused) {
        m_paused = paused;
        m_pauseToggle->setText(paused ? QStringLiteral("恢复") : QStringLiteral("定格"));
        if (!paused && m_dirty)
            rebuild();
    });
    head->addWidget(m_pauseToggle);

    auto *clearButton = new QPushButton(QStringLiteral("清空"), this);
    clearButton->setObjectName(QStringLiteral("ghostButton"));
    clearButton->setFixedHeight(32);
    clearButton->setCursor(Qt::PointingHandCursor);
    connect(clearButton, &QPushButton::clicked, this, &MonitorPage::clearHistory);
    head->addWidget(clearButton);

    layout->addLayout(head);

    // 黄金 2 + 3 精密仪表盘（现代科学仪器色板）
    auto *topRow = new QHBoxLayout;
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(12);

    auto *bottomRow = new QHBoxLayout;
    bottomRow->setContentsMargins(0, 0, 0, 0);
    bottomRow->setSpacing(12);

    auto *gasCard = new ChannelCard(QStringLiteral("气体电阻 Rs"), QStringLiteral("kΩ"),
                                    QStringLiteral("BME690 · 等待"), QColor(0x10, 0xB9, 0x81), 2, true, this);
    auto *co2Card = new ChannelCard(QStringLiteral("二氧化碳 CO₂"), QStringLiteral("ppm"),
                                    QStringLiteral("SCD41 · 等待"), QColor(0xF5, 0x9E, 0x0B), 0, true, this);
    auto *tempCard = new ChannelCard(QStringLiteral("温度"), QStringLiteral("°C"),
                                     QStringLiteral("BME690 · 等待"), QColor(0xF4, 0x3F, 0x5E), 2, false, this);
    auto *humiCard = new ChannelCard(QStringLiteral("湿度"), QStringLiteral("%RH"),
                                     QStringLiteral("BME690 · 等待"), QColor(0x0E, 0xA5, 0xE9), 2, false, this);
    auto *pressCard = new ChannelCard(QStringLiteral("气压"), QStringLiteral("hPa"),
                                      QStringLiteral("BME690 · 等待"), QColor(0x8B, 0x5C, 0xF6), 2, false, this);

    m_cards = {gasCard, co2Card, tempCard, humiCard, pressCard};

    topRow->addWidget(gasCard, 1);
    topRow->addWidget(co2Card, 1);
    bottomRow->addWidget(tempCard, 1);
    bottomRow->addWidget(humiCard, 1);
    bottomRow->addWidget(pressCard, 1);

    layout->addLayout(topRow, 11);
    layout->addLayout(bottomRow, 9);

    for (ChannelCard *card : m_cards)
        card->setWindowSeconds(m_windowSeconds);
}

void MonitorPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (m_dirty && !m_paused)
        rebuild();
}

void MonitorPage::onWindowSecondsSelected(double seconds)
{
    if (qFuzzyCompare(m_windowSeconds, seconds))
        return;
    m_windowSeconds = seconds;
    for (ChannelCard *card : m_cards)
        card->setWindowSeconds(m_windowSeconds);
    rebuild();
}

void MonitorPage::clearHistory()
{
    if (m_history)
        m_history->clear();
    m_dirty = false;
    for (ChannelCard *card : m_cards) {
        card->clearData();
        card->setReadout(qQNaN(), qQNaN(), qQNaN(), qQNaN(), qQNaN());
    }
    m_summary->setText(QStringLiteral("已清空 · 等待新数据…"));
}

void MonitorPage::appendSample()
{
    if (!m_history || m_history->count() == 0)
        return;

    // 性能优化：当监测页不可见或处于“定格”状态时，仅标记脏状态，不白绘 5 张 QtCharts
    if (!isVisible() || m_paused) {
        m_dirty = true;
        if (m_paused) {
            m_summary->setText(QStringLiteral("已定格 · 后台已收 %1 帧")
                                   .arg(m_history->count()));
        }
        return;
    }

    if (m_dirty || m_history->count() == 1) {
        rebuild();
        return;
    }

    const int last = m_history->count() - 1;
    const double x = m_history->secondsAt(last);
    const SensorPoint &point = m_history->at(last);

    for (int ch = 0; ch < m_cards.size(); ++ch) {
        const double y = channelValue(point, ch);
        if (std::isfinite(y))
            m_cards.at(ch)->appendPoint(x, y);
    }
    refreshReadouts();
}

void MonitorPage::rebuild()
{
    m_dirty = false;
    if (!m_history || m_history->count() == 0) {
        for (ChannelCard *card : m_cards) {
            card->clearData();
            card->setReadout(qQNaN(), qQNaN(), qQNaN(), qQNaN(), qQNaN());
        }
        m_summary->setText(QStringLiteral("等待设备数据…"));
        return;
    }

    const int n = m_history->count();
    const double lastSec = m_history->lastSeconds();
    const double minSec = m_windowSeconds > 0.0 ? (lastSec - m_windowSeconds) : -1e18;

    // 批量抑制中间重绘，5 张卡片一次绘制完成，杜绝切页闪烁
    setUpdatesEnabled(false);
    for (int ch = 0; ch < m_cards.size(); ++ch) {
        QVector<QPointF> pts;
        pts.reserve(n);
        for (int i = 0; i < n; ++i) {
            const double x = m_history->secondsAt(i);
            if (x < minSec)
                continue;
            const double y = channelValue(m_history->at(i), ch);
            if (std::isfinite(y))
                pts.append(QPointF(x, y));
        }
        m_cards.at(ch)->setPoints(pts);
    }
    refreshReadouts();
    setUpdatesEnabled(true);
}

void MonitorPage::refreshReadouts()
{
    if (!m_history || m_history->count() == 0)
        return;

    const int n = m_history->count();
    const double lastSec = m_history->lastSeconds();
    const double minSec = m_windowSeconds > 0.0 ? (lastSec - m_windowSeconds) : -1e18;
    const SensorPoint &latest = m_history->at(n - 1);

    // 对比基准：约 10 帧前（10 秒滑动变化趋势），不足则对比首帧
    const int refIdx = qMax(0, n - 11);

    for (int ch = 0; ch < m_cards.size(); ++ch) {
        double lo = 1e300;
        double hi = -1e300;
        double sum = 0.0;
        int validCount = 0;
        for (int i = 0; i < n; ++i) {
            if (m_history->secondsAt(i) < minSec)
                continue;
            const double y = channelValue(m_history->at(i), ch);
            if (!std::isfinite(y))
                continue;
            if (y < lo) lo = y;
            if (y > hi) hi = y;
            sum += y;
            ++validCount;
        }
        const double curVal = channelValue(latest, ch);
        const double refVal = channelValue(m_history->at(refIdx), ch);
        const double delta = (std::isfinite(curVal) && std::isfinite(refVal) && n >= 2)
                                 ? (curVal - refVal)
                                 : qQNaN();
        m_cards.at(ch)->setReadout(curVal,
                                   delta,
                                   validCount > 0 ? lo : qQNaN(),
                                   validCount > 0 ? (sum / validCount) : qQNaN(),
                                   validCount > 0 ? hi : qQNaN());
    }

    m_summary->setText(QStringLiteral("%1 帧  ·  %2")
                           .arg(n)
                           .arg(formatClock(lastSec)));
}

void MonitorPage::updateSensorBadges(const QString &bmeEnvText, bool bmeEnvOk,
                                     const QString &bmeGasText, bool bmeGasOk, bool bmeGasWarn,
                                     const QString &scdText, bool scdOk, bool scdWarn)
{
    if (m_cards.size() < 5)
        return;
    m_cards.at(0)->setStatusBadge(bmeGasText, bmeGasOk, bmeGasWarn);
    m_cards.at(1)->setStatusBadge(scdText, scdOk, scdWarn);
    m_cards.at(2)->setStatusBadge(bmeEnvText, bmeEnvOk, !bmeEnvOk);
    m_cards.at(3)->setStatusBadge(bmeEnvText, bmeEnvOk, !bmeEnvOk);
    m_cards.at(4)->setStatusBadge(bmeEnvText, bmeEnvOk, !bmeEnvOk);
}

void MonitorPage::resetBadges()
{
    if (m_cards.size() < 5)
        return;
    m_cards.at(0)->setStatusBadge(QStringLiteral("BME690 · 等待"), false, false);
    m_cards.at(1)->setStatusBadge(QStringLiteral("SCD41 · 等待"), false, false);
    m_cards.at(2)->setStatusBadge(QStringLiteral("BME690 · 等待"), false, false);
    m_cards.at(3)->setStatusBadge(QStringLiteral("BME690 · 等待"), false, false);
    m_cards.at(4)->setStatusBadge(QStringLiteral("BME690 · 等待"), false, false);
}

void MonitorPage::applyTheme(bool dark)
{
    m_dark = dark;
    ChartTheme::setDark(dark);
    for (ChannelCard *card : m_cards)
        card->applyTheme(dark);
}
