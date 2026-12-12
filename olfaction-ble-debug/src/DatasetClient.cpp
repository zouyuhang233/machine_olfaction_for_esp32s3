#include "DatasetClient.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

namespace {

constexpr int kTimeoutMs = 20000;

struct ReplyData
{
    bool ok = false;
    int status = 0;
    QJsonObject object;
    QString error;
};

ReplyData parseReply(QNetworkReply *reply)
{
    ReplyData data;
    const QByteArray body = reply->readAll();
    data.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(body, &parseError);
    if (doc.isObject())
        data.object = doc.object();

    const bool httpOk = reply->error() == QNetworkReply::NoError && data.status >= 200 && data.status < 300;
    // 服务端约定：2xx 且 ok != false 视为成功
    const bool bodyOk = !data.object.contains(QStringLiteral("ok"))
        || data.object.value(QStringLiteral("ok")).toBool();
    data.ok = httpOk && bodyOk;

    if (!data.ok) {
        if (data.object.value(QStringLiteral("error")).isString())
            data.error = data.object.value(QStringLiteral("error")).toString();
        else if (reply->error() != QNetworkReply::NoError)
            data.error = reply->errorString();
        else if (data.status > 0)
            data.error = QStringLiteral("HTTP %1").arg(data.status);
        else
            data.error = QStringLiteral("网络不可用");
    }
    return data;
}

} // namespace

DatasetClient::DatasetClient(QObject *parent)
    : QObject(parent)
    , m_net(new QNetworkAccessManager(this))
{
    m_baseUrl = QStringLiteral("https://zouyuhang.online/olfaction/api");
}

void DatasetClient::setBaseUrl(const QString &url)
{
    QString trimmed = url.trimmed();
    while (trimmed.endsWith(QLatin1Char('/')))
        trimmed.chop(1);
    m_baseUrl = trimmed;
}

void DatasetClient::setToken(const QString &token)
{
    m_token = token.trimmed();
}

QString DatasetClient::endpoint(const QString &path) const
{
    const QString base = m_baseUrl;
    if (base.isEmpty())
        return path;
    return base + path;
}

QNetworkReply *DatasetClient::send(const QString &method, const QString &path, const QJsonObject *body)
{
    QNetworkRequest request{QUrl(endpoint(path))};
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json; charset=utf-8"));
    request.setRawHeader("Accept", "application/json");
    if (!m_token.isEmpty())
        request.setRawHeader("X-Dataset-Token", m_token.toUtf8());
    request.setTransferTimeout(kTimeoutMs);

    const QByteArray payload = body ? QJsonDocument(*body).toJson(QJsonDocument::Compact) : QByteArray();
    if (method == QStringLiteral("POST"))
        return m_net->post(request, payload);
    if (method == QStringLiteral("PATCH"))
        return m_net->sendCustomRequest(request, "PATCH", payload);
    return m_net->get(request);
}

void DatasetClient::emitQueueChanged()
{
    emit queueChanged(pendingCount());
}

void DatasetClient::ping()
{
    if (m_baseUrl.isEmpty()) {
        emit pingFinished(false, QStringLiteral("请先填写网站 API 地址"), QJsonObject());
        return;
    }
    QNetworkReply *reply = send(QStringLiteral("GET"), QStringLiteral("/ping"));
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        onPingReply(reply);
    });
}

void DatasetClient::onPingReply(QNetworkReply *reply)
{
    const ReplyData data = parseReply(reply);
    reply->deleteLater();

    if (!data.ok) {
        emit pingFinished(false, data.error, QJsonObject());
        return;
    }

    const bool dbReady = data.object.value(QStringLiteral("dbReady")).toBool();
    const bool authRequired = data.object.value(QStringLiteral("authRequired")).toBool();
    const bool authOk = data.object.value(QStringLiteral("authOk")).toBool();
    const int batches = data.object.value(QStringLiteral("totalBatches")).toInt();
    const int samples = data.object.value(QStringLiteral("totalSamples")).toInt();

    QString message = QStringLiteral("已连接 · %1 批次 / %2 样本").arg(batches).arg(samples);
    if (!dbReady)
        message = QStringLiteral("服务在线，数据库未就绪");
    else if (authRequired && !authOk)
        message += QStringLiteral("（令牌未验证）");

    emit pingFinished(true, message, data.object);
}

void DatasetClient::fetchBatches()
{
    QNetworkReply *reply = send(QStringLiteral("GET"), QStringLiteral("/batches"));
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        onBatchesReply(reply);
    });
}

void DatasetClient::onBatchesReply(QNetworkReply *reply)
{
    const ReplyData data = parseReply(reply);
    reply->deleteLater();
    if (!data.ok) {
        emit batchesFinished(false, QJsonArray(), data.error);
        return;
    }
    emit batchesFinished(true, data.object.value(QStringLiteral("items")).toArray(), QString());
}

void DatasetClient::createBatch(const QJsonObject &batch)
{
    QNetworkReply *reply = send(QStringLiteral("POST"), QStringLiteral("/batches"), &batch);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        onCreateBatchReply(reply);
    });
}

void DatasetClient::onCreateBatchReply(QNetworkReply *reply)
{
    const ReplyData data = parseReply(reply);
    reply->deleteLater();
    if (!data.ok) {
        emit batchCreated(false, QJsonObject(), data.error);
        return;
    }
    emit batchCreated(true, data.object.value(QStringLiteral("item")).toObject(), QString());
}

void DatasetClient::uploadSample(const QJsonObject &payload)
{
    qDebug() << "[ds] POST" << endpoint(QStringLiteral("/samples/upload"))
             << "frames=" << payload.value(QStringLiteral("frames")).toArray().size();
    if (m_baseUrl.isEmpty()) {
        emit uploadFinished(false, QJsonObject(), QStringLiteral("请先填写网站 API 地址"));
        return;
    }
    if (!hasToken()) {
        emit uploadFinished(false, QJsonObject(), QStringLiteral("未填写上传密钥（X-Dataset-Token）"));
        return;
    }
    QNetworkReply *reply = send(QStringLiteral("POST"), QStringLiteral("/samples/upload"), &payload);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        onUploadReply(reply);
    });
}

void DatasetClient::onUploadReply(QNetworkReply *reply)
{
    const ReplyData data = parseReply(reply);
    qDebug() << "[ds] reply ok=" << data.ok << "status=" << data.status << "err=" << data.error;
    reply->deleteLater();
    emit uploadFinished(data.ok, data.object, data.error);
}

// ---------------------------------------------------------------- 离线缓存

QString DatasetClient::queueDir() const
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return base + QStringLiteral("/offline_queue");
}

int DatasetClient::pendingCount() const
{
    QDir dir(queueDir());
    if (!dir.exists())
        return 0;
    return dir.entryList(QStringList{QStringLiteral("*.json")}, QDir::Files).size();
}

bool DatasetClient::enqueue(const QJsonObject &payload, QString *savedPath)
{
    QDir dir(queueDir());
    if (!dir.exists() && !QDir().mkpath(dir.absolutePath()))
        return false;

    const QString name = QStringLiteral("queue_%1_%2.json")
                             .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz")))
                             .arg(++m_seq, 3, 10, QLatin1Char('0'));
    const QString path = dir.filePath(name);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const QByteArray raw = QJsonDocument(payload).toJson(QJsonDocument::Compact);
    if (file.write(raw) != raw.size()) {
        file.cancelWriting();
        return false;
    }
    if (!file.commit())
        return false;

    if (savedPath)
        *savedPath = path;
    emitQueueChanged();
    return true;
}

void DatasetClient::flushQueue()
{
    if (m_flushing)
        return;
    if (!hasToken()) {
        emit queueFlushFinished(0, pendingCount(), QStringLiteral("未填写上传密钥（X-Dataset-Token）"));
        return;
    }

    QDir dir(queueDir());
    const QStringList files = dir.exists()
        ? dir.entryList(QStringList{QStringLiteral("*.json")}, QDir::Files, QDir::Name)
        : QStringList();
    if (files.isEmpty()) {
        emit queueFlushFinished(0, 0, QString());
        emitQueueChanged();
        return;
    }

    m_flushing = true;
    m_flushSent = 0;
    m_flushFailed = 0;
    m_flushLastError.clear();
    m_flushQueue.clear();
    for (const QString &file : files)
        m_flushQueue.enqueue(dir.filePath(file));
    sendNextQueued();
}

void DatasetClient::sendNextQueued()
{
    if (m_flushQueue.isEmpty()) {
        m_flushing = false;
        emit queueFlushFinished(m_flushSent, m_flushFailed, m_flushLastError);
        emitQueueChanged();
        return;
    }

    const QString path = m_flushQueue.dequeue();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        ++m_flushFailed;
        m_flushLastError = QStringLiteral("无法读取缓存文件");
        sendNextQueued();
        return;
    }
    const QByteArray raw = file.readAll();
    file.close();

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
    if (!doc.isObject()) {
        // 坏文件改名保留，避免无限重试
        QFile::rename(path, path + QStringLiteral(".bad"));
        ++m_flushFailed;
        m_flushLastError = QStringLiteral("缓存文件已损坏");
        sendNextQueued();
        return;
    }

    const QJsonObject payload = doc.object();
    QNetworkReply *reply = send(QStringLiteral("POST"), QStringLiteral("/samples/upload"), &payload);
    connect(reply, &QNetworkReply::finished, this, [this, reply, path]() {
        const ReplyData data = parseReply(reply);
        reply->deleteLater();
        if (data.ok) {
            QFile::remove(path);
            ++m_flushSent;
        } else {
            ++m_flushFailed;
            m_flushLastError = data.error;
            const bool transportDown = data.status == 0;
            const bool serverDown = data.status >= 500;
            const bool authProblem = data.status == 401 || data.status == 403;
            if (transportDown || serverDown || authProblem) {
                // 断网 / 服务端故障 / Token 失效：后面的请求也没有意义，
                // 保留整条队列与当前文件，等下次条件恢复再补传。
                m_flushQueue.clear();
            } else {
                // 单条脏样本（400/404/409/422 等）：移出重试队列但保留 .bad 文件，
                // 否则坏文件会一直堵在队首，后面的合法样本永远传不出去。
                const QString badPath = path + QStringLiteral(".bad");
                QFile::remove(badPath);
                QFile::rename(path, badPath);
            }
        }
        sendNextQueued();
    });
}
