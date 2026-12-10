#include "MainWindow.h"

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
#include <QEnterEvent>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QGraphicsOpacityEffect>
#include <QGridLayout>
#include <QResizeEvent>
#include <QShortcut>
#include <QShowEvent>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonValue>
#include <QLabel>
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
#include <QSizePolicy>
#include <QSplitter>
#include <QSplitterHandle>
#include <QVariantAnimation>
#include <QtMath>
#include <QTabBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

namespace {
// 侧栏固定宽度（设计基准像素）：不跟随拖动变化，只随界面整体缩放
constexpr int kSidebarWidth = 224;

class SidebarSplitterHandle : public QSplitterHandle
{
public:
    explicit SidebarSplitterHandle(Qt::Orientation orientation, QSplitter *parent)
        : QSplitterHandle(orientation, parent)
    {
        // 宽度固定，分隔条只负责视觉分隔，不参与拖动
        setCursor(Qt::ArrowCursor);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QColor color(152, 162, 179, 90);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        const QPointF center = rect().center();
        painter.drawRoundedRect(QRectF(center.x() - 0.5, rect().top() + 8, 1, height() - 16), 0.5, 0.5);
    }
};

class SidebarSplitter : public QSplitter
{
public:
    explicit SidebarSplitter(Qt::Orientation orientation, QWidget *parent = nullptr)
        : QSplitter(orientation, parent)
    {
    }

protected:
    QSplitterHandle *createHandle() override
    {
        return new SidebarSplitterHandle(orientation(), this);
    }
};

// 左侧面板：允许被 QSplitter 收缩到 0（默认 minimumSizeHint 会被内部控件撑住，
// 折叠动画就只能"淡出"而不"变窄"）
class SidebarPanel : public QFrame
{
public:
    explicit SidebarPanel(QWidget *parent = nullptr)
        : QFrame(parent)
    {
    }

    QSize minimumSizeHint() const override
    {
        return QSize(0, QFrame::minimumSizeHint().height());
    }
};

QString stateColor(bool dark, bool connected)
{
    if (connected) return dark ? QStringLiteral("#4ADE9F") : QStringLiteral("#0E9F6E");
    return dark ? QStringLiteral("#FDB022") : QStringLiteral("#DC6803");
}

void makePointer(QPushButton *button)
{
    button->setCursor(Qt::PointingHandCursor);
}

// 把样式表里所有 "Npx" 按缩放比统一放大，避免窗口拉大后"框变了、字没变"。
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
    m_dark = settings.value(QStringLiteral("ui/dark"), false).toBool();
    m_sidebarCollapsed = settings.value(QStringLiteral("ui/sidebarCollapsed"), false).toBool();

    m_sidebarAnim = new QVariantAnimation(this);
    m_scaleTimer = new QTimer(this);
    m_scaleTimer->setSingleShot(true);
    m_scaleTimer->setInterval(110);
    connect(m_scaleTimer, &QTimer::timeout, this, &MainWindow::applyPendingScale);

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
    if (m_statusPulse)
        m_statusPulse->stop();
    if (m_modeIndicatorAnimation)
        m_modeIndicatorAnimation->stop();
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

    // 页签：图标（阿里巴巴 Ant Design 图标集）+ 悬停提示，面板收起后仍留在栏里
    // 选中 / 未选中各有一套图标：未选中是灰色线条，选中换成实心 + 主题蓝
    const QList<QPair<QString, QString>> railTabs{
        {QStringLiteral("debug"), QStringLiteral("调试")},
    };
    auto *railTabGroup = new QButtonGroup(m_rail);
    railTabGroup->setExclusive(true);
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
            updateRailIcons();
        });
        railTabGroup->addButton(button, tabIndex);
        m_tabButtons.append(button);
        m_tabRailLayout->addWidget(button, 0, Qt::AlignHCenter);
        ++tabIndex;
    }

    railLayout->addStretch();

    const auto makeRailAction = [this](const QString &tooltip) {
        auto *button = new QPushButton(m_rail);
        button->setObjectName(QStringLiteral("railButton"));
        button->setFixedSize(38, 38);
        button->setIconSize(QSize(19, 19));
        button->setToolTip(tooltip); // 说明只在鼠标悬停时出现
        button->setAccessibleName(tooltip);
        makePointer(button);
        return button;
    };

    m_railScan = makeRailAction(QStringLiteral("扫描 BLE 设备 / 刷新串口"));
    connect(m_railScan, &QPushButton::clicked, this, [this]() {
        if (m_connectionMode == ConnectionMode::Ble) {
            if (m_ble->state() == BleClient::State::Scanning)
                return;
            startScan();
        } else {
            refreshSerialPorts();
        }
    });
    railLayout->addWidget(m_railScan, 0, Qt::AlignHCenter);

    m_railConnect = makeRailAction(QStringLiteral("连接设备"));
    connect(m_railConnect, &QPushButton::clicked, this, &MainWindow::connectOrDisconnect);
    railLayout->addWidget(m_railConnect, 0, Qt::AlignHCenter);

    m_railClear = makeRailAction(QStringLiteral("清空日志"));
    connect(m_railClear, &QPushButton::clicked, this, &MainWindow::clearLogs);
    railLayout->addWidget(m_railClear, 0, Qt::AlignHCenter);

    m_themeButton = new QPushButton(m_rail);
    m_themeButton->setObjectName(QStringLiteral("railButton"));
    m_themeButton->setFixedSize(38, 38);
    m_themeButton->setIconSize(QSize(19, 19));
    m_themeButton->setToolTip(QStringLiteral("切换深色 / 浅色主题"));
    makePointer(m_themeButton);
    connect(m_themeButton, &QPushButton::clicked, this, &MainWindow::toggleTheme);
    railLayout->addWidget(m_themeButton, 0, Qt::AlignHCenter);

    rootRow->addWidget(m_rail, 0);

    auto *body = new QWidget(root);
    rootRow->addWidget(body, 1);

    m_rootLayout = new QVBoxLayout(body);
    QVBoxLayout *rootLayout = m_rootLayout;
    rootLayout->setContentsMargins(30, 24, 30, 28);
    rootLayout->setSpacing(20);

    auto *header = new QFrame(body);
    header->setObjectName(QStringLiteral("headerBar"));
    m_headerLayout = new QHBoxLayout(header);
    QHBoxLayout *headerLayout = m_headerLayout;
    headerLayout->setContentsMargins(2, 2, 2, 10);
    headerLayout->setSpacing(14);

    auto *logo = new QLabel(header);
    m_logo = logo;
    logo->setObjectName(QStringLiteral("logo"));
    m_logoSource = QPixmap(QStringLiteral(":/assets/app_icon.png"));
    if (!m_logoSource.isNull()) {
        QPixmap logoPixmap = m_logoSource;
        logoPixmap.setDevicePixelRatio(qMax(1.0, logoPixmap.width() / 50.0));
        logo->setPixmap(logoPixmap);
    }
    logo->setFixedSize(50, 50);
    logo->setAlignment(Qt::AlignCenter);
    headerLayout->addWidget(logo);

    auto *titles = new QVBoxLayout;
    titles->setSpacing(2);
    auto *title = new QLabel(QStringLiteral("MSF-TM FFE"), header);
    title->setObjectName(QStringLiteral("appTitle"));
    auto *subtitle = new QLabel(QStringLiteral("多传感器融合 · 温度调制 · 端侧食物新鲜度判别 · BLE / 串口"), header);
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
    statusLayout->setContentsMargins(13, 8, 14, 8);
    statusLayout->setSpacing(8);
    m_statusDot = new QLabel(statusChip);
    m_statusDot->setObjectName(QStringLiteral("statusDot"));
    m_statusDot->setFixedSize(12, 12);
    m_statusGlow = new QGraphicsDropShadowEffect(m_statusDot);
    m_statusGlow->setOffset(0, 0);
    m_statusGlow->setBlurRadius(8);
    m_statusGlow->setColor(QColor(220, 104, 3, 65));
    m_statusDot->setGraphicsEffect(m_statusGlow);
    m_statusPulse = new QVariantAnimation(this);
    m_statusPulse->setStartValue(0.0);
    m_statusPulse->setEndValue(1.0);
    m_statusPulse->setDuration(1800);
    m_statusPulse->setLoopCount(-1);
    m_statusPulse->setEasingCurve(QEasingCurve::Linear);
    connect(m_statusPulse, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        if (!m_statusGlow)
            return;
        const qreal wave = 0.5 - 0.5 * qCos(value.toReal() * 2.0 * M_PI);
        const QColor color(m_statusBaseColor);
        m_statusGlow->setBlurRadius(8);
        m_statusGlow->setColor(QColor(color.red(), color.green(), color.blue(),
                                     65 + qRound(150 * wave)));
    });
    m_statusLabel = new QLabel(QStringLiteral("等待连接"), statusChip);
    m_statusLabel->setObjectName(QStringLiteral("statusText"));
    statusLayout->addWidget(m_statusDot);
    statusLayout->addWidget(m_statusLabel);
    headerLayout->addWidget(statusChip, 0, Qt::AlignVCenter);
    rootLayout->addWidget(header);

    m_contentSplitter = new SidebarSplitter(Qt::Horizontal, root);
    m_contentSplitter->setObjectName(QStringLiteral("contentSplitter"));
    m_contentSplitter->setHandleWidth(16);
    m_contentSplitter->setChildrenCollapsible(true);

    auto *connectionCard = new SidebarPanel(m_contentSplitter);
    m_connectionCard = connectionCard;
    connectionCard->setObjectName(QStringLiteral("panel"));
    connectionCard->setMinimumWidth(0);
    connectionCard->setMaximumWidth(kSidebarWidth);
    connectionCard->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    m_sidebarOpacity = new QGraphicsOpacityEffect(connectionCard);
    m_sidebarOpacity->setOpacity(1.0);
    m_sidebarOpacity->setEnabled(false);
    connectionCard->setGraphicsEffect(m_sidebarOpacity);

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
    m_footerNote = new QLabel(QStringLiteral("发现 Olfaction-ESP32 后会自动选中"), connectionCard);
    m_footerNote->setObjectName(QStringLiteral("footerNote"));
    m_footerNote->setWordWrap(true);
    connectionLayout->addWidget(m_footerNote);

    auto *rightPanel = new QWidget(m_contentSplitter);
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

    m_rawJsonToggle = new QPushButton(QStringLiteral("原始 JSON"), logCard);
    m_rawJsonToggle->setObjectName(QStringLiteral("toggleButton"));
    m_rawJsonToggle->setCheckable(true);
    m_rawJsonToggle->setFixedHeight(34);
    makePointer(m_rawJsonToggle);
    m_autoScrollToggle = new QPushButton(QStringLiteral("自动滚动"), logCard);
    m_autoScrollToggle->setObjectName(QStringLiteral("toggleButton"));
    m_autoScrollToggle->setCheckable(true);
    m_autoScrollToggle->setChecked(true);
    m_autoScrollToggle->setFixedHeight(34);
    makePointer(m_autoScrollToggle);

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

    logHead->addWidget(m_rawJsonToggle);
    logHead->addWidget(m_autoScrollToggle);
    logHead->addSpacing(4);
    logHead->addWidget(copyButton);
    logHead->addWidget(clearButton);
    logLayout->addLayout(logHead);

    m_logView = new QPlainTextEdit(logCard);
    m_logView->setObjectName(QStringLiteral("logView"));
    m_logView->setReadOnly(true);
    m_logView->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_logView->setMaximumBlockCount(6000);
    m_logView->setPlaceholderText(QStringLiteral("连接设备后，每秒的传感器参数会显示在这里"));
    logLayout->addWidget(m_logView, 1);

    m_pageStack = new QStackedWidget(rightPanel);
    m_pageStack->setObjectName(QStringLiteral("pageStack"));
    m_pageStack->addWidget(logCard);
    m_pageStack->setCurrentIndex(0);
    right->addWidget(m_pageStack, 1);

    m_contentSplitter->addWidget(connectionCard);
    m_contentSplitter->addWidget(rightPanel);
    m_contentSplitter->setCollapsible(0, true);
    m_contentSplitter->setCollapsible(1, false);
    m_contentSplitter->setStretchFactor(0, 0);
    m_contentSplitter->setStretchFactor(1, 1);
    if (QWidget *handle = m_contentSplitter->handle(1)) {
        // 宽度已固定：分隔条不吃鼠标事件，只当视觉分隔线
        handle->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    }
    rootLayout->addWidget(m_contentSplitter, 1);
    setCentralWidget(root);

    QTimer::singleShot(0, this, [this]() {
        animateSidebar(m_sidebarCollapsed, false, false);
    });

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
    QTimer::singleShot(0, this, [this]() { updateModeIndicator(false); });
}

void MainWindow::applyTheme()
{
    m_themeButton->setIcon(QIcon(m_dark ? QStringLiteral(":/assets/icons/sun.png")
                                                : QStringLiteral(":/assets/icons/moon.png")));
    m_themeButton->setToolTip(m_dark ? QStringLiteral("切换到浅色模式")
                                     : QStringLiteral("切换到深色模式"));
    m_themeButton->setAccessibleName(m_themeButton->toolTip());

    const QString bg = m_dark
        ? QStringLiteral("qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #080B11,stop:0.55 #0D121B,stop:1 #111827)")
        : QStringLiteral("qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #F7F9FC,stop:0.55 #F3F6FB,stop:1 #EDF2FA)");
    const QString panel = m_dark ? QStringLiteral("#141922") : QStringLiteral("#FFFFFF");
    const QString soft = m_dark ? QStringLiteral("#1A202B") : QStringLiteral("#F5F7FA");
    const QString text = m_dark ? QStringLiteral("#F5F7FA") : QStringLiteral("#101828");
    const QString muted = m_dark ? QStringLiteral("#98A2B3") : QStringLiteral("#667085");
    const QString border = m_dark ? QStringLiteral("#29313D") : QStringLiteral("#E3E8EF");
    const QString accent = m_dark ? QStringLiteral("#7186FF") : QStringLiteral("#4F6BFF");
    const QString hover = m_dark ? QStringLiteral("#202838") : QStringLiteral("#EEF2FF");
    const QString subtle = m_dark ? QStringLiteral("#1D2430") : QStringLiteral("#F2F4F7");

    const QString sheet = QStringLiteral(R"(
        QWidget#root { background: %1; color: %2; }
        QLabel { color: %2; background: transparent; }
        QLabel#appTitle { font-family: 'Segoe UI Variable Display', 'Bahnschrift'; font-size: 25px; font-weight: 650; }
        QLabel#appSubtitle { color: %3; font-size: 11px; font-weight: 500; }
        QFrame#headerBar { background: transparent; border: none; border-bottom: 1px solid %6; }
        QFrame#tabSegment { background: %9; border: 1px solid %6; border-radius: 13px; }
        QTabBar#mainTabs { background: transparent; border: none; }
        QTabBar#mainTabs::tab { background: transparent; color: %3; border: none; border-radius: 9px; padding: 7px 24px; font-size: 12px; font-weight: 600; }
        QTabBar#mainTabs::tab:hover { background: %8; color: %2; }
        QTabBar#mainTabs::tab:selected { background: %4; color: %2; }
        QLabel#mutedText { color: %3; font-size: 12px; }
        QLabel#sectionTitle { font-size: 17px; font-weight: 650; }
        QLabel#subsectionTitle { color: %3; font-size: 12px; font-weight: 600; }
        QLabel#fieldCaption { color: %3; font-size: 11px; font-weight: 600; }
        QLabel#fieldCount { color: %3; font-size: 10px; font-weight: 600; }
        QLabel#detailKey { color: %3; font-size: 11px; }
        QLabel#detailValue { color: %2; font-size: 11px; font-weight: 600; }
        QLabel#footerNote { color: %3; font-size: 10px; }
        QFrame#panel { background: %4; border: 1px solid %6; border-radius: 20px; }
        QFrame#statusChip { background: %7; border: none; border-radius: 19px; }
        QLabel#statusText { font-size: 12px; font-weight: 600; }
        QLabel#statusDot { border-radius: 6px; background: #DC6803; }
        QStackedWidget#connectionStack, QStackedWidget#detailStack { background: transparent; border: none; }
        QFrame#divider { color: %6; }
        QPushButton { outline: none; }
        QFrame#modeSegment { background: %9; border: 1px solid %6; border-radius: 11px; }
        QFrame#modeIndicator { background: %4; border: 1px solid %6; border-radius: 8px; }
        QPushButton#modeButton { background: transparent; color: %3; border: none; border-radius: 8px; font-size: 11px; font-weight: 600; padding: 0 12px; }
        QPushButton#modeButton:hover { color: %2; }
        QPushButton#modeButton:checked { color: %2; }
        QPushButton#primaryButton { background: %5; color: white; border: none; border-radius: 12px; font-size: 13px; font-weight: 650; padding: 0 18px; }
        QPushButton#primaryButton:hover { background: #6980FF; }
        QPushButton#primaryButton:pressed { background: #405BE8; }
        QPushButton#primaryButton:disabled { background: %8; color: %3; }
        QPushButton#secondaryButton { background: %7; color: %2; border: 1px solid %6; border-radius: 12px; font-size: 12px; font-weight: 600; padding: 0 16px; }
        QPushButton#secondaryButton:hover, QPushButton#themeButton:hover, QPushButton#ghostButton:hover { background: %8; }
        QPushButton#secondaryButton:disabled { color: %3; background: %7; }
        QPushButton#themeButton { background: %7; border: 1px solid %6; border-radius: 19px; padding: 0; }
        QPushButton#themeButton:pressed { background: %8; border-color: %5; }
        QPushButton#ghostButton { background: transparent; color: %3; border: 1px solid transparent; border-radius: 9px; font-size: 12px; padding: 0 10px; }
        QFrame#rail { background: transparent; border: none; }
        QFrame#railSeparator { background: %6; border: none; }
        QPushButton#railButton { background: %7; border: 1px solid %6; border-radius: 19px; padding: 0; }
        QPushButton#railButton:hover { background: @HOVER@; border-color: @ACCENTSOFT@; }
        QPushButton#railButton:pressed { background: @CHECKEDBG@; border-color: @ACCENT@; }
        QPushButton#railTab { background: transparent; color: %3; border: 1px solid transparent; border-radius: 12px; font-size: 11px; font-weight: 600; padding: 0; }
        QPushButton#railTab:hover { background: @HOVER@; border-color: @ACCENTSOFT@; }
        QPushButton#railTab:checked { background: @CHECKEDBG@; border-color: @CHECKEDBORDER@; }
        QStackedWidget#pageStack { background: transparent; border: none; }
        QPushButton#toggleButton { background: transparent; color: %3; border: 1px solid %6; border-radius: 9px; font-size: 11px; font-weight: 600; padding: 0 11px; }
        QPushButton#toggleButton:hover { background: %8; }
        QPushButton#toggleButton:checked { background: %5; color: white; border-color: %5; }
        QComboBox#deviceCombo { background: %7; border: 1px solid %6; border-radius: 11px; padding: 0 12px; color: %2; font-size: 12px; }
        QComboBox#deviceCombo:hover { border-color: %9; }
        QComboBox#deviceCombo:focus { border: 1px solid %5; }
        QComboBox#deviceCombo::drop-down { border: none; width: 28px; }
        QComboBox QAbstractItemView { background: %4; color: %2; border: 1px solid %6; border-radius: 8px; selection-background-color: %8; selection-color: %2; outline: none; padding: 5px; }
        QProgressBar#scanProgress { border: none; background: %6; border-radius: 1px; }
        QProgressBar#scanProgress::chunk { background: %5; border-radius: 1px; }
        QPlainTextEdit#logView { background: %7; color: %2; border: 1px solid %6; border-radius: 13px; padding: 12px; selection-background-color: %5; }
        QScrollBar:vertical { background: transparent; width: 10px; margin: 5px 2px; }
        QScrollBar::handle:vertical { background: %6; min-height: 32px; border-radius: 4px; }
        QScrollBar::handle:vertical:hover { background: %9; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QToolTip { background: %4; color: %2; border: 1px solid %6; padding: 6px 8px; }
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
    themed.replace(QStringLiteral("@HOVER@"),
                   m_dark ? QStringLiteral("rgba(113, 134, 255, 0.16)")
                          : QStringLiteral("rgba(79, 107, 255, 0.10)"));
    themed.replace(QStringLiteral("@CHECKEDBG@"),
                   m_dark ? QStringLiteral("rgba(113, 134, 255, 0.26)")
                          : QStringLiteral("rgba(79, 107, 255, 0.16)"));
    themed.replace(QStringLiteral("@CHECKEDBORDER@"),
                   m_dark ? QStringLiteral("rgba(113, 134, 255, 0.75)")
                          : QStringLiteral("rgba(79, 107, 255, 0.60)"));
    themed.replace(QStringLiteral("@ACCENTSOFT@"),
                   m_dark ? QStringLiteral("rgba(113, 134, 255, 0.55)")
                          : QStringLiteral("rgba(79, 107, 255, 0.40)"));
    themed.replace(QStringLiteral("@ACCENT@"), accent);
    setStyleSheet(scaleStyleSheet(themed, m_uiScale));

    QFont mono(QStringLiteral("Cascadia Mono"));
    if (!mono.exactMatch()) mono = QFont(QStringLiteral("Consolas"));
    mono.setPointSizeF(9.5 * m_uiScale);
    m_logView->setFont(mono);
    updateSidebarToggle();
    updateRailIcons();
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
    m_scanButton->setEnabled(true);
    m_scanButton->setText(QStringLiteral("扫描设备"));
    m_scanProgress->hide();
    m_connectButton->setEnabled(m_deviceCombo->count() > 0);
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

    if (m_connectionMode == ConnectionMode::Ble) {
        if (m_ble->state() == BleClient::State::Ready ||
            m_ble->state() == BleClient::State::Scanning ||
            m_ble->state() == BleClient::State::Connecting ||
            m_ble->state() == BleClient::State::Discovering) {
            m_ble->disconnectDevice();
        }
    } else if (m_serial->isOpen()) {
        m_serial->closePort();
    }

    m_connectionMode = mode;
    m_bleModeButton->setChecked(mode == ConnectionMode::Ble);
    m_serialModeButton->setChecked(mode == ConnectionMode::Serial);
    updateModeIndicator(true);
    m_connectionStack->setCurrentIndex(mode == ConnectionMode::Ble ? 0 : 1);
    m_detailStack->setCurrentIndex(mode == ConnectionMode::Ble ? 0 : 1);

    if (mode == ConnectionMode::Ble) {
        m_footerNote->setText(QStringLiteral("发现 Olfaction-ESP32 后会自动选中"));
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

    QString color;
    if (error) color = QStringLiteral("#E5484D");
    else if (connected) color = stateColor(m_dark, true);
    else color = stateColor(m_dark, false);
    updateStatusIndicator(color, connected);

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
            m_connectButton->setEnabled(m_deviceCombo->count() > 0 && !scanning);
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
    // 圆角必须跟着缩放走，否则小比例下圆角大于半径会渲染成方块
    m_statusDot->setStyleSheet(
        QStringLiteral("background:%1;border-radius:%2px;").arg(colorHex).arg(px(6)));

    if (!m_statusGlow || !m_statusPulse)
        return;

    const QColor color(colorHex);
    m_statusGlow->setBlurRadius(8);
    if (breathing) {
        m_statusGlow->setColor(QColor(color.red(), color.green(), color.blue(), 150));
        if (m_statusPulse->state() != QAbstractAnimation::Running)
            m_statusPulse->start();
    } else {
        m_statusPulse->stop();
        m_statusGlow->setColor(QColor(color.red(), color.green(), color.blue(), 65));
    }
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
    const QString sensorState = !present ? QStringLiteral("未找到")
                               : !valid ? QStringLiteral("读取失败")
                               : gasValid ? QStringLiteral("正常")
                                          : QStringLiteral("环境正常 / Rs 无效");

    QString human = QStringLiteral("T %1 °C   H %2 %RH   P %3 hPa   Rs %4 kΩ   %5")
                        .arg(tempText, humiText, pressText, gasText, sensorState);
    const qint64 sample = object.value(QStringLiteral("sample")).toInteger();
    if (sample > 0)
        human += QStringLiteral("   #%1").arg(sample);

    appendLog(human);
    if (m_rawJsonToggle->isChecked())
        appendLog(QStringLiteral("           %1").arg(m_lastRawLine));
}

void MainWindow::appendLog(const QString &message)
{
    if (!m_logView) return;
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    m_logView->appendPlainText(QStringLiteral("[%1] %2").arg(stamp, message));
    if (m_autoScrollToggle && m_autoScrollToggle->isChecked()) {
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
            if (type == QStringLiteral("sensor") || type == QStringLiteral("hello")) {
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
        R"({"type":"hello","device":"Olfaction-ESP32","fw":"1.0.0","interval_ms":1000})"));
    onLineReceived(QByteArrayLiteral(
        R"({"type":"sensor","ms":1268000,"temp_c":27.24,"humidity_pct":56.71,"pressure_hpa":1009.06,"gas_kohm":32.58,"valid":true,"gas_valid":true,"present":true,"chip_id":97,"variant_id":2,"sample":1268})"));
    onLineReceived(QByteArrayLiteral(
        R"({"type":"sensor","ms":1269000,"temp_c":27.25,"humidity_pct":56.67,"pressure_hpa":1009.05,"gas_kohm":32.51,"valid":true,"gas_valid":true,"present":true,"chip_id":97,"variant_id":2,"sample":1269})"));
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
        R"(I (1269) services: OLF_JSON {"type":"sensor","ms":1269000,"temp_c":27.25,"humidity_pct":56.67,"pressure_hpa":1009.05,"gas_kohm":32.51,"valid":true,"gas_valid":true,"present":true,"chip_id":97,"variant_id":2,"sample":1269})"));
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
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    if (!m_scaleTimer || m_scaleGuard)
        return;
    const double scale = computeUiScale(width(), height());
    m_pendingScale = scale;
    if (qAbs(scale - m_uiScale) >= 0.015) {
        m_uiScale = scale;
        m_scaleGuard = true;
        applyScaleMetrics();
        applyTheme();
        m_scaleGuard = false;
    }
    syncSidebarSizes(false);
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
}

void MainWindow::applyScaleMetrics()
{
    if (m_rootLayout) {
        m_rootLayout->setContentsMargins(px(30), px(24), px(30), px(28));
        m_rootLayout->setSpacing(px(20));
    }
    if (m_headerLayout) {
        m_headerLayout->setContentsMargins(px(2), px(2), px(2), px(10));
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
        const int side = px(50);
        QPixmap pixmap = m_logoSource;
        pixmap.setDevicePixelRatio(qMax(1.0, pixmap.width() / double(side)));
        m_logo->setPixmap(pixmap);
        m_logo->setFixedSize(side, side);
    }
    if (m_logo)
        m_logo->setFixedSize(px(50), px(50));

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
    if (m_themeButton) {
        m_themeButton->setFixedSize(px(38), px(38));
        m_themeButton->setIconSize(QSize(px(19), px(19)));
    }
    if (m_sidebarToggle) {
        m_sidebarToggle->setFixedSize(px(38), px(38));
    }
    for (QPushButton *button : m_tabButtons) {
        if (button)
            button->setFixedSize(px(38), px(38));
    }
    const QList<QPushButton *> railActions{m_railScan, m_railConnect, m_railClear};
    for (QPushButton *button : railActions) {
        if (button)
            button->setFixedSize(px(38), px(38));
    }
    if (m_statusDot) {
        m_statusDot->setFixedSize(px(12), px(12));
        if (!m_statusBaseColor.isEmpty()) {
            m_statusDot->setStyleSheet(QStringLiteral("background:%1;border-radius:%2px;")
                                           .arg(m_statusBaseColor)
                                           .arg(px(6)));
        }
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

    if (m_rawJsonToggle)
        m_rawJsonToggle->setFixedHeight(px(34));
    if (m_autoScrollToggle)
        m_autoScrollToggle->setFixedHeight(px(34));

    if (m_contentSplitter) {
        m_contentSplitter->setHandleWidth(px(18));
        m_contentSplitter->setMinimumWidth(0);
    }
    if (m_connectionCard)
        m_connectionCard->setMaximumWidth(px(kSidebarWidth));
}

void MainWindow::syncSidebarSizes(bool animate)
{
    Q_UNUSED(animate)
    if (!m_contentSplitter || m_contentSplitter->count() < 2)
        return;
    const int total = m_contentSplitter->width();
    if (total <= 0)
        return;

    const int handle = m_contentSplitter->handleWidth();
    const int available = qMax(0, total - handle);
    int width = m_sidebarCollapsed ? 0 : px(kSidebarWidth);
    width = qBound(0, width, available);

    m_scaleGuard = true;
    m_contentSplitter->setSizes({width, qMax(0, available - width)});
    m_scaleGuard = false;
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
}



void MainWindow::animateSidebar(bool collapse, bool animate, bool persist)
{
    if (!m_contentSplitter || !m_connectionCard || !m_sidebarAnim || !m_sidebarOpacity)
        return;

    m_sidebarAnim->stop();
    m_sidebarAnim->disconnect(this);
    m_animatingSidebar = false;

    m_sidebarCollapsed = collapse;
    if (persist)
        QSettings().setValue(QStringLiteral("ui/sidebarCollapsed"), collapse);

    const int handle = m_contentSplitter->handleWidth();
    const int total = m_contentSplitter->width();
    const int available = qMax(0, total - handle);
    const int from = m_contentSplitter->sizes().value(0);
    const int to = qBound(0, collapse ? 0 : px(kSidebarWidth), available);

    m_connectionCard->setVisible(true);

    // 动画期间冻结内容宽度：面板只是被裁切，内容不跟着重排
    if (m_connectionContent) {
        if (collapse) {
            m_connectionContent->setFixedWidth(qMax(0, m_connectionContent->width()));
        } else {
            m_connectionContent->setFixedWidth(qMax(0, px(kSidebarWidth) - px(44)));
        }
    }

    if (!animate || total <= 0) {
        m_sidebarOpacity->setEnabled(false);
        m_sidebarOpacity->setOpacity(1.0);
        m_scaleGuard = true;
        m_contentSplitter->setSizes({to, qMax(0, available - to)});
        m_scaleGuard = false;
        m_connectionCard->setVisible(true); // 宽度 0 但仍在，分隔条抓手可以用来拖回
        if (m_connectionContent) {
            m_connectionContent->setMinimumWidth(0);
            m_connectionContent->setMaximumWidth(QWIDGETSIZE_MAX);
        }
        updateSidebarToggle();
        return;
    }

    m_sidebarOpacity->setEnabled(true);
    m_sidebarOpacity->setOpacity(1.0);

    connect(m_sidebarAnim, &QVariantAnimation::valueChanged, this,
            [this, available, from, to, collapse](const QVariant &value) {
        const int width = value.toInt();
        m_scaleGuard = true;
        m_contentSplitter->setSizes({width, qMax(0, available - width)});
        m_scaleGuard = false;

        const double span = double(to - from);
        double progress = qFuzzyIsNull(span) ? 1.0 : (double(width - from) / span);
        progress = qBound(0.0, progress, 1.0);

        // 收窄过程中保持完全不透明，只在最后 20% 才淡出：看起来是整块滑进去，
        // 而不是"缩到一半就没了"
        const double fade = collapse ? qBound(0.0, (1.0 - progress) / 0.20, 1.0) : 1.0;
        m_sidebarOpacity->setOpacity(fade * fade * (3.0 - 2.0 * fade));
    });

    connect(m_sidebarAnim, &QVariantAnimation::finished, this, [this, collapse]() {
        m_animatingSidebar = false;
        m_sidebarOpacity->setOpacity(1.0);
        m_sidebarOpacity->setEnabled(false);
        // 收起后不隐藏面板，只留 0 宽度：分隔条上的抓手还在，可以直接拖回来
        m_connectionCard->setVisible(true);
        if (m_connectionContent) {
            // 动画结束解除冻结，让内容重新按面板宽度自然排布（避免文字被省略号截断）
            m_connectionContent->setMinimumWidth(0);
            m_connectionContent->setMaximumWidth(QWIDGETSIZE_MAX);
        }
        syncSidebarSizes(false);
        updateSidebarToggle();
    });

    m_animatingSidebar = true;
    m_sidebarAnim->setStartValue(from);
    m_sidebarAnim->setEndValue(to);
    m_sidebarAnim->setDuration(320);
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

    if (m_railScan) {
        m_railScan->setIcon(icon(QStringLiteral("rail_scan")));
        m_railScan->setIconSize(QSize(px(19), px(19)));
        m_railScan->setToolTip(m_connectionMode == ConnectionMode::Ble
                                   ? QStringLiteral("扫描 BLE 设备")
                                   : QStringLiteral("刷新串口"));
    }

    const bool bleReady = m_ble && m_ble->state() == BleClient::State::Ready;
    const bool serialReady = m_serial && m_serial->isOpen();
    const bool connected = m_connectionMode == ConnectionMode::Ble ? bleReady : serialReady;

    if (m_railConnect) {
        m_railConnect->setIcon(icon(connected ? QStringLiteral("rail_disconnect")
                                             : QStringLiteral("rail_link")));
        m_railConnect->setIconSize(QSize(px(19), px(19)));
        m_railConnect->setToolTip(connected ? QStringLiteral("断开连接")
                                            : QStringLiteral("连接设备"));
    }
    if (m_railClear) {
        m_railClear->setIcon(icon(QStringLiteral("rail_clear")));
        m_railClear->setIconSize(QSize(px(19), px(19)));
    }
}

QIcon MainWindow::chevronIcon(bool pointsLeft) const
{
    const int size = px(18);
    const qreal dpr = qMax(1.0, devicePixelRatioF());
    const QColor color = m_dark ? QColor(0x98, 0xA2, 0xB3) : QColor(0x66, 0x70, 0x85);
    return makeChevronIcon(pointsLeft, color, size, dpr);
}
















