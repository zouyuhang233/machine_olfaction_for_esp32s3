#pragma once

// 数据集采集页（左侧导航第 4 个页签）：
//   1. 网站连接：API 地址 / 上传密钥 / 测试连接 / 打开官网，配置存 QSettings；
//   2. 批次与标注：批次下拉（与服务器同步）+ 新建批次弹窗 + 新鲜度/可食用性/存放时长/感官评分；
//   3. 三阶段录制：基线 / 暴露 / 恢复 各自秒数，或手动切阶段；录制期内逐帧收集真实 sensor 数据；
//   4. 录制结束自动上传 POST /samples/upload；失败落盘 offline_queue/ 并支持一键补传。
//
// 本页不直接连设备：MainWindow 收到 sensor JSON 后调用 appendSensorFrame() 喂进来，
// 保证与「调试日志 / 实时监测」用的是同一份真实数据，不额外起第二条链路。

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QWidget>

class DatasetClient;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFrame;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTimer;
class QVBoxLayout;

class DatasetPage : public QWidget
{
    Q_OBJECT

public:
    explicit DatasetPage(QWidget *parent = nullptr);

    void applyTheme(bool dark);

    // 设备链路（BLE / 串口）是否已连接；断开时禁止开始录制
    void setLinkState(bool connected, const QString &text);
    // MainWindow 收到 type=sensor 的 JSON 后转进来
    void appendSensorFrame(const QJsonObject &sensor);
    // 设备标识：写入上传报文的 device_id / fw_version
    void setDeviceIdentity(const QString &deviceId, const QString &fwVersion);

    bool recording() const { return m_phase != Phase::Idle && m_phase != Phase::Uploading; }

    // ---- 验收 / 自动化钩子（与 main.cpp 的 --dataset-run / --dataset-flush 配套，不影响正常交互）----
    void configureForScriptedRun(const QString &token, int batchId, const QString &apiUrl,
                                 int baselineSec, int exposureSec, int recoverySec);
    bool startScriptedRecording();
    void flushQueueNow();
    bool linkConnected() const { return m_linkConnected; }
    bool batchReady() const { return currentBatchId() > 0; }
    bool scriptedRunDone() const { return m_scriptedDone; }
    bool lastUploadOk() const { return m_lastUploadOk; }
    QString lastUploadError() const { return m_lastUploadError; }
    QJsonObject lastUploadResult() const { return m_lastUploadResult; }
    QString queueDirPath() const;
    int queuePending() const;

signals:
    void logMessage(const QString &text);
    void datasetChanged();

protected:
    void showEvent(QShowEvent *event) override;

private:
    enum class Phase { Idle, Baseline, Exposure, Recovery, Uploading };

    void buildUi();
    QFrame *makeCard(const QString &title, const QString &hint, QVBoxLayout **body);
    void loadSettings();
    void saveSettings();

    // 连接
    void testConnection();
    void onPing(bool ok, const QString &message, const QJsonObject &payload);
    void setStatusPill(const QString &text, const QString &kind);
    void openWebsite();

    // 批次
    void refreshBatches();
    void onBatches(bool ok, const QJsonArray &items, const QString &error);
    void openNewBatchDialog();
    void onCreateBatch(bool ok, const QJsonObject &item, const QString &error);
    QString currentBatchName() const;
    int currentBatchId() const;

    // 录制
    void startRecording();
    void advancePhase();
    void finishRecording(bool upload);
    void cancelRecording();
    void onTick();
    void updatePhaseUi();
    void updateLiveValues();
    int phaseSeconds(Phase phase) const;
    QString phaseName(Phase phase) const;
    QString phaseLabel(Phase phase) const;
    bool phaseEnabled(Phase phase) const;
    double overallProgress() const;
    QJsonObject buildPayload() const;

    // 上传
    void onUploadFinished(bool ok, const QJsonObject &result, const QString &error);
    void showResult(const QJsonObject &result);
    void clearResult();
    void setResultState(const QString &text, const QString &kind);
    void updateQueueLabel();
    void updateActionState();

    DatasetClient *m_client = nullptr;
    QTimer *m_timer = nullptr;
    QElapsedTimer m_clock;

    // 连接区
    QLineEdit *m_urlEdit = nullptr;
    QLineEdit *m_tokenEdit = nullptr;
    QPushButton *m_pingButton = nullptr;
    QPushButton *m_openSiteButton = nullptr;
    QLabel *m_statusPill = nullptr;
    QString m_statusPillKind = QStringLiteral("muted");
    QLabel *m_connHint = nullptr;

    // 批次与标注
    QComboBox *m_batchCombo = nullptr;
    QPushButton *m_newBatchButton = nullptr;
    QPushButton *m_refreshBatchesButton = nullptr;
    QComboBox *m_freshnessCombo = nullptr;
    QComboBox *m_edibilityCombo = nullptr;
    QDoubleSpinBox *m_storageSpin = nullptr;
    QSpinBox *m_scoreSpin = nullptr;
    QLineEdit *m_noteEdit = nullptr;
    QLabel *m_batchHint = nullptr;

    // 录制
    QSpinBox *m_baselineSpin = nullptr;
    QSpinBox *m_exposureSpin = nullptr;
    QSpinBox *m_recoverySpin = nullptr;
    QCheckBox *m_manualCheck = nullptr;
    QPushButton *m_startButton = nullptr;
    QPushButton *m_advanceButton = nullptr;
    QPushButton *m_finishButton = nullptr;
    QPushButton *m_cancelButton = nullptr;
    QLabel *m_phaseLabel = nullptr;
    QLabel *m_frameCountLabel = nullptr;
    QLabel *m_elapsedLabel = nullptr;
    QProgressBar *m_progress = nullptr;
    QLabel *m_liveLine = nullptr;
    QLabel *m_heatWarn = nullptr;
    QLabel *m_linkHint = nullptr;

    // 上传 / 队列
    QLabel *m_resultState = nullptr;
    QLabel *m_resultCode = nullptr;
    QLabel *m_resultBatch = nullptr;
    QLabel *m_resultFeatures = nullptr;
    QLabel *m_queueLabel = nullptr;
    QPushButton *m_flushButton = nullptr;
    QPushButton *m_openQueueButton = nullptr;

    QString m_deviceId = QStringLiteral("Olfaction-ESP32");
    QString m_fwVersion;
    bool m_linkConnected = false;
    QString m_linkText = QStringLiteral("未连接");
    bool m_dark = false;
    bool m_pinged = false;

    Phase m_phase = Phase::Idle;
    bool m_manual = false;
    QJsonArray m_frames;
    qint64 m_startedAtMs = 0;
    qint64 m_phaseStartMs = 0;   // 当前阶段开始的相对毫秒（用于显示阶段内秒数）
    QJsonObject m_lastPayload;
    QJsonObject m_lastPing;
    QJsonObject m_lastSensor;
    QJsonObject m_lastUploadResult;
    bool m_lastUploadOk = false;
    QString m_lastUploadError;
    bool m_scriptedDone = false;
    bool m_scriptedMode = false;
    int m_scriptedBatchId = 0;
};
