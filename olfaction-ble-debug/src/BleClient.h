#pragma once

#include <QByteArray>
#include <QBluetoothDeviceDiscoveryAgent>
#include <QBluetoothDeviceInfo>
#include <QLowEnergyCharacteristic>
#include <QLowEnergyController>
#include <QLowEnergyDescriptor>
#include <QLowEnergyService>
#include <QList>
#include <QObject>
#include <QTimer>

class BleClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(State state READ state NOTIFY stateChanged)

public:
    enum class State { Idle, Scanning, Connecting, Discovering, Ready, Error };
    Q_ENUM(State)

    explicit BleClient(QObject *parent = nullptr);
    ~BleClient() override;

    State state() const { return m_state; }
    const QList<QBluetoothDeviceInfo> &devices() const { return m_devices; }
    QString stateText() const;
    bool isReady() const { return m_state == State::Ready; }

    void startScan();
    void stopScan();
    void connectToDevice(int index);
    void disconnectDevice();

    // 往 FFE1 写一行命令（WiFi 配置等），成功返回 true
    bool sendCommand(const QByteArray &payload);

signals:
    void stateChanged(BleClient::State state, const QString &text);
    void deviceDiscovered(const QString &name, const QString &address, int rssi);
    void devicesCleared();
    void scanFinished();
    void lineReceived(const QByteArray &line);
    void logMessage(const QString &message);

private slots:
    void onDeviceDiscovered(const QBluetoothDeviceInfo &info);
    void onScanFinished();
    void onScanError(QBluetoothDeviceDiscoveryAgent::Error error);
    void onScanTimeout();
    void onControllerStateChanged(QLowEnergyController::ControllerState state);
    void onControllerError(QLowEnergyController::Error error);
    void onServiceDiscovered(const QBluetoothUuid &uuid);
    void onServiceDiscoveryFinished();
    void onServiceStateChanged(QLowEnergyService::ServiceState state);
    void onServiceError(QLowEnergyService::ServiceError error);
    void onCharacteristicChanged(const QLowEnergyCharacteristic &characteristic,
                                 const QByteArray &value);
    void onDescriptorWritten(const QLowEnergyDescriptor &descriptor,
                             const QByteArray &value);
    void onConnectTimeout();

private:
    void setState(State state, const QString &text);
    void teardownConnection();
    void processIncoming(const QByteArray &value);

    QBluetoothDeviceDiscoveryAgent *m_discovery = nullptr;
    QLowEnergyController *m_controller = nullptr;
    QLowEnergyService *m_service = nullptr;
    QLowEnergyCharacteristic m_dataChar;
    QList<QBluetoothDeviceInfo> m_devices;
    QByteArray m_rxBuffer;
    QTimer m_scanFallback;
    QTimer m_connectTimeout;
    State m_state = State::Idle;
    QString m_stateText = QStringLiteral("等待连接");
    bool m_manualDisconnect = false;
};