#include "BleClient.h"

#include <QBluetoothDeviceDiscoveryAgent>
#include <QBluetoothUuid>
#include <QLowEnergyController>
#include <QLowEnergyService>

namespace {
constexpr quint16 kServiceUuid = 0xFFE0;
constexpr quint16 kCharacteristicUuid = 0xFFE1;

bool uuidIs16(const QBluetoothUuid &uuid, quint16 value)
{
    bool ok = false;
    return uuid.toUInt16(&ok) == value && ok;
}
}

BleClient::BleClient(QObject *parent)
    : QObject(parent)
{
    m_discovery = new QBluetoothDeviceDiscoveryAgent(this);
    m_discovery->setLowEnergyDiscoveryTimeout(15000);
    connect(m_discovery, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered,
            this, &BleClient::onDeviceDiscovered);
    connect(m_discovery, &QBluetoothDeviceDiscoveryAgent::finished,
            this, &BleClient::onScanFinished);
    connect(m_discovery, &QBluetoothDeviceDiscoveryAgent::canceled,
            this, &BleClient::onScanFinished);
    connect(m_discovery, &QBluetoothDeviceDiscoveryAgent::errorOccurred,
            this, &BleClient::onScanError);
    m_scanFallback.setSingleShot(true);
    connect(&m_scanFallback, &QTimer::timeout, this, &BleClient::onScanTimeout);
    m_connectTimeout.setSingleShot(true);
    connect(&m_connectTimeout, &QTimer::timeout, this, &BleClient::onConnectTimeout);
}

BleClient::~BleClient()
{
    if (m_discovery) m_discovery->stop();
    teardownConnection();
}

QString BleClient::stateText() const
{
    return m_stateText;
}

void BleClient::setState(State state, const QString &text)
{
    m_state = state;
    m_stateText = text;
    emit stateChanged(m_state, m_stateText);
}

void BleClient::startScan()
{
    stopScan();
    teardownConnection();
    m_devices.clear();
    emit devicesCleared();
    setState(State::Scanning, QStringLiteral("正在扫描附近的 BLE 设备…"));
    m_scanFallback.start(18000);
    m_discovery->start(QBluetoothDeviceDiscoveryAgent::LowEnergyMethod);
}

void BleClient::stopScan()
{
    if (m_discovery && m_discovery->isActive())
        m_discovery->stop();
    m_scanFallback.stop();
}

void BleClient::connectToDevice(int index)
{
    if (index < 0 || index >= m_devices.size()) {
        setState(State::Error, QStringLiteral("请先选择一个 BLE 设备"));
        return;
    }

    // Windows WinRT BLE 在扫描进行中直接发起 GATT 连接极易卡顿或掉线：必须先停止扫描
    stopScan();
    teardownConnection();
    m_manualDisconnect = false;
    const QBluetoothDeviceInfo device = m_devices.at(index);
    setState(State::Connecting,
             QStringLiteral("正在连接 %1…").arg(device.name().isEmpty() ? device.address().toString() : device.name()));

    m_controller = QLowEnergyController::createCentral(device, this);
    if (!m_controller) {
        setState(State::Error, QStringLiteral("无法创建 BLE 控制器，请检查系统蓝牙状态"));
        return;
    }
    connect(m_controller, &QLowEnergyController::stateChanged,
            this, &BleClient::onControllerStateChanged);
    connect(m_controller, &QLowEnergyController::errorOccurred,
            this, &BleClient::onControllerError);
    connect(m_controller, &QLowEnergyController::serviceDiscovered,
            this, &BleClient::onServiceDiscovered);
    connect(m_controller, &QLowEnergyController::discoveryFinished,
            this, &BleClient::onServiceDiscoveryFinished);
    m_connectTimeout.start(15000);
    m_controller->connectToDevice();
}


bool BleClient::sendCommand(const QByteArray &payload)
{
    if (!m_service || !m_dataChar.isValid()) {
        emit logMessage(QStringLiteral("BLE 未就绪，命令没有发出去"));
        return false;
    }
    if (!(m_dataChar.properties() & (QLowEnergyCharacteristic::Write
                                     | QLowEnergyCharacteristic::WriteNoResponse))) {
        emit logMessage(QStringLiteral("FFE1 不支持写入，命令没有发出去"));
        return false;
    }

    QByteArray data = payload;
    if (!data.endsWith('\n'))
        data.append('\n');

    if (m_dataChar.properties() & QLowEnergyCharacteristic::Write)
        m_service->writeCharacteristic(m_dataChar, data, QLowEnergyService::WriteWithResponse);
    else
        m_service->writeCharacteristic(m_dataChar, data, QLowEnergyService::WriteWithoutResponse);

    emit logMessage(QStringLiteral("BLE 下发：%1").arg(QString::fromUtf8(payload).trimmed()));
    return true;
}
void BleClient::disconnectDevice()
{
    m_manualDisconnect = true;
    stopScan();
    teardownConnection();
    setState(State::Idle, QStringLiteral("已断开"));
}

void BleClient::onDeviceDiscovered(const QBluetoothDeviceInfo &info)
{
    if (!(info.coreConfigurations() & QBluetoothDeviceInfo::LowEnergyCoreConfiguration))
        return;

    for (const auto &existing : m_devices) {
        if (existing.address() == info.address()) return;
    }

    m_devices.append(info);
    const QString name = info.name().isEmpty() ? QStringLiteral("未命名 BLE 设备") : info.name();
    emit deviceDiscovered(name, info.address().toString(), info.rssi());
}

void BleClient::onScanFinished()
{
    m_scanFallback.stop();
    if (m_state == State::Scanning) {
        setState(State::Idle, QStringLiteral("扫描完成，发现 %1 个 BLE 设备").arg(m_devices.size()));
    }
    emit scanFinished();
}

void BleClient::onScanError(QBluetoothDeviceDiscoveryAgent::Error error)
{
    QString detail;
    switch (error) {
    case QBluetoothDeviceDiscoveryAgent::PoweredOffError:
        detail = QStringLiteral("电脑蓝牙已关闭");
        break;
    case QBluetoothDeviceDiscoveryAgent::InputOutputError:
        detail = QStringLiteral("蓝牙 I/O 错误");
        break;
    case QBluetoothDeviceDiscoveryAgent::InvalidBluetoothAdapterError:
        detail = QStringLiteral("未找到可用的蓝牙适配器");
        break;
    case QBluetoothDeviceDiscoveryAgent::UnsupportedDiscoveryMethod:
        detail = QStringLiteral("系统不支持 BLE 扫描");
        break;
    default:
        detail = QStringLiteral("BLE 扫描失败，错误码 %1").arg(static_cast<int>(error));
        break;
    }
    m_scanFallback.stop();
    setState(State::Error, detail);
    emit scanFinished();
}

void BleClient::onScanTimeout()
{
    if (m_discovery->isActive()) m_discovery->stop();
    onScanFinished();
}
void BleClient::onControllerStateChanged(QLowEnergyController::ControllerState state)
{
    if (!m_controller) return;

    switch (state) {
    case QLowEnergyController::ConnectedState:
        m_connectTimeout.start(15000);
        setState(State::Discovering, QStringLiteral("已连接，正在发现 GATT 服务…"));
        m_controller->discoverServices();
        break;
    case QLowEnergyController::UnconnectedState:
        m_connectTimeout.stop();
        m_dataChar = QLowEnergyCharacteristic();
        if (m_service) {
            disconnect(m_service, nullptr, this, nullptr);
            m_service->deleteLater();
            m_service = nullptr;
        }
        if (!m_manualDisconnect && m_state != State::Error) {
            setState(State::Idle, QStringLiteral("BLE 连接已断开"));
        }
        break;
    default:
        break;
    }
}

void BleClient::onControllerError(QLowEnergyController::Error error)
{
    m_connectTimeout.stop();
    const QString detail = QStringLiteral("BLE 连接错误：%1（%2）")
                               .arg(m_controller ? m_controller->errorString() : QString())
                               .arg(static_cast<int>(error));
    teardownConnection();
    setState(State::Error, detail);
}

void BleClient::onServiceDiscovered(const QBluetoothUuid &uuid)
{
    if (!m_controller || m_service || !uuidIs16(uuid, kServiceUuid)) return;

    m_service = m_controller->createServiceObject(uuid, this);
    if (!m_service) {
        m_connectTimeout.stop();
        setState(State::Error, QStringLiteral("无法创建 BLE 服务对象"));
        return;
    }

    connect(m_service, &QLowEnergyService::stateChanged,
            this, &BleClient::onServiceStateChanged);
    connect(m_service, &QLowEnergyService::characteristicChanged,
            this, &BleClient::onCharacteristicChanged);
    connect(m_service, &QLowEnergyService::descriptorWritten,
            this, &BleClient::onDescriptorWritten);
    connect(m_service, &QLowEnergyService::errorOccurred,
            this, &BleClient::onServiceError);
    m_connectTimeout.start(12000);
    m_service->discoverDetails();
}

void BleClient::onServiceDiscoveryFinished()
{
    if (!m_controller || m_service)
        return;
    m_connectTimeout.stop();
    teardownConnection();
    setState(State::Error, QStringLiteral("未发现 FFE0 服务，请确认选中的是 Olfaction-ESP32"));
}

void BleClient::onConnectTimeout()
{
    if (m_state != State::Connecting && m_state != State::Discovering)
        return;
    teardownConnection();
    setState(State::Error, QStringLiteral("BLE 连接超时，请重试或检查设备是否被占用"));
}

void BleClient::onServiceStateChanged(QLowEnergyService::ServiceState state)
{
    if (!m_service || state != QLowEnergyService::RemoteServiceDiscovered) return;

    QLowEnergyCharacteristic target;
    for (const auto &characteristic : m_service->characteristics()) {
        if (uuidIs16(characteristic.uuid(), kCharacteristicUuid)) {
            target = characteristic;
            break;
        }
    }

    if (!target.isValid()) {
        setState(State::Error, QStringLiteral("未找到 FFE1 数据特征"));
        return;
    }
    m_dataChar = target;
    if (!(target.properties() & QLowEnergyCharacteristic::Notify)) {
        setState(State::Error, QStringLiteral("FFE1 特征不支持通知"));
        return;
    }

    const auto descriptors = target.descriptors();
    for (const auto &descriptor : descriptors) {
        if (descriptor.isValid() &&
            descriptor.type() == QBluetoothUuid(QBluetoothUuid::DescriptorType::ClientCharacteristicConfiguration)) {
            m_service->writeDescriptor(descriptor, QByteArray::fromHex("0100"));
            setState(State::Discovering, QStringLiteral("正在启用实时数据通知…"));
            return;
        }
    }

    setState(State::Error, QStringLiteral("FFE1 缺少通知配置描述符"));
}

void BleClient::onServiceError(QLowEnergyService::ServiceError error)
{
    m_connectTimeout.stop();
    setState(State::Error,
             QStringLiteral("BLE 服务错误：%1").arg(static_cast<int>(error)));
}

void BleClient::onCharacteristicChanged(const QLowEnergyCharacteristic &characteristic,
                                         const QByteArray &value)
{
    if (!uuidIs16(characteristic.uuid(), kCharacteristicUuid)) return;
    processIncoming(value);
}

void BleClient::onDescriptorWritten(const QLowEnergyDescriptor &descriptor,
                                    const QByteArray &value)
{
    Q_UNUSED(descriptor)
    if (value == QByteArray::fromHex("0100")) {
        m_connectTimeout.stop();
        setState(State::Ready, QStringLiteral("已连接，正在接收参数"));
        emit logMessage(QStringLiteral("BLE 通知已启用，开始接收 ESP32 数据"));
    }
}

void BleClient::processIncoming(const QByteArray &value)
{
    m_rxBuffer.append(value);
    while (true) {
        const int newline = m_rxBuffer.indexOf('\n');
        if (newline < 0) break;
        QByteArray line = m_rxBuffer.left(newline).trimmed();
        m_rxBuffer.remove(0, newline + 1);
        if (!line.isEmpty()) emit lineReceived(line);
    }
    if (m_rxBuffer.size() > 8192) {
        emit logMessage(QStringLiteral("接收缓存异常增长，已清空"));
        m_rxBuffer.clear();
    }
}

void BleClient::teardownConnection()
{
    m_connectTimeout.stop();
    m_rxBuffer.clear();
    m_dataChar = QLowEnergyCharacteristic();
    if (m_service) {
        disconnect(m_service, nullptr, this, nullptr);
        m_service->deleteLater();
        m_service = nullptr;
    }
    if (m_controller) {
        disconnect(m_controller, nullptr, this, nullptr);
        if (m_controller->state() != QLowEnergyController::UnconnectedState)
            m_controller->disconnectFromDevice();
        m_controller->deleteLater();
        m_controller = nullptr;
    }
}