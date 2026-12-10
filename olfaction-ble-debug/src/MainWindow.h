#pragma once

#include <QIcon>
#include <QJsonObject>
#include <QMainWindow>
#include <QPixmap>

#include "BleClient.h"
#include "SerialClient.h"

class QComboBox;
class QFrame;
class QGraphicsDropShadowEffect;
class QGraphicsOpacityEffect;
class QHBoxLayout;
class QLabel;
class QPushButton;
class QPlainTextEdit;
class QProgressBar;
class QPropertyAnimation;
class QResizeEvent;
class QShowEvent;
class QSplitter;
class QStackedWidget;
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
    void showSerialDemoSnapshot();
    void autoConnectSerial(const QString &portName, qint32 baudRate);

public slots:
    void toggleSidebar();
    void showPage(int index);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;

private slots:
    void toggleTheme();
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
    void appendLog(const QString &message);
    void switchConnectionMode(ConnectionMode mode);
    void updateConnectionUi(const QString &text, bool connected, bool busy,
                            bool scanning, bool error);
    void updateStatusIndicator(const QString &colorHex, bool breathing);
    void updateModeIndicator(bool animate);
    void applyNativeWindowTheme();

    // 等比缩放：设计基准 1320x820，窗口变大时字号与控件一起放大
    int px(int designPx) const { return qRound(designPx * m_uiScale); }
    static double computeUiScale(int width, int height);
    void applyScaleMetrics();
    void syncSidebarSizes(bool animate);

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
    QLabel *m_statusDot = nullptr;
    QLabel *m_statusLabel = nullptr;
    QGraphicsDropShadowEffect *m_statusGlow = nullptr;
    QVariantAnimation *m_statusPulse = nullptr;
    QString m_statusBaseColor;
    QLabel *m_bleDeviceCountLabel = nullptr;
    QPlainTextEdit *m_logView = nullptr;
    QPushButton *m_rawJsonToggle = nullptr;
    QPushButton *m_autoScrollToggle = nullptr;
    QProgressBar *m_scanProgress = nullptr;
    QProgressBar *m_serialProgress = nullptr;
    QStackedWidget *m_connectionStack = nullptr;
    QStackedWidget *m_detailStack = nullptr;
    QSplitter *m_contentSplitter = nullptr;
    QLabel *m_footerNote = nullptr;
    QLabel *m_serialDetailPort = nullptr;
    QLabel *m_serialDetailBaud = nullptr;
    ConnectionMode m_connectionMode = ConnectionMode::Ble;
    bool m_dark = false;
    bool m_autoConnect = false;
    int m_deviceCount = 0;
    QString m_lastRawLine;

    // 布局与可缩放控件
    QWidget *m_root = nullptr;
    QWidget *m_connectionCard = nullptr;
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

    // 左侧常驻图标栏
    QFrame *m_rail = nullptr;
    QVBoxLayout *m_tabRailLayout = nullptr;
    QList<QPushButton *> m_tabButtons;
    QPushButton *m_railDebugTab = nullptr;
    QPushButton *m_railScan = nullptr;
    QPushButton *m_railConnect = nullptr;
    QPushButton *m_railClear = nullptr;
    QStackedWidget *m_pageStack = nullptr;
    QGraphicsOpacityEffect *m_sidebarOpacity = nullptr;
    QVariantAnimation *m_sidebarAnim = nullptr;
    bool m_sidebarCollapsed = false;
    bool m_animatingSidebar = false;
};
