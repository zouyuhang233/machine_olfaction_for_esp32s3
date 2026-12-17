#pragma once

#include <QElapsedTimer>
#include <QIcon>
#include <QJsonObject>
#include <QMainWindow>
#include <QPixmap>
#include <QStringList>
#include <QPoint>

#include "MonitorPage.h"
#include "WiFiPage.h"
#include "DatasetPage.h"
#include "BleClient.h"
#include "SerialClient.h"

class QComboBox;
class QEvent;
class QFrame;
class QGraphicsDropShadowEffect;
class QGridLayout;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class WiFiPage;
class QPushButton;
class QPlainTextEdit;
class QProgressBar;
class QPropertyAnimation;
class QResizeEvent;
class QShowEvent;
class QStackedWidget;
class QSyntaxHighlighter;
class QTimer;
class QVariantAnimation;
class QVBoxLayout;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
    void autoScanAndConnect();
    void showDemoSnapshot();
    void feedDemoStream(int count);
    void showSerialDemoSnapshot();
    void autoConnectSerial(const QString &portName, qint32 baudRate);
    // 验收脚本入口（main.cpp --dataset-run / --dataset-flush 使用）
    DatasetPage *datasetPage() const { return m_datasetPage; }

public slots:
    void toggleSidebar();
    void showPage(int index);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void toggleTheme();
    void toggleLogPause(bool paused);
    void onWifiApply(const QString &ssid, const QString &pass);
    void startScan();
    void connectOrDisconnect();
    void onDeviceDiscovered(const QString &name, const QString &address, int rssi);
    void onDevicesCleared();
    void onScanFinished();
    void onConnectionStateChanged(BleClient::State state, const QString &text);
    void onLineReceived(const QByteArray &line);
    void onBleLog(const QString &message);
    void onSerialStateChanged(SerialClient::State state, const QString &text);
    void onSerialLineReceived(const QByteArray &line);
    void refreshSerialPorts();
    void clearLogs();
    void copyLogs();
    void applyPendingScale();

private:
    enum class ConnectionMode { Ble, Serial };

    void buildUi();
    void applyTheme();
    void appendLog(const QString &message, bool notify = true);
    void switchConnectionMode(ConnectionMode mode);
    void updateConnectionUi(const QString &text, bool connected, bool busy,
                            bool scanning, bool error);
    void updateStatusIndicator(const QString &colorHex, bool breathing);
    void updateModeIndicator(bool animate);
    void updateRailIndicator(bool animate);
    void updateHeaderTelemetry(double gasKohm, double co2Ppm, double tempC, bool visible);
    void applyNativeWindowTheme();

    // 等比缩放：设计基准 1320x820，窗口变大时字号与控件一起放大
    int px(int designPx) const { return qRound(designPx * m_uiScale); }
    static double computeUiScale(int width, int height);
    void applyScaleMetrics();
    void syncSidebarSizes(bool animate);
    void setWifiControlsEnabled(bool enabled);
    void updateWifiStatus(const QJsonObject &object);
    void requestWifiStatus();
    bool sendDeviceCommand(const QJsonObject &command);
    void setControlButtonsEnabled(bool enabled);
    void updateKeypadGeometry();
    void updateLogTickerText();
    void updateLogTickerGeometry();

public:
    // 验收钩子：把关键控件几何追加写到 path（日志条显隐前后对比用）
    void dumpLayout(const QString &path, int tag);

private:
    void updateLogTickerVisibility();
    void applySidebarWidth(int width, bool adjustContent = true);

    // 左侧面板折叠 / 展开
    void animateSidebar(bool collapse, bool animate = true, bool persist = true);
    void updateSidebarToggle();
    void updateRailIcons();
    QIcon chevronIcon(bool pointsLeft) const;

    BleClient *m_ble = nullptr;
    SerialClient *m_serial = nullptr;
    QPushButton *m_themeButton = nullptr;
    QPushButton *m_sidebarToggle = nullptr;
    QPushButton *m_scanButton = nullptr;
    QPushButton *m_connectButton = nullptr;
    QPushButton *m_bleModeButton = nullptr;
    QPushButton *m_serialModeButton = nullptr;
    QFrame *m_modeSegment = nullptr;
    QFrame *m_modeIndicator = nullptr;
    QPropertyAnimation *m_modeIndicatorAnimation = nullptr;
    QPushButton *m_serialRefreshButton = nullptr;
    QPushButton *m_serialConnectButton = nullptr;
    QComboBox *m_deviceCombo = nullptr;
    QComboBox *m_serialPortCombo = nullptr;
    QComboBox *m_baudCombo = nullptr;
    QWidget *m_statusDot = nullptr;
    QLabel *m_statusLabel = nullptr;
    QFrame *m_telemetryChip = nullptr;
    QLabel *m_telemetryLabel = nullptr;
    QSyntaxHighlighter *m_logHighlighter = nullptr;
    QString m_statusBaseColor;
    QLabel *m_bleDeviceCountLabel = nullptr;
    QPlainTextEdit *m_logView = nullptr;

    // 日志暂停（只停显示，数据照收）
    QPushButton *m_logPauseButton = nullptr;
    bool m_logPaused = false;
    QLabel *m_logPausedHint = nullptr;
    QStringList m_pausedLines;
    QProgressBar *m_scanProgress = nullptr;
    QProgressBar *m_serialProgress = nullptr;
    QStackedWidget *m_connectionStack = nullptr;
    QStackedWidget *m_detailStack = nullptr;
    QLabel *m_footerNote = nullptr;

    // 底部临时日志提示（只在非调试页显示，5 秒后自动隐藏）
    QFrame *m_logTicker = nullptr;
    QLabel *m_logTickerLabel = nullptr;
    QTimer *m_logTickerTimer = nullptr;
    QString m_lastLogLine;

    // WiFi 配置页（页签 index 2）
    WiFiPage *m_wifiPage = nullptr;
    bool m_wifiUnlocked = false;
    bool m_wifiSsidFilled = false;
    QLabel *m_serialDetailPort = nullptr;
    QLabel *m_serialDetailBaud = nullptr;

    // 调试页右下角毛玻璃按键浮窗
    QFrame *m_keypadOverlay = nullptr;
    QGridLayout *m_keypadLayout = nullptr;
    QList<QPushButton *> m_controlButtons;
    QPoint m_keypadPressGlobalPos;
    QPoint m_keypadDragStartPos;
    bool m_keypadDragging = false;
    double m_keypadRatioX = 1.0;
    double m_keypadRatioY = 1.0;

    // 连接统计：纯文字显示连接时长 / 接收帧数
    QLabel *m_statsLabel = nullptr;
    QElapsedTimer m_connTimer;
    quint64 m_frameCount = 0;
    qint64 m_lastSensorLogMs = 0;   // 日志里采样行的上次输出时间
    bool m_statsArmed = false;
    ConnectionMode m_connectionMode = ConnectionMode::Ble;
    bool m_dark = false;
    bool m_autoConnect = false;
    int m_deviceCount = 0;
    QString m_lastRawLine;

    // 布局与可缩放控件
    QWidget *m_root = nullptr;
    QWidget *m_contentRow = nullptr;
    QWidget *m_body = nullptr;
    QWidget *m_connectionCard = nullptr;
    QFrame *m_sidebarDivider = nullptr;
    QWidget *m_connectionContent = nullptr;
    QWidget *m_rightPanel = nullptr;
    QLabel *m_logo = nullptr;
    QFrame *m_tabSegment = nullptr;
    QFrame *m_statusChip = nullptr;
    QVBoxLayout *m_rootLayout = nullptr;
    QHBoxLayout *m_headerLayout = nullptr;
    QVBoxLayout *m_connectionLayout = nullptr;
    QVBoxLayout *m_logLayout = nullptr;
    QPixmap m_logoSource;
    double m_uiScale = 1.0;
    double m_pendingScale = 1.0;
    QTimer *m_scaleTimer = nullptr;
    bool m_scaleGuard = false;

    // 左侧常驻图标栏 + 弹性滑动指示底托
    QFrame *m_rail = nullptr;
    QFrame *m_railIndicator = nullptr;
    QPropertyAnimation *m_railIndicatorAnim = nullptr;
    QVBoxLayout *m_tabRailLayout = nullptr;
    QList<QPushButton *> m_tabButtons;
    QPushButton *m_railDebugTab = nullptr;
    QStackedWidget *m_pageStack = nullptr;
    MonitorPage *m_monitorPage = nullptr;
    DatasetPage *m_datasetPage = nullptr;
    SensorHistory m_history;
    QVariantAnimation *m_sidebarAnim = nullptr;
    bool m_sidebarCollapsed = false;
    bool m_animatingSidebar = false;
};
