#pragma once

// 数据集平台客户端：只负责与 https://zouyuhang.online/olfaction/api 通信。
// 设计原则：
//   1. 一律异步（QNetworkAccessManager），绝不阻塞 UI 线程；
//   2. 令牌只放在 X-Dataset-Token 请求头，不拼进 URL、不写日志；
//   3. 上传失败（断网 / 非 2xx）时把整条 JSON 落盘到用户目录 offline_queue/，等网络恢复再补传。

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QQueue>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;

class DatasetClient : public QObject
{
    Q_OBJECT

public:
    explicit DatasetClient(QObject *parent = nullptr);

    // baseUrl 形如 https://zouyuhang.online/olfaction/api（末尾斜杠自动去掉）
    void setBaseUrl(const QString &url);
    QString baseUrl() const { return m_baseUrl; }

    void setToken(const QString &token);
    QString token() const { return m_token; }
    bool hasToken() const { return !m_token.isEmpty(); }

    // GET /ping —— 连通性 + 令牌自检
    void ping();
    // GET /batches —— 同步服务器批次
    void fetchBatches();
    // POST /batches —— 新建批次
    void createBatch(const QJsonObject &batch);
    // POST /samples/upload —— 上传一条样本（帧数组）
    void uploadSample(const QJsonObject &payload);
    // POST /samples/:id/photos —— 上传单张测试实拍照片（大图自动缩放压缩）
    void uploadSamplePhoto(int sampleId, const QString &filePath, const QString &caption = QString());
    // POST /samples/:id/csv —— 上传原始 CSV 录制文件
    void uploadSampleCsv(int sampleId, const QString &filePath, int rows = -1);

    // ---- 离线缓存 ----
    QString queueDir() const;
    int pendingCount() const;
    bool enqueue(const QJsonObject &payload, QString *savedPath = nullptr);
    void flushQueue();
    bool flushing() const { return m_flushing; }

signals:
    void pingFinished(bool ok, const QString &message, const QJsonObject &payload);
    void batchesFinished(bool ok, const QJsonArray &items, const QString &error);
    void batchCreated(bool ok, const QJsonObject &item, const QString &error);
    // 用户主动上传的结果（补传过程不打扰界面）
    void uploadFinished(bool ok, const QJsonObject &result, const QString &error);
    void photoUploaded(bool ok, int sampleId, const QString &filePath, const QString &error);
    void csvUploaded(bool ok, int sampleId, const QString &filePath, const QString &error);
    void queueFlushFinished(int sent, int failed, const QString &lastError);
    void queueChanged(int pending);

private:
    QNetworkReply *send(const QString &method, const QString &path,
                        const QJsonObject *body = nullptr);
    QString endpoint(const QString &path) const;
    void emitQueueChanged();

    void onPingReply(QNetworkReply *reply);
    void onBatchesReply(QNetworkReply *reply);
    void onCreateBatchReply(QNetworkReply *reply);
    void onUploadReply(QNetworkReply *reply);

    void sendNextQueued();

    QNetworkAccessManager *m_net = nullptr;
    QString m_baseUrl;
    QString m_token;

    QQueue<QString> m_flushQueue;   // 待补传的文件（绝对路径，先进先出）
    bool m_flushing = false;
    int m_flushSent = 0;
    int m_flushFailed = 0;
    int m_seq = 0;                  // 队列文件名自增序号
    QString m_flushLastError;
};
