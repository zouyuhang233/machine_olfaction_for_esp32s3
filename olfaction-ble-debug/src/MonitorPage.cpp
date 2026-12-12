#include "MonitorPage.h"

#include "charts/ChartStyle.h"
#include "charts/ChartTheme.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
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
    // 设备复位（ms 回退）或时间基准切换（如单调毫秒 ↔ Unix 时间戳跳变超过 10 分钟）时自动重新计时，
    // 避免 X 轴拉出天文数字把有效曲线挤成一条竖线。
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

// ---------------------------------------------------------------- 通道卡片

ChannelCard::ChannelCard(const QString &title, const QString &unit, const QString &defaultBadge,
                         const QColor &color, int decimals, bool primary, QWidget *parent)
    : QFrame(parent)
    , m_color(color)
    , m_decimals(decimals)
{
    setObjectName(QStringLiteral("panel"));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 14, 18, 12);
    layout->setSpacing(6);

    // 标题栏：色点 + 名称 + 状态胶囊 + 右侧单位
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
    unitLabel->setObjectName(QStringLiteral("fieldCaption"));
    head->addWidget(unitLabel, 0, Qt::AlignVCenter);
    layout->addLayout(head);

    // 数值行：主读数 + 最小/最大统计
    auto *readout = new QHBoxLayout;
    readout->setContentsMargins(0, 0, 0, 2);
    readout->setSpacing(12);

    m_value = new QLabel(QStringLiteral("--"), this);
    m_value->setObjectName(QStringLiteral("monitorCardValue"));
    QFont valueFont(QStringLiteral("Segoe UI Variable Display"));
    if (!valueFont.exactMatch())
        valueFont = QFont(QStringLiteral("Bahnschrift"));
    valueFont.setPointSizeF(primary ? 22.0 : 19.0);
    valueFont.setWeight(QFont::DemiBold);
    m_value->setFont(valueFont);
    m_value->setStyleSheet(QStringLiteral("color:%1;background:transparent;").arg(color.name()));
    m_value->setTextInteractionFlags(Qt::TextSelectableByMouse);
    readout->addWidget(m_value, 0, Qt::AlignBaseline);

    m_range = new QLabel(QStringLiteral("最小 --  ·  最大 --"), this);
    m_range->setObjectName(QStringLiteral("fieldCaption"));
    readout->addWidget(m_range, 0, Qt::AlignBaseline);
    readout->addStretch();
    layout->addLayout(readout);

    // 曲线区
    m_plot = new ChannelPlot(QString(), color, this);
    m_plot->setValueLabelVisible(false);
    m_plot->setChartStyle(ChartStyle::Gradient);
    m_plot->setXAxisFloor(0.0);
    if (decimals == 0)
        m_plot->setForceIntegerY(true);
    m_plot->setFrameShape(QFrame::NoFrame);
    m_plot->setStyleSheet(QStringLiteral("background:transparent;"));
    m_plot->chart()->setBackgroundPen(Qt::NoPen);
    m_plot->setMinimumHeight(primary ? 175 : 148);
    layout->addWidget(m_plot, 1);

    refreshBadgeStyle();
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
    if (m_badgeOk) {
        bg = m_dark ? QStringLiteral("rgba(18, 183, 106, 0.16)")
                    : QStringLiteral("rgba(18, 183, 106, 0.12)");
        fg = m_dark ? QStringLiteral("#4ADE9F") : QStringLiteral("#067647");
    } else if (m_badgeWarn) {
        bg = m_dark ? QStringLiteral("rgba(247, 144, 9, 0.18)")
                    : QStringLiteral("rgba(247, 144, 9, 0.12)");
        fg = m_dark ? QStringLiteral("#FDB022") : QStringLiteral("#B54708");
    } else {
        bg = m_dark ? QStringLiteral("rgba(152, 162, 179, 0.14)")
                    : QStringLiteral("rgba(102, 112, 133, 0.10)");
        fg = m_dark ? QStringLiteral("#98A2B3") : QStringLiteral("#667085");
    }
    m_badge->setStyleSheet(
        QStringLiteral("background:%1;color:%2;border-radius:8px;padding:2px 8px;font-size:10px;font-weight:600;")
            .arg(bg, fg));
}

void ChannelCard::setStatusBadge(const QString &text, bool ok, bool warn)
{
    m_badgeOk = ok;
    m_badgeWarn = warn;
    if (m_badge)
        m_badge->setText(text);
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
    refreshBadgeStyle();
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

void ChannelCard::setReadout(double value, double minValue, double maxValue)
{
    m_value->setText(formatNum(value));
    m_range->setText(QStringLiteral("最小 %1  ·  最大 %2")
                         .arg(formatNum(minValue), formatNum(maxValue)));
}

// ---------------------------------------------------------------- 页面

MonitorPage::MonitorPage(SensorHistory *history, QWidget *parent)
    : QWidget(parent)
    , m_history(history)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 2, 0);
    layout->setSpacing(12);

    // 顶部工具栏
    auto *head = new QHBoxLayout;
    head->setContentsMargins(2, 0, 2, 0);
    head->setSpacing(10);

    auto *title = new QLabel(QStringLiteral("数据实时查看"), this);
    title->setObjectName(QStringLiteral("sectionTitle"));
    head->addWidget(title);

    m_summary = new QLabel(QStringLiteral("等待设备数据…"), this);
    m_summary->setObjectName(QStringLiteral("mutedText"));
    head->addWidget(m_summary);
    head->addStretch();

    auto *windowCaption = new QLabel(QStringLiteral("时间窗"), this);
    windowCaption->setObjectName(QStringLiteral("fieldCaption"));
    head->addWidget(windowCaption);

    m_windowCombo = new QComboBox(this);
    m_windowCombo->setObjectName(QStringLiteral("deviceCombo"));
    m_windowCombo->addItem(QStringLiteral("1 分钟"), 60);
    m_windowCombo->addItem(QStringLiteral("5 分钟"), 300);
    m_windowCombo->addItem(QStringLiteral("15 分钟"), 900);
    m_windowCombo->addItem(QStringLiteral("全部"), 0);
    m_windowCombo->setCurrentIndex(1);
    m_windowCombo->setFixedHeight(34);
    m_windowCombo->setMinimumWidth(98);
    connect(m_windowCombo, &QComboBox::currentIndexChanged, this, &MonitorPage::onWindowChanged);
    head->addWidget(m_windowCombo);

    auto *styleCaption = new QLabel(QStringLiteral("风格"), this);
    styleCaption->setObjectName(QStringLiteral("fieldCaption"));
    head->addWidget(styleCaption);

    auto *styleCombo = new QComboBox(this);
    styleCombo->setObjectName(QStringLiteral("deviceCombo"));
    styleCombo->addItem(QStringLiteral("极简"));
    styleCombo->addItem(QStringLiteral("渐变"));
    styleCombo->addItem(QStringLiteral("密集"));
    styleCombo->setCurrentIndex(int(ChartStyle::Gradient));
    styleCombo->setFixedHeight(34);
    styleCombo->setMinimumWidth(82);
    connect(styleCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        for (ChannelCard *card : m_cards) {
            if (card->plot())
                card->plot()->setChartStyle(ChartStyle(index));
        }
    });
    head->addWidget(styleCombo);

    m_smoothToggle = new QPushButton(QStringLiteral("平滑曲线"), this);
    m_smoothToggle->setObjectName(QStringLiteral("toggleButton"));
    m_smoothToggle->setCheckable(true);
    m_smoothToggle->setChecked(false);
    m_smoothToggle->setFixedHeight(34);
    m_smoothToggle->setCursor(Qt::PointingHandCursor);
    connect(m_smoothToggle, &QPushButton::toggled, this, [this](bool smooth) {
        for (ChannelCard *card : m_cards) {
            if (card->plot())
                card->plot()->setSmooth(smooth);
        }
    });
    head->addWidget(m_smoothToggle);

    auto *clearButton = new QPushButton(QStringLiteral("清空曲线"), this);
    clearButton->setObjectName(QStringLiteral("ghostButton"));
    clearButton->setFixedHeight(34);
    clearButton->setCursor(Qt::PointingHandCursor);
    connect(clearButton, &QPushButton::clicked, this, &MonitorPage::clearHistory);
    head->addWidget(clearButton);

    layout->addLayout(head);

    // 黄金 2 + 3 仪表盘：
    // 上排（2 宽卡）：核心气体响应 —— BME690 气体电阻 + SCD41 CO2
    // 下排（3 均分卡）：环境基线 —— 温度 + 湿度 + 气压
    auto *topRow = new QHBoxLayout;
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(12);

    auto *bottomRow = new QHBoxLayout;
    bottomRow->setContentsMargins(0, 0, 0, 0);
    bottomRow->setSpacing(12);

    auto *gasCard = new ChannelCard(QStringLiteral("气体电阻 Rs"), QStringLiteral("kΩ"),
                                    QStringLiteral("BME690 · 等待"), QColor(0x12, 0xB7, 0x6A), 2, true, this);
    auto *co2Card = new ChannelCard(QStringLiteral("二氧化碳 CO₂"), QStringLiteral("ppm"),
                                    QStringLiteral("SCD41 · 等待"), QColor(0xF7, 0x90, 0x09), 0, true, this);
    auto *tempCard = new ChannelCard(QStringLiteral("温度"), QStringLiteral("°C"),
                                     QStringLiteral("BME690 · 等待"), QColor(0xF0, 0x44, 0x38), 2, false, this);
    auto *humiCard = new ChannelCard(QStringLiteral("湿度"), QStringLiteral("%RH"),
                                     QStringLiteral("BME690 · 等待"), QColor(0x2E, 0x90, 0xFA), 2, false, this);
    auto *pressCard = new ChannelCard(QStringLiteral("气压"), QStringLiteral("hPa"),
                                      QStringLiteral("BME690 · 等待"), QColor(0x7A, 0x5A, 0xF8), 2, false, this);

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

void MonitorPage::onWindowChanged(int index)
{
    m_windowSeconds = m_windowCombo->itemData(index).toDouble();
    for (ChannelCard *card : m_cards)
        card->setWindowSeconds(m_windowSeconds);
    rebuild();
}

void MonitorPage::clearHistory()
{
    if (m_history)
        m_history->clear();
    for (ChannelCard *card : m_cards) {
        card->clearData();
        card->setReadout(qQNaN(), qQNaN(), qQNaN());
    }
    m_summary->setText(QStringLiteral("已清空 · 等待新数据…"));
}

void MonitorPage::appendSample()
{
    if (!m_history || m_history->count() == 0)
        return;

    if (m_history->count() == 1) {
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
    if (!m_history || m_history->count() == 0) {
        for (ChannelCard *card : m_cards) {
            card->clearData();
            card->setReadout(qQNaN(), qQNaN(), qQNaN());
        }
        m_summary->setText(QStringLiteral("等待设备数据…"));
        return;
    }

    const int n = m_history->count();
    const double lastSec = m_history->lastSeconds();
    const double minSec = m_windowSeconds > 0.0 ? (lastSec - m_windowSeconds) : -1e18;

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
}

void MonitorPage::refreshReadouts()
{
    if (!m_history || m_history->count() == 0)
        return;

    const int n = m_history->count();
    const double lastSec = m_history->lastSeconds();
    const double minSec = m_windowSeconds > 0.0 ? (lastSec - m_windowSeconds) : -1e18;
    const SensorPoint &latest = m_history->at(n - 1);

    for (int ch = 0; ch < m_cards.size(); ++ch) {
        double lo = 1e300;
        double hi = -1e300;
        bool hasAny = false;
        for (int i = 0; i < n; ++i) {
            if (m_history->secondsAt(i) < minSec)
                continue;
            const double y = channelValue(m_history->at(i), ch);
            if (!std::isfinite(y))
                continue;
            if (y < lo) lo = y;
            if (y > hi) hi = y;
            hasAny = true;
        }
        m_cards.at(ch)->setReadout(channelValue(latest, ch),
                                   hasAny ? lo : qQNaN(),
                                   hasAny ? hi : qQNaN());
    }

    m_summary->setText(QStringLiteral("已收 %1 帧  ·  跨度 %2")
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
