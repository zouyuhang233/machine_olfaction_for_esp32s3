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

QColor phaseMarkerColor(const QString &phase, bool dark)
{
    if (phase == QStringLiteral("baseline"))
        return dark ? QColor(0x38, 0xBD, 0xF8) : QColor(0x02, 0x84, 0xC7); // 清透蓝
    if (phase == QStringLiteral("exposure"))
        return dark ? QColor(0x34, 0xD3, 0x99) : QColor(0x05, 0x96, 0x69); // 翠绿
    if (phase == QStringLiteral("recovery"))
        return dark ? QColor(0xFB, 0xBF, 0x24) : QColor(0xD9, 0x77, 0x06); // 琥珀橙
    return dark ? QColor(0xA1, 0xA1, 0xAA) : QColor(0x71, 0x71, 0x7A);     // 结束/其它 中性灰
}

QColor tmStepColor(int stepIdx)
{
    static const QColor kColors[] = {
        QColor(0x3B, 0x82, 0xF6), // 200°C 蓝
        QColor(0x06, 0xB6, 0xD4), // 260°C 青
        QColor(0x10, 0xB9, 0x81), // 320°C 绿
        QColor(0xF5, 0x9E, 0x0B), // 380°C 橙
        QColor(0xF9, 0x73, 0x16),
        QColor(0xEF, 0x44, 0x44),
    };
    return kColors[qMax(0, stepIdx) % 6];
}

int defaultTmStepFor(const QVector<int> &temps)
{
    // 默认优先选中 320°C 或 300°C 主参考温阶，贴近传统单点阻值量级
    for (int i = 0; i < temps.size(); ++i) {
        if (temps.at(i) == 320 || temps.at(i) == 300)
            return i;
    }
    return temps.isEmpty() ? 0 : temps.size() / 2;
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
    QFont f(QStringLiteral("Microsoft YaHei UI"));
    f.setPointSizeF(8.5);
    f.setWeight(QFont::DemiBold);
    f.setStyleStrategy(QFont::PreferAntialias);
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

void SlidingTabBar::setCompact(bool compact)
{
    setFixedHeight(compact ? 26 : 34);
    if (auto *lay = layout())
        lay->setContentsMargins(compact ? 2 : 3, compact ? 2 : 3, compact ? 2 : 3, compact ? 2 : 3);
    for (QPushButton *btn : m_buttons)
        btn->setFixedHeight(compact ? 22 : 28);
    refreshButtonStyles();
    QTimer::singleShot(0, this, [this]() { updateIndicator(false); });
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

    const bool compact = (maximumHeight() <= 28);
    const QString padCss = compact ? QStringLiteral("0 7px") : QStringLiteral("0 11px");
    const QString fontCss = compact ? QStringLiteral("10.5px") : QStringLiteral("11px");

    for (int i = 0; i < m_buttons.size(); ++i) {
        const bool selected = (i == m_currentIndex);
        const bool lit = m_activeDots.at(i);
        const QString fg = lit ? dotColor : (selected ? activeFg : idleFg);
        const QString weight = (selected || lit) ? QStringLiteral("700") : QStringLiteral("600");
        m_buttons.at(i)->setStyleSheet(
            QStringLiteral("QPushButton { background: transparent; border: none; border-radius: 6px;"
                           " padding: %4; font-size: %5; font-weight: %1; color: %2; }"
                           "QPushButton:hover { color: %3; }")
                .arg(weight, fg, lit ? dotColor : hoverFg, padCss, fontCss));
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

    m_dot = new QLabel(this);
    m_dot->setFixedSize(8, 8);
    m_dot->setStyleSheet(QStringLiteral("background:%1;border-radius:4px;").arg(color.name()));
    head->addWidget(m_dot, 0, Qt::AlignVCenter);

    auto *titleLabel = new QLabel(title, this);
    titleLabel->setObjectName(QStringLiteral("monitorCardTitle"));
    head->addWidget(titleLabel, 0, Qt::AlignVCenter);

    m_badge = new PillBadge(defaultBadge, this);
    m_badge->setFontPointSize(8.0, QFont::DemiBold);
    m_badge->setPadding(9, 2);
    head->addWidget(m_badge, 0, Qt::AlignVCenter);

    head->addStretch();

    // 标题栏右侧微型温度切换槽（仅多步温调时显示，与 CO2 卡片保持像素级等高对齐）
    m_tmTabsHost = new QHBoxLayout;
    m_tmTabsHost->setContentsMargins(0, 0, 0, 0);
    m_tmTabsHost->setSpacing(0);
    head->addLayout(m_tmTabsHost);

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

void ChannelCard::setUnitText(const QString &unit)
{
    if (m_unitBadge)
        m_unitBadge->setText(unit);
}

void ChannelCard::setAccentColor(const QColor &color)
{
    if (!color.isValid() || m_color == color)
        return;
    m_color = color;
    if (m_dot)
        m_dot->setStyleSheet(QStringLiteral("background:%1;border-radius:4px;").arg(color.name()));
    if (m_value)
        m_value->setStyleSheet(QStringLiteral("color:%1;background:transparent;").arg(color.name()));
    if (m_plot)
        m_plot->setPrimaryColor(color);
    update();
}

void ChannelCard::setTmStepsConfig(const QVector<int> &temps, int defaultIndex)
{
    if (m_tmTemps == temps)
        return;
    m_tmTemps = temps;

    if (m_tmTabs) {
        m_tmTabsHost->removeWidget(m_tmTabs);
        m_tmTabs->deleteLater();
        m_tmTabs = nullptr;
    }

    if (temps.size() <= 1) {
        m_tmStepIndex = 0;
        return;
    }

    QStringList labels;
    for (int t : temps)
        labels << QStringLiteral("%1°").arg(t);

    m_tmTabs = new SlidingTabBar(labels, this);
    m_tmTabs->setCompact(true);
    m_tmTabs->applyTheme(m_dark);
    m_tmStepIndex = qBound(0, defaultIndex, temps.size() - 1);
    m_tmTabs->setCurrentIndex(m_tmStepIndex, false);
    for (int i = 0; i < temps.size(); ++i) {
        m_tmTabs->setButtonToolTip(i, QStringLiteral("切换到 %1°C 温阶气体电阻曲线 (kΩ)").arg(temps.at(i)));
    }
    connect(m_tmTabs, &SlidingTabBar::tabClicked, this, [this](int idx) {
        if (m_tmStepIndex == idx)
            return;
        m_tmStepIndex = idx;
        emit tmStepChanged(idx);
    });
    m_tmTabsHost->addWidget(m_tmTabs, 0, Qt::AlignVCenter);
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
    if (m_tmTabs)
        m_tmTabs->applyTheme(dark);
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

    connect(gasCard, &ChannelCard::tmStepChanged, this, [this](int) {
        rebuildGasCard();
        refreshReadouts();
    });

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
    m_phaseMarkers.clear();
    m_dirty = false;
    for (ChannelCard *card : m_cards) {
        card->clearData();
        card->setReadout(qQNaN(), qQNaN(), qQNaN(), qQNaN(), qQNaN());
    }
    m_summary->setText(QStringLiteral("已清空 · 等待新数据…"));
}

void MonitorPage::addPhaseMarker(const QString &label, const QString &phase)
{
    const double x = (m_history && m_history->count() > 0) ? m_history->lastSeconds() : 0.0;
    if (!m_phaseMarkers.isEmpty() && m_phaseMarkers.last().x > x + 60.0)
        m_phaseMarkers.clear();
    constexpr int kMaxPhaseMarkers = 60;
    if (m_phaseMarkers.size() >= kMaxPhaseMarkers)
        m_phaseMarkers.remove(0, m_phaseMarkers.size() - kMaxPhaseMarkers + 1);

    m_phaseMarkers.append(PhaseMarker{x, label, phase});
    const QColor color = phaseMarkerColor(phase, m_dark);
    for (ChannelCard *card : m_cards) {
        if (card->plot())
            card->plot()->addMarker(x, label, color);
    }
}

void MonitorPage::syncPhaseMarkers()
{
    if (m_cards.isEmpty())
        return;
    if (m_history && m_history->count() > 0 && !m_phaseMarkers.isEmpty()
        && m_phaseMarkers.last().x > m_history->lastSeconds() + 60.0) {
        m_phaseMarkers.clear();
    }
    for (ChannelCard *card : m_cards) {
        ChannelPlot *plot = card->plot();
        if (!plot)
            continue;
        plot->clearMarkers();
        for (const PhaseMarker &m : m_phaseMarkers)
            plot->addMarker(m.x, m.label, phaseMarkerColor(m.phase, m_dark));
    }
}

void MonitorPage::syncGasTmConfig()
{
    if (!m_history || m_history->count() == 0 || m_cards.isEmpty())
        return;
    const SensorPoint &latest = m_history->at(m_history->count() - 1);
    QVector<int> temps;
    if (latest.tmSteps.size() > 1) {
        temps.reserve(latest.tmSteps.size());
        for (const TmStepPoint &st : latest.tmSteps)
            temps.append(st.tempC);
    }
    if (temps != m_tmTemps) {
        m_tmTemps = temps;
        m_cards.at(0)->setTmStepsConfig(m_tmTemps, defaultTmStepFor(m_tmTemps));
        rebuildGasCard();
    }
}

void MonitorPage::rebuildGasCard()
{
    if (m_cards.isEmpty())
        return;
    ChannelCard *gasCard = m_cards.at(0);
    ChannelPlot *plot = gasCard->plot();
    if (!plot)
        return;

    plot->clearOverlays();
    gasCard->setUnitText(QStringLiteral("kΩ"));

    if (!m_history || m_history->count() == 0) {
        gasCard->clearData();
        return;
    }

    const int n = m_history->count();
    const double lastSec = m_history->lastSeconds();
    const double minSec = m_windowSeconds > 0.0 ? (lastSec - m_windowSeconds) : -1e18;

    if (m_tmTemps.size() > 1) {
        const int stepIdx = qBound(0, gasCard->tmStepIndex(), m_tmTemps.size() - 1);
        gasCard->setAccentColor(tmStepColor(stepIdx));
        plot->setHoverMeta(QStringLiteral("气体电阻 %1°C").arg(m_tmTemps.at(stepIdx)), QStringLiteral("kΩ"));

        QVector<QPointF> pts;
        pts.reserve(n);
        for (int i = 0; i < n; ++i) {
            const double x = m_history->secondsAt(i);
            if (x < minSec)
                continue;
            const SensorPoint &pt = m_history->at(i);
            if (stepIdx < pt.tmSteps.size() && pt.tmSteps.at(stepIdx).ok && std::isfinite(pt.tmSteps.at(stepIdx).rs))
                pts.append(QPointF(x, pt.tmSteps.at(stepIdx).rs));
        }
        gasCard->setPoints(pts);
    } else {
        gasCard->setAccentColor(QColor(0x10, 0xB9, 0x81));
        plot->setHoverMeta(QStringLiteral("气体电阻 Rs"), QStringLiteral("kΩ"));

        QVector<QPointF> pts;
        pts.reserve(n);
        for (int i = 0; i < n; ++i) {
            const double x = m_history->secondsAt(i);
            if (x < minSec)
                continue;
            const double y = m_history->at(i).gas;
            if (std::isfinite(y))
                pts.append(QPointF(x, y));
        }
        gasCard->setPoints(pts);
    }
}

void MonitorPage::appendGasSample(double x, const SensorPoint &point)
{
    if (m_cards.isEmpty())
        return;
    ChannelCard *gasCard = m_cards.at(0);

    if (m_tmTemps.size() > 1) {
        const int stepIdx = qBound(0, gasCard->tmStepIndex(), m_tmTemps.size() - 1);
        if (stepIdx < point.tmSteps.size()) {
            const TmStepPoint &st = point.tmSteps.at(stepIdx);
            if (st.ok && std::isfinite(st.rs))
                gasCard->appendPoint(x, st.rs);
        }
        return;
    }

    if (std::isfinite(point.gas))
        gasCard->appendPoint(x, point.gas);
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

    syncGasTmConfig();
    appendGasSample(x, point);
    for (int ch = 1; ch < m_cards.size(); ++ch) {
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
    syncGasTmConfig();
    rebuildGasCard();
    for (int ch = 1; ch < m_cards.size(); ++ch) {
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
    syncPhaseMarkers();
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

    const int stepIdx = (!m_cards.isEmpty() && m_tmTemps.size() > 1)
        ? qBound(0, m_cards.at(0)->tmStepIndex(), m_tmTemps.size() - 1)
        : -1;
    const auto gasValueOf = [this, stepIdx](const SensorPoint &pt) -> double {
        if (stepIdx >= 0 && stepIdx < pt.tmSteps.size()) {
            const TmStepPoint &st = pt.tmSteps.at(stepIdx);
            return st.ok ? st.rs : qQNaN();
        }
        return pt.gas;
    };

    for (int ch = 0; ch < m_cards.size(); ++ch) {
        double lo = 1e300;
        double hi = -1e300;
        double sum = 0.0;
        int validCount = 0;
        for (int i = 0; i < n; ++i) {
            if (m_history->secondsAt(i) < minSec)
                continue;
            const double y = (ch == 0) ? gasValueOf(m_history->at(i)) : channelValue(m_history->at(i), ch);
            if (!std::isfinite(y))
                continue;
            if (y < lo) lo = y;
            if (y > hi) hi = y;
            sum += y;
            ++validCount;
        }
        const double curVal = (ch == 0) ? gasValueOf(latest) : channelValue(latest, ch);
        const double refVal = (ch == 0) ? gasValueOf(m_history->at(refIdx)) : channelValue(m_history->at(refIdx), ch);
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
    syncPhaseMarkers();
}
