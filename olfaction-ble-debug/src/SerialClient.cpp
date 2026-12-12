#include "SerialClient.h"

#include <QSerialPort>

SerialClient::SerialClient(QObject *parent)
    : QObject(parent)
    , m_port(new QSerialPort(this))
{
    connect(m_port, &QSerialPort::readyRead, this, &SerialClient::onReadyRead);
    connect(m_port, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError error) {
        onErrorOccurred(static_cast<int>(error));
    });
}

SerialClient::~SerialClient()
{
    m_manualClose = true;
    if (m_port->isOpen())
        m_port->close();
}

bool SerialClient::isOpen() const
{
    return m_port && m_port->isOpen();
}

QString SerialClient::portName() const
{
    return m_port ? m_port->portName() : QString();
}

qint32 SerialClient::baudRate() const
{
    return m_port ? m_port->baudRate() : 0;
}

void SerialClient::openPort(const QString &portName, qint32 baudRate)
{
    if (portName.trimmed().isEmpty()) {
        setState(State::Error, QStringLiteral("请先选择一个串口"));
        return;
    }

    if (m_port->isOpen())
        m_port->close();

    m_manualClose = false;
    m_rxBuffer.clear();
    m_port->setPortName(portName);
    m_port->setBaudRate(baudRate);
    m_port->setDataBits(QSerialPort::Data8);
    m_port->setParity(QSerialPort::NoParity);
    m_port->setStopBits(QSerialPort::OneStop);
    m_port->setFlowControl(QSerialPort::NoFlowControl);

    setState(State::Connecting, QStringLiteral("正在打开 %1…").arg(portName));
    if (!m_port->open(QIODevice::ReadWrite)) {
        setState(State::Error, QStringLiteral("串口打开失败：%1").arg(m_port->errorString()));
        return;
    }

    setState(State::Connected,
             QStringLiteral("串口已连接：%1 · %2 8N1").arg(portName).arg(baudRate));
    emit logMessage(QStringLiteral("串口 %1 已打开，波特率 %2").arg(portName).arg(baudRate));
}


bool SerialClient::sendCommand(const QByteArray &payload)
{
    if (!m_port || !m_port->isOpen()) {
        emit logMessage(QStringLiteral("串口未打开，命令没有发出去"));
        return false;
    }
    QByteArray data = payload;
    if (!data.endsWith('\n'))
        data.append('\n');
    const qint64 written = m_port->write(data);
    if (written != data.size()) {
        emit logMessage(QStringLiteral("串口写入不完整：%1/%2 字节").arg(written).arg(data.size()));
        return false;
    }
    if (!m_port->waitForBytesWritten(500)) {
        emit logMessage(QStringLiteral("串口写入超时（%1 字节未发出）").arg(m_port->bytesToWrite()));
        return false;
    }
    emit logMessage(QStringLiteral("串口下发：%1").arg(QString::fromUtf8(payload).trimmed()));
    return true;
}
void SerialClient::closePort()
{
    if (!m_port->isOpen())
        return;

    m_manualClose = true;
    m_port->close();
    m_rxBuffer.clear();
    setState(State::Disconnected, QStringLiteral("串口已断开"));
}

void SerialClient::onReadyRead()
{
    m_rxBuffer.append(m_port->readAll());
    if (m_rxBuffer.size() > 1024 * 1024) {
        m_rxBuffer.clear();
        emit logMessage(QStringLiteral("串口接收缓存超过 1 MB，已清空"));
        return;
    }

    int newline = -1;
    while ((newline = m_rxBuffer.indexOf('\n')) >= 0) {
        QByteArray line = m_rxBuffer.left(newline);
        m_rxBuffer.remove(0, newline + 1);
        while (line.endsWith('\r') || line.endsWith('\0'))
            line.chop(1);
        if (!line.isEmpty())
            emit lineReceived(line);
    }
}

void SerialClient::onErrorOccurred(int error)
{
    const auto serialError = static_cast<QSerialPort::SerialPortError>(error);
    if (serialError == QSerialPort::NoError)
        return;
    if (!m_port->isOpen())
        return;


    if (serialError == QSerialPort::ResourceError ||
        serialError == QSerialPort::DeviceNotFoundError ||
        serialError == QSerialPort::PermissionError ||
        serialError == QSerialPort::NotOpenError) {
        if (m_port->isOpen())
            m_port->close();
        if (!m_manualClose) {
            setState(State::Error,
                     QStringLiteral("串口异常：%1").arg(m_port->errorString()));
        }
    }
}

void SerialClient::setState(State state, const QString &text)
{
    m_state = state;
    emit stateChanged(state, text);
}

