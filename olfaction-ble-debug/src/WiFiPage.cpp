#include "WiFiPage.h"

#include <QAction>
#include <QGridLayout>
#include <QComboBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QToolButton>
#include <QTimer>
#include <QEvent>
#include <QVBoxLayout>

namespace {

QString stateColorFor(bool dark, const QString &state)
{
    if (state == QStringLiteral("connected"))
        return dark ? QStringLiteral("#4ADE9F") : QStringLiteral("#0E9F6E");
    if (state == QStringLiteral("connecting"))
        return dark ? QStringLiteral("#FDB022") : QStringLiteral("#B54708");
    if (state == QStringLiteral("failed"))
        return QStringLiteral("#E5484D");
    return dark ? QStringLiteral("#98A2B3") : QStringLiteral("#667085");
}

QLabel *makeCaption(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("fieldCaption"));
    return label;
}

} // namespace

WiFiPage::WiFiPage(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    // ---- 页头 ----
    auto *head = new QHBoxLayout;
    head->setContentsMargins(0, 0, 0, 0);
    head->setSpacing(12);
    auto *title = new QLabel(QStringLiteral("WiFi 配置"), this);
    title->setObjectName(QStringLiteral("sectionTitle"));
    head->addWidget(title);

    m_linkHint = new QLabel(QStringLiteral("先在左侧连接设备（BLE 或串口）"), this);
    m_linkHint->setObjectName(QStringLiteral("mutedText"));
    head->addWidget(m_linkHint);
    head->addStretch();
    layout->addLayout(head);

    // ---- 当前状态卡片 ----
    auto *statusCard = new QFrame(this);
    statusCard->setObjectName(QStringLiteral("panel"));
    statusCard->setMaximumWidth(780);
    auto *statusLayout = new QVBoxLayout(statusCard);
    statusLayout->setContentsMargins(20, 18, 20, 18);
    statusLayout->setSpacing(8);

    auto *statusCaption = new QLabel(QStringLiteral("当前状态"), statusCard);
    statusCaption->setObjectName(QStringLiteral("subsectionTitle"));
    statusLayout->addWidget(statusCaption);

    m_stateValue = new QLabel(QStringLiteral("未配置"), statusCard);
    QFont valueFont = m_stateValue->font();
    valueFont.setPointSizeF(17.0);
    valueFont.setWeight(QFont::DemiBold);
    m_stateValue->setFont(valueFont);
    m_stateValue->setStyleSheet(QStringLiteral("color:#667085;background:transparent;"));
    statusLayout->addWidget(m_stateValue);

    m_stateDetail = new QLabel(QStringLiteral("设备还没收到 WiFi 凭据"), statusCard);
    m_stateDetail->setObjectName(QStringLiteral("mutedText"));
    m_stateDetail->setWordWrap(true);
    statusLayout->addWidget(m_stateDetail);
    layout->addWidget(statusCard);

    // ---- 参数表单卡片 ----
    auto *formCard = new QFrame(this);
    formCard->setObjectName(QStringLiteral("panel"));
    formCard->setMaximumWidth(780);
    auto *formLayout = new QVBoxLayout(formCard);
    formLayout->setContentsMargins(20, 18, 20, 18);
    formLayout->setSpacing(10);

    auto *formCaption = new QLabel(QStringLiteral("网络参数"), formCard);
    formCaption->setObjectName(QStringLiteral("subsectionTitle"));
    formLayout->addWidget(formCaption);

    auto *grid = new QGridLayout;
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(10);
    grid->setColumnStretch(1, 1);

    grid->addWidget(makeCaption(QStringLiteral("WiFi 名称"), formCard), 0, 0);
    m_ssidCombo = new QComboBox(formCard);
    m_ssidCombo->setObjectName(QStringLiteral("deviceCombo"));
    m_ssidCombo->setEditable(true);
    m_ssidCombo->setInsertPolicy(QComboBox::NoInsert);
    m_ssidCombo->setMinimumHeight(36);
    m_ssidCombo->lineEdit()->setPlaceholderText(QStringLiteral("点开选一个 WiFi，或直接输入"));
    m_ssidCombo->lineEdit()->setClearButtonEnabled(true);
    grid->addWidget(m_ssidCombo, 0, 1);

    m_localButton = new QPushButton(QStringLiteral("刷新列表"), formCard);
    m_localButton->setObjectName(QStringLiteral("ghostButton"));
    m_localButton->setMinimumHeight(36);
    m_localButton->setCursor(Qt::PointingHandCursor);
    connect(m_localButton, &QPushButton::clicked, this, &WiFiPage::fillLocalSsid);
    grid->addWidget(m_localButton, 0, 2);

    grid->addWidget(makeCaption(QStringLiteral("WiFi 密码"), formCard), 1, 0);
    m_passEdit = new QLineEdit(formCard);
    m_passEdit->setObjectName(QStringLiteral("textInput"));
    m_passEdit->setPlaceholderText(QStringLiteral("密码（开放网络留空）"));
    m_passEdit->setEchoMode(QLineEdit::Password);
    m_passEdit->setClearButtonEnabled(true);
    m_passEdit->setMinimumHeight(36);

    // 密码右侧小眼睛：默认隐藏（圆点），点一下明文显示，再点回到圆点。
    // 不用 QLineEdit::addAction（Qt 6.11.1 在退出析构时会堆损坏），改为
    // 直接叠一个透明 QToolButton 在输入框右侧，位置在 eventFilter 里跟着重排。
    m_passEye = new QToolButton(m_passEdit);
    m_passEye->setObjectName(QStringLiteral("passEye"));
    m_passEye->setIcon(QIcon(QStringLiteral(":/assets/icons/eye_show.svg")));
    m_passEye->setIconSize(QSize(18, 18));
    m_passEye->setFixedSize(30, 30);
    m_passEye->setCursor(Qt::PointingHandCursor);
    m_passEye->setFocusPolicy(Qt::NoFocus);
    m_passEye->setToolTip(QStringLiteral("显示密码"));
    m_passEye->setStyleSheet(QStringLiteral(
        "QToolButton { background: transparent; border: none; border-radius: 6px; }"
        "QToolButton:hover { background: rgba(128, 128, 128, 0.16); }"));
    connect(m_passEye, &QToolButton::clicked, this, &WiFiPage::togglePasswordVisibility);
    m_passEdit->setTextMargins(0, 0, 30, 0);   // 给眼睛让出位置，文字不压到图标下面
    m_passEdit->installEventFilter(this);
    connect(m_passEdit, &QLineEdit::textChanged, this, [this]() {
        QTimer::singleShot(0, this, [this]() { positionEyeButton(); });
    });
    grid->addWidget(m_passEdit, 1, 1, 1, 2);

    formLayout->addLayout(grid);

    auto *hint = new QLabel(
        QStringLiteral("凭据写入设备 NVS，断电重启会自动重连；下发后设备会回一条状态，"
                       "连上就能在这里看到 IP。"),
        formCard);
    hint->setObjectName(QStringLiteral("mutedText"));
    hint->setWordWrap(true);
    formLayout->addWidget(hint);

    auto *actions = new QHBoxLayout;
    actions->setContentsMargins(0, 4, 0, 0);
    actions->setSpacing(10);
    m_applyButton = new QPushButton(QStringLiteral("下发并连接"), formCard);
    m_applyButton->setObjectName(QStringLiteral("primaryButton"));
    m_applyButton->setMinimumHeight(38);
    m_applyButton->setMinimumWidth(140);
    m_applyButton->setCursor(Qt::PointingHandCursor);
    connect(m_applyButton, &QPushButton::clicked, this, [this]() {
        const QString ssid = m_ssidCombo->currentText().trimmed();
        if (ssid.isEmpty()) {
            setStateText(QStringLiteral("请先填 WiFi 名称"), stateColorFor(m_dark, QStringLiteral("failed")));
            m_ssidCombo->setFocus();
            return;
        }
        emit applyRequested(ssid, m_passEdit->text());
    });
    actions->addWidget(m_applyButton);

    m_refreshButton = new QPushButton(QStringLiteral("查询设备状态"), formCard);
    m_refreshButton->setObjectName(QStringLiteral("secondaryButton"));  // 带描边，和主按钮区分
    m_refreshButton->setMinimumHeight(38);
    m_refreshButton->setMinimumWidth(120);
    m_refreshButton->setCursor(Qt::PointingHandCursor);
    connect(m_refreshButton, &QPushButton::clicked, this, &WiFiPage::refreshRequested);
    actions->addWidget(m_refreshButton);
    actions->addStretch();
    formLayout->addLayout(actions);

    layout->addWidget(formCard);
    layout->addStretch();

    updateActionState();
}

void WiFiPage::setLinkConnected(bool connected)
{
    m_linkConnected = connected;
    if (!connected)
        m_pending = false;
    updateActionState();

    // 区分“上位机 BLE/串口链路”与“设备自身 Wi-Fi 状态”：
    // 已有设备 Wi-Fi 同步结果时，上位机断开不要误把 Wi-Fi 覆盖成“设备未连接”
    if (!connected) {
        if (m_hasDeviceWifiStatus && m_lastWifiState == QStringLiteral("connected")) {
            setStateText(QStringLiteral("Wi-Fi 已连接（离线缓存）"),
                         stateColorFor(m_dark, QStringLiteral("connected")));
        } else if (!m_hasDeviceWifiStatus) {
            setStateText(QStringLiteral("等待连接设备"), stateColorFor(m_dark, QString()));
        }
    } else if (m_hasDeviceWifiStatus && m_lastWifiState == QStringLiteral("connected")) {
        setStateText(QStringLiteral("已连接"), stateColorFor(m_dark, QStringLiteral("connected")));
    } else if (!m_hasDeviceWifiStatus) {
        setStateText(QStringLiteral("正在同步 Wi-Fi 状态…"),
                     stateColorFor(m_dark, QStringLiteral("connecting")));
    }
}

void WiFiPage::updateActionState()
{
    const bool enabled = m_linkConnected;
    if (m_ssidCombo) m_ssidCombo->setEnabled(enabled);
    if (m_passEdit) m_passEdit->setEnabled(enabled);
    if (m_applyButton) m_applyButton->setEnabled(enabled && !m_pending);
    if (m_refreshButton) m_refreshButton->setEnabled(enabled);
    if (m_localButton) m_localButton->setEnabled(true);
    if (m_linkHint) {
        if (enabled) {
            m_linkHint->setText(QStringLiteral("设备已连接，可实时查看或下发配置"));
        } else if (m_hasDeviceWifiStatus) {
            m_linkHint->setText(QStringLiteral("上位机未连线 · 下方保留上次同步的设备 Wi-Fi 状态"));
        } else {
            m_linkHint->setText(QStringLiteral("先在左侧连接设备（BLE 或串口）"));
        }
    }
}

void WiFiPage::setStateText(const QString &text, const QString &color)
{
    if (!m_stateValue)
        return;
    m_stateValue->setText(text);
    m_stateValue->setStyleSheet(
        QStringLiteral("color:%1;background:transparent;").arg(color));
}

void WiFiPage::setDeviceStatus(const QString &state, const QString &ssid, const QString &ip, int rssi)
{
    m_pending = false;
    m_hasDeviceWifiStatus = true;
    m_lastWifiState = state;
    m_lastWifiSsid = ssid;
    updateActionState();

    // 兜底识别：如果固件已上报合法 IP（且非 0.0.0.0）与 SSID，即视为已连接
    const bool ipValid = !ip.isEmpty() && ip != QStringLiteral("0.0.0.0") && ip != QStringLiteral("--");
    const QString effectiveState = (state == QStringLiteral("connected") || (state.isEmpty() && ipValid))
                                       ? QStringLiteral("connected")
                                       : state;
    m_lastWifiState = effectiveState;

    QString text;
    if (effectiveState == QStringLiteral("connected")) {
        text = QStringLiteral("已连接");
    } else if (effectiveState == QStringLiteral("connecting")) {
        text = QStringLiteral("正在连接…");
    } else if (effectiveState == QStringLiteral("failed")) {
        text = QStringLiteral("连接失败");
    } else {
        text = QStringLiteral("未配置");
    }
    setStateText(text, stateColorFor(m_dark, effectiveState));

    QStringList parts;
    parts << (ssid.isEmpty() ? QStringLiteral("SSID：--") : QStringLiteral("SSID：%1").arg(ssid));
    if (effectiveState == QStringLiteral("connected") || ipValid)
        parts << QStringLiteral("IP：%1").arg(ip.isEmpty() ? QStringLiteral("--") : ip);
    if (rssi != 0)
        parts << QStringLiteral("信号：%1 dBm").arg(rssi);
    m_stateDetail->setText(parts.join(QStringLiteral("　·　")));

    if (!ssid.isEmpty() && m_ssidCombo && m_ssidCombo->currentText().trimmed().isEmpty())
        m_ssidCombo->setEditText(ssid);
}

void WiFiPage::setPending()
{
    m_pending = true;
    updateActionState();
    setStateText(QStringLiteral("已下发，等待设备回包…"),
                 stateColorFor(m_dark, QStringLiteral("connecting")));
    m_stateDetail->setText(QStringLiteral("设备正在保存凭据并连接路由器"));
}

void WiFiPage::applyTheme(bool dark)
{
    m_dark = dark;
    if (m_stateValue) {
        // 主题切换后按当前文字颜色重刷一次（颜色字面量随主题不同）
        const QString current = m_stateValue->text();
        QString state = QStringLiteral("");
        if (current.contains(QStringLiteral("已连接"))) state = QStringLiteral("connected");
        else if (current.contains(QStringLiteral("正在连接")) || current.contains(QStringLiteral("已下发")))
            state = QStringLiteral("connecting");
        else if (current.contains(QStringLiteral("失败"))) state = QStringLiteral("failed");
        setStateText(current, stateColorFor(dark, state));
    }
}

// 读本机可见的 WiFi 列表（netsh），填进下拉框；当前连着的那个排最前并默认选中。
// 中文系统的 netsh 输出是 GBK，先用 chcp 65001 切成 UTF-8 再解码。
// 全程异步：netsh 在无网卡/驱动异常时可能挂几秒，不能卡住 UI 线程。
void WiFiPage::fillLocalSsid()
{
    if (!m_ssidCombo)
        return;

    if (m_scanProc == nullptr) {
        m_scanProc = new QProcess(this);
        m_scanProc->setProcessChannelMode(QProcess::MergedChannels);
        connect(m_scanProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, &WiFiPage::handleScanFinished);
        connect(m_scanProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
            if (m_localButton) {
                m_localButton->setEnabled(true);
                m_localButton->setText(QStringLiteral("本机 WiFi"));
            }
        });
    }
    if (m_scanProc->state() != QProcess::NotRunning)
        return;  // 上一次还没结束

    if (m_localButton) {
        m_localButton->setEnabled(false);
        m_localButton->setText(QStringLiteral("读取中…"));
    }

    const QString script = QStringLiteral(
        "chcp 65001>nul & netsh wlan show interfaces & echo ___NETWORKS___ "
        "& netsh wlan show networks mode=bssid");
    m_scanProc->start(QStringLiteral("cmd"), {QStringLiteral("/c"), script});
}

void WiFiPage::handleScanFinished(int exitCode, QProcess::ExitStatus status)
{
    Q_UNUSED(exitCode);

    if (m_localButton) {
        m_localButton->setEnabled(true);
        m_localButton->setText(QStringLiteral("本机 WiFi"));
    }
    if (!m_ssidCombo || m_scanProc == nullptr)
        return;
    if (status != QProcess::NormalExit)
        return;

    const QString output = QString::fromUtf8(m_scanProc->readAllStandardOutput());
    const QString marker = QStringLiteral("___NETWORKS___");
    const int split = output.indexOf(marker);
    const QString interfaces = split >= 0 ? output.left(split) : output;
    const QString scanned = split >= 0 ? output.mid(split + marker.size()) : QString();

    // 1) 当前连着的 SSID
    QString current;
    for (const QString &line : interfaces.split(QLatin1Char('\n'))) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QStringLiteral("SSID")) &&
            !trimmed.startsWith(QStringLiteral("BSSID"))) {
            const int colon = trimmed.indexOf(QLatin1Char(':'));
            if (colon > 0)
                current = trimmed.mid(colon + 1).trimmed();
            break;
        }
    }

    // 2) 扫描到的所有网络：形如 "SSID 1 : 优选家7楼-5G"
    QStringList networks;
    for (const QString &line : scanned.split(QLatin1Char('\n'))) {
        const QString trimmed = line.trimmed();
        if (!trimmed.startsWith(QStringLiteral("SSID")) ||
            trimmed.startsWith(QStringLiteral("BSSID")))
            continue;
        const int colon = trimmed.indexOf(QLatin1Char(':'));
        if (colon <= 0)
            continue;
        const QString ssid = trimmed.mid(colon + 1).trimmed();
        if (!ssid.isEmpty() && !networks.contains(ssid))
            networks.append(ssid);
    }

    if (!current.isEmpty()) {
        networks.removeAll(current);
        networks.prepend(current);
    }

    const QString keep = m_ssidCombo->currentText().trimmed();
    m_ssidCombo->blockSignals(true);
    m_ssidCombo->clear();
    m_ssidCombo->addItems(networks);
    if (!current.isEmpty())
        m_ssidCombo->setCurrentText(current);
    else if (!keep.isEmpty())
        m_ssidCombo->setCurrentText(keep);
    else if (!networks.isEmpty())
        m_ssidCombo->setCurrentIndex(0);
    m_ssidCombo->blockSignals(false);
}

WiFiPage::~WiFiPage()
{
    // 析构时子控件会继续派发 Resize/Hide 等事件；先摘掉过滤器，
    // 否则 eventFilter 里可能碰到已经销毁的眼睛按钮（悬空指针 → 堆损坏）
    if (m_passEdit)
        m_passEdit->removeEventFilter(this);
}

void WiFiPage::togglePasswordVisibility()
{
    if (!m_passEdit)
        return;
    const bool wasHidden = m_passEdit->echoMode() == QLineEdit::Password;
    m_passEdit->setEchoMode(wasHidden ? QLineEdit::Normal : QLineEdit::Password);
    if (m_passEye) {
        m_passEye->setIcon(QIcon(wasHidden ? QStringLiteral(":/assets/icons/eye_hide.svg")
                                            : QStringLiteral(":/assets/icons/eye_show.svg")));
        m_passEye->setToolTip(wasHidden ? QStringLiteral("隐藏密码") : QStringLiteral("显示密码"));
    }
    m_passEdit->setFocus();
}

// 让小眼睛贴在密码框右侧：有清除按钮(X)时排在它左边，没有时直接贴右缘
void WiFiPage::positionEyeButton()
{
    if (!m_passEdit || !m_passEye)
        return;
    int right = m_passEdit->width() - 6;

    if (m_passEdit->isClearButtonEnabled()) {
        const QList<QToolButton *> buttons = m_passEdit->findChildren<QToolButton *>();
        for (QToolButton *btn : buttons) {
            if (btn == m_passEye || !btn->isVisible())
                continue;
            // 清除按钮在右侧，且比眼睛宽，据此识别出来
            if (btn->geometry().right() > m_passEdit->width() / 2)
                right = qMin(right, btn->x() - 4);
        }
    }

    const int x = qMax(0, right - m_passEye->width());
    const int y = qMax(0, (m_passEdit->height() - m_passEye->height()) / 2);
    m_passEye->move(x, y);
    m_passEye->raise();
}

bool WiFiPage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_passEdit &&
        (event->type() == QEvent::Resize || event->type() == QEvent::Show || event->type() == QEvent::LayoutRequest)) {
        positionEyeButton();
    }
    return QWidget::eventFilter(watched, event);
}