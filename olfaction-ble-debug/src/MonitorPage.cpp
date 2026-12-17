#include "MonitorPage.h"

#include "charts/ChartStyle.h"
#include "charts/ChartTheme.h"

#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QPainter>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QResizeEvent>
#include <QShowEvent>
#include <QTimer>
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

// ---------------------------------------------------------------- 自绘完美圆角药丸徽标

PillBadge::PillBadge(const QString &text, QWidget *parent)
    : QWidget(parent)
    , m_text(text)
{
    QFont f = font();
    f.setFamilies({QStringLiteral("Inter"), QStringLiteral("HarmonyOS Sans SC"),
                   QStringLiteral("Microsoft YaHei UI")});
    f.setPointSizeF(8.3);
    f.setWeight(QFont::DemiBold);
    f.setStyleStrategy(QFont::PreferAntialias);
    f.setHintingPreference(QFont::PreferNoHinting);
    f.setFeature(QFont::Tag("tnum"), 1);
    setFont(f);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void PillBadge::setText(const QString &text)
{
    if (m_text == text)
        return;
    m_text = text;
    updateGeometry();
    update();
}

void PillBadge::setColors(const QColor &bg, const QColor &fg, const QColor &border)
{
    if (m_bg == bg && m_fg == fg && m_border == border)
        return;
    m_bg = bg;
    m_fg = fg;
    m_border = border;
    update();
}

void PillBadge::setFontPointSize(qreal pt, QFont::Weight weight)
{
    QFont f = font();
    f.setPointSizeF(pt);
    f.setWeight(weight);
    setFont(f);
    updateGeometry();
    update();
}

void PillBadge::setPadding(int padX, int padY)
{
    m_padX = padX;
    m_padY = padY;
    updateGeometry();
    update();
}

QSize PillBadge::sizeHint() const
{
    const QFontMetrics fm(font());
    const int w = fm.horizontalAdvance(m_text) + m_padX * 2 + 2;
    const int h = qMax(20, fm.height() + m_padY * 2);
    return QSize(w, h);
}

void PillBadge::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF r = QRectF(rect()).adjusted(0.6, 0.6, -0.6, -0.6);
    const qreal radius = r.height() * 0.5;

    p.setBrush(m_bg);
    if (m_border.alpha() > 0)
        p.setPen(QPen(m_border, 1.0));
    else
        p.setPen(Qt::NoPen);
    p.drawRoundedRect(r, radius, radius);

    p.setPen(m_fg);
    p.setFont(font());
    p.drawText(rect(), Qt::AlignCenter, m_text);
}

// ---------------------------------------------------------------- 带弹性滑动底托的胶囊 Tab 栏

SlidingTabBar::SlidingTabBar(const QStringList &labels, QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("segBar"));
    setFixedHeight(34);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(3, 3, 3, 3);
    layout->setSpacing(2);

    m_indicator = new QFrame(this);
    m_indicator->setObjectName(QStringLiteral("segIndicator"));
    m_indicator->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_indicator->hide();

    m_anim = new QPropertyAnimation(m_indicator, "geometry", this);
    m_anim->setDuration(220);
    m_anim->setEasingCurve(QEasingCurve::OutCubic);

    m_activeDots.fill(false, labels.size());
    for (int i = 0; i < labels.size(); ++i) {
        auto *btn = new QPushButton(labels.at(i), this);
        btn->setObjectName(QStringLiteral("segTabBtn"));
        btn->setFixedHeight(28);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFocusPolicy(Qt::NoFocus);
        connect(btn, &QPushButton::clicked, this, [this, i]() {
            setCurrentIndex(i, true);
            emit tabClicked(i);
        });
        m_buttons.append(btn);
        layout->addWidget(btn);
    }

    m_indicator->lower();
    refreshButtonStyles();
}

void SlidingTabBar::setCurrentIndex(int index, bool animate)
{
    if (index < -1 || index >= m_buttons.size())
        return;
    m_currentIndex = index;
    refreshButtonStyles();
    updateIndicator(animate);
}

void SlidingTabBar::setButtonText(int index, const QString &text)
{
    if (index < 0 || index >= m_buttons.size())
        return;
    m_buttons.at(index)->setText(text);
    QTimer::singleShot(0, this, [this]() { updateIndicator(false); });
}

void SlidingTabBar::setButtonToolTip(int index, const QString &tip)
{
    if (index >= 0 && index < m_buttons.size())
        m_buttons.at(index)->setToolTip(tip);
}

void SlidingTabBar::setActiveDot(int index, bool active)
{
    if (index < 0 || index >= m_activeDots.size())
        return;
    m_activeDots[index] = active;
    refreshButtonStyles();
}

void SlidingTabBar::applyTheme(bool dark)
{
    m_dark = dark;
    refreshButtonStyles();
    updateIndicator(false);
}

void SlidingTabBar::resizeEvent(QResizeEvent *event)
{
    QFrame::resizeEvent(event);
    updateIndicator(false);
}

void SlidingTabBar::showEvent(QShowEvent *event)
{
    QFrame::showEvent(event);
    QTimer::singleShot(0, this, [this]() { updateIndicator(false); });
}

void SlidingTabBar::updateIndicator(bool animate)
{
    if (!m_indicator)
        return;
    if (m_currentIndex < 0 || m_currentIndex >= m_buttons.size()) {
        m_indicator->hide();
        return;
    }

    QPushButton *target = m_buttons.at(m_currentIndex);
    const QRect rect = target->geometry();
    if (rect.width() <= 0 || rect.height() <= 0)
        return;

    m_indicator->show();
    m_indicator->lower();
    for (QPushButton *btn : m_buttons)
        btn->raise();

    if (!animate || !m_anim || !m_indicator->isVisible() || m_indicator->geometry().width() <= 0) {
        if (m_anim)
            m_anim->stop();
        m_indicator->setGeometry(rect);
        return;
    }

    m_anim->stop();
    m_anim->setStartValue(m_indicator->geometry());
    m_anim->setEndValue(rect);
    m_anim->start();
}

void SlidingTabBar::refreshButtonStyles()
{
    const QString activeFg = m_dark ? QStringLiteral("#FAFAFA") : QStringLiteral("#09090B");
    const QString idleFg = m_dark ? QStringLiteral("#A1A1AA") : QStringLiteral("#71717A");
    const QString hoverFg = m_dark ? QStringLiteral("#E4E4E7") : QStringLiteral("#18181B");
    const QString dotColor = m_dark ? QStringLiteral("#34D399") : QStringLiteral("#059669");

    for (int i = 0; i < m_buttons.size(); ++i) {
        const bool selected = (i == m_currentIndex);
        const bool lit = m_activeDots.at(i);
        const QString fg = lit ? dotColor : (selected ? activeFg : idleFg);
        const QString weight = (selected || lit) ? QStringLiteral("700") : QStringLiteral("600");
        m_buttons.at(i)->setStyleSheet(
            QStringLiteral("QPushButton { background: transparent; border: none; border-radius: 7px;"
                           " padding: 0 11px; font-size: 11px; font-weight: %1; color: %2; }"
                           "QPushButton:hover { color: %3; }")
                .arg(weight, fg, lit ? dotColor : hoverFg));
    }
}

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

    // 标题栏：色点 + 名称 + 全圆角状态药丸 + 右侧全圆角单位药丸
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

    m_badge = new PillBadge(defaultBadge, this);
    m_badge->setFontPointSize(8.0, QFont::DemiBold);
    m_badge->setPadding(9, 2);
    head->addWidget(m_badge, 0, Qt::AlignVCenter);

    head->addStretch();

    m_unitBadge = new PillBadge(unit, this);
    m_unitBadge->setFontPointSize(8.0, QFont::DemiBold);
    m_unitBadge->setPadding(8, 2);
    head->addWidget(m_unitBadge, 0, Qt::AlignVCenter);
    layout->addLayout(head);

    // 数值行：主读数 + 全圆角趋势药丸 + 统计范围
    auto *readout = new QHBoxLayout;
    readout->setContentsMargins(0, 2, 0, 2);
    readout->setSpacing(10);

    m_value = new QLabel(QStringLiteral("--"), this);
    m_value->setObjectName(QStringLiteral("monitorCardValue"));
    QFont valueFont;
    valueFont.setFamilies({QStringLiteral("Inter"), QStringLiteral("HarmonyOS Sans SC"),
                           QStringLiteral("Segoe UI Variable Display")});
    valueFont.setPointSizeF(primary ? 23.0 : 19.5);
    valueFont.setWeight(QFont::DemiBold);
    valueFont.setStyleStrategy(QFont::PreferAntialias);
    valueFont.setHintingPreference(QFont::PreferNoHinting);
    valueFont.setLetterSpacing(QFont::PercentageSpacing, 97.5);
    valueFont.setFeature(QFont::Tag("tnum"), 1);
    m_value->setFont(valueFont);
    m_value->setStyleSheet(QStringLiteral("color:%1;background:transparent;").arg(color.name()));
    m_value->setTextInteractionFlags(Qt::TextSelectableByMouse);
    readout->addWidget(m_value, 0, Qt::AlignBaseline);

    m_delta = new PillBadge(QStringLiteral("—"), this);
    m_delta->setFontPointSize(8.0, QFont::DemiBold);
    m_delta->setPadding(8, 2);
    readout->addWidget(m_delta, 0, Qt::AlignVCenter);

    readout->addStretch();

    m_range = new QLabel(primary ? QStringLiteral("最小 --  ·  均值 --  ·  最大 --")
                                 : QStringLiteral("-- ~ --"),
                         this);
    m_range->setObjectName(QStringLiteral("fieldCaption"));
    readout->addWidget(m_range, 0, Qt::AlignVCenter);
    layout->addLayout(readout);

    // 示波曲线区（默认固定最耐看的渐变域风格）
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
    refreshUnitStyle();
    refreshDeltaStyle(0);
}

void ChannelCard::paintEvent(QPaintEvent *event)
{
    QFrame::paintEvent(event);

    // 卡片顶部极细通道主题色极光细边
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
    core.setAlpha(m_dark ? 185 : 155);
    lineGrad.setColorAt(0.0, edge);
    lineGrad.setColorAt(0.18, core);
    lineGrad.setColorAt(0.82, core);
    lineGrad.setColorAt(1.0, edge);

    p.setPen(Qt::NoPen);
    p.setBrush(lineGrad);
    p.drawRoundedRect(QRectF(marginX, 1.0, barW, 2.0), 1.0, 1.0);
}

QString ChannelCard::formatNum(double value) const
{
    if (!std::isfinite(value))
        return QStringLiteral("--");
    if (m_decimals <= 0)
        return QString::number(qRound(value));
    return QString::number(value, 'f', m_decimals);
}

void ChannelCard::refreshUnitStyle()
{
    if (!m_unitBadge)
        return;
    if (m_dark) {
        m_unitBadge->setColors(QColor(255, 255, 255, 16), QColor(161, 161, 170),
                               QColor(255, 255, 255, 24));
    } else {
        m_unitBadge->setColors(QColor(244, 244, 245), QColor(113, 113, 122),
                               QColor(228, 228, 231));
    }
}

void ChannelCard::refreshBadgeStyle()
{
    if (!m_badge)
        return;

    if (m_badgeOk) {
        if (m_dark)
            m_badge->setColors(QColor(16, 185, 129, 36), QColor(52, 211, 153), QColor(16, 185, 129, 72));
        else
            m_badge->setColors(QColor(16, 185, 129, 26), QColor(4, 120, 87), QColor(16, 185, 129, 62));
    } else if (m_badgeWarn) {
        if (m_dark)
            m_badge->setColors(QColor(245, 158, 11, 38), QColor(251, 191, 36), QColor(245, 158, 11, 76));
        else
            m_badge->setColors(QColor(245, 158, 11, 28), QColor(180, 83, 9), QColor(245, 158, 11, 66));
    } else {
        if (m_dark)
            m_badge->setColors(QColor(255, 255, 255, 16), QColor(161, 161, 170), QColor(255, 255, 255, 26));
        else
            m_badge->setColors(QColor(244, 244, 245), QColor(113, 113, 122), QColor(228, 228, 231));
    }
}

void ChannelCard::refreshDeltaStyle(int sign)
{
    if (!m_delta || m_lastDeltaSign == sign)
        return;
    m_lastDeltaSign = sign;

    if (sign > 0) {
        if (m_dark)
            m_delta->setColors(QColor(16, 185, 129, 34), QColor(52, 211, 153));
        else
            m_delta->setColors(QColor(16, 185, 129, 24), QColor(4, 120, 87));
    } else if (sign < 0) {
        if (m_dark)
            m_delta->setColors(QColor(244, 63, 94, 36), QColor(251, 113, 133));
        else
            m_delta->setColors(QColor(244, 63, 94, 24), QColor(190, 18, 60));
    } else {
        if (m_dark)
            m_delta->setColors(QColor(255, 255, 255, 16), QColor(161, 161, 170));
        else
            m_delta->setColors(QColor(244, 244, 245), QColor(113, 113, 122));
    }
}

void ChannelCard::setStatusBadge(const QString &text, bool ok, bool warn)
{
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
    refreshUnitStyle();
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

    // 顶部示波控制台工具栏：左侧标题 + 全圆角帧数药丸，右侧两组同款弹性滑动 Tab
    auto *head = new QHBoxLayout;
    head->setContentsMargins(2, 0, 2, 2);
    head->setSpacing(10);

    auto *title = new QLabel(QStringLiteral("多通道实时波形"), this);
    title->setObjectName(QStringLiteral("sectionTitle"));
    head->addWidget(title);

    m_summary = new PillBadge(QStringLiteral("等待设备数据…"), this);
    m_summary->setFontPointSize(8.5, QFont::DemiBold);
    m_summary->setPadding(10, 3);
    head->addWidget(m_summary, 0, Qt::AlignVCenter);
    head->addStretch();

    // Tab 组 1：时间窗（1m | 5m | 15m | 全部），带弹性滑动底托
    m_windowTabs = new SlidingTabBar(
        {QStringLiteral("1m"), QStringLiteral("5m"), QStringLiteral("15m"), QStringLiteral("全部")},
        this);
    m_windowTabs->setCurrentIndex(1, false);
    connect(m_windowTabs, &SlidingTabBar::tabClicked, this, [this](int idx) {
        static constexpr double kWindows[] = {60.0, 300.0, 900.0, 0.0};
        if (idx >= 0 && idx < 4)
            onWindowSecondsSelected(kWindows[idx]);
    });
    head->addWidget(m_windowTabs);

    // Tab 组 2：曲线控制（平滑 | 定格 | 清空），同款弹性滑动动效 Tab
    m_actionTabs = new SlidingTabBar(
        {QStringLiteral("平滑"), QStringLiteral("定格"), QStringLiteral("清空")},
        this);
    m_actionTabs->setCurrentIndex(-1, false);
    m_actionTabs->setButtonToolTip(0, QStringLiteral("切换样条平滑 / 原始折线"));
    m_actionTabs->setButtonToolTip(1, QStringLiteral("定格当前波形查看细节，后台照常记录数据"));
    m_actionTabs->setButtonToolTip(2, QStringLiteral("清空当前所有通道历史曲线"));
    connect(m_actionTabs, &SlidingTabBar::tabClicked, this, &MonitorPage::onActionTabClicked);
    head->addWidget(m_actionTabs);

    layout->addLayout(head);

    // 黄金 2 + 3 精密仪表盘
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

    refreshSummaryStyle();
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

void MonitorPage::onActionTabClicked(int index)
{
    if (index == 0) {
        m_smooth = !m_smooth;
        for (ChannelCard *card : m_cards) {
            if (card->plot())
                card->plot()->setSmooth(m_smooth);
        }
        m_actionTabs->setActiveDot(0, m_smooth);
        if (!m_smooth) {
            // 关闭平滑时若“定格”开着则滑到定格，否则留停片刻回位
            if (m_paused)
                m_actionTabs->setCurrentIndex(1, true);
        }
    } else if (index == 1) {
        m_paused = !m_paused;
        m_actionTabs->setButtonText(1, m_paused ? QStringLiteral("恢复") : QStringLiteral("定格"));
        m_actionTabs->setActiveDot(1, m_paused);
        if (!m_paused) {
            if (m_dirty)
                rebuild();
            if (m_smooth)
                m_actionTabs->setCurrentIndex(0, true);
        }
    } else if (index == 2) {
        clearHistory();
        // 滑块滑到“清空”完成视觉反馈后，若当前有激活开关则平滑滑回该开关
        QTimer::singleShot(320, this, [this]() {
            if (!m_actionTabs)
                return;
            if (m_paused)
                m_actionTabs->setCurrentIndex(1, true);
            else if (m_smooth)
                m_actionTabs->setCurrentIndex(0, true);
        });
    }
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

    if (!isVisible() || m_paused) {
        m_dirty = true;
        if (m_paused) {
            m_summary->setText(QStringLiteral("已定格 · 后台 %1 帧")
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

void MonitorPage::refreshSummaryStyle()
{
    if (!m_summary)
        return;
    if (m_dark)
        m_summary->setColors(QColor(255, 255, 255, 16), QColor(161, 161, 170), QColor(255, 255, 255, 26));
    else
        m_summary->setColors(QColor(244, 244, 245), QColor(113, 113, 122), QColor(228, 228, 231));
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
    refreshSummaryStyle();
    if (m_windowTabs)
        m_windowTabs->applyTheme(dark);
    if (m_actionTabs)
        m_actionTabs->applyTheme(dark);
    for (ChannelCard *card : m_cards)
        card->applyTheme(dark);
}
