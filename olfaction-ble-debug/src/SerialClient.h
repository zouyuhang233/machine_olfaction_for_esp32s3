#pragma once

#include <QByteArray>
#include <QObject>

class QSerialPort;

class SerialClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(State state READ state NOTIFY stateChanged)

public:
    enum class State { Disconnected, Connecting, Connected, Error };
    Q_ENUM(State)

    explicit SerialClient(QObject *parent = nullptr);
    ~SerialClient() override;

    State state() const { return m_state; }
    bool isOpen() const;
    QString portName() const;
    qint32 baudRate() const;

    void openPort(const QString &portName, qint32 baudRate);
    void closePort();

signals:
    void stateChanged(SerialClient::State state, const QString &text);
    void lineReceived(const QByteArray &line);
    void logMessage(const QString &message);

private slots:
    void onReadyRead();
    void onErrorOccurred(int error);

private:
    void setState(State state, const QString &text);

    QSerialPort *m_port = nullptr;
    QByteArray m_rxBuffer;
    State m_state = State::Disconnected;
    bool m_manualClose = false;
};
