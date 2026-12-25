#pragma once

// 数据集采集页（左侧导航第 3 个页签）：
//   1. 网站连接：API 地址 / 上传密钥 / 测试连接 / 打开官网，配置存 QSettings；
//   2. 批次与标注：批次下拉（真实环境温湿度展示 + 同步更新顶栏计数）+ 新建批次弹窗 + 标签；
//   3. 阶段录制：支持 单阶段 / 三阶段 / 多阶段（2~8 段自由编排）与手动/定时模式；
//      - 断线自动暂停并完整保留已采帧，重连后自动恢复继续录制；
//      - 随时支持手动暂停 / 继续、存入本地离线队列待补传；
//      - 支持附加实测现场照片，样本入库成功后自动随样本上传至服务器；
//      - 进度条与录制按钮仅在录制 / 暂停 / 上传期间展示，结束后自动收起。

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

class DatasetClient;
class QComboBox;
class QDoubleSpinBox;
class QDragEnterEvent;
class QDropEvent;
class QFile;
class QFrame;
class QGraphicsOpacityEffect;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPropertyAnimation;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTimer;
class QVBoxLayout;
class SlidingTabBar;

class DatasetPage : public QWidget
{
    Q_OBJECT

public:
    explicit DatasetPage(QWidget *parent = nullptr);

    void applyTheme(bool dark);

    // 设备链路（BLE / 串口）是否已连接；断开时若在录制则自动暂停等待重连
    void setLinkState(bool connected, const QString &text);
    // MainWindow 收到 type=sensor 的 JSON 后转进来
    void appendSensorFrame(const QJsonObject &sensor);
    // 设备标识：写入上传报文的 device_id / fw_version
    void setDeviceIdentity(const QString &deviceId, const QString &fwVersion);
    // 设备上报当前加热调制策略（hello / heater / sensor）
    void setHeaterProfileFromDevice(const QString &profile);

    bool recording() const { return m_state == RunState::Recording; }

    // ---- 验收 / 自动化钩子（与 main.cpp 的 --dataset-run / --dataset-flush 配套）----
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
    QString csvDirPath() const;
    QString lastCsvPath() const { return m_lastCsvPath; }
    int queuePending() const;

signals:
    void logMessage(const QString &text);
    void datasetChanged();
    void heaterProfileRequested(const QString &profile);
    void stageMarkerAdded(const QString &stageName, const QString &phase);

protected:
    void showEvent(QShowEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    enum class RunState { Idle, Recording, Paused, Uploading };
    enum class RecordMode { Single = 0, Three = 1, Multi = 2 };

    struct StageDef {
        QString name;       // 显示名（如 基线 / 暴露 1 / 连续采集）
        QString phase;      // 服务端标准枚举：baseline | exposure | recovery
        int seconds = 30;
    };

    struct StageRunRecord {
        QString name;
        QString phase;
        int plannedSec = 0;
        qint64 startMs = 0;
        qint64 endMs = 0;
        int frames = 0;
    };

    struct MultiStageRowWidgets {
        QWidget *rowWidget = nullptr;
        QLabel *indexLabel = nullptr;
        QLineEdit *nameEdit = nullptr;
        QComboBox *phaseCombo = nullptr;
        QSpinBox *secSpin = nullptr;
        QPushButton *removeBtn = nullptr;
    };

    void buildUi();
    QFrame *makeCard(const QString &title, const QString &hint, QVBoxLayout **body,
                     QWidget *headerRight = nullptr);
    void loadSettings();
    void saveSettings();

    // 连接
    void setConnectionExpanded(bool expanded, bool animate = true);
    void testConnection();
    void onPing(bool ok, const QString &message, const QJsonObject &payload);
    void setStatusPill(const QString &text, const QString &kind);
    void openWebsite();

    // 批次与智能标注
    void refreshBatches();
    void onBatches(bool ok, const QJsonArray &items, const QString &error);
    void openNewBatchDialog();
    void onCreateBatch(bool ok, const QJsonObject &item, const QString &error);
    void openJsonInjectDialog(const QString &initialText = QString());
    bool applyTestConfigJson(const QJsonObject &obj, QString *summaryOut = nullptr,
                             QString *warnOut = nullptr);
    QJsonObject exportCurrentConfigJson() const;
    QString currentBatchName() const;
    int currentBatchId() const;
    void onFreshnessChanged(int index);
    void setStorageUnitDays(bool useDays, bool convertValue = true, bool animate = true);
    void setStorageHours(double hours, bool save = true);
    double storageHoursValue() const;

    // 录制模式与多阶段编排
    void setRecordMode(RecordMode mode, bool save = true, bool animate = true);
    void setProgressPanelVisible(bool visible, bool animate = true);
    void rebuildMultiStageRows();
    void addMultiStage(const StageDef &def, bool save = true);
    void removeMultiStage(int index);
    void applyMultiPresetCycle();
    void applyMultiPresetWarmup();
    QVector<StageDef> buildActiveStagePlan() const;
    QString recordModeCode() const;

    // 实测照片
    void pickPhotos();
    void clearPhotos();
    void rebuildPhotoStrip();
    void uploadPendingPhotosForSample(int sampleId, const QStringList &paths);

    // 录制状态机（支持断线暂停、重连自动续测与存入本地离线队列）
    qint64 effectiveElapsedMs() const;
    void startRecording();
    void pauseRecording(bool byDisconnect);
    void resumeRecording();
    void saveCurrentToLocalQueue();
    void advancePhase();
    void finishRecording(bool upload);
    void cancelRecording();
    void onTick();
    void updatePhaseUi();
    void updateLiveValues();
    double overallProgress() const;
    QJsonObject buildPayload(bool includePendingPhotos = false) const;
    void openCsvRecord();
    void appendCsvRow(const QJsonObject &frame, const QString &stageName);
    void closeCsvRecord(const QString &suffix = QString());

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

    // 连接区（支持平滑展开/收起动画）
    QWidget *m_connDetails = nullptr;
    QPropertyAnimation *m_connAnim = nullptr;
    QPushButton *m_connToggleBtn = nullptr;
    bool m_connExpanded = true;
    QLineEdit *m_urlEdit = nullptr;
    QLineEdit *m_tokenEdit = nullptr;
    QPushButton *m_pingButton = nullptr;
    QPushButton *m_openSiteButton = nullptr;
    QLabel *m_statusPill = nullptr;
    QString m_statusPillKind = QStringLiteral("muted");
    QLabel *m_connHint = nullptr;
    bool m_serverOnline = false;

    // 批次与标注（清爽下拉框 + 智能联动 + 滑动 天/时 切换）
    QPushButton *m_jsonInjectButton = nullptr;
    QComboBox *m_batchCombo = nullptr;
    QPushButton *m_newBatchButton = nullptr;
    QPushButton *m_refreshBatchesButton = nullptr;
    QComboBox *m_freshnessCombo = nullptr;
    QComboBox *m_edibilityCombo = nullptr;
    QDoubleSpinBox *m_storageSpin = nullptr;
    SlidingTabBar *m_unitTabs = nullptr;
    bool m_storageInDays = true;
    QComboBox *m_scoreCombo = nullptr;
    QLineEdit *m_noteEdit = nullptr;
    QLabel *m_batchHint = nullptr;
    QJsonArray m_batchesCache;

    // 阶段录制（带丝滑滑动指示条的 SlidingTabBar + 切页淡入动画）
    SlidingTabBar *m_modeTabs = nullptr;
    QStackedWidget *m_modeStack = nullptr;
    QGraphicsOpacityEffect *m_modeOpacity = nullptr;
    QPropertyAnimation *m_modeFadeAnim = nullptr;

    QComboBox *m_singlePhaseCombo = nullptr;
    QSpinBox *m_singleSecSpin = nullptr;

    QSpinBox *m_baselineSpin = nullptr;
    QSpinBox *m_exposureSpin = nullptr;
    QSpinBox *m_recoverySpin = nullptr;

    QVBoxLayout *m_multiRowsLayout = nullptr;
    QPushButton *m_addStageBtn = nullptr;
    QPushButton *m_presetCycleBtn = nullptr;
    QPushButton *m_presetWarmupBtn = nullptr;
    QVector<StageDef> m_multiStages;
    QVector<MultiStageRowWidgets> m_multiRowWidgets;

    SlidingTabBar *m_manualTabs = nullptr;
    QPushButton *m_startButton = nullptr;
    QPushButton *m_pauseButton = nullptr;
    QPushButton *m_resumeButton = nullptr;
    QPushButton *m_advanceButton = nullptr;
    QPushButton *m_finishButton = nullptr;
    QPushButton *m_saveLocalButton = nullptr;
    QPushButton *m_cancelButton = nullptr;

    QWidget *m_progressPanel = nullptr;
    QPropertyAnimation *m_progressAnim = nullptr;
    QLabel *m_phaseLabel = nullptr;
    QLabel *m_stageRouteLabel = nullptr;
    QLabel *m_frameCountLabel = nullptr;
    QLabel *m_elapsedLabel = nullptr;
    QProgressBar *m_progress = nullptr;

    // 实测照片附加区
    QPushButton *m_addPhotoBtn = nullptr;
    QPushButton *m_clearPhotoBtn = nullptr;
    QLabel *m_photoCountLabel = nullptr;
    QWidget *m_photoStripHost = nullptr;
    QHBoxLayout *m_photoStripLayout = nullptr;
    QStringList m_photoPaths;
    int m_photoUploadOkCount = 0;
    int m_photoUploadFailCount = 0;
    int m_photoUploadRemaining = 0;

    QLabel *m_liveLine = nullptr;
    QWidget *m_tmLiveHost = nullptr;
    QLabel *m_tmLiveLine = nullptr;
    QComboBox *m_heaterCombo = nullptr;
    QLabel *m_heaterHint = nullptr;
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
    QPushButton *m_openCsvButton = nullptr;

    QFile *m_csvFile = nullptr;
    QString m_csvActivePath;
    QString m_lastCsvPath;
    bool m_csvHeaderWritten = false;
    int m_csvRowsSinceFlush = 0;
    QVector<int> m_csvStepTemps;

    QString m_deviceId = QStringLiteral("Olfaction-ESP32");
    QString m_fwVersion;
    QString m_deviceHeaterProfile;
    QString m_recordedHeaterProfile;
    bool m_linkConnected = false;
    QString m_linkText = QStringLiteral("未连接");
    bool m_dark = false;
    bool m_pinged = false;

    RunState m_state = RunState::Idle;
    RecordMode m_recordMode = RecordMode::Three;
    bool m_manual = false;
    bool m_pausedByDisconnect = false;
    qint64 m_pausedAtMs = 0;
    qint64 m_totalPausedMs = 0;
    QVector<StageDef> m_runStages;
    QVector<StageRunRecord> m_stageRecords;
    int m_activeStageIdx = 0;
    QJsonArray m_frames;
    qint64 m_startedAtMs = 0;
    qint64 m_phaseStartMs = 0;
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
