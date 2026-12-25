#include "MainWindow.h"
#include "ModernCombo.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>
#endif

#include <QApplication>
#include <QButtonGroup>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QEnterEvent>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QGridLayout>
#include <QResizeEvent>
#include <QShortcut>
#include <QShowEvent>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QStringList>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QProcess>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPainter>
#include <QProgressBar>
#include <QPropertyAnimation>
#include <QRegularExpression>
#include <QPushButton>
#include <QScrollBar>
#include <QSerialPortInfo>
#include <QStackedWidget>
#include <QSettings>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QVariantAnimation>
#include <QtMath>
#include <cmath>
#include <QTabBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

namespace {
// 侧栏固定宽度（设计基准像素）：不跟随拖动变化，只随界面整体缩放
constexpr int kSidebarWidth = 224;

QString stateColor(bool dark, bool connected)
{
    if (connected) return dark ? QStringLiteral("#34D399") : QStringLiteral("#059669");
    return dark ? QStringLiteral("#FBBF24") : QStringLiteral("#D97706");
}

void makePointer(QPushButton *button)
{
    button->setCursor(Qt::PointingHandCursor);
}

// 轻量级自绘呼吸光点：彻底替代高 CPU 占用的 QGraphicsDropShadowEffect，
// 以抗锯齿双层径向光晕呈现仪器级脉冲质感（CPU 占用 < 0.05%）。
class BreathingDot : public QWidget
{
public:
    explicit BreathingDot(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        m_timer = new QTimer(this);
        m_timer->setInterval(40); // 25fps 极其顺滑且超低功耗
        connect(m_timer, &QTimer::timeout, this, [this]() {
            m_phase += 0.036;
            if (m_phase >= 1.0)
                m_phase -= 1.0;
            update();
        });
    }

    void setState(const QColor &color, bool breathing)
    {
        m_color = color;
        m_breathing = breathing;
        if (breathing) {
            if (!m_timer->isActive())
                m_timer->start();
        } else {
            m_timer->stop();
            m_phase = 0.0;
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QPointF center(width() * 0.5, height() * 0.5);
        const qreal maxR = qMin(width(), height()) * 0.5;
        const qreal coreR = qMax(3.2, maxR * 0.44);

        if (m_breathing) {
            // 向外柔和扩散消散的脉冲波环
            const qreal ringR = coreR + (maxR - coreR - 0.5) * m_phase;
            QColor halo = m_color;
            halo.setAlphaF(0.48 * (1.0 - m_phase));
            p.setPen(Qt::NoPen);
            p.setBrush(halo);
            p.drawEllipse(center, ringR, ringR);
        } else {
            QColor soft = m_color;
            soft.setAlpha(45);
            p.setPen(Qt::NoPen);
            p.setBrush(soft);
            p.drawEllipse(center, coreR + 2.2, coreR + 2.2);
        }

        // 晶莹实心内核
        p.setPen(Qt::NoPen);
        p.setBrush(m_color);
        p.drawEllipse(center, coreR, coreR);

        // 顶部微小高光点
        p.setBrush(QColor(255, 255, 255, 110));
        p.drawEllipse(center + QPointF(-coreR * 0.28, -coreR * 0.28),
                      coreR * 0.28, coreR * 0.28);
    }

private:
    QColor m_color{0xD9, 0x77, 0x06};
    bool m_breathing = false;
    qreal m_phase = 0.0;
    QTimer *m_timer = nullptr;
};

// 左侧导航栏弹性滑动底托：圆角翡翠玻璃垫 + 左侧 3px 发光指示竖条
class RailIndicatorWidget : public QFrame
{
public:
    explicit RailIndicatorWidget(QWidget *parent = nullptr)
        : QFrame(parent)
    {
        setFrameShape(QFrame::NoFrame);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setAutoFillBackground(false);
    }

    void setDark(bool dark)
    {
        m_dark = dark;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const QColor bg = m_dark ? QColor(255, 255, 255, 24) : QColor(24, 24, 27, 20);
        const QColor bd = m_dark ? QColor(255, 255, 255, 42) : QColor(24, 24, 27, 36);
        p.setPen(QPen(bd, 1.0));
        p.setBrush(bg);
        p.drawRoundedRect(r, 11.0, 11.0);

        // 左侧 3px 极简单色指示光条（白底炭黑 / 暗底纯白）
        p.setPen(Qt::NoPen);
        p.setBrush(m_dark ? QColor(244, 244, 245) : QColor(24, 24, 27));
        const qreal barH = qMax(12.0, r.height() * 0.46);
        p.drawRoundedRect(QRectF(r.left() + 1.5, r.center().y() - barH * 0.5, 3.0, barH), 1.5, 1.5);
    }

private:
    bool m_dark = false;
};

// 实时日志终端语义语法高亮器（只在新增行增量执行，极低开销）
class LogSyntaxHighlighter : public QSyntaxHighlighter
{
public:
    explicit LogSyntaxHighlighter(QTextDocument *parent)
        : QSyntaxHighlighter(parent)
    {
        rebuildFormats(false);
    }

    void setDark(bool dark)
    {
        if (m_dark == dark)
            return;
        rebuildFormats(dark);
        rehighlight();
    }

protected:
    void highlightBlock(const QString &text) override
    {
        for (const Rule &rule : m_rules) {
            auto it = rule.pattern.globalMatch(text);
            while (it.hasNext()) {
                const QRegularExpressionMatch m = it.next();
                setFormat(m.capturedStart(), m.capturedLength(), rule.format);
            }
        }
    }

private:
    struct Rule
    {
        QRegularExpression pattern;
        QTextCharFormat format;
    };

    void rebuildFormats(bool dark)
    {
        m_dark = dark;
        m_rules.clear();

        auto addRule = [this](const QString &expr, const QColor &color, bool bold = false) {
            Rule r;
            r.pattern = QRegularExpression(expr);
            r.format.setForeground(color);
            if (bold)
                r.format.setFontWeight(QFont::DemiBold);
            m_rules.append(r);
        };

        // 1) [HH:mm:ss] 时间戳
        addRule(QStringLiteral(R"(^\[\d{2}:\d{2}:\d{2}\])"),
                dark ? QColor(0x64, 0x74, 0x8B) : QColor(0x94, 0xA3, 0xB8));
        // 2) 传感器核心通道读数（Rs / CO2 / NH3）
        addRule(QStringLiteral(R"(\bRs\s+[-+0-9.]+\s*kΩ)"),
                dark ? QColor(0x34, 0xD3, 0x99) : QColor(0x04, 0x78, 0x57), true);
        addRule(QStringLiteral(R"(\bCO2\s+[-+0-9.]+\s*ppm)"),
                dark ? QColor(0xFB, 0xBF, 0x24) : QColor(0xB4, 0x53, 0x09), true);
        addRule(QStringLiteral(R"(\b(?:NH3|MQ-137)\s+[-+0-9.]+\s*kΩ)"),
                dark ? QColor(0xC0, 0x84, 0xFC) : QColor(0x7C, 0x3A, 0xED), true);
        // 3) 温湿压数值
        addRule(QStringLiteral(R"(\b[THP]\s+[-+0-9.]+\s*(?:°C|%RH|hPa))"),
                dark ? QColor(0x38, 0xBD, 0xF8) : QColor(0x03, 0x69, 0xA1));
        // 4) 帧编号 #1234
        addRule(QStringLiteral(R"(#\d+)"),
                dark ? QColor(0x94, 0xA3, 0xB8) : QColor(0x64, 0x74, 0x8B));
        // 5) 成功 / 握手 / 已连接
        addRule(QStringLiteral(R"((?:设备握手成功|已连接|连接成功|已入库|补传完成|正常|在线))"),
                dark ? QColor(0x34, 0xD3, 0x99) : QColor(0x05, 0x96, 0x69), true);
        // 6) 警告 / 预热 / 扫描
        addRule(QStringLiteral(R"((?:警告|预热中|预热\s*\d+\s*s|未接入|待标定|等待连接))"),
                dark ? QColor(0xFB, 0xBF, 0x24) : QColor(0xD9, 0x77, 0x06), true);
        // 7) 错误 / 失败 / 异常
        addRule(QStringLiteral(R"((?:失败|错误|异常|未找到|断开连接|ESP_FAIL))"),
                dark ? QColor(0xFB, 0x71, 0x85) : QColor(0xE1, 0x1D, 0x48), true);
    }

    bool m_dark = false;
    QVector<Rule> m_rules;
};

// 自绘透明毛玻璃底板：QSS 的半透明 child frame 在 Windows 上不稳定，
// 这里直接画圆角渐变与高光，保证浅色/深色主题下都能看清浮窗边界。
class KeypadGlassPanel : public QFrame
{
public:
    explicit KeypadGlassPanel(QWidget *parent = nullptr)
        : QFrame(parent)
    {
        setFrameShape(QFrame::NoFrame);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAutoFillBackground(false);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const bool dark = property("glassDark").toBool();
        const qreal radius = qMax(8, property("glassRadius").toInt());
        const QRectF panel = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);

        QLinearGradient fill(panel.topLeft(), panel.bottomRight());
        if (dark) {
            fill.setColorAt(0.0, QColor(42, 51, 68, 238));
            fill.setColorAt(0.55, QColor(29, 37, 50, 226));
            fill.setColorAt(1.0, QColor(18, 25, 36, 214));
        } else {
            fill.setColorAt(0.0, QColor(252, 254, 255, 238));
            fill.setColorAt(0.55, QColor(235, 241, 249, 222));
            fill.setColorAt(1.0, QColor(217, 228, 242, 205));
        }

        painter.setPen(QPen(dark ? QColor(255, 255, 255, 44)
                                : QColor(255, 255, 255, 248), 1.0));
        painter.setBrush(fill);
        painter.drawRoundedRect(panel, radius, radius);

        QLinearGradient gloss(panel.topLeft(), QPointF(panel.left(), panel.top() + panel.height() * 0.48));
        gloss.setColorAt(0.0, dark ? QColor(255, 255, 255, 24) : QColor(255, 255, 255, 110));
        gloss.setColorAt(1.0, QColor(255, 255, 255, 0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(gloss);
        painter.drawRoundedRect(panel.adjusted(1.0, 1.0, -1.0, -panel.height() * 0.48),
                                qMax(7.0, radius - 1.0), qMax(7.0, radius - 1.0));

        // 顶部拖动把手
        const qreal gripWidth = 22.0;
        painter.setPen(Qt::NoPen);
        painter.setBrush(dark ? QColor(255, 255, 255, 62) : QColor(16, 24, 40, 58));
        painter.drawRoundedRect(QRectF(panel.center().x() - gripWidth / 2.0,
                                       panel.top() + 7.0, gripWidth, 3.0),
                                1.5, 1.5);
    }
};

QString scaleStyleSheet(const QString &sheet, double scale)
{
    if (qFuzzyCompare(scale, 1.0))
        return sheet;

    static const QRegularExpression pxValue(QStringLiteral("(\\d+(?:\\.\\d+)?)px"));
    QString scaled;
    scaled.reserve(sheet.size() + 256);
    int last = 0;
    auto it = pxValue.globalMatch(sheet);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        scaled += sheet.mid(last, match.capturedStart() - last);
        scaled += QString::number(qMax(1, qRound(match.captured(1).toDouble() * scale)));
        scaled += QStringLiteral("px");
        last = match.capturedEnd();
    }
    scaled += sheet.mid(last);
    return scaled;
}

// 手绘折叠箭头：任意缩放比、任意主题下都清晰，不依赖额外图片资源。
QIcon makeChevronIcon(bool pointsLeft, const QColor &color, int size, qreal dpr)
{
    const int side = qMax(12, size);
    QPixmap pixmap(qRound(side * dpr), qRound(side * dpr));
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(color);
    pen.setWidthF(qMax(1.4, side * 0.11));
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);

    const qreal cx = side / 2.0;
    const qreal cy = side / 2.0;
    const qreal armX = side * 0.16;
    const qreal armY = side * 0.26;
    QPolygonF chevron;
    if (pointsLeft) {
        chevron << QPointF(cx + armX, cy - armY)
                << QPointF(cx - armX, cy)
                << QPointF(cx + armX, cy + armY);
    } else {
        chevron << QPointF(cx - armX, cy - armY)
                << QPointF(cx + armX, cy)
                << QPointF(cx - armX, cy + armY);
    }
    painter.drawPolyline(chevron);
    painter.end();
    return QIcon(pixmap);
}
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_ble(new BleClient(this))
    , m_serial(new SerialClient(this))
{
    setWindowTitle(QStringLiteral("MSF-TM FFE · Food Freshness Edge System"));
    setWindowIcon(QIcon(QStringLiteral(":/assets/app_icon.png")));
    setMinimumSize(1120, 720);
    resize(1320, 820);

    QSettings settings;
    // QSettings 在注册表里把 bool 存成字符串 "true"/"false"，直接 toBool()
    // 会把 "false" 也当成 true（和 Qt 的 String->bool 规则一致），这里按字面解析
    // 注册表里的 bool 是 "true"/"false" 字符串，QVariant::toBool() 会把 "false"
    // 当成 true（非空即真），所以这里只做字符串比较
    const auto readBool = [](const QVariant &value, bool fallback) {
        if (!value.isValid())
            return fallback;
        const QString text = value.toString().trimmed().toLower();
        if (text.isEmpty())
            return fallback;
        return text == QLatin1String("true") || text == QLatin1String("1");
    };
    m_dark = readBool(settings.value(QStringLiteral("ui/dark")), false);
    // 折叠只是临时 UI 状态，不做持久化：每次启动都是展开（避免注册表里残留的
    // 旧值把面板藏起来）
    m_sidebarCollapsed = false;
    m_keypadRatioX = qBound(0.0, settings.value(QStringLiteral("ui/keypadRatioX"), 1.0).toDouble(), 1.0);
    m_keypadRatioY = qBound(0.0, settings.value(QStringLiteral("ui/keypadRatioY"), 1.0).toDouble(), 1.0);

    m_sidebarAnim = new QVariantAnimation(this);
    m_scaleTimer = new QTimer(this);
    m_scaleTimer->setSingleShot(true);
    m_scaleTimer->setInterval(110);
    connect(m_scaleTimer, &QTimer::timeout, this, &MainWindow::applyPendingScale);

    m_logTickerTimer = new QTimer(this);
    m_logTickerTimer->setSingleShot(true);
    m_logTickerTimer->setInterval(5000);
    connect(m_logTickerTimer, &QTimer::timeout, this, [this]() {
        if (m_logTicker)
            m_logTicker->hide();
    });

    buildUi();
    applyScaleMetrics();
    applyTheme();
    updateSidebarToggle();

    connect(m_ble, &BleClient::deviceDiscovered, this, &MainWindow::onDeviceDiscovered);
    connect(m_ble, &BleClient::devicesCleared, this, &MainWindow::onDevicesCleared);
    connect(m_ble, &BleClient::scanFinished, this, &MainWindow::onScanFinished);
    connect(m_ble, &BleClient::stateChanged, this, &MainWindow::onConnectionStateChanged);
    connect(m_ble, &BleClient::lineReceived, this, &MainWindow::onLineReceived);
    connect(m_ble, &BleClient::logMessage, this, &MainWindow::onBleLog);
    connect(m_serial, &SerialClient::stateChanged, this, &MainWindow::onSerialStateChanged);
    connect(m_serial, &SerialClient::lineReceived, this, &MainWindow::onSerialLineReceived);
    connect(m_serial, &SerialClient::logMessage, this, &MainWindow::onBleLog);

    onConnectionStateChanged(BleClient::State::Idle, QStringLiteral("等待连接"));
    appendLog(QStringLiteral("上位机已启动，可通过 BLE 或 USB 串口连接 Olfaction-ESP32"));
}

MainWindow::~MainWindow()
{
    if (m_modeIndicatorAnimation)
        m_modeIndicatorAnimation->stop();
    if (m_railIndicatorAnim)
        m_railIndicatorAnim->stop();
}


void MainWindow::applyNativeWindowTheme()
{
#ifdef Q_OS_WIN
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    if (!hwnd)
        return;

    const BOOL dark = m_dark ? TRUE : FALSE;
    HRESULT result = DwmSetWindowAttribute(
        hwnd, static_cast<DWMWINDOWATTRIBUTE>(20), &dark, sizeof(dark));
    if (FAILED(result)) {
        DwmSetWindowAttribute(
            hwnd, static_cast<DWMWINDOWATTRIBUTE>(19), &dark, sizeof(dark));
    }

    // Windows 11 原生标题栏背景与极简黑白窗体无缝融合
    const COLORREF captionColor = m_dark ? RGB(9, 9, 11) : RGB(246, 247, 249);
    const COLORREF textColor = m_dark ? RGB(250, 250, 250) : RGB(9, 9, 11);
    const COLORREF borderColor = m_dark ? RGB(39, 39, 42) : RGB(228, 228, 231);
    DwmSetWindowAttribute(hwnd, static_cast<DWMWINDOWATTRIBUTE>(35), &captionColor, sizeof(captionColor));
    DwmSetWindowAttribute(hwnd, static_cast<DWMWINDOWATTRIBUTE>(36), &textColor, sizeof(textColor));
    DwmSetWindowAttribute(hwnd, static_cast<DWMWINDOWATTRIBUTE>(34), &borderColor, sizeof(borderColor));
#endif
}

void MainWindow::buildUi()
{
    auto *root = new QWidget(this);
    root->setObjectName(QStringLiteral("root"));
    m_root = root;

    // 最左侧常驻图标栏（参考 Codex）：折叠按钮固定在栏顶，面板收起后它仍然在
    auto *rootRow = new QHBoxLayout(root);
    rootRow->setContentsMargins(0, 0, 0, 0);
    rootRow->setSpacing(0);

    m_rail = new QFrame(root);
    m_rail->setObjectName(QStringLiteral("rail"));
    m_rail->setFrameShape(QFrame::NoFrame);
    m_rail->installEventFilter(this);
    auto *railLayout = new QVBoxLayout(m_rail);
    railLayout->setContentsMargins(9, 16, 9, 16);
    railLayout->setSpacing(10);

    m_sidebarToggle = new QPushButton(m_rail);
    m_sidebarToggle->setObjectName(QStringLiteral("railButton"));
    m_sidebarToggle->setFixedSize(38, 38);
    m_sidebarToggle->setIconSize(QSize(18, 18));
    m_sidebarToggle->setToolTip(QStringLiteral("收起左侧面板（Ctrl+B）"));
    m_sidebarToggle->setAccessibleName(QStringLiteral("收起或展开左侧连接面板"));
    makePointer(m_sidebarToggle);
    connect(m_sidebarToggle, &QPushButton::clicked, this, &MainWindow::toggleSidebar);
    railLayout->addWidget(m_sidebarToggle, 0, Qt::AlignHCenter);

    auto *railSeparator = new QFrame(m_rail);
    railSeparator->setObjectName(QStringLiteral("railSeparator"));
    railSeparator->setFrameShape(QFrame::NoFrame);
    railSeparator->setFixedHeight(1);
    railLayout->addWidget(railSeparator);
    railLayout->addSpacing(2);

    m_tabRailLayout = new QVBoxLayout;
    m_tabRailLayout->setContentsMargins(0, 0, 0, 0);
    m_tabRailLayout->setSpacing(6);
    railLayout->addLayout(m_tabRailLayout);

    // 左侧导航栏弹性滑动高亮底托（绝对定位在 m_rail 内部，随选中 Tab 丝滑滑动）
    m_railIndicator = new RailIndicatorWidget(m_rail);
    m_railIndicator->hide();
    m_railIndicatorAnim = new QPropertyAnimation(m_railIndicator, "geometry", this);
    m_railIndicatorAnim->setDuration(220);
    m_railIndicatorAnim->setEasingCurve(QEasingCurve::OutCubic);

    const QList<QPair<QString, QString>> railTabs{
        {QStringLiteral("debug"), QStringLiteral("调试控制台")},
        {QStringLiteral("monitor"), QStringLiteral("实时波形监测")},
        {QStringLiteral("wifi"), QStringLiteral("WiFi 配网")},
        {QStringLiteral("dataset"), QStringLiteral("科研数据集采集")},
    };
    auto *railTabGroup = new QButtonGroup(m_rail);
    railTabGroup->setExclusive(true);
    QPushButton *wifiTabButton = nullptr;
    int tabIndex = 0;
    for (const auto &tab : railTabs) {
        auto *button = new QPushButton(m_rail);
        button->setObjectName(QStringLiteral("railTab"));
        button->setCheckable(true);
        button->setChecked(tabIndex == 0);
        button->setFixedSize(38, 38);
        button->setIconSize(QSize(19, 19));
        button->setToolTip(tab.second);
        button->setAccessibleName(tab.second);
        button->setProperty("tabKey", tab.first);
        makePointer(button);
        connect(button, &QPushButton::clicked, this, [this, tabIndex]() {
            if (m_pageStack)
                m_pageStack->setCurrentIndex(tabIndex);
            if (tabIndex == 2)
                requestWifiStatus();
            updateRailIcons();
            updateRailIndicator(true);
            updateLogTickerVisibility();
        });
        railTabGroup->addButton(button, tabIndex);
        m_tabButtons.append(button);
        if (tab.first == QLatin1String("wifi"))
            wifiTabButton = button;
        else
            m_tabRailLayout->addWidget(button, 0, Qt::AlignHCenter);
        ++tabIndex;
    }

    railLayout->addStretch();

    auto *bottomRailLayout = new QVBoxLayout;
    bottomRailLayout->setContentsMargins(0, 0, 0, 0);
    bottomRailLayout->setSpacing(8);
    if (wifiTabButton)
        bottomRailLayout->addWidget(wifiTabButton, 0, Qt::AlignHCenter);

    m_themeButton = new QPushButton(m_rail);
    m_themeButton->setObjectName(QStringLiteral("railButton"));
    m_themeButton->setFixedSize(38, 38);
    m_themeButton->setIconSize(QSize(19, 19));
    m_themeButton->setToolTip(QStringLiteral("切换深色 / 浅色主题"));
    makePointer(m_themeButton);
    connect(m_themeButton, &QPushButton::clicked, this, &MainWindow::toggleTheme);
    bottomRailLayout->addWidget(m_themeButton, 0, Qt::AlignHCenter);
    railLayout->addLayout(bottomRailLayout);

    rootRow->addWidget(m_rail, 0);

    auto *body = new QWidget(root);
    m_body = body;
    rootRow->addWidget(body, 1);

    m_rootLayout = new QVBoxLayout(body);
    QVBoxLayout *rootLayout = m_rootLayout;
    rootLayout->setContentsMargins(24, 24, 24, 28);
    rootLayout->setSpacing(20);

    auto *header = new QFrame(body);
    header->setObjectName(QStringLiteral("headerBar"));
    m_headerLayout = new QHBoxLayout(header);
    QHBoxLayout *headerLayout = m_headerLayout;
    headerLayout->setContentsMargins(2, 0, 2, 6);
    headerLayout->setSpacing(14);

    auto *logo = new QLabel(header);
    m_logo = logo;
    logo->setObjectName(QStringLiteral("logo"));
    m_logoSource = QPixmap(QStringLiteral(":/assets/app_icon.png"));
    if (!m_logoSource.isNull()) {
        QPixmap logoPixmap = m_logoSource;
        logoPixmap.setDevicePixelRatio(qMax(1.0, logoPixmap.width() / 42.0));
        logo->setPixmap(logoPixmap);
    }
    logo->setFixedSize(42, 42);
    logo->setAlignment(Qt::AlignCenter);
    headerLayout->addWidget(logo);

    auto *titles = new QVBoxLayout;
    titles->setSpacing(0);
    auto *title = new QLabel(QStringLiteral("MSF-TM FFE"), header);
    title->setObjectName(QStringLiteral("appTitle"));
    auto *subtitle = new QLabel(QStringLiteral("多传感器融合 · 温度调制 · 端侧食物新鲜度判别"), header);
    subtitle->setObjectName(QStringLiteral("appSubtitle"));
    titles->addWidget(title);
    titles->addWidget(subtitle);
    headerLayout->addLayout(titles);
    headerLayout->addStretch();

    auto *sidebarShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+B")), this);
    connect(sidebarShortcut, &QShortcut::activated, this, &MainWindow::toggleSidebar);

    auto *statusChip = new QFrame(header);
    m_statusChip = statusChip;
    statusChip->setObjectName(QStringLiteral("statusChip"));
    auto *statusLayout = new QHBoxLayout(statusChip);
    statusLayout->setContentsMargins(12, 7, 14, 7);
    statusLayout->setSpacing(8);
    auto *dot = new BreathingDot(statusChip);
    dot->setFixedSize(16, 16);
    m_statusDot = dot;
    m_statusLabel = new QLabel(QStringLiteral("等待连接"), statusChip);
    m_statusLabel->setObjectName(QStringLiteral("statusText"));
    statusLayout->addWidget(m_statusDot);
    statusLayout->addWidget(m_statusLabel);
    headerLayout->addWidget(statusChip, 0, Qt::AlignVCenter);
    rootLayout->addWidget(header);

    // 内容区：左面板（固定宽度）+ 分隔线 + 右侧页面区，用普通布局代替 QSplitter，
    // 避免初始布局时面板被挤窄、也避免拖动把宽度改掉
    m_contentRow = new QWidget(body);
    auto *contentLayout = new QHBoxLayout(m_contentRow);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(px(8));

    auto *connectionCard = new QFrame(m_contentRow);
    m_connectionCard = connectionCard;
    connectionCard->setObjectName(QStringLiteral("panel"));
    connectionCard->setFixedWidth(px(kSidebarWidth));
    connectionCard->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);

    // 面板内容放进一个固定宽度的子控件：折叠时面板只是"裁切"内容，
    // 里面的按钮/文字不会随宽度重排被挤扁，看起来是真的滑进去
    auto *cardLayout = new QVBoxLayout(connectionCard);
    cardLayout->setContentsMargins(0, 0, 0, 0);
    cardLayout->setSpacing(0);
    cardLayout->setSizeConstraint(QLayout::SetNoConstraint);
    m_connectionContent = new QWidget(connectionCard);
    m_connectionContent->setObjectName(QStringLiteral("connectionContent"));
    cardLayout->addWidget(m_connectionContent, 0, Qt::AlignLeft);

    m_connectionLayout = new QVBoxLayout(m_connectionContent);
    QVBoxLayout *connectionLayout = m_connectionLayout;
    // 不让内容把面板撑出最小宽度，否则折叠动画会被 QSplitter 卡在半路
    m_connectionLayout->setSizeConstraint(QLayout::SetNoConstraint);
    connectionLayout->setContentsMargins(22, 22, 22, 22);
    connectionLayout->setSpacing(14);

    auto *connectTitle = new QLabel(QStringLiteral("设备连接"), connectionCard);
    connectTitle->setObjectName(QStringLiteral("sectionTitle"));
    connectionLayout->addWidget(connectTitle);

    m_modeSegment = new QFrame(connectionCard);
    m_modeSegment->setObjectName(QStringLiteral("modeSegment"));
    m_modeSegment->setFixedHeight(38);
    auto *modeLayout = new QHBoxLayout(m_modeSegment);
    modeLayout->setContentsMargins(4, 4, 4, 4);
    modeLayout->setSpacing(0);

    m_modeIndicator = new QFrame(m_modeSegment);
    m_modeIndicator->setObjectName(QStringLiteral("modeIndicator"));
    m_modeIndicator->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_modeIndicator->hide();

    m_bleModeButton = new QPushButton(QStringLiteral("BLE 蓝牙"), m_modeSegment);
    m_bleModeButton->setObjectName(QStringLiteral("modeButton"));
    m_bleModeButton->setCheckable(true);
    m_bleModeButton->setMinimumHeight(30);
    makePointer(m_bleModeButton);
    m_serialModeButton = new QPushButton(QStringLiteral("串口"), m_modeSegment);
    m_serialModeButton->setObjectName(QStringLiteral("modeButton"));
    m_serialModeButton->setCheckable(true);
    m_serialModeButton->setMinimumHeight(30);
    makePointer(m_serialModeButton);
    auto *modeGroup = new QButtonGroup(m_modeSegment);
    modeGroup->setExclusive(true);
    modeGroup->addButton(m_bleModeButton);
    modeGroup->addButton(m_serialModeButton);
    modeLayout->addWidget(m_bleModeButton, 1);
    modeLayout->addWidget(m_serialModeButton, 1);
    m_modeIndicator->lower();

    m_modeIndicatorAnimation = new QPropertyAnimation(m_modeIndicator, "geometry", this);
    m_modeIndicatorAnimation->setDuration(220);
    m_modeIndicatorAnimation->setEasingCurve(QEasingCurve::OutCubic);
    connectionLayout->addWidget(m_modeSegment);

    m_connectionStack = new QStackedWidget(connectionCard);
    m_connectionStack->setObjectName(QStringLiteral("connectionStack"));

    auto *blePage = new QWidget(m_connectionStack);
    auto *bleLayout = new QVBoxLayout(blePage);
    bleLayout->setContentsMargins(0, 0, 0, 0);
    bleLayout->setSpacing(10);

    auto *deviceCaptionRow = new QHBoxLayout;
    deviceCaptionRow->setSpacing(7);
    auto *deviceCaption = new QLabel(QStringLiteral("附近的 BLE 设备"), blePage);
    deviceCaption->setObjectName(QStringLiteral("fieldCaption"));
    m_bleDeviceCountLabel = new QLabel(QStringLiteral("0 台"), blePage);
    m_bleDeviceCountLabel->setObjectName(QStringLiteral("fieldCount"));
    deviceCaptionRow->addWidget(deviceCaption);
    deviceCaptionRow->addWidget(m_bleDeviceCountLabel);
    deviceCaptionRow->addStretch();
    bleLayout->addLayout(deviceCaptionRow);

    m_deviceCombo = new QComboBox(blePage);
    m_deviceCombo->setObjectName(QStringLiteral("deviceCombo"));
    m_deviceCombo->setPlaceholderText(QStringLiteral("选择 BLE 设备"));
    m_deviceCombo->setMinimumHeight(42);
    bleLayout->addWidget(m_deviceCombo);

    m_scanButton = new QPushButton(QStringLiteral("扫描设备"), blePage);
    m_scanButton->setObjectName(QStringLiteral("secondaryButton"));
    m_scanButton->setMinimumHeight(38);
    makePointer(m_scanButton);
    connect(m_scanButton, &QPushButton::clicked, this, &MainWindow::startScan);
    bleLayout->addWidget(m_scanButton);

    m_scanProgress = new QProgressBar(blePage);
    m_scanProgress->setObjectName(QStringLiteral("scanProgress"));
    m_scanProgress->setRange(0, 0);
    m_scanProgress->setTextVisible(false);
    m_scanProgress->setFixedHeight(3);
    m_scanProgress->hide();
    bleLayout->addWidget(m_scanProgress);

    m_connectButton = new QPushButton(QStringLiteral("连接设备"), blePage);
    m_connectButton->setObjectName(QStringLiteral("primaryButton"));
    m_connectButton->setMinimumHeight(42);
    m_connectButton->setEnabled(false);
    makePointer(m_connectButton);
    connect(m_connectButton, &QPushButton::clicked, this, &MainWindow::connectOrDisconnect);
    bleLayout->addWidget(m_connectButton);
    m_connectionStack->addWidget(blePage);

    auto *serialPage = new QWidget(m_connectionStack);
    auto *serialLayout = new QVBoxLayout(serialPage);
    serialLayout->setContentsMargins(0, 0, 0, 0);
    serialLayout->setSpacing(10);

    auto *serialCaption = new QLabel(QStringLiteral("ESP32 串口"), serialPage);
    serialCaption->setObjectName(QStringLiteral("fieldCaption"));
    serialLayout->addWidget(serialCaption);

    auto *serialPortRow = new QHBoxLayout;
    serialPortRow->setSpacing(7);
    m_serialPortCombo = new QComboBox(serialPage);
    m_serialPortCombo->setObjectName(QStringLiteral("deviceCombo"));
    m_serialPortCombo->setPlaceholderText(QStringLiteral("选择 COM 口"));
    m_serialPortCombo->setMinimumHeight(42);
    auto *serialRefreshButton = new QPushButton(QStringLiteral("刷新"), serialPage);
    serialRefreshButton->setObjectName(QStringLiteral("secondaryButton"));
    serialRefreshButton->setMinimumSize(58, 42);
    makePointer(serialRefreshButton);
    connect(serialRefreshButton, &QPushButton::clicked, this, &MainWindow::refreshSerialPorts);
    m_serialRefreshButton = serialRefreshButton;
    serialPortRow->addWidget(m_serialPortCombo, 1);
    serialPortRow->addWidget(serialRefreshButton);
    serialLayout->addLayout(serialPortRow);

    auto *baudCaption = new QLabel(QStringLiteral("波特率"), serialPage);
    baudCaption->setObjectName(QStringLiteral("fieldCaption"));
    serialLayout->addWidget(baudCaption);

    m_baudCombo = new QComboBox(serialPage);
    m_baudCombo->setObjectName(QStringLiteral("deviceCombo"));
    m_baudCombo->setMinimumHeight(40);
    m_baudCombo->addItem(QStringLiteral("115200"), 115200);
    m_baudCombo->addItem(QStringLiteral("921600"), 921600);
    m_baudCombo->addItem(QStringLiteral("460800"), 460800);
    m_baudCombo->addItem(QStringLiteral("230400"), 230400);
    m_baudCombo->addItem(QStringLiteral("9600"), 9600);
    serialLayout->addWidget(m_baudCombo);

    m_serialProgress = new QProgressBar(serialPage);
    m_serialProgress->setObjectName(QStringLiteral("scanProgress"));
    m_serialProgress->setRange(0, 0);
    m_serialProgress->setTextVisible(false);
    m_serialProgress->setFixedHeight(3);
    m_serialProgress->hide();
    serialLayout->addWidget(m_serialProgress);

    m_serialConnectButton = new QPushButton(QStringLiteral("连接串口"), serialPage);
    m_serialConnectButton->setObjectName(QStringLiteral("primaryButton"));
    m_serialConnectButton->setMinimumHeight(42);
    m_serialConnectButton->setEnabled(false);
    makePointer(m_serialConnectButton);
    connect(m_serialConnectButton, &QPushButton::clicked, this, &MainWindow::connectOrDisconnect);
    serialLayout->addWidget(m_serialConnectButton);
    m_connectionStack->addWidget(serialPage);
    connectionLayout->addWidget(m_connectionStack);

    auto *divider = new QFrame(connectionCard);
    divider->setObjectName(QStringLiteral("divider"));
    divider->setFrameShape(QFrame::HLine);
    connectionLayout->addWidget(divider);

    auto *detailsTitle = new QLabel(QStringLiteral("连接参数"), connectionCard);
    detailsTitle->setObjectName(QStringLiteral("subsectionTitle"));
    connectionLayout->addWidget(detailsTitle);

    m_detailStack = new QStackedWidget(connectionCard);
    m_detailStack->setObjectName(QStringLiteral("detailStack"));

    auto *bleDetailsPage = new QWidget(m_detailStack);
    auto *bleDetails = new QGridLayout(bleDetailsPage);
    bleDetails->setContentsMargins(0, 0, 0, 0);
    bleDetails->setHorizontalSpacing(12);
    bleDetails->setVerticalSpacing(10);
    const auto addBleDetail = [bleDetailsPage, bleDetails](int row, const QString &key, const QString &value) {
        auto *keyLabel = new QLabel(key, bleDetailsPage);
        keyLabel->setObjectName(QStringLiteral("detailKey"));
        auto *valueLabel = new QLabel(value, bleDetailsPage);
        valueLabel->setObjectName(QStringLiteral("detailValue"));
        valueLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        bleDetails->addWidget(keyLabel, row, 0);
        bleDetails->addWidget(valueLabel, row, 1, Qt::AlignRight);
    };
    addBleDetail(0, QStringLiteral("设备名称"), QStringLiteral("Olfaction-ESP32"));
    addBleDetail(1, QStringLiteral("服务 UUID"), QStringLiteral("FFE0 / FFE1"));
    addBleDetail(2, QStringLiteral("接收周期"), QStringLiteral("1 秒"));
    addBleDetail(3, QStringLiteral("数据格式"), QStringLiteral("UTF-8 JSON"));
    m_detailStack->addWidget(bleDetailsPage);

    auto *serialDetailsPage = new QWidget(m_detailStack);
    auto *serialDetails = new QGridLayout(serialDetailsPage);
    serialDetails->setContentsMargins(0, 0, 0, 0);
    serialDetails->setHorizontalSpacing(12);
    serialDetails->setVerticalSpacing(10);
    const auto addSerialDetail = [serialDetailsPage, serialDetails](int row, const QString &key,
                                                                     const QString &value) -> QLabel * {
        auto *keyLabel = new QLabel(key, serialDetailsPage);
        keyLabel->setObjectName(QStringLiteral("detailKey"));
        auto *valueLabel = new QLabel(value, serialDetailsPage);
        valueLabel->setObjectName(QStringLiteral("detailValue"));
        valueLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        serialDetails->addWidget(keyLabel, row, 0);
        serialDetails->addWidget(valueLabel, row, 1, Qt::AlignRight);
        return valueLabel;
    };
    m_serialDetailPort = addSerialDetail(0, QStringLiteral("串口"), QStringLiteral("--"));
    m_serialDetailBaud = addSerialDetail(1, QStringLiteral("波特率"), QStringLiteral("115200"));
    addSerialDetail(2, QStringLiteral("接收周期"), QStringLiteral("1 秒"));
    addSerialDetail(3, QStringLiteral("数据格式"), QStringLiteral("UTF-8 JSON"));
    m_detailStack->addWidget(serialDetailsPage);
    connectionLayout->addWidget(m_detailStack);


    connectionLayout->addStretch();
    m_footerNote = new QLabel(QStringLiteral("发现设备后自动选中"), connectionCard);
    m_footerNote->setObjectName(QStringLiteral("footerNote"));
    m_footerNote->setWordWrap(true);
    connectionLayout->addWidget(m_footerNote);

    auto *rightPanel = new QWidget(m_contentRow);
    m_rightPanel = rightPanel;
    auto *right = new QVBoxLayout(rightPanel);
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(0);

    auto *logCard = new QFrame(rightPanel);
    logCard->setObjectName(QStringLiteral("panel"));
    m_logLayout = new QVBoxLayout(logCard);
    QVBoxLayout *logLayout = m_logLayout;
    logLayout->setContentsMargins(20, 18, 20, 18);
    logLayout->setSpacing(12);

    auto *logHead = new QHBoxLayout;
    logHead->setSpacing(8);
    auto *logTitle = new QLabel(QStringLiteral("实时参数日志"), logCard);
    logTitle->setObjectName(QStringLiteral("sectionTitle"));
    logHead->addWidget(logTitle);
    logHead->addStretch();

    m_statsLabel = new QLabel(QStringLiteral("未连接 · -- · 0 帧"), logCard);
    m_statsLabel->setObjectName(QStringLiteral("mutedText"));
    m_statsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_statsLabel->setVisible(false);  // 未连接时隐藏，收到第一帧才出现
    logHead->addWidget(m_statsLabel);
    logHead->addSpacing(10);

    // 暂停：只停住日志显示，链路与曲线照常跑
    m_logPauseButton = new QPushButton(QStringLiteral("暂停"), logCard);
    m_logPauseButton->setObjectName(QStringLiteral("textButton"));
    m_logPauseButton->setCheckable(true);
    m_logPauseButton->setFixedHeight(34);
    m_logPauseButton->setToolTip(QStringLiteral("暂停滚动日志（数据仍在接收、曲线不受影响）"));
    makePointer(m_logPauseButton);
    connect(m_logPauseButton, &QPushButton::toggled, this, &MainWindow::toggleLogPause);
    logHead->addWidget(m_logPauseButton);

    m_logPausedHint = new QLabel(logCard);
    m_logPausedHint->setObjectName(QStringLiteral("fieldCaption"));
    m_logPausedHint->setVisible(false);
    logHead->addWidget(m_logPausedHint);
    logHead->addSpacing(4);

    auto *copyButton = new QPushButton(QStringLiteral("复制日志"), logCard);
    copyButton->setObjectName(QStringLiteral("ghostButton"));
    copyButton->setFixedHeight(34);
    makePointer(copyButton);
    auto *clearButton = new QPushButton(QStringLiteral("清空"), logCard);
    clearButton->setObjectName(QStringLiteral("ghostButton"));
    clearButton->setFixedHeight(34);
    makePointer(clearButton);
    connect(copyButton, &QPushButton::clicked, this, &MainWindow::copyLogs);
    connect(clearButton, &QPushButton::clicked, this, &MainWindow::clearLogs);

    logHead->addWidget(copyButton);
    logHead->addWidget(clearButton);
    logLayout->addLayout(logHead);

    m_logView = new QPlainTextEdit(logCard);
    m_logView->setObjectName(QStringLiteral("logView"));
    m_logView->setReadOnly(true);
    m_logView->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_logView->setMaximumBlockCount(1500);
    m_logView->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_logView->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_logView->setPlaceholderText(QStringLiteral("连接设备后，实时传感器参数与协议事件将自动按语义高亮显示在这里"));
    m_logHighlighter = new LogSyntaxHighlighter(m_logView->document());
    logLayout->addWidget(m_logView, 1);

    // 日志右下角的透明毛玻璃按键浮窗：2×2 方形圆角按键
    m_keypadOverlay = new KeypadGlassPanel(logCard);
    m_keypadOverlay->setObjectName(QStringLiteral("keypadOverlay"));
    m_keypadOverlay->setProperty("glassRadius", px(24));
    m_keypadOverlay->setProperty("glassDark", m_dark);
    m_keypadOverlay->setCursor(Qt::OpenHandCursor);
    m_keypadOverlay->installEventFilter(this);

    m_keypadLayout = new QGridLayout(m_keypadOverlay);
    m_keypadLayout->setContentsMargins(px(14), px(14), px(14), px(14));
    m_keypadLayout->setHorizontalSpacing(px(8));
    m_keypadLayout->setVerticalSpacing(px(8));

    const auto addKeypadButton = [this, logCard](int row, int column,
                                                   const QString &tooltip, const QString &key) {
        QJsonObject command{{QStringLiteral("cmd"), QStringLiteral("button")},
                            {QStringLiteral("key"), key}};
        auto *button = new QPushButton(logCard);
        button->setObjectName(QStringLiteral("keypadButton"));
        button->setProperty("keyName", key);
        button->setAccessibleName(tooltip);
        button->setEnabled(false);
        button->setFocusPolicy(Qt::NoFocus);
        button->setAttribute(Qt::WA_Hover, true);
        makePointer(button);
        connect(button, &QPushButton::clicked, this, [this, command]() {
            sendDeviceCommand(command);
        });
        m_keypadLayout->addWidget(button, row, column);
        m_controlButtons.append(button);
    };
    addKeypadButton(0, 0, QStringLiteral("左"), QStringLiteral("left"));
    addKeypadButton(0, 1, QStringLiteral("右"), QStringLiteral("right"));
    addKeypadButton(1, 0, QStringLiteral("确定"), QStringLiteral("ok"));
    addKeypadButton(1, 1, QStringLiteral("返回"), QStringLiteral("back"));


    auto *keypadShadow = new QGraphicsDropShadowEffect(m_keypadOverlay);
    keypadShadow->setBlurRadius(px(30));
    keypadShadow->setOffset(0, px(9));
    keypadShadow->setColor(QColor(16, 24, 40, m_dark ? 120 : 58));
    m_keypadOverlay->setGraphicsEffect(keypadShadow);
    m_keypadOverlay->raise();

    m_pageStack = new QStackedWidget(rightPanel);
    m_pageStack->setObjectName(QStringLiteral("pageStack"));
    m_pageStack->addWidget(logCard);

    m_monitorPage = new MonitorPage(&m_history, rightPanel);
    m_pageStack->addWidget(m_monitorPage);

    m_wifiPage = new WiFiPage(rightPanel);
    m_pageStack->addWidget(m_wifiPage);
    connect(m_wifiPage, &WiFiPage::applyRequested, this, &MainWindow::onWifiApply);
    connect(m_wifiPage, &WiFiPage::refreshRequested, this, &MainWindow::requestWifiStatus);

    // 数据集采集页（页签 3）：把三阶段实测数据直传科研数据集平台
    m_datasetPage = new DatasetPage(rightPanel);
    m_pageStack->addWidget(m_datasetPage);
    connect(m_datasetPage, &DatasetPage::logMessage, this, [this](const QString &message) {
        appendLog(message);
    });
    connect(m_datasetPage, &DatasetPage::datasetChanged, this, [this]() {
        // 上传成功后刷新底部提示，让用户确信数据已进库
        if (m_footerNote)
            m_footerNote->setText(QStringLiteral("数据集已更新 · 可在网站 /olfaction/dataset 查看"));
    });
    connect(m_datasetPage, &DatasetPage::heaterProfileRequested, this, [this](const QString &profile) {
        const QJsonObject cmd{
            {QStringLiteral("cmd"), QStringLiteral("heater_set")},
            {QStringLiteral("profile"), profile},
        };
        if (sendDeviceCommand(cmd)) {
            appendLog(QStringLiteral("已下发加热调制策略切换：%1").arg(profile));
        }
    });
    connect(m_datasetPage, &DatasetPage::stageMarkerAdded, this,
            [this](const QString &stageName, const QString &phase) {
                if (m_monitorPage)
                    m_monitorPage->addPhaseMarker(stageName, phase);
            });

    m_pageStack->setCurrentIndex(0);
    right->addWidget(m_pageStack, 1);

    m_sidebarDivider = new QFrame(m_contentRow);
    m_sidebarDivider->setObjectName(QStringLiteral("sidebarDivider"));
    m_sidebarDivider->setFixedWidth(1);
    m_sidebarDivider->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);

    contentLayout->addWidget(connectionCard, 0);
    contentLayout->addWidget(m_sidebarDivider, 0);
    contentLayout->addWidget(rightPanel, 1);
    rootLayout->addWidget(m_contentRow, 1);

    // 底部日志：无边框、无背景的小字提示，显示 5 秒后自动隐藏
    m_logTicker = new QFrame(body);
    m_logTicker->setObjectName(QStringLiteral("logTicker"));
    auto *tickerLayout = new QHBoxLayout(m_logTicker);
    tickerLayout->setContentsMargins(px(18), 0, px(18), 0);
    tickerLayout->setSpacing(0);

    m_logTickerLabel = new QLabel(m_logTicker);
    m_logTickerLabel->setObjectName(QStringLiteral("logTickerText"));
    m_logTickerLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_logTickerLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_logTickerLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    tickerLayout->addWidget(m_logTickerLabel, 1);

    // 只做独立子控件叠放，不加入任何 QLayout：显示/隐藏都不会触发主界面重排
    m_logTicker->setVisible(false);
    setCentralWidget(root);

    QTimer::singleShot(0, this, [this]() {
        m_sidebarCollapsed = false;              // 启动一律展开
        animateSidebar(false, false, false);
    });
    QTimer::singleShot(0, this, &MainWindow::updateKeypadGeometry);

    m_bleModeButton->setChecked(true);
    m_connectionStack->setCurrentIndex(0);
    m_detailStack->setCurrentIndex(0);
    connect(m_bleModeButton, &QPushButton::clicked, this, [this]() {
        switchConnectionMode(ConnectionMode::Ble);
    });
    connect(m_serialModeButton, &QPushButton::clicked, this, [this]() {
        switchConnectionMode(ConnectionMode::Serial);
    });
    connect(m_serialPortCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        if (m_serialDetailPort) {
            m_serialDetailPort->setText(
                m_serialPortCombo->currentData().toString().isEmpty()
                    ? QStringLiteral("--")
                    : m_serialPortCombo->currentData().toString());
        }
    });
    connect(m_baudCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        if (m_serialDetailBaud)
            m_serialDetailBaud->setText(m_baudCombo->currentText());
    });
    QTimer::singleShot(0, this, [this]() {
        updateModeIndicator(false);
        updateRailIndicator(false);
    });
}

void MainWindow::applyTheme()
{
    m_themeButton->setIcon(QIcon(m_dark ? QStringLiteral(":/assets/icons/sun.png")
                                                : QStringLiteral(":/assets/icons/moon.png")));
    m_themeButton->setToolTip(m_dark ? QStringLiteral("切换到浅色模式")
                                     : QStringLiteral("切换到深色模式"));
    m_themeButton->setAccessibleName(m_themeButton->toolTip());

    const QString bg = m_dark
        ? QStringLiteral("qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #09090B,stop:0.55 #0D0D10,stop:1 #111115)")
        : QStringLiteral("qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #FAFAFB,stop:0.55 #F6F7F9,stop:1 #F1F2F5)");
    const QString panel = m_dark ? QStringLiteral("#141418") : QStringLiteral("#FFFFFF");
    const QString soft = m_dark ? QStringLiteral("#1A1A20") : QStringLiteral("#F7F7F9");
    const QString text = m_dark ? QStringLiteral("#FAFAFA") : QStringLiteral("#09090B");
    const QString muted = m_dark ? QStringLiteral("#A1A1AA") : QStringLiteral("#71717A");
    const QString border = m_dark ? QStringLiteral("#27272A") : QStringLiteral("#E4E4E7");
    const QString accent = m_dark ? QStringLiteral("#F4F4F5") : QStringLiteral("#18181B");
    const QString hover = m_dark ? QStringLiteral("#202026") : QStringLiteral("#F0F0F3");
    const QString subtle = m_dark ? QStringLiteral("#1B1B20") : QStringLiteral("#F2F3F5");

    const QString sheet = QStringLiteral(R"(
        QWidget#root { background: %1; color: %2; }
        QLabel { color: %2; background: transparent; }
        QLabel#appTitle { font-family: 'Segoe UI Variable Display', 'Bahnschrift', 'Microsoft YaHei UI'; font-size: 22px; font-weight: 700; letter-spacing: 0.4px; }
        QLabel#appSubtitle { color: %3; font-size: 11px; font-weight: 500; }
        QFrame#headerBar { background: transparent; border: none; border-bottom: 1px solid @HAIRLINE@; }
        QFrame#tabSegment { background: %9; border: 1px solid %6; border-radius: 13px; }
        QTabBar#mainTabs { background: transparent; border: none; }
        QTabBar#mainTabs::tab { background: transparent; color: %3; border: none; border-radius: 9px; padding: 7px 24px; font-size: 12px; font-weight: 600; }
        QTabBar#mainTabs::tab:hover { background: %8; color: %2; }
        QTabBar#mainTabs::tab:selected { background: %4; color: %2; }
        QLabel#mutedText { color: %3; font-size: 12px; }
        QLabel#sectionTitle { font-size: 16px; font-weight: 700; }
        QLabel#subsectionTitle { color: %3; font-size: 12px; font-weight: 650; }
        QLabel#fieldCaption { color: %3; font-size: 11px; font-weight: 600; }
        QLabel#fieldCount { color: %3; font-size: 10px; font-weight: 600; }
        QLabel#detailKey { color: %3; font-size: 11px; }
        QLabel#detailValue { color: %2; font-size: 11px; font-weight: 650; }
        QLabel#footerNote { color: %3; font-size: 10px; }
        QFrame#panel { background: %4; border: 1px solid %6; border-radius: 18px; }
        QFrame#statusChip { background: @CHIPBG@; border: 1px solid %6; border-radius: 15px; }
        QLabel#statusText { font-size: 12px; font-weight: 650; }
        QStackedWidget#connectionStack, QStackedWidget#detailStack { background: transparent; border: none; }
        QFrame#divider { color: @HAIRLINE@; }
        QPushButton { outline: none; }
        QFrame#modeSegment { background: %9; border: 1px solid %6; border-radius: 11px; }
        QFrame#modeIndicator { background: @SEGIND@; border: 1px solid @SEGINDBORDER@; border-radius: 8px; }
        QPushButton#modeButton { background: transparent; color: %3; border: none; border-radius: 8px; font-size: 11px; font-weight: 650; padding: 0 12px; }
        QPushButton#modeButton:hover { color: %2; }
        QPushButton#modeButton:checked { color: %2; }
        QFrame#segBar { background: %9; border: 1px solid %6; border-radius: 11px; }
        QFrame#segIndicator { background: @SEGIND@; border: 1px solid @SEGINDBORDER@; border-radius: 8px; }
        QPushButton#primaryButton { background: @PRIMARYBG@; color: @PRIMARYFG@; border: 1px solid @PRIMARYBORDER@; border-radius: 11px; font-size: 13px; font-weight: 650; padding: 0 18px; }
        QPushButton#primaryButton:hover { background: @PRIMARYHOVER@; }
        QPushButton#primaryButton:pressed { background: @PRIMARYPRESS@; }
        QPushButton#primaryButton:disabled { background: %9; color: %3; border-color: %6; }
        QPushButton#secondaryButton { background: %7; color: %2; border: 1px solid %6; border-radius: 11px; font-size: 12px; font-weight: 600; padding: 0 16px; }
        QPushButton#secondaryButton:hover, QPushButton#themeButton:hover, QPushButton#ghostButton:hover { background: %8; border-color: @ACCENTSOFT@; color: %2; }
        QPushButton#secondaryButton:disabled { color: %3; background: %7; border-color: %6; }
        QPushButton#themeButton { background: %7; border: 1px solid %6; border-radius: 19px; padding: 0; }
        QPushButton#themeButton:pressed { background: %8; border-color: %5; }
        QPushButton#ghostButton { background: transparent; color: %3; border: 1px solid transparent; border-radius: 9px; font-size: 12px; font-weight: 600; padding: 0 10px; }
        QFrame#keypadOverlay { background: @KEYPADBG@; border: 1px solid @KEYPADBORDER@; border-radius: 24px; }
        QPushButton#keypadButton, QPushButton#keypadArrowButton { background: @KEYPADBTN@; border: 1px solid @KEYPADBTNBORDER@; border-radius: 17px; color: %2; font-size: 13px; font-weight: 650; padding: 0; }
        QPushButton#keypadArrowButton { font-size: 20px; font-weight: 700; }
        QPushButton#keypadButton:hover, QPushButton#keypadArrowButton:hover { background: @KEYPADBTNHOVER@; border-color: %5; }
        QPushButton#keypadButton:pressed, QPushButton#keypadArrowButton:pressed { background: @KEYPADBTNPRESSED@; }
        QPushButton#keypadButton:disabled, QPushButton#keypadArrowButton:disabled { color: %3; background: @KEYPADBTNDISABLED@; border-color: @KEYPADBTNDISABLEDBORDER@; }

        QFrame#rail { background: @RAILBG@; border: none; border-right: 1px solid @HAIRLINE@; }
        QFrame#railSeparator { background: @HAIRLINE@; border: none; }
        QPushButton#railButton { background: %7; border: 1px solid %6; border-radius: 19px; padding: 0; }
        QPushButton#railButton:hover { background: @HOVER@; border-color: @ACCENTSOFT@; }
        QPushButton#railButton:pressed { background: @CHECKEDBG@; border-color: @ACCENT@; }
        QPushButton#railTab { background: transparent; color: %3; border: 1px solid transparent; border-radius: 11px; font-size: 11px; font-weight: 600; padding: 0; }
        QPushButton#railTab:hover { background: @HOVER@; }
        QPushButton#railTab:checked { background: transparent; border-color: transparent; }
        QStackedWidget#pageStack { background: transparent; border: none; }
        QPushButton#textButton { background: transparent; color: %3; border: 1px solid transparent; border-radius: 9px; font-size: 12px; font-weight: 600; padding: 0 10px; }
        QPushButton#textButton:hover { background: %8; color: %2; }
        QPushButton#textButton:pressed { background: %8; }
        QPushButton#textButton:checked { background: @CHECKEDBG@; color: %2; border-color: @ACCENTSOFT@; }
        QPushButton#textButton:disabled { color: %3; }
        QPushButton#toggleButton { background: %7; color: %3; border: 1px solid %6; border-radius: 9px; font-size: 11px; font-weight: 650; padding: 0 11px; }
        QPushButton#toggleButton:hover { background: %8; border-color: @ACCENTSOFT@; color: %2; }
        QPushButton#toggleButton:checked { background: @PRIMARYBG@; color: @PRIMARYFG@; border-color: @PRIMARYBG@; }
        QFrame#logTicker { background: transparent; border: none; border-radius: 0; }
        QLabel#logTickerText { color: %3; font-size: 11px; background: transparent; }
        QLabel#monitorCardTitle { color: %2; font-size: 13px; font-weight: 700; }
        QFrame#panelSeparator { background: @HAIRLINE@; border: none; }
        QFrame#sidebarDivider { background: transparent; border: none; }
        QLineEdit#textInput { background: %7; border: 1px solid %6; border-radius: 10px; padding: 0 11px; color: %2; font-size: 12px; selection-background-color: %5; selection-color: @PRIMARYFG@; }
        QLineEdit#textInput:hover { border-color: @ACCENTSOFT@; }
        QLineEdit#textInput:focus { border: 1px solid %5; background: %4; }
        QLineEdit#textInput:disabled { color: %3; background: %9; }
        QComboBox#deviceCombo { background: %7; border: 1px solid %6; border-radius: 10px; padding: 0 28px 0 12px; color: %2; font-size: 12px; font-weight: 500; }
        QComboBox#deviceCombo:hover { border-color: @ACCENTSOFT@; }
        QComboBox#deviceCombo:focus { border: 1px solid %5; background: %4; }
        QComboBox#deviceCombo::drop-down { subcontrol-origin: padding; subcontrol-position: center right; width: 28px; border: none; }
        QComboBox#deviceCombo::down-arrow { image: url(:/assets/icons/chevron_down.svg); width: 14px; height: 14px; }
        QProgressBar#scanProgress { border: none; background: %6; border-radius: 2px; }
        QProgressBar#scanProgress::chunk { background: %5; border-radius: 2px; }
        QPlainTextEdit#logView { background: @TERMINALBG@; color: %2; border: 1px solid %6; border-radius: 13px; padding: 14px; selection-background-color: %5; selection-color: @PRIMARYFG@; }
        /* 数据集采集页：数字输入 / 复选框 / 阶段进度 / 状态胶囊 */
        QSpinBox#numInput, QDoubleSpinBox#numInput { background: %7; border: 1px solid %6; border-radius: 10px; padding: 0 9px; color: %2; font-size: 12px; }
        QSpinBox#numInput:hover, QDoubleSpinBox#numInput:hover { border-color: @ACCENTSOFT@; }
        QSpinBox#numInput:focus, QDoubleSpinBox#numInput:focus { border: 1px solid %5; background: %4; }
        QSpinBox#numInput:disabled, QDoubleSpinBox#numInput:disabled { color: %3; background: %9; }
        QSpinBox#numInput::up-button, QSpinBox#numInput::down-button,
        QDoubleSpinBox#numInput::up-button, QDoubleSpinBox#numInput::down-button { width: 0; border: none; }
        QCheckBox#checkToggle { color: %2; font-size: 12px; font-weight: 600; spacing: 8px; }
        QCheckBox#checkToggle::indicator { width: 15px; height: 15px; border-radius: 5px; border: 1px solid %6; background: %7; }
        QCheckBox#checkToggle::indicator:hover { border-color: %5; }
        QCheckBox#checkToggle::indicator:checked { background: %5; border-color: %5; }
        QCheckBox#checkToggle:disabled { color: %3; }
        QProgressBar#phaseProgress { background: %9; border: none; border-radius: 4px; }
        QProgressBar#phaseProgress::chunk { background: %5; border-radius: 4px; }
        QLabel#datasetStatusPill { background: %9; color: %3; border-radius: 10px; padding: 4px 12px; font-size: 11px; font-weight: 600; }
        QLabel#datasetResultCode { color: %2; font-size: 13px; font-weight: 650; }
        QLabel#datasetLiveValue { color: %2; font-size: 15px; font-weight: 650; }
        QScrollArea#datasetScroll, QWidget#datasetContent { background: transparent; border: none; }
        QScrollBar:vertical { background: transparent; width: 12px; margin: 0px; border: none; }
        QScrollBar::handle:vertical { background: @SCROLLHANDLE@; min-height: 44px; border-radius: 3px; margin: 3px 3px; }
        QScrollBar::handle:vertical:hover, QScrollBar::handle:vertical:pressed { background: @SCROLLHOVER@; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; background: transparent; border: none; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
        QScrollBar:horizontal { background: transparent; height: 12px; margin: 0px; border: none; }
        QScrollBar::handle:horizontal { background: @SCROLLHANDLE@; min-width: 44px; border-radius: 3px; margin: 3px 3px; }
        QScrollBar::handle:horizontal:hover, QScrollBar::handle:horizontal:pressed { background: @SCROLLHOVER@; }
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; background: transparent; border: none; }
        QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: transparent; }
        QScrollBar::corner { background: transparent; }
        QToolTip { background: %4; color: %2; border: 1px solid %6; border-radius: 8px; padding: 6px 9px; }
    )")
        .arg(bg)
        .arg(text)
        .arg(muted)
        .arg(panel)
        .arg(accent)
        .arg(border)
        .arg(soft)
        .arg(hover)
        .arg(subtle);
    QString themed = sheet;
    themed.replace(QStringLiteral("@RAILBG@"),
                   m_dark ? QStringLiteral("rgba(16, 16, 20, 0.92)")
                          : QStringLiteral("rgba(255, 255, 255, 0.86)"));
    themed.replace(QStringLiteral("@CHIPBG@"),
                   m_dark ? QStringLiteral("rgba(20, 20, 24, 0.92)")
                          : QStringLiteral("rgba(255, 255, 255, 0.94)"));
    themed.replace(QStringLiteral("@HAIRLINE@"),
                   m_dark ? QStringLiteral("rgba(255, 255, 255, 0.08)")
                          : QStringLiteral("rgba(9, 9, 11, 0.08)"));
    themed.replace(QStringLiteral("@TERMINALBG@"),
                   m_dark ? QStringLiteral("#0B0B0E")
                          : QStringLiteral("#FAFAFB"));
    themed.replace(QStringLiteral("@SEGIND@"),
                   m_dark ? QStringLiteral("#27272A")
                          : QStringLiteral("#FFFFFF"));
    themed.replace(QStringLiteral("@SEGINDBORDER@"),
                   m_dark ? QStringLiteral("rgba(255, 255, 255, 0.12)")
                          : QStringLiteral("#E4E4E7"));
    themed.replace(QStringLiteral("@PRIMARYBG@"),
                   m_dark ? QStringLiteral("#F4F4F5")
                          : QStringLiteral("#18181B"));
    themed.replace(QStringLiteral("@PRIMARYFG@"),
                   m_dark ? QStringLiteral("#09090B")
                          : QStringLiteral("#FFFFFF"));
    themed.replace(QStringLiteral("@PRIMARYHOVER@"),
                   m_dark ? QStringLiteral("#FFFFFF")
                          : QStringLiteral("#27272A"));
    themed.replace(QStringLiteral("@PRIMARYPRESS@"),
                   m_dark ? QStringLiteral("#E4E4E7")
                          : QStringLiteral("#09090B"));
    themed.replace(QStringLiteral("@PRIMARYBORDER@"),
                   m_dark ? QStringLiteral("#FAFAFA")
                          : QStringLiteral("#18181B"));
    themed.replace(QStringLiteral("@HOVER@"),
                   m_dark ? QStringLiteral("rgba(255, 255, 255, 0.08)")
                          : QStringLiteral("rgba(24, 24, 27, 0.06)"));
    themed.replace(QStringLiteral("@CHECKEDBG@"),
                   m_dark ? QStringLiteral("rgba(255, 255, 255, 0.14)")
                          : QStringLiteral("rgba(24, 24, 27, 0.10)"));
    themed.replace(QStringLiteral("@CHECKEDBORDER@"),
                   m_dark ? QStringLiteral("rgba(255, 255, 255, 0.28)")
                          : QStringLiteral("rgba(24, 24, 27, 0.28)"));
    themed.replace(QStringLiteral("@ACCENTSOFT@"),
                   m_dark ? QStringLiteral("rgba(255, 255, 255, 0.24)")
                          : QStringLiteral("rgba(24, 24, 27, 0.24)"));
    themed.replace(QStringLiteral("@SCROLLHANDLE@"),
                   m_dark ? QStringLiteral("rgba(161, 161, 170, 0.36)")
                          : QStringLiteral("rgba(24, 24, 27, 0.20)"));
    themed.replace(QStringLiteral("@SCROLLHOVER@"),
                   m_dark ? QStringLiteral("rgba(161, 161, 170, 0.68)")
                          : QStringLiteral("rgba(24, 24, 27, 0.40)"));
    themed.replace(QStringLiteral("@ACCENT@"), accent);
    themed.replace(QStringLiteral("@KEYPADBG@"),
                   m_dark ? QStringLiteral("qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 rgba(28,28,34,0.92),stop:0.55 rgba(20,20,24,0.82),stop:1 rgba(12,12,15,0.72))")
                          : QStringLiteral("qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 rgba(255,255,255,0.94),stop:0.55 rgba(248,248,250,0.82),stop:1 rgba(240,240,244,0.70))"));
    themed.replace(QStringLiteral("@KEYPADBORDER@"),
                   m_dark ? QStringLiteral("rgba(255,255,255,0.14)")
                          : QStringLiteral("rgba(24,24,27,0.10)"));
    themed.replace(QStringLiteral("@KEYPADBTN@"),
                   m_dark ? QStringLiteral("rgba(255,255,255,0.08)")
                          : QStringLiteral("rgba(255,255,255,0.80)"));
    themed.replace(QStringLiteral("@KEYPADBTNBORDER@"),
                   m_dark ? QStringLiteral("rgba(255,255,255,0.13)")
                          : QStringLiteral("rgba(24,24,27,0.10)"));
    themed.replace(QStringLiteral("@KEYPADBTNHOVER@"),
                   m_dark ? QStringLiteral("rgba(255,255,255,0.16)")
                          : QStringLiteral("rgba(24,24,27,0.08)"));
    themed.replace(QStringLiteral("@KEYPADBTNPRESSED@"),
                   m_dark ? QStringLiteral("rgba(255,255,255,0.24)")
                          : QStringLiteral("rgba(24,24,27,0.15)"));
    themed.replace(QStringLiteral("@KEYPADBTNDISABLED@"),
                   m_dark ? QStringLiteral("rgba(255,255,255,0.04)")
                          : QStringLiteral("rgba(255,255,255,0.44)"));
    themed.replace(QStringLiteral("@KEYPADBTNDISABLEDBORDER@"),
                   m_dark ? QStringLiteral("rgba(255,255,255,0.07)")
                          : QStringLiteral("rgba(24,24,27,0.06)"));
    setStyleSheet(scaleStyleSheet(themed, m_uiScale));

    QFont mono(QStringLiteral("Cascadia Mono"));
    if (!mono.exactMatch()) mono = QFont(QStringLiteral("Consolas"));
    mono.setPointSizeF(9.5 * m_uiScale);
    m_logView->setFont(mono);
    if (auto *hl = dynamic_cast<LogSyntaxHighlighter *>(m_logHighlighter))
        hl->setDark(m_dark);
    if (auto *ind = dynamic_cast<RailIndicatorWidget *>(m_railIndicator))
        ind->setDark(m_dark);
    if (m_logTickerLabel) {
        QFont tickerFont = mono;
        tickerFont.setPointSizeF(9.0 * m_uiScale);
        m_logTickerLabel->setFont(tickerFont);
    }
    updateSidebarToggle();
    updateRailIcons();
    updateRailIndicator(false);
    if (m_monitorPage)
        m_monitorPage->applyTheme(m_dark);
    if (m_wifiPage)
        m_wifiPage->applyTheme(m_dark);
    if (m_datasetPage)
        m_datasetPage->applyTheme(m_dark);
    ModernCombo::applyThemeAll(this, m_dark);
    if (m_keypadOverlay) {
        const QString buttonBg = m_dark ? QStringLiteral("rgba(255, 255, 255, 0.08)")
                                        : QStringLiteral("rgba(255, 255, 255, 0.90)");
        const QString buttonBorder = m_dark ? QStringLiteral("rgba(255, 255, 255, 0.14)")
                                            : QStringLiteral("rgba(24, 24, 27, 0.10)");
        const QString buttonHover = m_dark ? QStringLiteral("rgba(255, 255, 255, 0.16)")
                                           : QStringLiteral("rgba(24, 24, 27, 0.08)");
        const QString buttonPressed = m_dark ? QStringLiteral("rgba(255, 255, 255, 0.24)")
                                             : QStringLiteral("rgba(24, 24, 27, 0.15)");
        const QString disabledBg = m_dark ? QStringLiteral("rgba(255, 255, 255, 0.04)")
                                          : QStringLiteral("rgba(255, 255, 255, 0.50)");
        const QString disabledBorder = m_dark ? QStringLiteral("rgba(255, 255, 255, 0.07)")
                                              : QStringLiteral("rgba(24, 24, 27, 0.06)");
        m_keypadOverlay->setStyleSheet(QStringLiteral(R"(
            QPushButton#keypadButton, QPushButton#keypadArrowButton {
                background-color: %1;
                border: 1px solid %2;
                border-radius: %3px;
                color: %4;
                font-size: %5px;
                font-weight: 650;
                padding: 0;
            }
            QPushButton#keypadArrowButton { font-size: %6px; font-weight: 700; }
            QPushButton#keypadButton:hover, QPushButton#keypadArrowButton:hover {
                background-color: %7;
                border-color: %8;
            }
            QPushButton#keypadButton:pressed, QPushButton#keypadArrowButton:pressed {
                background-color: %9;
            }
            QPushButton#keypadButton:disabled, QPushButton#keypadArrowButton:disabled {
                color: %10;
                background-color: %11;
                border-color: %12;
            }
            QPushButton#keypadButton:disabled:hover, QPushButton#keypadArrowButton:disabled:hover {
                background-color: %7;
                border-color: %8;
            }
        )").arg(buttonBg, buttonBorder)
               .arg(px(17))
               .arg(m_dark ? QStringLiteral("#FAFAFA") : QStringLiteral("#09090B"))
               .arg(px(13))
               .arg(px(20))
               .arg(buttonHover, m_dark ? QStringLiteral("#F4F4F5") : QStringLiteral("#18181B"))
               .arg(buttonPressed)
               .arg(m_dark ? QStringLiteral("#71717A") : QStringLiteral("#A1A1AA"))
               .arg(disabledBg, disabledBorder));
        m_keypadOverlay->setProperty("glassDark", m_dark);
        m_keypadOverlay->setProperty("glassRadius", px(24));
        m_keypadOverlay->update();
        if (auto *shadow = qobject_cast<QGraphicsDropShadowEffect *>(m_keypadOverlay->graphicsEffect()))
            shadow->setColor(QColor(9, 9, 11, m_dark ? 130 : 42));
        updateKeypadGeometry();
    }
    applyNativeWindowTheme();
}

void MainWindow::toggleTheme()
{
    m_dark = !m_dark;
    QSettings().setValue(QStringLiteral("ui/dark"), m_dark);
    applyTheme();
}

void MainWindow::autoScanAndConnect()
{
    if (m_connectionMode != ConnectionMode::Ble)
        switchConnectionMode(ConnectionMode::Ble);
    m_autoConnect = true;
    startScan();
}

void MainWindow::startScan()
{
    m_deviceCount = 0;
    m_bleDeviceCountLabel->setText(QStringLiteral("扫描中 · 0 台"));
    m_scanButton->setEnabled(false);
    m_scanButton->setText(QStringLiteral("正在扫描…"));
    m_scanProgress->show();
    m_connectButton->setEnabled(false);
    m_deviceCombo->clear();
    m_ble->startScan();
}

void MainWindow::onDevicesCleared()
{
    m_deviceCombo->clear();
    m_connectButton->setEnabled(false);
    m_bleDeviceCountLabel->setText(QStringLiteral("0 台"));
}

void MainWindow::onDeviceDiscovered(const QString &name, const QString &address, int rssi)
{
    const QString displayName = name.trimmed().isEmpty() ? QStringLiteral("未命名设备") : name;
    const QString label = QStringLiteral("%1  ·  %2  ·  %3 dBm").arg(displayName, address).arg(rssi);
    m_deviceCombo->addItem(label);
    const int index = m_deviceCombo->count() - 1;
    m_deviceCombo->setItemData(index, address, Qt::UserRole + 1);
    ++m_deviceCount;
    m_bleDeviceCountLabel->setText(
        QStringLiteral("扫描中 · %1 台").arg(m_deviceCombo->count()));
    if (name.contains(QStringLiteral("Olfaction"), Qt::CaseInsensitive)) {
        m_deviceCombo->setCurrentIndex(index);
        appendLog(QStringLiteral("发现设备 %1 [%2]").arg(displayName, address));
        if (m_autoConnect) {
            m_autoConnect = false;
            m_ble->connectToDevice(index);
        }
    }
    m_connectButton->setEnabled(true);
}

void MainWindow::onScanFinished()
{
    const auto st = m_ble ? m_ble->state() : BleClient::State::Idle;
    const bool bleActive = (st == BleClient::State::Connecting
                            || st == BleClient::State::Discovering
                            || st == BleClient::State::Ready);
    m_scanButton->setEnabled(!bleActive);
    m_scanButton->setText(QStringLiteral("扫描设备"));
    m_scanProgress->hide();
    m_connectButton->setEnabled(bleActive || m_deviceCombo->count() > 0);
    m_bleDeviceCountLabel->setText(
        QStringLiteral("共 %1 台").arg(m_deviceCombo->count()));
    appendLog(QStringLiteral("BLE 扫描结束，共发现 %1 个设备").arg(m_deviceCombo->count()));
}

void MainWindow::connectOrDisconnect()
{
    if (m_connectionMode == ConnectionMode::Serial) {
        if (m_serial->isOpen()) {
            m_serial->closePort();
            return;
        }

        const QString portName = m_serialPortCombo->currentData().toString();
        const qint32 baudRate = m_baudCombo->currentData().toInt();
        if (m_serialDetailPort)
            m_serialDetailPort->setText(portName.isEmpty() ? QStringLiteral("--") : portName);
        if (m_serialDetailBaud)
            m_serialDetailBaud->setText(QString::number(baudRate));
        m_serial->openPort(portName, baudRate);
        return;
    }

    if (m_ble->state() == BleClient::State::Ready ||
        m_ble->state() == BleClient::State::Connecting ||
        m_ble->state() == BleClient::State::Discovering) {
        m_ble->disconnectDevice();
        return;
    }
    m_ble->connectToDevice(m_deviceCombo->currentIndex());
}

void MainWindow::onConnectionStateChanged(BleClient::State state, const QString &text)
{
    const bool connected = state == BleClient::State::Ready;
    const bool busy = state == BleClient::State::Connecting || state == BleClient::State::Discovering;
    const bool scanning = state == BleClient::State::Scanning;
    const bool error = state == BleClient::State::Error;

    if (m_connectionMode == ConnectionMode::Ble)
        updateConnectionUi(text, connected, busy, scanning, error);
    appendLog(text);
}

void MainWindow::switchConnectionMode(ConnectionMode mode)
{
    if (m_connectionMode == mode)
        return;

    // 防止误点另一模式直接断掉当前活跃连接：必须先手动断开
    if (m_connectionMode == ConnectionMode::Ble) {
        const auto s = m_ble->state();
        if (s == BleClient::State::Ready || s == BleClient::State::Scanning ||
            s == BleClient::State::Connecting || s == BleClient::State::Discovering) {
            m_bleModeButton->setChecked(true);
            m_serialModeButton->setChecked(false);
            updateModeIndicator(false);
            appendLog(QStringLiteral("BLE 已连接，请先手动断开 BLE 后再切换至串口"));
            return;
        }
    } else if (m_serial->isOpen()) {
        m_serialModeButton->setChecked(true);
        m_bleModeButton->setChecked(false);
        updateModeIndicator(false);
        appendLog(QStringLiteral("串口已连接，请先手动断开串口后再切换至 BLE"));
        return;
    }

    m_connectionMode = mode;
    m_bleModeButton->setChecked(mode == ConnectionMode::Ble);
    m_serialModeButton->setChecked(mode == ConnectionMode::Serial);
    updateModeIndicator(true);
    m_connectionStack->setCurrentIndex(mode == ConnectionMode::Ble ? 0 : 1);
    m_detailStack->setCurrentIndex(mode == ConnectionMode::Ble ? 0 : 1);

    if (mode == ConnectionMode::Ble) {
        m_footerNote->setText(QStringLiteral("发现设备后自动选中"));
        updateConnectionUi(QStringLiteral("等待 BLE 连接"), false, false, false, false);
        appendLog(QStringLiteral("已切换到 BLE 蓝牙连接模式"));
    } else {
        m_footerNote->setText(QStringLiteral("选择 ESP32 所在 COM 口，115200 8N1"));
        refreshSerialPorts();
        if (m_serialPortCombo->count() == 0)
            updateConnectionUi(QStringLiteral("未发现可用串口"), false, false, false, true);
        else
            updateConnectionUi(QStringLiteral("请选择串口并连接"), false, false, false, false);
        appendLog(QStringLiteral("已切换到 USB 串口连接模式"));
    }
}

void MainWindow::updateConnectionUi(const QString &text, bool connected, bool busy,
                                    bool scanning, bool error)
{
    m_statusLabel->setText(text);
    updateRailIcons();

    // 断开时隐藏统计
    if (!connected) {
        m_statsArmed = false;
        if (m_statsLabel)
            m_statsLabel->setVisible(false);
    }

    // WiFi 配置：连上才解锁；刚连上时问一次设备当前状态
    const bool wasConnected = m_wifiUnlocked;
    m_wifiUnlocked = connected;
    setWifiControlsEnabled(connected);
    setControlButtonsEnabled(connected);
    if (connected && !wasConnected) {
        // 串口打开会拉 DTR/RTS 让板子复位，立刻发命令会掉在复位窗口里，
        // 所以串口多等 2 秒；BLE 已经走完服务发现，给 300 ms 就够，并补问一次防丢包。
        const int delayMs = m_connectionMode == ConnectionMode::Serial ? 2000 : 300;
        QTimer::singleShot(delayMs, this, &MainWindow::requestWifiStatus);
        QTimer::singleShot(delayMs + 1800, this, &MainWindow::requestWifiStatus);
    }

    QString color;
    if (error) color = QStringLiteral("#E5484D");
    else if (connected) color = stateColor(m_dark, true);
    else color = stateColor(m_dark, false);
    updateStatusIndicator(color, connected);

    // 数据集采集页：只有链路就绪才允许开始录制，并把链路名写进提示
    if (m_datasetPage) {
        QString linkText = QStringLiteral("未连接");
        if (connected) {
            if (m_connectionMode == ConnectionMode::Ble) {
                const QString name = m_deviceCombo->currentText().trimmed();
                linkText = name.isEmpty() ? QStringLiteral("BLE 设备")
                                          : QStringLiteral("BLE · %1").arg(name);
            } else {
                const QString port = m_serialPortCombo->currentData().toString();
                linkText = port.isEmpty() ? QStringLiteral("USB 串口")
                                          : QStringLiteral("串口 · %1").arg(port);
            }
        }
        m_datasetPage->setLinkState(connected, linkText);
    }

    if (m_connectionMode == ConnectionMode::Ble) {
        m_scanProgress->setVisible(scanning);
        m_scanButton->setEnabled(!scanning && !busy && !connected);
        if (scanning) m_scanButton->setText(QStringLiteral("正在扫描…"));
        else if (!busy && !connected) m_scanButton->setText(QStringLiteral("扫描设备"));

        if (connected || busy) {
            m_connectButton->setText(busy ? QStringLiteral("取消连接") : QStringLiteral("断开连接"));
            m_connectButton->setEnabled(true);
        } else {
            m_connectButton->setText(QStringLiteral("连接设备"));
            m_connectButton->setEnabled(m_deviceCombo->count() > 0);
        }
        return;
    }

    m_serialProgress->setVisible(busy);
    m_serialPortCombo->setEnabled(!connected && !busy);
    m_baudCombo->setEnabled(!connected && !busy);
    m_serialRefreshButton->setEnabled(!connected && !busy);
    m_serialConnectButton->setText(busy ? QStringLiteral("正在连接…")
                                        : connected ? QStringLiteral("断开串口")
                                                    : QStringLiteral("连接串口"));
    m_serialConnectButton->setEnabled(connected || busy || m_serialPortCombo->count() > 0);
}
void MainWindow::updateModeIndicator(bool animate)
{
    if (!m_modeSegment || !m_modeIndicator || !m_bleModeButton || !m_serialModeButton)
        return;

    QPushButton *target = m_connectionMode == ConnectionMode::Ble
        ? m_bleModeButton : m_serialModeButton;
    const QRect targetGeometry = target->geometry().adjusted(0, 0, -1, -1);
    if (targetGeometry.width() <= 0 || targetGeometry.height() <= 0)
        return;

    m_modeIndicator->show();
    m_modeIndicator->raise();
    m_bleModeButton->raise();
    m_serialModeButton->raise();

    if (!animate || !m_modeIndicatorAnimation) {
        m_modeIndicatorAnimation->stop();
        m_modeIndicator->setGeometry(targetGeometry);
        return;
    }

    m_modeIndicatorAnimation->stop();
    m_modeIndicatorAnimation->setStartValue(m_modeIndicator->geometry());
    m_modeIndicatorAnimation->setEndValue(targetGeometry);
    m_modeIndicatorAnimation->start();
}

void MainWindow::updateStatusIndicator(const QString &colorHex, bool breathing)
{
    m_statusBaseColor = colorHex;
    if (auto *dot = dynamic_cast<BreathingDot *>(m_statusDot))
        dot->setState(QColor(colorHex), breathing);
}

void MainWindow::updateRailIndicator(bool animate)
{
    if (!m_rail || !m_railIndicator || !m_pageStack)
        return;
    const int idx = m_pageStack->currentIndex();
    if (idx < 0 || idx >= m_tabButtons.size())
        return;
    QPushButton *target = m_tabButtons.at(idx);
    if (!target)
        return;
    const QRect rect = target->geometry();
    if (rect.width() <= 0 || rect.height() <= 0)
        return;

    const bool wasVisible = m_railIndicator->isVisible() && !m_railIndicator->geometry().isEmpty();
    m_railIndicator->show();
    m_railIndicator->lower();
    for (QPushButton *btn : m_tabButtons) {
        if (btn)
            btn->raise();
    }

    if (!animate || !m_railIndicatorAnim || !wasVisible) {
        if (m_railIndicatorAnim)
            m_railIndicatorAnim->stop();
        m_railIndicator->setGeometry(rect);
        return;
    }
    m_railIndicatorAnim->stop();
    m_railIndicatorAnim->setStartValue(m_railIndicator->geometry());
    m_railIndicatorAnim->setEndValue(rect);
    m_railIndicatorAnim->start();
}

void MainWindow::onLineReceived(const QByteArray &line)
{
    m_lastRawLine = QString::fromUtf8(line);
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(line, &parseError);
    if (!doc.isObject()) {
        appendLog(QStringLiteral("原始数据：%1").arg(m_lastRawLine));
        return;
    }

    const QJsonObject object = doc.object();
    const QString type = object.value(QStringLiteral("type")).toString();

    if (type == QStringLiteral("hello")) {
        appendLog(QStringLiteral("设备握手成功：%1 · 固件 %2 · 周期 %3 ms")
                      .arg(object.value(QStringLiteral("device")).toString(),
                           object.value(QStringLiteral("fw")).toString())
                      .arg(object.value(QStringLiteral("interval_ms")).toInt()));
        // 上报 dataset 页：设备名与固件版本会写进上传报文，便于溯源
        if (m_datasetPage) {
            m_datasetPage->setDeviceIdentity(object.value(QStringLiteral("device")).toString(),
                                             object.value(QStringLiteral("fw")).toString());
            const QString prof = object.value(QStringLiteral("heater_profile")).toString();
            if (!prof.isEmpty())
                m_datasetPage->setHeaterProfileFromDevice(prof);
        }
        return;
    }

    if (type == QStringLiteral("heater")) {
        const QString prof = object.value(QStringLiteral("profile")).toString();
        const int periodMs = object.value(QStringLiteral("period_ms")).toInt();
        appendLog(QStringLiteral("加热调制策略同步：%1 · 周期 %2 ms").arg(prof).arg(periodMs));
        if (m_datasetPage && !prof.isEmpty())
            m_datasetPage->setHeaterProfileFromDevice(prof);
        return;
    }

    if (type == QStringLiteral("wifi")) {
        updateWifiStatus(object);
        return;
    }
    if (type == QStringLiteral("ack")) {
        appendLog(QStringLiteral("设备回执：%1").arg(m_lastRawLine));
        return;
    }

    if (type == QStringLiteral("i2c")) {
        QStringList devices;
        const QJsonArray list = object.value(QStringLiteral("devices")).toArray();
        for (const QJsonValue &value : list)
            devices.append(value.toString());
        QString text = QStringLiteral("I2C 扫描：%1")
                           .arg(devices.isEmpty() ? QStringLiteral("没有设备应答")
                                                  : devices.join(QStringLiteral(", ")));
        text += QStringLiteral("   BME690 %1")
                    .arg(object.value(QStringLiteral("bme690")).toBool() ? QStringLiteral("在线")
                                                                        : QStringLiteral("未接"));
        text += QStringLiteral("   SCD41 %1")
                    .arg(object.value(QStringLiteral("scd41")).toBool() ? QStringLiteral("在线")
                                                                       : QStringLiteral("未接"));
        const QString i2cError = object.value(QStringLiteral("error")).toString();
        if (!i2cError.isEmpty())
            text += QStringLiteral("   错误：%1").arg(i2cError);
        appendLog(text);
        return;
    }

    if (type == QStringLiteral("aux")) {
        QString text;
        const QJsonValue co2 = object.value(QStringLiteral("co2_ppm"));
        if (co2.isDouble())
            text += QStringLiteral("CO2 %1 ppm").arg(co2.toInt());
        else
            text += object.value(QStringLiteral("scd41_present")).toBool()
                        ? QStringLiteral("SCD41 预热中")
                        : QStringLiteral("SCD41 未接入");

        text += QStringLiteral("   MQ-137 ");
        const QJsonValue nh3 = object.value(QStringLiteral("nh3_rs_kohm"));
        const qint64 warmup = object.value(QStringLiteral("warmup_ms")).toInteger();
        if (nh3.isDouble()) {
            text += QStringLiteral("%1 kΩ").arg(nh3.toDouble(), 0, 'f', 1);
        } else if (warmup > 0) {
            text += QStringLiteral("预热 %1 s").arg(warmup / 1000);
        } else if (object.value(QStringLiteral("r0_kohm")).isNull()) {
            text += QStringLiteral("待标定 R0");
        } else {
            text += QStringLiteral("未接线");
        }

        text += QStringLiteral("   加热 %1")
                    .arg(object.value(QStringLiteral("heater")).toBool() ? QStringLiteral("开")
                                                                        : QStringLiteral("关"));
        text += QStringLiteral("   ADC %1 mV（波动 %2 mV）")
                    .arg(object.value(QStringLiteral("nh3_adc_mv")).toInt())
                    .arg(object.value(QStringLiteral("nh3_span_mv")).toInt());
        appendLog(text);
        return;
    }

    if (type != QStringLiteral("sensor")) {
        appendLog(m_lastRawLine);
        return;
    }

    const auto valueText = [](const QJsonObject &obj, const QString &key, int decimals) {
        const QJsonValue value = obj.value(key);
        return value.isDouble()
            ? QString::number(value.toDouble(), 'f', decimals)
            : QStringLiteral("--");
    };

    const QString tempText = valueText(object, QStringLiteral("temp_c"), 2);
    const QString humiText = valueText(object, QStringLiteral("humidity_pct"), 2);
    const QString pressText = valueText(object, QStringLiteral("pressure_hpa"), 2);
    const QString gasText = valueText(object, QStringLiteral("gas_kohm"), 2);

    const bool present = object.value(QStringLiteral("present")).toBool();
    const bool valid = object.value(QStringLiteral("valid")).toBool();
    const bool gasValid = object.value(QStringLiteral("gas_valid")).toBool();
    // heat_stable 是后加的字段：老固件/演示数据没有这个键时按"已稳定"处理
    const bool heatStable = object.contains(QStringLiteral("heat_stable"))
                                ? object.value(QStringLiteral("heat_stable")).toBool()
                                : true;
    const QString sensorState = !present ? QStringLiteral("未找到")
                               : !valid ? QStringLiteral("读取失败")
                               : (gasValid && !heatStable) ? QStringLiteral("预热中 / Rs 未稳定")
                               : gasValid ? QStringLiteral("正常")
                                          : QStringLiteral("环境正常 / Rs 无效");

    // 写入实时曲线历史（监测页用）
    const bool hasScd41Fields = object.contains(QStringLiteral("scd41_present")) ||
                                object.contains(QStringLiteral("co2_ppm"));
    const bool scdPresent = object.value(QStringLiteral("scd41_present")).toBool();
    const bool scdValid = object.value(QStringLiteral("scd41_valid")).toBool();
    const QJsonValue co2Value = object.value(QStringLiteral("co2_ppm"));
    const bool co2Ok = co2Value.isDouble() && (!object.contains(QStringLiteral("scd41_valid")) || scdValid);

    QString scdBadge;
    if (co2Ok) {
        const QJsonValue scdT = object.value(QStringLiteral("scd41_temp_c"));
        const QJsonValue scdH = object.value(QStringLiteral("scd41_humi_pct"));
        if (scdT.isDouble() && scdH.isDouble()) {
            scdBadge = QStringLiteral("SCD41 · %1°C / %2%")
                           .arg(scdT.toDouble(), 0, 'f', 1)
                           .arg(scdH.toDouble(), 0, 'f', 0);
        } else {
            scdBadge = QStringLiteral("SCD41 · 正常");
        }
    } else if (scdPresent) {
        scdBadge = QStringLiteral("SCD41 · 预热中");
    } else if (hasScd41Fields) {
        scdBadge = QStringLiteral("SCD41 · 未接入");
    } else {
        scdBadge = QStringLiteral("SCD41 · 等待");
    }

    const QString bmeEnvBadge = !present ? QStringLiteral("BME690 · 未找到")
                               : valid ? QStringLiteral("BME690 · 正常")
                                       : QStringLiteral("BME690 · 异常");
    const QString heaterProfile = object.value(QStringLiteral("heater_profile")).toString().trimmed();
    const QJsonArray tmArr = object.value(QStringLiteral("tm_steps")).toArray();
    const bool hasTmSteps = tmArr.size() > 1;
    const QString bmeGasBadge = !present ? QStringLiteral("BME690 · 未找到")
                               : !valid ? QStringLiteral("BME690 · 异常")
                               : !gasValid ? QStringLiteral("BME690 · Rs 无效")
                               : !heatStable ? QStringLiteral("BME690 · 预热中")
                               : hasTmSteps ? QStringLiteral("%1步温调").arg(tmArr.size())
                                            : QStringLiteral("BME690 · 稳定");

    {
        SensorPoint point;
        point.ms = object.value(QStringLiteral("ms")).toInteger();
        if (point.ms <= 0)
            point.ms = QDateTime::currentMSecsSinceEpoch();
        const auto numberOrNan = [&object](const QString &key) {
            const QJsonValue value = object.value(key);
            return value.isDouble() ? value.toDouble() : qQNaN();
        };
        point.temp = valid ? numberOrNan(QStringLiteral("temp_c")) : qQNaN();
        point.humidity = valid ? numberOrNan(QStringLiteral("humidity_pct")) : qQNaN();
        point.pressure = valid ? numberOrNan(QStringLiteral("pressure_hpa")) : qQNaN();
        /* 预热首帧的 Rs 会到几百 kΩ 甚至上 MΩ，绘进曲线会把 Y 轴量程拉偏；
         * 未稳定时给 NaN，让曲线断开而不是画假尖峰。 */
        point.gas = (valid && gasValid && heatStable) ? numberOrNan(QStringLiteral("gas_kohm")) : qQNaN();
        point.co2 = co2Ok ? co2Value.toDouble() : qQNaN();
        point.heaterProfile = heaterProfile;
        if (valid && hasTmSteps) {
            point.tmSteps.reserve(tmArr.size());
            for (const QJsonValue &v : tmArr) {
                const QJsonObject stObj = v.toObject();
                TmStepPoint st;
                st.tempC = stObj.value(QStringLiteral("t")).toInt();
                const QJsonValue rsV = stObj.value(QStringLiteral("rs"));
                st.ok = stObj.value(QStringLiteral("ok")).toInt(1) != 0;
                st.rs = (rsV.isDouble() && st.ok) ? rsV.toDouble() : qQNaN();
                point.tmSteps.append(st);
            }
        }
        m_history.append(point);
        if (m_monitorPage) {
            m_monitorPage->updateSensorBadges(
                bmeEnvBadge, present && valid,
                bmeGasBadge, present && valid && gasValid && heatStable,
                present && valid && (!gasValid || !heatStable),
                scdBadge, co2Ok, scdPresent && !co2Ok);
            m_monitorPage->appendSample();
        }
    }

    // 数据集采集页：录制中把同一份真实帧存进待上传样本
    if (m_datasetPage)
        m_datasetPage->appendSensorFrame(object);

    QString human = QStringLiteral("T %1 °C   H %2 %RH   P %3 hPa   Rs %4 kΩ   %5")
                        .arg(tempText, humiText, pressText, gasText, sensorState);

    // 辅助气体通道（SCD41 CO2，以及兼容旧固件的 MQ-137 NH3）
    if (co2Ok) {
        human += QStringLiteral("   CO2 %1 ppm").arg(co2Value.toInt());
    } else if (scdPresent) {
        human += QStringLiteral("   CO2 预热中");
    } else if (hasScd41Fields) {
        human += QStringLiteral("   CO2 未接入");
    }

    const QJsonValue nh3Value = object.value(QStringLiteral("nh3_rs_kohm"));
    if (nh3Value.isDouble()) {
        human += QStringLiteral("   NH3 %1 kΩ").arg(nh3Value.toDouble(), 0, 'f', 1);
    } else {
        const QJsonValue warmValue = object.value(QStringLiteral("nh3_warmup_ms"));
        if (warmValue.isDouble() && warmValue.toInteger() > 0)
            human += QStringLiteral("   NH3 预热 %1 s").arg(warmValue.toInteger() / 1000);
    }

    const qint64 sample = object.value(QStringLiteral("sample")).toInteger();
    if (sample > 0)
        human += QStringLiteral("   #%1").arg(sample);

    // 连接统计：连接时长 + 已收帧数（纯文字，无背景；未连接时不显示）
    if (!m_statsArmed) {
        m_connTimer.start();
        m_frameCount = 0;
        m_statsArmed = true;
        if (m_statsLabel)
            m_statsLabel->setVisible(true);
    }
    ++m_frameCount;
    if (m_statsLabel) {
        const qint64 secs = m_connTimer.elapsed() / 1000;
        m_statsLabel->setText(QStringLiteral("已连接 %1:%2:%3 · 已收 %4 帧")
                                  .arg(secs / 3600, 2, 10, QLatin1Char('0'))
                                  .arg((secs / 60) % 60, 2, 10, QLatin1Char('0'))
                                  .arg(secs % 60, 2, 10, QLatin1Char('0'))
                                  .arg(m_frameCount));
    }

    // 日志里的采样行降频：数据照收（曲线、统计仍是 1 Hz），只在日志里每 5 秒留一条
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (m_lastSensorLogMs == 0 || nowMs - m_lastSensorLogMs >= 5000) {
        m_lastSensorLogMs = nowMs;
        appendLog(human, false);
    }
}

void MainWindow::appendLog(const QString &message, bool notify)
{
    if (!m_logView) return;
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    const QString line = QStringLiteral("[%1] %2").arg(stamp, message);

    if (m_logPaused) {
        // 暂停时只缓存，不上屏；数据解析、曲线、统计都照常
        m_pausedLines.append(line);
        if (m_pausedLines.size() > 2000)
            m_pausedLines.removeFirst();
        if (m_logPauseButton)
            m_logPauseButton->setText(QStringLiteral("继续(%1)").arg(m_pausedLines.size()));
        if (m_logPausedHint) {
            m_logPausedHint->setText(QStringLiteral("已暂停 · 缓存 %1 条").arg(m_pausedLines.size()));
            m_logPausedHint->setVisible(true);
        }
        if (m_logTickerLabel)
            m_logTickerLabel->setText(QStringLiteral("日志已暂停 · 已缓存 %1 条，点「继续」回放")
                                          .arg(m_pausedLines.size()));
        return;
    }

    m_logView->appendPlainText(line);
    m_lastLogLine = line;
    updateLogTickerText();
    if (notify && m_logTicker && m_logTickerTimer
        && m_pageStack && m_pageStack->currentIndex() != 0) {
        m_logTicker->show();
        m_logTickerTimer->start();
    }
    if (m_logView) {
        auto *bar = m_logView->verticalScrollBar();
        bar->setValue(bar->maximum());
    }
}

void MainWindow::onBleLog(const QString &message)
{
    appendLog(message);
}

void MainWindow::onSerialStateChanged(SerialClient::State state, const QString &text)
{
    const bool connected = state == SerialClient::State::Connected;
    const bool busy = state == SerialClient::State::Connecting;
    const bool error = state == SerialClient::State::Error;

    if (m_connectionMode == ConnectionMode::Serial) {
        const QString statusText = connected
            ? QStringLiteral("串口已连接 · %1").arg(m_serial->portName())
            : text;
        updateConnectionUi(statusText, connected, busy, false, error);
    }

    if (connected) {
        if (m_serialDetailPort)
            m_serialDetailPort->setText(m_serial->portName());
        if (m_serialDetailBaud)
            m_serialDetailBaud->setText(QString::number(m_serial->baudRate()));
    }
    appendLog(text);
}

void MainWindow::refreshSerialPorts()
{
    const QString previousPort = m_serialPortCombo->currentData().toString();
    m_serialPortCombo->clear();

    const auto ports = QSerialPortInfo::availablePorts();
    int preferredIndex = -1;
    for (const QSerialPortInfo &port : ports) {
        QString label = port.portName();
        QString description = port.description().trimmed();
        const QString identity = description + QStringLiteral(" ") + port.manufacturer();
        const bool likelyEsp32 =
            identity.contains(QStringLiteral("CH340"), Qt::CaseInsensitive) ||
            identity.contains(QStringLiteral("CP210"), Qt::CaseInsensitive) ||
            identity.contains(QStringLiteral("ESP32"), Qt::CaseInsensitive) ||
            identity.contains(QStringLiteral("USB-SERIAL"), Qt::CaseInsensitive) ||
            identity.contains(QStringLiteral("Silicon Labs"), Qt::CaseInsensitive);
        if (preferredIndex < 0 && likelyEsp32)
            preferredIndex = m_serialPortCombo->count();

        if (description.contains(QStringLiteral("CH340"), Qt::CaseInsensitive))
            description = QStringLiteral("CH340");
        else if (description.contains(QStringLiteral("CP210"), Qt::CaseInsensitive))
            description = QStringLiteral("CP210x");
        else if (description.contains(QStringLiteral("蓝牙"), Qt::CaseInsensitive))
            description = QStringLiteral("蓝牙串口");
        else if (description.contains(QStringLiteral("USB-SERIAL"), Qt::CaseInsensitive))
            description = QStringLiteral("USB 串口");
        else if (description.size() > 10)
            description = description.left(10) + QStringLiteral("…");

        if (!description.isEmpty())
            label += QStringLiteral(" · %1").arg(description);
        m_serialPortCombo->addItem(label, port.portName());
    }

    if (m_serialPortCombo->count() > 0) {
        int selectedIndex = previousPort.isEmpty() ? -1 : m_serialPortCombo->findData(previousPort);
        if (selectedIndex < 0)
            selectedIndex = preferredIndex >= 0 ? preferredIndex : 0;
        m_serialPortCombo->setCurrentIndex(selectedIndex);
    }

    if (m_serialPortCombo->count() > 0) {
        const QString selectedPort = m_serialPortCombo->currentData().toString();
        if (m_serialDetailPort)
            m_serialDetailPort->setText(selectedPort);
        if (m_serialDetailBaud)
            m_serialDetailBaud->setText(m_baudCombo->currentText());
        appendLog(QStringLiteral("发现 %1 个串口，当前选择 %2")
                      .arg(m_serialPortCombo->count())
                      .arg(selectedPort));
        if (m_connectionMode == ConnectionMode::Serial && !m_serial->isOpen())
            updateConnectionUi(QStringLiteral("请选择串口并连接"), false, false, false, false);
    } else {
        if (m_serialDetailPort)
            m_serialDetailPort->setText(QStringLiteral("--"));
        appendLog(QStringLiteral("未发现可用串口，请检查 USB 线和 CH340/CP210x 驱动"));
        if (m_connectionMode == ConnectionMode::Serial)
            updateConnectionUi(QStringLiteral("未发现可用串口"), false, false, false, true);
    }

    m_serialConnectButton->setEnabled(m_serialPortCombo->count() > 0 && !m_serial->isOpen());
}

void MainWindow::onSerialLineReceived(const QByteArray &line)
{
    QString text = QString::fromUtf8(line).trimmed();
    if (text.isEmpty())
        return;

    static const QRegularExpression ansiEscape(QStringLiteral("\\x1B\\[[0-?]*[ -/]*[@-~]"));
    static const QRegularExpression controlChars(
        QStringLiteral("[\\x00-\\x08\\x0B\\x0C\\x0E-\\x1F\\x7F]"));
    text.remove(ansiEscape);
    text.remove(controlChars);
    text.replace(QLatin1Char('\r'), QLatin1Char(' '));
    text = text.simplified();
    if (text.isEmpty())
        return;

    QString candidate = text;
    const int marker = text.indexOf(QStringLiteral("OLF_JSON"));
    if (marker >= 0)
        candidate = text.mid(marker + 8).trimmed();

    const int jsonStart = candidate.indexOf('{');
    const int jsonEnd = candidate.lastIndexOf('}');
    if (jsonStart >= 0 && jsonEnd > jsonStart) {
        const QByteArray json = candidate.mid(jsonStart, jsonEnd - jsonStart + 1).toUtf8();
        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
        if (parseError.error == QJsonParseError::NoError && doc.isObject()) {
            const QString type = doc.object().value(QStringLiteral("type")).toString();
            static const QStringList kForwardedTypes = {
                QStringLiteral("sensor"), QStringLiteral("hello"), QStringLiteral("wifi"),
                QStringLiteral("ack"), QStringLiteral("i2c"), QStringLiteral("aux"),
                QStringLiteral("heater"),
            };
            if (kForwardedTypes.contains(type)) {
                onLineReceived(json);
                return;
            }
        }
    }

    static const QRegularExpression legacySensor(
        QStringLiteral(R"(BME690\s+#(\d+):\s*([-+0-9.]+)\s*°C\s*([-+0-9.]+)\s*%\s*([-+0-9.]+)\s*hPa\s*Rs=([-+0-9.]+)\s*kΩ)"));
    const QRegularExpressionMatch match = legacySensor.match(text);
    if (match.hasMatch()) {
        QJsonObject object;
        object.insert(QStringLiteral("type"), QStringLiteral("sensor"));
        object.insert(QStringLiteral("ms"), QDateTime::currentMSecsSinceEpoch());
        object.insert(QStringLiteral("temp_c"), match.captured(2).toDouble());
        object.insert(QStringLiteral("humidity_pct"), match.captured(3).toDouble());
        object.insert(QStringLiteral("pressure_hpa"), match.captured(4).toDouble());
        object.insert(QStringLiteral("gas_kohm"), match.captured(5).toDouble());
        object.insert(QStringLiteral("valid"), true);
        object.insert(QStringLiteral("gas_valid"), true);
        object.insert(QStringLiteral("present"), true);
        object.insert(QStringLiteral("sample"), match.captured(1).toInt());
        onLineReceived(QJsonDocument(object).toJson(QJsonDocument::Compact));
        return;
    }

    if (text.contains(QStringLiteral("OLF_JSON"))) {
        appendLog(QStringLiteral("串口数据解析失败 | %1").arg(text));
    } else if (text.contains(QStringLiteral("E (")) ||
               text.contains(QStringLiteral("W (")) ||
               text.contains(QStringLiteral("ESP_FAIL")) ||
               text.contains(QStringLiteral("失败"))) {
        appendLog(QStringLiteral("串口警告 | %1").arg(text));
    }
}
void MainWindow::showDemoSnapshot()
{
    if (m_connectionMode != ConnectionMode::Ble)
        switchConnectionMode(ConnectionMode::Ble);
    m_deviceCombo->clear();
    m_deviceCombo->addItem(QStringLiteral("Olfaction-ESP32 · DEMO · -42 dBm"));
    m_deviceCombo->setCurrentIndex(0);
    m_bleDeviceCountLabel->setText(QStringLiteral("共 1 台"));
    onConnectionStateChanged(BleClient::State::Ready, QStringLiteral("已连接 · 实时数据"));
    onLineReceived(QByteArrayLiteral(
        R"({"type":"hello","device":"Olfaction-ESP32","fw":"1.1.0-tm","interval_ms":1000,"heater_profile":"tm_4step_200_260_320_380"})"));
    onLineReceived(QByteArrayLiteral(
        R"({"type":"sensor","ms":1268000,"temp_c":27.24,"humidity_pct":56.71,"pressure_hpa":1009.06,"gas_kohm":88.42,"valid":true,"gas_valid":true,"heat_stable":true,"co2_ppm":611,"nh3_rs_kohm":22.2,"nh3_adc_mv":518,"nh3_valid":true,"nh3_warmup_ms":0,"present":true,"chip_id":97,"variant_id":2,"sample":1268,"heater_profile":"tm_4step_200_260_320_380","tm_steps":[{"t":200,"d":150,"rs":142.35,"ok":1},{"t":260,"d":150,"rs":108.60,"ok":1},{"t":320,"d":150,"rs":88.42,"ok":1},{"t":380,"d":150,"rs":63.18,"ok":1}]})"));
    onLineReceived(QByteArrayLiteral(
        R"({"type":"sensor","ms":1269000,"temp_c":27.25,"humidity_pct":56.67,"pressure_hpa":1009.05,"gas_kohm":88.15,"valid":true,"gas_valid":true,"heat_stable":true,"co2_ppm":612,"nh3_rs_kohm":22.1,"nh3_adc_mv":520,"nh3_valid":true,"nh3_warmup_ms":0,"present":true,"chip_id":97,"variant_id":2,"sample":1269,"heater_profile":"tm_4step_200_260_320_380","tm_steps":[{"t":200,"d":150,"rs":141.90,"ok":1},{"t":260,"d":150,"rs":108.22,"ok":1},{"t":320,"d":150,"rs":88.15,"ok":1},{"t":380,"d":150,"rs":62.94,"ok":1}]})"));
    onLineReceived(QByteArrayLiteral(
        R"({"type":"aux","co2_ppm":612,"scd41_present":true,"nh3_rs_kohm":22.1,"nh3_adc_mv":520,"nh3_span_mv":3,"nh3_valid":true,"heater":true,"warmup_ms":0,"r0_kohm":21.4})"));
}


// 演示用：灌入 count 帧 1 Hz 的合成多步温度调制数据，让监测页的曲线有内容
void MainWindow::feedDemoStream(int count)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (int i = 0; i < count; ++i) {
        const double t = double(i);
        const double temp = 20.1 + 0.25 * qSin(t / 120.0) + 0.02 * qSin(t / 7.0);
        const double humi = 47.5 - 0.8 * qSin(t / 100.0) + 0.05 * qSin(t / 5.0);
        const double press = 1027.6 + 0.3 * qSin(t / 180.0);
        const double expFactor = (i > count / 3 && i < count * 4 / 5)
                                     ? (1.0 - qExp(-double(i - count / 3) / 28.0))
                                     : (i >= count * 4 / 5 ? qExp(-double(i - count * 4 / 5) / 22.0) : 0.0);
        const double rs200 = 1650.0 * (1.0 - 0.56 * expFactor) + 18.0 * qSin(t / 11.0);
        const double rs260 = 430.0 * (1.0 - 0.44 * expFactor) + 5.0 * qSin(t / 13.0);
        const double rs320 = 172.0 * (1.0 - 0.34 * expFactor) + 2.2 * qSin(t / 9.0);
        const double rs380 = 96.0 * (1.0 - 0.21 * expFactor) + 1.1 * qSin(t / 8.0);
        const double co2 = 1120.0 + 260.0 * expFactor + 18.0 * qSin(t / 25.0);
        const QByteArray line = QStringLiteral(
            R"({"type":"sensor","ms":%1,"temp_c":%2,"humidity_pct":%3,"pressure_hpa":%4,"gas_kohm":%5,"valid":true,"gas_valid":true,"heat_stable":true,"co2_ppm":%7,"scd41_temp_c":%2,"scd41_humi_pct":%3,"scd41_present":true,"scd41_valid":true,"present":true,"sample":%6,"heater_profile":"tm_4step_200_260_320_380","tm_steps":[{"t":200,"d":150,"rs":%8,"ok":1},{"t":260,"d":150,"rs":%9,"ok":1},{"t":320,"d":150,"rs":%5,"ok":1},{"t":380,"d":150,"rs":%10,"ok":1}]})")
            .arg(now - (count - i) * 1000)
            .arg(temp, 0, 'f', 2)
            .arg(humi, 0, 'f', 2)
            .arg(press, 0, 'f', 2)
            .arg(rs320, 0, 'f', 2)
            .arg(i + 1)
            .arg(qRound(co2))
            .arg(rs200, 0, 'f', 2)
            .arg(rs260, 0, 'f', 2)
            .arg(rs380, 0, 'f', 2)
            .toUtf8();
        onLineReceived(line);
    }
}
void MainWindow::showSerialDemoSnapshot()
{
    if (m_connectionMode != ConnectionMode::Serial)
        switchConnectionMode(ConnectionMode::Serial);

    if (m_serialPortCombo->findData(QStringLiteral("COM12")) < 0)
        m_serialPortCombo->addItem(QStringLiteral("COM12 · CH340"), QStringLiteral("COM12"));
    m_serialPortCombo->setCurrentIndex(m_serialPortCombo->findData(QStringLiteral("COM12")));
    m_serialConnectButton->setEnabled(true);
    m_serialDetailPort->setText(QStringLiteral("COM12"));
    m_serialDetailBaud->setText(QStringLiteral("115200"));
    updateConnectionUi(QStringLiteral("串口已连接 · COM12"), true, false, false, false);
    appendLog(QStringLiteral("串口已连接：COM12 · 115200 8N1"));
    onSerialLineReceived(QByteArrayLiteral(
        R"(I (1269) services: OLF_JSON {"type":"sensor","ms":1269000,"temp_c":27.25,"humidity_pct":56.67,"pressure_hpa":1009.05,"gas_kohm":32.51,"valid":true,"gas_valid":true,"heat_stable":true,"co2_ppm":612,"nh3_rs_kohm":22.1,"nh3_adc_mv":520,"nh3_valid":true,"nh3_warmup_ms":0,"present":true,"chip_id":97,"variant_id":2,"sample":1269})"));
}

void MainWindow::autoConnectSerial(const QString &portName, qint32 baudRate)
{
    if (m_connectionMode != ConnectionMode::Serial)
        switchConnectionMode(ConnectionMode::Serial);

    int portIndex = m_serialPortCombo->findData(portName);
    if (portIndex < 0) {
        m_serialPortCombo->addItem(portName, portName);
        portIndex = m_serialPortCombo->count() - 1;
    }
    m_serialPortCombo->setCurrentIndex(portIndex);

    int baudIndex = m_baudCombo->findData(baudRate);
    if (baudIndex < 0) {
        m_baudCombo->addItem(QString::number(baudRate), baudRate);
        baudIndex = m_baudCombo->count() - 1;
    }
    m_baudCombo->setCurrentIndex(baudIndex);
    m_serial->openPort(portName, baudRate);
}
void MainWindow::clearLogs()
{
    m_logView->clear();
}

void MainWindow::copyLogs()
{
    QApplication::clipboard()->setText(m_logView->toPlainText());
}

// ---------------------------------------------------------------- 等比缩放

double MainWindow::computeUiScale(int width, int height)
{
    // 设计基准 1320x820：窗口越大，字号与控件按同一比例放大，避免"框变大、字不变"
    const double scale = qMin(width / 1320.0, height / 820.0);
    return qBound(0.85, scale, 2.0);
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    if (!m_scaleTimer || m_scaleGuard)
        return;
    m_pendingScale = computeUiScale(event->size().width(), event->size().height());
    m_scaleTimer->start();
    QTimer::singleShot(0, this, [this]() {
        updateKeypadGeometry();
        updateRailIndicator(false);
    });
    updateLogTickerGeometry();   // 叠放位置跟着窗口走，不参与排版
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    if (!m_scaleTimer || m_scaleGuard)
        return;
    const double scale = computeUiScale(width(), height());
    m_pendingScale = scale;
    applySidebarWidth(m_sidebarCollapsed ? 0 : px(kSidebarWidth));
    updateLogTickerGeometry();
    if (qAbs(scale - m_uiScale) >= 0.015) {
        m_uiScale = scale;
        m_scaleGuard = true;
        applyScaleMetrics();
        applyTheme();
        m_scaleGuard = false;
    }
    syncSidebarSizes(false);
    QTimer::singleShot(0, this, [this]() {
        updateKeypadGeometry();
        updateRailIndicator(false);
        updateModeIndicator(false);
    });
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_rail) {
        if (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest)
            QTimer::singleShot(0, this, [this]() { updateRailIndicator(false); });
        return QMainWindow::eventFilter(watched, event);
    }

    if (watched != m_keypadOverlay)
        return QMainWindow::eventFilter(watched, event);

    if (event->type() == QEvent::MouseButtonPress) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() != Qt::LeftButton)
            return QMainWindow::eventFilter(watched, event);

        m_keypadDragging = true;
        m_keypadPressGlobalPos = mouse->globalPosition().toPoint();
        m_keypadDragStartPos = m_keypadOverlay->pos();
        m_keypadOverlay->setCursor(Qt::ClosedHandCursor);
        m_keypadOverlay->grabMouse();
        return true;
    }

    if (event->type() == QEvent::MouseMove && m_keypadDragging) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        QPoint target = m_keypadDragStartPos
            + (mouse->globalPosition().toPoint() - m_keypadPressGlobalPos);
        const QRect logRect = m_logView->geometry();
        const int margin = px(8);
        const int minX = logRect.left() + margin;
        const int maxX = qMax(minX, logRect.right() - m_keypadOverlay->width() - margin);
        const int minY = logRect.top() + margin;
        const int maxY = qMax(minY, logRect.bottom() - m_keypadOverlay->height() - margin);
        target.setX(qBound(minX, target.x(), maxX));
        target.setY(qBound(minY, target.y(), maxY));
        m_keypadOverlay->move(target);
        return true;
    }

    if (event->type() == QEvent::MouseButtonRelease && m_keypadDragging) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() != Qt::LeftButton)
            return QMainWindow::eventFilter(watched, event);

        const QRect logRect = m_logView->geometry();
        const int inset = px(28);
        const int availableWidth = qMax(0, logRect.width() - m_keypadOverlay->width() - inset * 2);
        const int availableHeight = qMax(0, logRect.height() - m_keypadOverlay->height() - inset * 2);
        m_keypadRatioX = availableWidth > 0
            ? qBound(0.0, double(m_keypadOverlay->x() - logRect.left() - inset) / availableWidth, 1.0)
            : 0.0;
        m_keypadRatioY = availableHeight > 0
            ? qBound(0.0, double(m_keypadOverlay->y() - logRect.top() - inset) / availableHeight, 1.0)
            : 0.0;
        QSettings settings;
        settings.setValue(QStringLiteral("ui/keypadRatioX"), m_keypadRatioX);
        settings.setValue(QStringLiteral("ui/keypadRatioY"), m_keypadRatioY);

        m_keypadDragging = false;
        if (QWidget::mouseGrabber() == m_keypadOverlay)
            m_keypadOverlay->releaseMouse();
        m_keypadOverlay->setCursor(Qt::OpenHandCursor);
        return true;
    }

    return QMainWindow::eventFilter(watched, event);
}
void MainWindow::applyPendingScale()
{
    if (m_scaleGuard)
        return;
    if (qAbs(m_pendingScale - m_uiScale) < 0.015)
        return;

    m_uiScale = m_pendingScale;
    m_scaleGuard = true;
    applyScaleMetrics();
    applyTheme();
    syncSidebarSizes(false);
    m_scaleGuard = false;
    updateModeIndicator(false);
    updateRailIndicator(false);
    updateKeypadGeometry();
    QTimer::singleShot(0, this, [this]() { updateRailIndicator(false); });
}

void MainWindow::applyScaleMetrics()
{
    if (m_rootLayout) {
        m_rootLayout->setContentsMargins(px(24), px(24), px(24), px(28));
        m_rootLayout->setSpacing(px(20));
    }
    if (m_logTicker) {
        // 底部留白带高度变了，日志条重新贴合（仍不进布局）
        if (QLayout *tickerLayout = m_logTicker->layout())
            tickerLayout->setContentsMargins(px(18), 0, px(18), 0);
        updateLogTickerGeometry();
    }
    if (m_headerLayout) {
        m_headerLayout->setContentsMargins(px(2), px(0), px(2), px(6));
        m_headerLayout->setSpacing(px(14));
    }
    if (m_connectionLayout) {
        m_connectionLayout->setContentsMargins(px(22), px(22), px(22), px(22));
        m_connectionLayout->setSpacing(px(14));
    }
    if (m_logLayout) {
        m_logLayout->setContentsMargins(px(20), px(18), px(20), px(18));
        m_logLayout->setSpacing(px(12));
    }

    if (m_logo && !m_logoSource.isNull()) {
        const int side = px(42);
        QPixmap pixmap = m_logoSource;
        pixmap.setDevicePixelRatio(qMax(1.0, pixmap.width() / double(side)));
        m_logo->setPixmap(pixmap);
        m_logo->setFixedSize(side, side);
    }
    if (m_logo)
        m_logo->setFixedSize(px(42), px(42));

    if (m_tabSegment)
        m_tabSegment->setFixedHeight(px(38));
    if (m_modeSegment)
        m_modeSegment->setFixedHeight(px(38));
    if (m_bleModeButton)
        m_bleModeButton->setMinimumHeight(px(30));
    if (m_serialModeButton)
        m_serialModeButton->setMinimumHeight(px(30));

    if (m_rail)
        m_rail->setFixedWidth(px(56));
    // 圆形按钮的圆角按实际边长算：QSS 里写死的 19px 经 scaleStyleSheet 取整后，
    // 可能比按钮一半还大一点，Qt 遇到这种情况会直接画成方块（缩放大窗口时可见）
    const QString roundStyle = QStringLiteral("QPushButton#railButton { border-radius: %1px; }")
                                   .arg(qMax(1, px(38) / 2 - 1));
    if (m_themeButton) {
        m_themeButton->setFixedSize(px(38), px(38));
        m_themeButton->setIconSize(QSize(px(19), px(19)));
        m_themeButton->setStyleSheet(roundStyle);
    }
    if (m_sidebarToggle) {
        m_sidebarToggle->setFixedSize(px(38), px(38));
        m_sidebarToggle->setStyleSheet(roundStyle);
    }
    for (QPushButton *button : m_tabButtons) {
        if (button)
            button->setFixedSize(px(38), px(38));
    }

    if (m_statusDot) {
        m_statusDot->setFixedSize(px(16), px(16));
    }

    if (m_deviceCombo)
        m_deviceCombo->setMinimumHeight(px(42));
    if (m_serialPortCombo)
        m_serialPortCombo->setMinimumHeight(px(42));
    if (m_baudCombo)
        m_baudCombo->setMinimumHeight(px(40));

    if (m_scanButton)
        m_scanButton->setMinimumHeight(px(38));
    if (m_connectButton)
        m_connectButton->setMinimumHeight(px(42));
    if (m_serialConnectButton)
        m_serialConnectButton->setMinimumHeight(px(42));
    if (m_serialRefreshButton)
        m_serialRefreshButton->setMinimumSize(px(58), px(42));

    if (m_scanProgress)
        m_scanProgress->setFixedHeight(px(3));
    if (m_serialProgress)
        m_serialProgress->setFixedHeight(px(3));

    if (m_connectionCard && !m_animatingSidebar)
        applySidebarWidth(m_sidebarCollapsed ? 0 : px(kSidebarWidth));
    updateKeypadGeometry();
}

// 直接把左侧面板设成某个宽度：0 就是收起（连分隔线一起隐藏）
void MainWindow::applySidebarWidth(int width, bool adjustContent)
{
    if (!m_connectionCard)
        return;

    const int target = qMax(0, width);

    m_connectionCard->setFixedWidth(target);
    m_connectionCard->setVisible(target > 0);
    if (m_sidebarDivider)
        m_sidebarDivider->setVisible(target > 0);
    if (m_connectionContent && adjustContent)
        m_connectionContent->setFixedWidth(qMax(0, target));
    QTimer::singleShot(0, this, &MainWindow::updateKeypadGeometry);
}

void MainWindow::syncSidebarSizes(bool animate)
{
    Q_UNUSED(animate)
    applySidebarWidth(m_sidebarCollapsed ? 0 : px(kSidebarWidth));
}

// ------------------------------------------------------------ 侧栏折叠动画

void MainWindow::toggleSidebar()
{
    animateSidebar(!m_sidebarCollapsed);
}

void MainWindow::showPage(int index)
{
    if (!m_pageStack)
        return;
    const int target = qBound(0, index, m_pageStack->count() - 1);
    m_pageStack->setCurrentIndex(target);
    for (int i = 0; i < m_tabButtons.size(); ++i)
        m_tabButtons.at(i)->setChecked(i == target);
    updateRailIcons();
    updateRailIndicator(false);
    updateLogTickerVisibility();
    updateKeypadGeometry();
}

void MainWindow::animateSidebar(bool collapse, bool animate, bool persist)
{
    if (!m_connectionCard || !m_sidebarAnim)
        return;

    m_sidebarAnim->stop();
    m_sidebarAnim->disconnect(this);
    m_animatingSidebar = false;


    m_sidebarCollapsed = collapse;
    if (persist)
        QSettings().setValue(QStringLiteral("ui/sidebarCollapsed"), collapse);

    const int from = m_connectionCard->width();
    const int to = collapse ? 0 : px(kSidebarWidth);

    // 动画期间冻结内容宽度：面板只是被裁切，内容不跟着重排（这也是卡顿的主因之一）
    if (m_connectionContent)
        m_connectionContent->setFixedWidth(qMax(0, (collapse ? from : px(kSidebarWidth))));

    if (!animate || from == to) {
        applySidebarWidth(to);
        updateSidebarToggle();
        return;
    }

    m_animatingSidebar = true;
    m_connectionCard->setVisible(true);
    if (m_sidebarDivider)
        m_sidebarDivider->setVisible(true);

    connect(m_sidebarAnim, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        applySidebarWidth(value.toInt(), false);
    });

    connect(m_sidebarAnim, &QVariantAnimation::finished, this, [this, collapse]() {
        m_animatingSidebar = false;
        applySidebarWidth(collapse ? 0 : px(kSidebarWidth));
        updateSidebarToggle();
    });

    m_sidebarAnim->setStartValue(from);
    m_sidebarAnim->setEndValue(to);
    m_sidebarAnim->setDuration(300);
    m_sidebarAnim->setEasingCurve(QEasingCurve::InOutCubic);
    m_sidebarAnim->start();
}

void MainWindow::updateSidebarToggle()
{
    if (!m_sidebarToggle)
        return;

    const int iconSize = px(18);
    m_sidebarToggle->setIcon(chevronIcon(!m_sidebarCollapsed));
    m_sidebarToggle->setIconSize(QSize(iconSize, iconSize));
    m_sidebarToggle->setToolTip(m_sidebarCollapsed
                                    ? QStringLiteral("展开左侧面板（Ctrl+B）")
                                    : QStringLiteral("收起左侧面板（Ctrl+B）"));
}

// ------------------------------------------------------------ WiFi 配置页

void MainWindow::setWifiControlsEnabled(bool enabled)
{
    if (!m_wifiPage)
        return;

    m_wifiPage->setLinkConnected(enabled);
    if (enabled && !m_wifiSsidFilled) {
        // 首次连上时用本机 WiFi 名预填，省得手打
        m_wifiSsidFilled = true;
        m_wifiPage->fillLocalSsid();
    }
}

void MainWindow::requestWifiStatus()
{
    // 只在链路真的可用时才问：刚切到"已连接"时 BLE 服务可能还没发现完
    const QByteArray payload = QByteArrayLiteral("{\"cmd\":\"wifi_status\"}");
    if (m_connectionMode == ConnectionMode::Ble) {
        if (m_ble && m_ble->isReady())
            m_ble->sendCommand(payload);
    } else if (m_serial && m_serial->isOpen()) {
        m_serial->sendCommand(payload);
    }
}

bool MainWindow::sendDeviceCommand(const QJsonObject &command)
{
    const QByteArray payload = QJsonDocument(command).toJson(QJsonDocument::Compact);
    if (m_connectionMode == ConnectionMode::Ble) {
        if (m_ble && m_ble->isReady())
            return m_ble->sendCommand(payload);
    } else if (m_serial && m_serial->isOpen()) {
        return m_serial->sendCommand(payload);
    }
    appendLog(QStringLiteral("设备未连接，命令没有发出去"));
    return false;
}

void MainWindow::setControlButtonsEnabled(bool enabled)
{
    for (QPushButton *button : m_controlButtons) {
        if (!button)
            continue;
        button->setEnabled(enabled);
    }
}

void MainWindow::updateKeypadGeometry()
{
    if (!m_keypadOverlay || !m_keypadLayout || !m_logView)
        return;

    const int buttonSide = px(74);
    const int padding = px(16);
    const int spacing = px(10);
    m_keypadLayout->setContentsMargins(padding, padding, padding, padding);
    m_keypadLayout->setHorizontalSpacing(spacing);
    m_keypadLayout->setVerticalSpacing(spacing);
    for (QPushButton *button : m_controlButtons) {
        if (button)
            button->setFixedSize(buttonSide, buttonSide);
    }

    const int overlaySide = buttonSide * 2 + spacing + padding * 2;
    m_keypadOverlay->setFixedSize(overlaySide, overlaySide);

    const QRect logRect = m_logView->geometry();
    const int inset = px(28);
    const int availableWidth = qMax(0, logRect.width() - overlaySide - inset * 2);
    const int availableHeight = qMax(0, logRect.height() - overlaySide - inset * 2);
    const int x = logRect.left() + inset + qRound(availableWidth * m_keypadRatioX);
    const int y = logRect.top() + inset + qRound(availableHeight * m_keypadRatioY);
    m_keypadOverlay->move(x, y);
    m_keypadOverlay->raise();
}


void MainWindow::onWifiApply(const QString &ssid, const QString &pass)
{
    QJsonObject command;
    command.insert(QStringLiteral("cmd"), QStringLiteral("wifi"));
    command.insert(QStringLiteral("ssid"), ssid);
    command.insert(QStringLiteral("pass"), pass);
    const QByteArray payload = QJsonDocument(command).toJson(QJsonDocument::Compact);

    bool sent = false;
    if (m_connectionMode == ConnectionMode::Ble) {
        if (m_ble) sent = m_ble->sendCommand(payload);
    } else if (m_serial) {
        sent = m_serial->sendCommand(payload);
    }

    if (sent) {
        if (m_wifiPage) m_wifiPage->setPending();
        appendLog(QStringLiteral("WiFi 配置已下发（SSID：%1）").arg(ssid));
    } else {
        appendLog(QStringLiteral("WiFi 配置下发失败（SSID：%1）").arg(ssid));
    }
}

void MainWindow::updateWifiStatus(const QJsonObject &object)
{
    const QString state = object.value(QStringLiteral("state")).toString();
    const QString ssid = object.value(QStringLiteral("ssid")).toString();
    const QString ip = object.value(QStringLiteral("ip")).toString();
    const int rssi = object.value(QStringLiteral("rssi")).toInt();

    if (m_wifiPage)
        m_wifiPage->setDeviceStatus(state, ssid, ip, rssi);

    QString text;
    if (state == QStringLiteral("connected"))
        text = QStringLiteral("已连接 %1 · %2").arg(ssid, ip);
    else if (state == QStringLiteral("connecting"))
        text = QStringLiteral("正在连接 %1…").arg(ssid);
    else if (state == QStringLiteral("failed"))
        text = QStringLiteral("连接失败，检查密码后重试");
    else
        text = QStringLiteral("设备未配置 WiFi");
    appendLog(QStringLiteral("设备 WiFi 状态：%1").arg(text));
}

// ------------------------------------------------------------ 底部日志条

// 把日志条摆到 body 底部那条留白带里（rootLayout 的下边距），完全不占用排版空间
void MainWindow::updateLogTickerGeometry()
{
    if (!m_logTicker || !m_body)
        return;

    const int marginX = px(24);
    const int band = px(28);          // 与 rootLayout 的下边距一致
    // 高度按字体实际行高来，别写死：写死 px(20) 再扣掉上下内边距，
    // 中文字形下半截（如"备"）会被裁掉
    int height = px(20);
    if (m_logTickerLabel) {
        const QFontMetrics metrics(m_logTickerLabel->font());
        height = qMax(px(20), metrics.height() + px(2));
    }
    height = qMin(height, qMax(px(16), band - px(2)));
    const int width = qMax(px(200), m_body->width() - marginX * 2);
    const int y = m_body->height() - band + qMax(0, (band - height) / 2);

    m_logTicker->setGeometry(marginX, y, width, height);
    m_logTicker->raise();             // 压在卡片之上，避免被裁掉
    if (m_keypadOverlay && m_keypadOverlay->isVisible())
        m_keypadOverlay->raise();     // 虚拟按键面板仍然在最上层
    updateLogTickerText();
}

void MainWindow::updateLogTickerText()
{
    if (!m_logTickerLabel)
        return;

    const QString text = m_lastLogLine.isEmpty()
        ? QStringLiteral("等待设备数据…")
        : m_lastLogLine;
    const int available = qMax(120, m_logTickerLabel->width() - 4);
    const QFontMetrics metrics(m_logTickerLabel->font());
    m_logTickerLabel->setText(metrics.elidedText(text, Qt::ElideRight, available));
    m_logTickerLabel->setToolTip(text);
}

void MainWindow::updateLogTickerVisibility()
{
    if (!m_logTicker || !m_pageStack)
        return;
    // 调试页本来就有完整日志，这里只服务监测 / WiFi 页
    const bool visible = m_pageStack->currentIndex() != 0;
    m_logTicker->setVisible(visible);
    if (visible) {
        updateLogTickerGeometry();
        updateLogTickerText();
        if (m_logTickerTimer)
            m_logTickerTimer->start();
    } else if (m_logTickerTimer) {
        m_logTickerTimer->stop();
    }
}

void MainWindow::toggleLogPause(bool paused)
{
    m_logPaused = paused;

    if (m_logPauseButton) {
        const QSignalBlocker blocker(m_logPauseButton);
        m_logPauseButton->setChecked(paused);
        m_logPauseButton->setText(paused ? QStringLiteral("继续")
                                         : QStringLiteral("暂停"));
        m_logPauseButton->setToolTip(paused
            ? QStringLiteral("已暂停：点一下把缓存的日志刷上来")
            : QStringLiteral("暂停滚动日志（数据仍在接收、曲线不受影响）"));
    }

    if (paused) {
        if (m_logTickerLabel)
            m_logTickerLabel->setText(QStringLiteral("日志已暂停"));
        if (m_logPausedHint) {
            m_logPausedHint->setText(QStringLiteral("已暂停 · 缓存 %1 条").arg(m_pausedLines.size()));
            m_logPausedHint->setVisible(true);
        }
        return;
    }

    if (m_logPausedHint)
        m_logPausedHint->setVisible(false);

    // 恢复：把暂停期间缓存的日志补上，再回到最新一条
    if (m_logView && !m_pausedLines.isEmpty()) {
        m_logView->appendPlainText(m_pausedLines.join(QLatin1Char('\n')));
        m_lastLogLine = m_pausedLines.last();
        m_pausedLines.clear();
        auto *bar = m_logView->verticalScrollBar();
        bar->setValue(bar->maximum());
    }
    updateLogTickerText();
}

void MainWindow::dumpLayout(const QString &path, int tag)
{
    QFile f(path);
    if (!f.open(QIODevice::Append | QIODevice::Text))
        return;
    QTextStream s(&f);
    const auto rect = [](QWidget *w) {
        if (!w)
            return QStringLiteral("null");
        const QRect g = w->geometry();
        return QStringLiteral("[%1,%2 %3x%4]%5")
            .arg(g.x()).arg(g.y()).arg(g.width()).arg(g.height())
            .arg(w->isVisible() ? QStringLiteral("v") : QStringLiteral("h"));
    };
    s << "tag=" << tag
      << " body=" << rect(m_body)
      << " row=" << rect(m_contentRow)
      << " sidebar=" << rect(m_connectionCard)
      << " page=" << rect(m_pageStack ? m_pageStack->currentWidget() : nullptr)
      << " ticker=" << rect(m_logTicker)
      << " scale=" << m_uiScale
      << "\n";
}

void MainWindow::updateRailIcons()
{
    const QString theme = m_dark ? QStringLiteral("dark") : QStringLiteral("light");
    const auto icon = [&theme](const QString &name) {
        return QIcon(QStringLiteral(":/assets/icons/%1_%2.svg").arg(name, theme));
    };

    // 页签：选中的用实心 + 主题蓝，未选中的用灰色线条
    for (QPushButton *button : m_tabButtons) {
        if (!button)
            continue;
        const QString key = button->property("tabKey").toString();
        const QString state = button->isChecked() ? QStringLiteral("active") : QStringLiteral("idle");
        button->setIcon(icon(QStringLiteral("rail_tab_%1_%2").arg(key, state)));
        button->setIconSize(QSize(px(19), px(19)));
    }

    // 浮窗按键：阿里巴巴 Ant Design 线性图标，随主题换色
    for (QPushButton *button : m_controlButtons) {
        if (!button)
            continue;
        const QString key = button->property("keyName").toString();
        button->setIcon(icon(QStringLiteral("key_%1").arg(key)));
        button->setIconSize(QSize(px(27), px(27)));
    }
}

QIcon MainWindow::chevronIcon(bool pointsLeft) const
{
    const int size = px(18);
    const qreal dpr = qMax(1.0, devicePixelRatioF());
    const QColor color = m_dark ? QColor(0x98, 0xA2, 0xB3) : QColor(0x66, 0x70, 0x85);
    return makeChevronIcon(pointsLeft, color, size, dpr);
}
















