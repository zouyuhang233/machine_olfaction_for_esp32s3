#pragma once

// WiFi 配置页：连上设备（BLE 或串口）后下发 SSID / 密码，设备侧保存到 NVS 并连网。
// 页面只负责界面与状态呈现，真正的收发在 MainWindow（它持有两条链路）。

#include <QProcess>
#include <QWidget>

class QToolButton;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

class WiFiPage : public QWidget
{
    Q_OBJECT

public:
    explicit WiFiPage(QWidget *parent = nullptr);
    ~WiFiPage() override;

    // 设备链路是否已连接（决定表单是否可用）
    void setLinkConnected(bool connected);
    // 设备回包：state = idle / connecting / connected / failed
    void setDeviceStatus(const QString &state, const QString &ssid,
                         const QString &ip, int rssi);
    // 已下发、等回包
    void setPending();
    void applyTheme(bool dark);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

public:

public slots:
    // 用本机当前 WiFi 名填 SSID
    void fillLocalSsid();
    // 密码框右侧小眼睛：在「隐藏为圆点」和「明文显示」之间切换
    void togglePasswordVisibility();

signals:
    void applyRequested(const QString &ssid, const QString &pass);
    void refreshRequested();

private:
    void updateActionState();
    void positionEyeButton();
    void setStateText(const QString &text, const QString &color);
    void handleScanFinished(int exitCode, QProcess::ExitStatus status);

    QLabel *m_stateValue = nullptr;
    QLabel *m_stateDetail = nullptr;
    QLabel *m_linkHint = nullptr;
    QComboBox *m_ssidCombo = nullptr;
    QLineEdit *m_passEdit = nullptr;
    QToolButton *m_passEye = nullptr;   // 密码可见性切换（小眼睛，叠在输入框里）
    QPushButton *m_applyButton = nullptr;
    QPushButton *m_refreshButton = nullptr;
    QPushButton *m_localButton = nullptr;
    QProcess *m_scanProc = nullptr;   // netsh 扫描：异步，别阻塞 UI 线程
    bool m_linkConnected = false;
    bool m_dark = false;
    bool m_pending = false;
    bool m_hasDeviceWifiStatus = false;
    QString m_lastWifiState;
    QString m_lastWifiSsid;
};
