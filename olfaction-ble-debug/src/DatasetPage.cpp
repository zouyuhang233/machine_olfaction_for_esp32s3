#include "DatasetPage.h"

#include "DatasetClient.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QtMath>

namespace {

const QString kDefaultApi = QStringLiteral("https://zouyuhang.online/olfaction/api");
const QString kSiteUrl = QStringLiteral("https://zouyuhang.online/olfaction/");

QLabel *makeCaption(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("fieldCaption"));
    return label;
}

QString numberText(const QJsonValue &value, int decimals)
{
    return value.isDouble() ? QString::number(value.toDouble(), 'f', decimals) : QStringLiteral("--");
}

QJsonValue jsonNumber(const QJsonObject &object, const QString &key)
{
    const QJsonValue value = object.value(key);
    return value.isDouble() ? value : QJsonValue();
}

QString categoryLabel(const QString &code)
{
    if (code == QStringLiteral("meat")) return QStringLiteral("肉类");
    if (code == QStringLiteral("fruit")) return QStringLiteral("水果");
    if (code == QStringLiteral("vegetable")) return QStringLiteral("蔬菜");
    if (code == QStringLiteral("blank")) return QStringLiteral("空白对照");
    if (code == QStringLiteral("mixed")) return QStringLiteral("混合");
    return code;
}

QString envLabel(const QString &code)
{
    if (code == QStringLiteral("fridge_4c")) return QStringLiteral("冰箱 4℃");
    if (code == QStringLiteral("room_25c")) return QStringLiteral("室温 25℃");
    if (code == QStringLiteral("chamber")) return QStringLiteral("恒温腔");
    if (code == QStringLiteral("mixed_odor")) return QStringLiteral("混合气味");
    return code;
}

} // namespace

DatasetPage::DatasetPage(QWidget *parent)
    : QWidget(parent)
    , m_client(new DatasetClient(this))
{
    buildUi();
    loadSettings();

    connect(m_client, &DatasetClient::pingFinished, this, &DatasetPage::onPing);
    connect(m_client, &DatasetClient::batchesFinished, this, &DatasetPage::onBatches);
    connect(m_client, &DatasetClient::batchCreated, this, &DatasetPage::onCreateBatch);
    connect(m_client, &DatasetClient::uploadFinished, this, &DatasetPage::onUploadFinished);
    connect(m_client, &DatasetClient::queueChanged, this, [this](int) { updateQueueLabel(); });
    connect(m_client, &DatasetClient::queueFlushFinished, this,
            [this](int sent, int failed, const QString &error) {
                m_flushButton->setEnabled(true);
                m_lastUploadOk = (failed == 0);
                m_lastUploadError = error;
                m_lastUploadResult = QJsonObject{{QStringLiteral("sent"), sent},
                                                 {QStringLiteral("failed"), failed},
                                                 {QStringLiteral("error"), error}};
                m_scriptedDone = true;
                updateQueueLabel();
                if (sent > 0 && failed == 0)
                    setResultState(QStringLiteral("补传完成：%1 条已入库").arg(sent), QStringLiteral("ok"));
                else if (sent == 0 && failed == 0)
                    setResultState(QStringLiteral("没有待补传的数据"), QStringLiteral("muted"));
                else
                    setResultState(QStringLiteral("补传 %1 条成功，%2 条失败%3")
                                       .arg(sent)
                                       .arg(failed)
                                       .arg(error.isEmpty() ? QString() : QStringLiteral("：") + error),
                                   QStringLiteral("warn"));
                if (sent > 0)
                    refreshBatches();
            });

    m_timer = new QTimer(this);
    m_timer->setInterval(100);
    connect(m_timer, &QTimer::timeout, this, &DatasetPage::onTick);

    updateQueueLabel();
    updateActionState();
    updatePhaseUi();
}

// ---------------------------------------------------------------- UI 构建

QFrame *DatasetPage::makeCard(const QString &title, const QString &hint, QVBoxLayout **body)
{
    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("panel"));
    auto *outer = new QVBoxLayout(card);
    outer->setContentsMargins(18, 14, 18, 14);
    outer->setSpacing(8);

    auto *head = new QHBoxLayout;
    head->setContentsMargins(0, 0, 0, 0);
    head->setSpacing(10);
    auto *titleLabel = new QLabel(title, card);
    titleLabel->setObjectName(QStringLiteral("subsectionTitle"));
    head->addWidget(titleLabel);
    if (!hint.isEmpty()) {
        auto *hintLabel = new QLabel(hint, card);
        hintLabel->setObjectName(QStringLiteral("mutedText"));
        head->addWidget(hintLabel);
    }
    head->addStretch();
    outer->addLayout(head);

    auto *bodyLayout = new QVBoxLayout;
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(8);
    outer->addLayout(bodyLayout);
    if (body)
        *body = bodyLayout;
    return card;
}

void DatasetPage::buildUi()
{
    auto *scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("datasetScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral(
        "QScrollArea#datasetScroll { background: transparent; border: none; }"
        "QScrollArea#datasetScroll > QWidget > QWidget { background: transparent; }"));

    auto *content = new QWidget(scroll);
    content->setObjectName(QStringLiteral("datasetContent"));
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 16, 4);
    layout->setSpacing(14);

    // ---- 页头 ----
    auto *head = new QHBoxLayout;
    head->setContentsMargins(0, 0, 0, 0);
    head->setSpacing(12);
    auto *title = new QLabel(QStringLiteral("数据集采集"), content);
    title->setObjectName(QStringLiteral("sectionTitle"));
    head->addWidget(title);
    auto *headHint = new QLabel(QStringLiteral("三阶段实测 → 直传科研数据集平台（MySQL）"), content);
    headHint->setObjectName(QStringLiteral("mutedText"));
    head->addWidget(headHint);
    head->addStretch();
    layout->addLayout(head);

    // ---- 网站连接 ----
    QVBoxLayout *connBody = nullptr;
    QFrame *connCard = makeCard(QStringLiteral("网站连接"),
                                QStringLiteral("写接口需要上传密钥；配置自动保存在本机"),
                                &connBody);

    auto *connGrid = new QGridLayout;
    connGrid->setContentsMargins(0, 0, 0, 0);
    connGrid->setHorizontalSpacing(10);
    connGrid->setVerticalSpacing(8);
    connGrid->setColumnStretch(1, 1);

    connGrid->addWidget(makeCaption(QStringLiteral("API 地址"), connCard), 0, 0);
    m_urlEdit = new QLineEdit(connCard);
    m_urlEdit->setObjectName(QStringLiteral("textInput"));
    m_urlEdit->setPlaceholderText(kDefaultApi);
    m_urlEdit->setMinimumHeight(36);
    m_urlEdit->setClearButtonEnabled(true);
    connGrid->addWidget(m_urlEdit, 0, 1, 1, 2);

    m_pingButton = new QPushButton(QStringLiteral("测试连接"), connCard);
    m_pingButton->setObjectName(QStringLiteral("secondaryButton"));
    m_pingButton->setMinimumHeight(36);
    m_pingButton->setCursor(Qt::PointingHandCursor);
    connGrid->addWidget(m_pingButton, 0, 3);

    m_openSiteButton = new QPushButton(QStringLiteral("打开数据集网站"), connCard);
    m_openSiteButton->setObjectName(QStringLiteral("ghostButton"));
    m_openSiteButton->setMinimumHeight(36);
    m_openSiteButton->setCursor(Qt::PointingHandCursor);
    m_openSiteButton->setToolTip(kSiteUrl);
    connGrid->addWidget(m_openSiteButton, 0, 4);

    connGrid->addWidget(makeCaption(QStringLiteral("上传密钥"), connCard), 1, 0);
    m_tokenEdit = new QLineEdit(connCard);
    m_tokenEdit->setObjectName(QStringLiteral("textInput"));
    m_tokenEdit->setPlaceholderText(QStringLiteral("X-Dataset-Token（管理员发放）"));
    m_tokenEdit->setEchoMode(QLineEdit::Password);
    m_tokenEdit->setClearButtonEnabled(true);
    m_tokenEdit->setMinimumHeight(36);
    connGrid->addWidget(m_tokenEdit, 1, 1, 1, 2);

    m_statusPill = new QLabel(QStringLiteral("未测试"), connCard);
    m_statusPill->setObjectName(QStringLiteral("datasetStatusPill"));
    m_statusPill->setAlignment(Qt::AlignCenter);
    m_statusPill->setMinimumHeight(26);
    connGrid->addWidget(m_statusPill, 1, 3, 1, 2);

    connBody->addLayout(connGrid);

    m_connHint = new QLabel(QStringLiteral("上传失败会自动存入本机 offline_queue/，联网后一键补传。"),
                            connCard);
    m_connHint->setObjectName(QStringLiteral("mutedText"));
    m_connHint->setWordWrap(true);
    connBody->addWidget(m_connHint);
    layout->addWidget(connCard);

    // ---- 批次与标注 ----
    QVBoxLayout *labelBody = nullptr;
    QFrame *labelCard = makeCard(QStringLiteral("批次与标注"),
                                 QStringLiteral("同一物理批次不会跨 train/val/test，防止数据泄露"),
                                 &labelBody);

    auto *batchRow = new QHBoxLayout;
    batchRow->setContentsMargins(0, 0, 0, 0);
    batchRow->setSpacing(10);
    batchRow->addWidget(makeCaption(QStringLiteral("批次"), labelCard));
    m_batchCombo = new QComboBox(labelCard);
    m_batchCombo->setObjectName(QStringLiteral("deviceCombo"));
    m_batchCombo->setMinimumHeight(36);
    m_batchCombo->setMinimumWidth(320);
    batchRow->addWidget(m_batchCombo, 1);

    m_newBatchButton = new QPushButton(QStringLiteral("新建批次"), labelCard);
    m_newBatchButton->setObjectName(QStringLiteral("secondaryButton"));
    m_newBatchButton->setMinimumHeight(36);
    m_newBatchButton->setCursor(Qt::PointingHandCursor);
    batchRow->addWidget(m_newBatchButton);

    m_refreshBatchesButton = new QPushButton(QStringLiteral("同步"), labelCard);
    m_refreshBatchesButton->setObjectName(QStringLiteral("ghostButton"));
    m_refreshBatchesButton->setMinimumHeight(36);
    m_refreshBatchesButton->setCursor(Qt::PointingHandCursor);
    m_refreshBatchesButton->setToolTip(QStringLiteral("从服务器重新拉取批次列表"));
    batchRow->addWidget(m_refreshBatchesButton);
    labelBody->addLayout(batchRow);

    auto *labelGrid = new QGridLayout;
    labelGrid->setContentsMargins(0, 0, 0, 0);
    labelGrid->setHorizontalSpacing(10);
    labelGrid->setVerticalSpacing(8);

    labelGrid->addWidget(makeCaption(QStringLiteral("新鲜度"), labelCard), 0, 0);
    m_freshnessCombo = new QComboBox(labelCard);
    m_freshnessCombo->setObjectName(QStringLiteral("deviceCombo"));
    m_freshnessCombo->setMinimumHeight(36);
    m_freshnessCombo->addItem(QStringLiteral("新鲜"), QStringLiteral("fresh"));
    m_freshnessCombo->addItem(QStringLiteral("次新鲜"), QStringLiteral("sub_fresh"));
    m_freshnessCombo->addItem(QStringLiteral("腐败"), QStringLiteral("spoiled"));
    m_freshnessCombo->addItem(QStringLiteral("不适用"), QStringLiteral("na"));
    labelGrid->addWidget(m_freshnessCombo, 0, 1);

    labelGrid->addWidget(makeCaption(QStringLiteral("可食用性"), labelCard), 0, 2);
    m_edibilityCombo = new QComboBox(labelCard);
    m_edibilityCombo->setObjectName(QStringLiteral("deviceCombo"));
    m_edibilityCombo->setMinimumHeight(36);
    m_edibilityCombo->addItem(QStringLiteral("可食用"), QStringLiteral("edible"));
    m_edibilityCombo->addItem(QStringLiteral("尽快食用"), QStringLiteral("eat_soon"));
    m_edibilityCombo->addItem(QStringLiteral("不可食用"), QStringLiteral("inedible"));
    m_edibilityCombo->addItem(QStringLiteral("不适用"), QStringLiteral("na"));
    labelGrid->addWidget(m_edibilityCombo, 0, 3);

    labelGrid->addWidget(makeCaption(QStringLiteral("存放时长"), labelCard), 1, 0);
    m_storageSpin = new QDoubleSpinBox(labelCard);
    m_storageSpin->setObjectName(QStringLiteral("numInput"));
    m_storageSpin->setMinimumHeight(36);
    m_storageSpin->setDecimals(1);
    m_storageSpin->setSingleStep(0.5);
    m_storageSpin->setRange(-1.0, 20000.0);
    m_storageSpin->setSuffix(QStringLiteral(" h"));
    m_storageSpin->setSpecialValueText(QStringLiteral("未填写"));
    m_storageSpin->setValue(-1.0);
    labelGrid->addWidget(m_storageSpin, 1, 1);

    labelGrid->addWidget(makeCaption(QStringLiteral("感官评分"), labelCard), 1, 2);
    m_scoreSpin = new QSpinBox(labelCard);
    m_scoreSpin->setObjectName(QStringLiteral("numInput"));
    m_scoreSpin->setMinimumHeight(36);
    m_scoreSpin->setRange(0, 5);
    m_scoreSpin->setSpecialValueText(QStringLiteral("未评分"));
    m_scoreSpin->setValue(0);
    labelGrid->addWidget(m_scoreSpin, 1, 3);

    labelGrid->setColumnStretch(1, 1);
    labelGrid->setColumnStretch(3, 1);
    labelBody->addLayout(labelGrid);

    m_noteEdit = new QLineEdit(labelCard);
    m_noteEdit->setObjectName(QStringLiteral("textInput"));
    m_noteEdit->setPlaceholderText(QStringLiteral("备注（可选）：样品来源、处理方式等"));
    m_noteEdit->setMinimumHeight(36);
    labelBody->addWidget(m_noteEdit);

    m_batchHint = new QLabel(QStringLiteral("批次列表尚未同步"), labelCard);
    m_batchHint->setObjectName(QStringLiteral("mutedText"));
    m_batchHint->setWordWrap(true);
    labelBody->addWidget(m_batchHint);
    layout->addWidget(labelCard);

    // ---- 三阶段录制 ----
    QVBoxLayout *recBody = nullptr;
    QFrame *recCard = makeCard(QStringLiteral("三阶段录制"),
                               QStringLiteral("录制期间逐帧采集当前设备的真实数据"),
                               &recBody);

    auto *durRow = new QHBoxLayout;
    durRow->setContentsMargins(0, 0, 0, 0);
    durRow->setSpacing(10);
    const auto addDuration = [this, recCard, durRow](const QString &text, int seconds,
                                                     QSpinBox **target) {
        durRow->addWidget(makeCaption(text, recCard));
        auto *spin = new QSpinBox(recCard);
        spin->setObjectName(QStringLiteral("numInput"));
        spin->setMinimumHeight(36);
        spin->setRange(0, 900);
        spin->setSuffix(QStringLiteral(" s"));
        spin->setValue(seconds);
        spin->setFixedWidth(96);
        durRow->addWidget(spin);
        *target = spin;
    };
    addDuration(QStringLiteral("基线"), 10, &m_baselineSpin);
    addDuration(QStringLiteral("暴露"), 30, &m_exposureSpin);
    addDuration(QStringLiteral("恢复"), 15, &m_recoverySpin);

    m_manualCheck = new QCheckBox(QStringLiteral("手动结束"), recCard);
    m_manualCheck->setObjectName(QStringLiteral("checkToggle"));
    m_manualCheck->setToolTip(QStringLiteral("勾选后不按秒数自动切换，自己决定何时进入下一阶段"));
    durRow->addWidget(m_manualCheck);
    durRow->addStretch();
    recBody->addLayout(durRow);

    auto *btnRow = new QHBoxLayout;
    btnRow->setContentsMargins(0, 0, 0, 0);
    btnRow->setSpacing(10);
    m_startButton = new QPushButton(QStringLiteral("开始录制"), recCard);
    m_startButton->setObjectName(QStringLiteral("primaryButton"));
    m_startButton->setMinimumHeight(38);
    m_startButton->setMinimumWidth(130);
    m_startButton->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(m_startButton);

    m_advanceButton = new QPushButton(QStringLiteral("下一阶段"), recCard);
    m_advanceButton->setObjectName(QStringLiteral("secondaryButton"));
    m_advanceButton->setMinimumHeight(38);
    m_advanceButton->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(m_advanceButton);

    m_finishButton = new QPushButton(QStringLiteral("结束并上传"), recCard);
    m_finishButton->setObjectName(QStringLiteral("secondaryButton"));
    m_finishButton->setMinimumHeight(38);
    m_finishButton->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(m_finishButton);

    m_cancelButton = new QPushButton(QStringLiteral("取消"), recCard);
    m_cancelButton->setObjectName(QStringLiteral("ghostButton"));
    m_cancelButton->setMinimumHeight(38);
    m_cancelButton->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(m_cancelButton);
    btnRow->addStretch();
    recBody->addLayout(btnRow);

    auto *progressRow = new QHBoxLayout;
    progressRow->setContentsMargins(0, 0, 0, 0);
    progressRow->setSpacing(12);
    m_phaseLabel = new QLabel(QStringLiteral("待开始"), recCard);
    m_phaseLabel->setMinimumWidth(180);
    progressRow->addWidget(m_phaseLabel);
    m_progress = new QProgressBar(recCard);
    m_progress->setObjectName(QStringLiteral("phaseProgress"));
    m_progress->setTextVisible(false);
    m_progress->setFixedHeight(8);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    progressRow->addWidget(m_progress, 1);
    m_frameCountLabel = new QLabel(QStringLiteral("0 帧"), recCard);
    m_frameCountLabel->setObjectName(QStringLiteral("mutedText"));
    progressRow->addWidget(m_frameCountLabel);
    m_elapsedLabel = new QLabel(QStringLiteral("0.0 s"), recCard);
    m_elapsedLabel->setObjectName(QStringLiteral("mutedText"));
    progressRow->addWidget(m_elapsedLabel);
    recBody->addLayout(progressRow);

    auto *liveRow = new QHBoxLayout;
    liveRow->setContentsMargins(0, 0, 0, 0);
    liveRow->setSpacing(12);
    auto *liveCaption = makeCaption(QStringLiteral("实时"), recCard);
    liveRow->addWidget(liveCaption);
    m_liveLine = new QLabel(QStringLiteral("Rs -- · CO₂ -- · T -- · RH --"), recCard);
    m_liveLine->setObjectName(QStringLiteral("datasetLiveValue"));
    liveRow->addWidget(m_liveLine);
    liveRow->addStretch();
    recBody->addLayout(liveRow);

    auto *warnRow = new QHBoxLayout;
    warnRow->setContentsMargins(0, 0, 0, 0);
    warnRow->setSpacing(10);
    m_heatWarn = new QLabel(QString(), recCard);
    m_heatWarn->setObjectName(QStringLiteral("datasetWarn"));
    m_heatWarn->setVisible(false);
    warnRow->addWidget(m_heatWarn);
    m_linkHint = new QLabel(QStringLiteral("设备未连接：请先在左侧连接 BLE 或串口"), recCard);
    m_linkHint->setObjectName(QStringLiteral("mutedText"));
    warnRow->addWidget(m_linkHint);
    warnRow->addStretch();
    recBody->addLayout(warnRow);
    layout->addWidget(recCard);

    // ---- 上传结果与离线队列 ----
    QVBoxLayout *resBody = nullptr;
    QFrame *resCard = makeCard(QStringLiteral("上传与离线队列"), QString(), &resBody);

    m_resultState = new QLabel(QStringLiteral("尚未上传"), resCard);
    m_resultState->setObjectName(QStringLiteral("mutedText"));
    resBody->addWidget(m_resultState);

    m_resultCode = new QLabel(QString(), resCard);
    m_resultCode->setObjectName(QStringLiteral("datasetResultCode"));
    m_resultCode->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_resultCode->setWordWrap(true);
    resBody->addWidget(m_resultCode);

    m_resultBatch = new QLabel(QString(), resCard);
    m_resultBatch->setObjectName(QStringLiteral("mutedText"));
    m_resultBatch->setWordWrap(true);
    resBody->addWidget(m_resultBatch);

    m_resultFeatures = new QLabel(QString(), resCard);
    m_resultFeatures->setObjectName(QStringLiteral("mutedText"));
    m_resultFeatures->setWordWrap(true);
    resBody->addWidget(m_resultFeatures);

    auto *queueRow = new QHBoxLayout;
    queueRow->setContentsMargins(0, 0, 0, 0);
    queueRow->setSpacing(10);
    m_queueLabel = new QLabel(QStringLiteral("待补传 0 条"), resCard);
    m_queueLabel->setObjectName(QStringLiteral("fieldCaption"));
    queueRow->addWidget(m_queueLabel);
    m_flushButton = new QPushButton(QStringLiteral("一键补传"), resCard);
    m_flushButton->setObjectName(QStringLiteral("secondaryButton"));
    m_flushButton->setMinimumHeight(34);
    m_flushButton->setCursor(Qt::PointingHandCursor);
    queueRow->addWidget(m_flushButton);
    m_openQueueButton = new QPushButton(QStringLiteral("打开缓存目录"), resCard);
    m_openQueueButton->setObjectName(QStringLiteral("ghostButton"));
    m_openQueueButton->setMinimumHeight(34);
    m_openQueueButton->setCursor(Qt::PointingHandCursor);
    queueRow->addWidget(m_openQueueButton);
    queueRow->addStretch();
    resBody->addLayout(queueRow);
    layout->addWidget(resCard);

    layout->addStretch();
    scroll->setWidget(content);

    auto *pageLayout = new QVBoxLayout(this);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    pageLayout->addWidget(scroll);

    // ---- 连接 ----
    connect(m_pingButton, &QPushButton::clicked, this, &DatasetPage::testConnection);
    connect(m_openSiteButton, &QPushButton::clicked, this, &DatasetPage::openWebsite);
    connect(m_refreshBatchesButton, &QPushButton::clicked, this, &DatasetPage::refreshBatches);
    connect(m_newBatchButton, &QPushButton::clicked, this, &DatasetPage::openNewBatchDialog);
    connect(m_urlEdit, &QLineEdit::editingFinished, this, [this]() {
        m_client->setBaseUrl(m_urlEdit->text());
        saveSettings();
    });
    connect(m_tokenEdit, &QLineEdit::editingFinished, this, [this]() {
        m_client->setToken(m_tokenEdit->text());
        saveSettings();
    });
    connect(m_tokenEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_client->setToken(text);
    });

    // ---- 录制 ----
    connect(m_manualCheck, &QCheckBox::toggled, this, [this](bool checked) {
        m_manual = checked;
        QSettings().setValue(QStringLiteral("dataset/manual"), checked);
        updateActionState();
    });
    connect(m_startButton, &QPushButton::clicked, this, &DatasetPage::startRecording);
    connect(m_advanceButton, &QPushButton::clicked, this, &DatasetPage::advancePhase);
    connect(m_finishButton, &QPushButton::clicked, this, [this]() { finishRecording(true); });
    connect(m_cancelButton, &QPushButton::clicked, this, &DatasetPage::cancelRecording);

    // ---- 队列 ----
    connect(m_flushButton, &QPushButton::clicked, this, [this]() {
        if (!m_client->hasToken()) {
            setResultState(QStringLiteral("请先填写上传密钥，再补传"), QStringLiteral("warn"));
            return;
        }
        m_flushButton->setEnabled(false);
        setResultState(QStringLiteral("正在补传…"), QStringLiteral("muted"));
        m_client->flushQueue();
    });
    connect(m_openQueueButton, &QPushButton::clicked, this, [this]() {
        const QString dir = m_client->queueDir();
        QDir().mkpath(dir);
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });

    // 标注/时长改动即时落盘，避免误关窗口丢配置
    const auto persist = [this]() { saveSettings(); };
    connect(m_freshnessCombo, &QComboBox::currentIndexChanged, this, persist);
    connect(m_edibilityCombo, &QComboBox::currentIndexChanged, this, persist);
    connect(m_storageSpin, &QDoubleSpinBox::valueChanged, this, persist);
    connect(m_scoreSpin, &QSpinBox::valueChanged, this, persist);
    connect(m_baselineSpin, &QSpinBox::valueChanged, this, persist);
    connect(m_exposureSpin, &QSpinBox::valueChanged, this, persist);
    connect(m_recoverySpin, &QSpinBox::valueChanged, this, persist);
}

// ---------------------------------------------------------------- 配置

void DatasetPage::loadSettings()
{
    QSettings settings;
    const QString url = settings.value(QStringLiteral("dataset/baseUrl"), kDefaultApi).toString();
    const QString token = settings.value(QStringLiteral("dataset/token")).toString();
    m_urlEdit->setText(url.isEmpty() ? kDefaultApi : url);
    m_tokenEdit->setText(token);
    m_client->setBaseUrl(m_urlEdit->text());
    m_client->setToken(token);

    m_baselineSpin->setValue(settings.value(QStringLiteral("dataset/baselineSec"), 10).toInt());
    m_exposureSpin->setValue(settings.value(QStringLiteral("dataset/exposureSec"), 30).toInt());
    m_recoverySpin->setValue(settings.value(QStringLiteral("dataset/recoverySec"), 15).toInt());

    m_manual = settings.value(QStringLiteral("dataset/manual"), false).toBool();
    m_manualCheck->setChecked(m_manual);

    const auto setByData = [](QComboBox *combo, const QString &value) {
        const int index = combo->findData(value);
        if (index >= 0)
            combo->setCurrentIndex(index);
    };
    setByData(m_freshnessCombo, settings.value(QStringLiteral("dataset/freshness"), QStringLiteral("fresh")).toString());
    setByData(m_edibilityCombo, settings.value(QStringLiteral("dataset/edibility"), QStringLiteral("edible")).toString());

    m_storageSpin->setValue(settings.value(QStringLiteral("dataset/storageHours"), -1.0).toDouble());
    m_scoreSpin->setValue(settings.value(QStringLiteral("dataset/sensoryScore"), 0).toInt());

    m_deviceId = settings.value(QStringLiteral("dataset/deviceId"), QStringLiteral("Olfaction-ESP32")).toString();
    m_fwVersion = settings.value(QStringLiteral("dataset/fwVersion")).toString();
}

void DatasetPage::saveSettings()
{
    // 验收脚本的 4/4/3 参数与临时批次只作用于本次运行，不能覆盖用户配置
    if (m_scriptedMode)
        return;
    QSettings settings;
    settings.setValue(QStringLiteral("dataset/baseUrl"), m_urlEdit->text().trimmed());
    settings.setValue(QStringLiteral("dataset/token"), m_tokenEdit->text().trimmed());
    settings.setValue(QStringLiteral("dataset/baselineSec"), m_baselineSpin->value());
    settings.setValue(QStringLiteral("dataset/exposureSec"), m_exposureSpin->value());
    settings.setValue(QStringLiteral("dataset/recoverySec"), m_recoverySpin->value());
    settings.setValue(QStringLiteral("dataset/manual"), m_manualCheck->isChecked());
    settings.setValue(QStringLiteral("dataset/freshness"), m_freshnessCombo->currentData().toString());
    settings.setValue(QStringLiteral("dataset/edibility"), m_edibilityCombo->currentData().toString());
    settings.setValue(QStringLiteral("dataset/storageHours"), m_storageSpin->value());
    settings.setValue(QStringLiteral("dataset/sensoryScore"), m_scoreSpin->value());
    if (m_batchCombo->currentData().toInt() > 0)
        settings.setValue(QStringLiteral("dataset/lastBatchId"), m_batchCombo->currentData().toInt());
    if (!m_deviceId.isEmpty())
        settings.setValue(QStringLiteral("dataset/deviceId"), m_deviceId);
    if (!m_fwVersion.isEmpty())
        settings.setValue(QStringLiteral("dataset/fwVersion"), m_fwVersion);
}

void DatasetPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (!m_pinged) {
        m_pinged = true;
        testConnection();
    }
}

// ---------------------------------------------------------------- 连接

void DatasetPage::testConnection()
{
    m_client->setBaseUrl(m_urlEdit->text());
    m_client->setToken(m_tokenEdit->text());
    saveSettings();

    m_pingButton->setEnabled(false);
    setStatusPill(QStringLiteral("连接中…"), QStringLiteral("muted"));
    m_client->ping();
    // 成功后由 onPing() 统一刷新批次，避免一次测试发两次 GET /batches
}

void DatasetPage::onPing(bool ok, const QString &message, const QJsonObject &payload)
{
    m_pingButton->setEnabled(true);
    m_lastPing = payload;
    if (!ok) {
        setStatusPill(QStringLiteral("连接失败"), QStringLiteral("err"));
        m_connHint->setText(QStringLiteral("连接失败：%1").arg(message));
        return;
    }
    setStatusPill(message, QStringLiteral("ok"));
    const bool authOk = payload.value(QStringLiteral("authOk")).toBool();
    if (payload.value(QStringLiteral("authRequired")).toBool() && !authOk) {
        m_connHint->setText(QStringLiteral("%1。上传前请填写正确的上传密钥。").arg(message));
    } else {
        m_connHint->setText(QStringLiteral("%1。上传失败会自动存入本机 offline_queue/，联网后一键补传。")
                                .arg(message));
    }
    refreshBatches();
}

void DatasetPage::setStatusPill(const QString &text, const QString &kind)
{
    m_statusPillKind = kind;
    QString bg;
    QString fg;
    if (kind == QStringLiteral("ok")) {
        bg = m_dark ? QStringLiteral("rgba(74, 222, 159, 0.16)") : QStringLiteral("#E7F8EF");
        fg = m_dark ? QStringLiteral("#4ADE9F") : QStringLiteral("#0E9F6E");
    } else if (kind == QStringLiteral("warn")) {
        bg = m_dark ? QStringLiteral("rgba(253, 176, 34, 0.16)") : QStringLiteral("#FEF3E2");
        fg = m_dark ? QStringLiteral("#FDB022") : QStringLiteral("#B54708");
    } else if (kind == QStringLiteral("err")) {
        bg = m_dark ? QStringLiteral("rgba(229, 72, 77, 0.18)") : QStringLiteral("#FDECEC");
        fg = m_dark ? QStringLiteral("#FF8A8F") : QStringLiteral("#D92D20");
    } else {
        bg = m_dark ? QStringLiteral("rgba(152, 162, 179, 0.14)") : QStringLiteral("#F2F4F7");
        fg = m_dark ? QStringLiteral("#98A2B3") : QStringLiteral("#667085");
    }
    if (m_statusPill) {
        m_statusPill->setText(text);
        m_statusPill->setStyleSheet(
            QStringLiteral("QLabel#datasetStatusPill { background:%1; color:%2; border-radius:11px;"
                           "padding:4px 12px; font-size:11px; font-weight:600; }")
                .arg(bg, fg));
    }
}

void DatasetPage::openWebsite()
{
    QDesktopServices::openUrl(QUrl(kSiteUrl));
}

// ---------------------------------------------------------------- 批次

void DatasetPage::refreshBatches()
{
    m_refreshBatchesButton->setEnabled(false);
    m_batchHint->setText(QStringLiteral("正在同步批次…"));
    m_client->fetchBatches();
}

void DatasetPage::onBatches(bool ok, const QJsonArray &items, const QString &error)
{
    qDebug() << "[ds] onBatches ok=" << ok << "count=" << items.size() << "err=" << error
             << "scriptedBatch=" << m_scriptedBatchId;
    m_refreshBatchesButton->setEnabled(true);
    if (!ok) {
        m_batchHint->setText(QStringLiteral("批次同步失败：%1").arg(error));
        m_batchHint->setStyleSheet(m_dark ? QStringLiteral("color:#FF8A8F;") : QStringLiteral("color:#D92D20;"));
        return;
    }
    m_batchHint->setStyleSheet(QString());

    const int keepId = QSettings().value(QStringLiteral("dataset/lastBatchId"), 0).toInt();
    const int currentId = m_batchCombo->currentData().toInt();
    m_batchCombo->blockSignals(true);
    m_batchCombo->clear();
    for (const QJsonValue &value : items) {
        const QJsonObject batch = value.toObject();
        const int id = batch.value(QStringLiteral("id")).toInt();
        const QString code = batch.value(QStringLiteral("batch_code")).toString();
        const QString category = categoryLabel(batch.value(QStringLiteral("food_category")).toString());
        const QString env = envLabel(batch.value(QStringLiteral("env_domain")).toString());
        const int samples = batch.value(QStringLiteral("sample_count")).toInt();
        m_batchCombo->addItem(QStringLiteral("%1 · %2 · %3 · %4 样本").arg(code, category, env)
                                  .arg(samples),
                              id);
    }
    int restore = currentId;
    if (m_scriptedBatchId > 0)
        restore = m_scriptedBatchId;
    else if (restore <= 0)
        restore = keepId;
    const int index = m_batchCombo->findData(restore);
    if (index >= 0)
        m_batchCombo->setCurrentIndex(index);
    m_batchCombo->blockSignals(false);

    if (items.isEmpty()) {
        m_batchHint->setText(QStringLiteral("服务器还没有批次：点「新建批次」创建第一个物理批次。"));
    } else {
        int sampleTotal = 0;
        for (const QJsonValue &value : items)
            sampleTotal += value.toObject().value(QStringLiteral("sample_count")).toInt();
        m_batchHint->setText(QStringLiteral("已同步 %1 个批次（共 %2 个样本）")
                                 .arg(static_cast<int>(items.size()))
                                 .arg(sampleTotal));
    }
    updateActionState();
}

void DatasetPage::onCreateBatch(bool ok, const QJsonObject &item, const QString &error)
{
    m_newBatchButton->setEnabled(true);
    if (!ok) {
        m_batchHint->setText(QStringLiteral("新建批次失败：%1").arg(error));
        m_batchHint->setStyleSheet(m_dark ? QStringLiteral("color:#FF8A8F;") : QStringLiteral("color:#D92D20;"));
        return;
    }
    const int id = item.value(QStringLiteral("id")).toInt();
    if (id > 0)
        QSettings().setValue(QStringLiteral("dataset/lastBatchId"), id);
    m_batchHint->setText(QStringLiteral("已创建批次 %1").arg(item.value(QStringLiteral("batch_code")).toString()));
    m_batchHint->setStyleSheet(QString());
    refreshBatches();
}

QString DatasetPage::currentBatchName() const
{
    return m_batchCombo->currentText();
}

int DatasetPage::currentBatchId() const
{
    return m_batchCombo->currentData().toInt();
}

void DatasetPage::openNewBatchDialog()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("新建批次"));
    dialog.setMinimumWidth(440);
    dialog.setStyleSheet(QStringLiteral("QDialog { background:%1; }")
                             .arg(m_dark ? QStringLiteral("#141922") : QStringLiteral("#FFFFFF")));

    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(12);

    auto *title = new QLabel(QStringLiteral("新建物理批次"), &dialog);
    title->setObjectName(QStringLiteral("sectionTitle"));
    layout->addWidget(title);
    auto *hint = new QLabel(QStringLiteral("批次是数据切分的最小单元，同类样品请放在同一批次。"), &dialog);
    hint->setObjectName(QStringLiteral("mutedText"));
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto *form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignLeft);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(8);

    auto *categoryCombo = new QComboBox(&dialog);
    categoryCombo->setObjectName(QStringLiteral("deviceCombo"));
    categoryCombo->setMinimumHeight(34);
    categoryCombo->addItem(QStringLiteral("肉类"), QStringLiteral("meat"));
    categoryCombo->addItem(QStringLiteral("水果"), QStringLiteral("fruit"));
    categoryCombo->addItem(QStringLiteral("蔬菜"), QStringLiteral("vegetable"));
    categoryCombo->addItem(QStringLiteral("空白对照"), QStringLiteral("blank"));
    categoryCombo->addItem(QStringLiteral("混合"), QStringLiteral("mixed"));
    form->addRow(makeCaption(QStringLiteral("食物大类"), &dialog), categoryCombo);

    auto *subCodeEdit = new QLineEdit(&dialog);
    subCodeEdit->setObjectName(QStringLiteral("textInput"));
    subCodeEdit->setPlaceholderText(QStringLiteral("如 beef / apple（可空）"));
    subCodeEdit->setMinimumHeight(34);
    form->addRow(makeCaption(QStringLiteral("子类编码"), &dialog), subCodeEdit);

    auto *subNameEdit = new QLineEdit(&dialog);
    subNameEdit->setObjectName(QStringLiteral("textInput"));
    subNameEdit->setPlaceholderText(QStringLiteral("如 牛肉 / 苹果（可空）"));
    subNameEdit->setMinimumHeight(34);
    form->addRow(makeCaption(QStringLiteral("子类名称"), &dialog), subNameEdit);

    auto *envCombo = new QComboBox(&dialog);
    envCombo->setObjectName(QStringLiteral("deviceCombo"));
    envCombo->setMinimumHeight(34);
    envCombo->addItem(QStringLiteral("冰箱 4℃"), QStringLiteral("fridge_4c"));
    envCombo->addItem(QStringLiteral("室温 25℃"), QStringLiteral("room_25c"));
    envCombo->addItem(QStringLiteral("恒温腔"), QStringLiteral("chamber"));
    envCombo->addItem(QStringLiteral("混合气味"), QStringLiteral("mixed_odor"));
    form->addRow(makeCaption(QStringLiteral("环境域"), &dialog), envCombo);

    auto *weightSpin = new QDoubleSpinBox(&dialog);
    weightSpin->setObjectName(QStringLiteral("numInput"));
    weightSpin->setRange(-1.0, 100000.0);
    weightSpin->setDecimals(1);
    weightSpin->setSuffix(QStringLiteral(" g"));
    weightSpin->setSpecialValueText(QStringLiteral("未填写"));
    weightSpin->setValue(-1.0);
    weightSpin->setMinimumHeight(34);
    form->addRow(makeCaption(QStringLiteral("样品重量"), &dialog), weightSpin);

    auto *containerEdit = new QLineEdit(&dialog);
    containerEdit->setObjectName(QStringLiteral("textInput"));
    containerEdit->setPlaceholderText(QStringLiteral("如 sealed_box / open_plate"));
    containerEdit->setMinimumHeight(34);
    form->addRow(makeCaption(QStringLiteral("容器"), &dialog), containerEdit);

    auto *noteEdit = new QLineEdit(&dialog);
    noteEdit->setObjectName(QStringLiteral("textInput"));
    noteEdit->setPlaceholderText(QStringLiteral("来源、处理方式等（可选）"));
    noteEdit->setMinimumHeight(34);
    form->addRow(makeCaption(QStringLiteral("备注"), &dialog), noteEdit);

    layout->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("创建"));
    buttons->button(QDialogButtonBox::Ok)->setObjectName(QStringLiteral("primaryButton"));
    buttons->button(QDialogButtonBox::Ok)->setMinimumHeight(36);
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("取消"));
    buttons->button(QDialogButtonBox::Cancel)->setObjectName(QStringLiteral("secondaryButton"));
    buttons->button(QDialogButtonBox::Cancel)->setMinimumHeight(36);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() != QDialog::Accepted)
        return;

    QJsonObject batch;
    batch.insert(QStringLiteral("food_category"), categoryCombo->currentData().toString());
    const QString subCode = subCodeEdit->text().trimmed();
    if (!subCode.isEmpty())
        batch.insert(QStringLiteral("food_sub_code"), subCode);
    const QString subName = subNameEdit->text().trimmed();
    if (!subName.isEmpty())
        batch.insert(QStringLiteral("food_sub_name"), subName);
    batch.insert(QStringLiteral("env_domain"), envCombo->currentData().toString());
    if (weightSpin->value() > 0)
        batch.insert(QStringLiteral("weight_g"), weightSpin->value());
    const QString container = containerEdit->text().trimmed();
    if (!container.isEmpty())
        batch.insert(QStringLiteral("container_type"), container);
    const QString note = noteEdit->text().trimmed();
    if (!note.isEmpty())
        batch.insert(QStringLiteral("origin_note"), note);

    if (!m_client->hasToken()) {
        m_batchHint->setText(QStringLiteral("新建批次需要上传密钥，请先在「网站连接」里填写。"));
        return;
    }

    m_newBatchButton->setEnabled(false);
    m_batchHint->setText(QStringLiteral("正在创建批次…"));
    m_client->createBatch(batch);
}

// ---------------------------------------------------------------- 录制

QString DatasetPage::phaseName(Phase phase) const
{
    switch (phase) {
    case Phase::Baseline: return QStringLiteral("baseline");
    case Phase::Exposure: return QStringLiteral("exposure");
    case Phase::Recovery: return QStringLiteral("recovery");
    default: return QStringLiteral("exposure");
    }
}

QString DatasetPage::phaseLabel(Phase phase) const
{
    switch (phase) {
    case Phase::Baseline: return QStringLiteral("基线");
    case Phase::Exposure: return QStringLiteral("暴露");
    case Phase::Recovery: return QStringLiteral("恢复");
    case Phase::Uploading: return QStringLiteral("上传中");
    default: return QStringLiteral("待开始");
    }
}

int DatasetPage::phaseSeconds(Phase phase) const
{
    switch (phase) {
    case Phase::Baseline: return m_baselineSpin->value();
    case Phase::Exposure: return m_exposureSpin->value();
    case Phase::Recovery: return m_recoverySpin->value();
    default: return 0;
    }
}

bool DatasetPage::phaseEnabled(Phase phase) const
{
    return phaseSeconds(phase) > 0;
}

void DatasetPage::setLinkState(bool connected, const QString &text)
{
    m_linkConnected = connected;
    m_linkText = text;
    if (!connected && m_phase != Phase::Idle && m_phase != Phase::Uploading) {
        finishRecording(false);
        setResultState(QStringLiteral("设备已断开，本次录制已中止，未上传"), QStringLiteral("warn"));
        m_phaseLabel->setText(QStringLiteral("设备断开"));
    }
    if (m_linkHint) {
        m_linkHint->setText(connected
                                ? QStringLiteral("设备已连接：%1 · 录制将采集真实帧").arg(text)
                                : QStringLiteral("设备未连接：请先在左侧连接 BLE 或串口"));
    }
    updateActionState();
}

void DatasetPage::setDeviceIdentity(const QString &deviceId, const QString &fwVersion)
{
    if (!deviceId.isEmpty())
        m_deviceId = deviceId;
    if (!fwVersion.isEmpty())
        m_fwVersion = fwVersion;
    QSettings settings;
    settings.setValue(QStringLiteral("dataset/deviceId"), m_deviceId);
    if (!m_fwVersion.isEmpty())
        settings.setValue(QStringLiteral("dataset/fwVersion"), m_fwVersion);
}

void DatasetPage::startRecording()
{
    qDebug() << "[ds] startRecording link=" << m_linkConnected << "batch=" << currentBatchId();
    if (!m_linkConnected) {
        m_linkHint->setText(QStringLiteral("设备未连接：请先在左侧连接 BLE 或串口"));
        return;
    }
    if (currentBatchId() <= 0) {
        m_batchHint->setText(QStringLiteral("请先选择或新建一个批次"));
        return;
    }
    if (!m_client->hasToken()) {
        m_connHint->setText(QStringLiteral("请先填写上传密钥（X-Dataset-Token）"));
        setStatusPill(QStringLiteral("需要密钥"), QStringLiteral("warn"));
        return;
    }

    saveSettings();
    m_frames = QJsonArray();
    clearResult();
    m_startedAtMs = QDateTime::currentMSecsSinceEpoch();
    m_manual = m_manualCheck->isChecked();

    // 跳过 0 秒的阶段
    Phase first = Phase::Baseline;
    if (!m_manual) {
        if (!phaseEnabled(first))
            first = phaseEnabled(Phase::Exposure) ? Phase::Exposure : Phase::Recovery;
    }
    m_phase = first;
    m_clock.start();
    m_phaseStartMs = 0;
    m_timer->start();
    updateActionState();
    updatePhaseUi();
    m_phaseLabel->setText(QStringLiteral("%1采集 …").arg(phaseLabel(m_phase)));
    emit logMessage(QStringLiteral("数据集录制开始：批次 %1，阶段 %2")
                        .arg(currentBatchName(), phaseLabel(m_phase)));
}

void DatasetPage::advancePhase()
{
    if (m_phase == Phase::Idle || m_phase == Phase::Uploading)
        return;
    if (m_phase == Phase::Baseline) {
        m_phase = Phase::Exposure;
    } else if (m_phase == Phase::Exposure) {
        m_phase = Phase::Recovery;
    } else {
        finishRecording(true);
        return;
    }
    m_phaseStartMs = m_clock.elapsed();
    updatePhaseUi();
}

void DatasetPage::cancelRecording()
{
    finishRecording(false);
}

void DatasetPage::finishRecording(bool upload)
{
    qDebug() << "[ds] finishRecording upload=" << upload << "frames=" << m_frames.size()
             << "phase=" << int(m_phase);
    if (m_phase == Phase::Idle)
        return;
    m_timer->stop();

    const int frameCount = static_cast<int>(m_frames.size());
    if (!upload) {
        m_phase = Phase::Idle;
        setResultState(QStringLiteral("已取消本次录制（%1 帧未上传）").arg(frameCount), QStringLiteral("muted"));
        m_phaseLabel->setText(QStringLiteral("已取消"));
        m_progress->setValue(0);
        updateActionState();
        return;
    }

    if (frameCount <= 0) {
        m_phase = Phase::Idle;
        setResultState(QStringLiteral("未采集到传感器帧：请确认设备正在推送数据"), QStringLiteral("warn"));
        m_phaseLabel->setText(QStringLiteral("没有数据"));
        m_progress->setValue(0);
        updateActionState();
        return;
    }

    m_phase = Phase::Uploading;
    m_lastPayload = buildPayload();
    updateActionState();
    setResultState(QStringLiteral("正在上传 %1 帧…").arg(frameCount), QStringLiteral("muted"));
    m_phaseLabel->setText(QStringLiteral("上传中"));
    emit logMessage(QStringLiteral("数据集上传：%1 帧，批次 %2").arg(frameCount).arg(currentBatchName()));
    m_client->uploadSample(m_lastPayload);
}

QJsonObject DatasetPage::buildPayload() const
{
    QJsonObject payload;
    payload.insert(QStringLiteral("source_client"), QStringLiteral("qt-host"));
    payload.insert(QStringLiteral("device_id"), m_deviceId);
    if (!m_fwVersion.isEmpty())
        payload.insert(QStringLiteral("fw_version"), m_fwVersion);
    payload.insert(QStringLiteral("batch_id"), currentBatchId());
    payload.insert(QStringLiteral("freshness_level"), m_freshnessCombo->currentData().toString());
    payload.insert(QStringLiteral("edibility"), m_edibilityCombo->currentData().toString());
    if (m_storageSpin->value() >= 0)
        payload.insert(QStringLiteral("storage_hours"), m_storageSpin->value());
    if (m_scoreSpin->value() > 0)
        payload.insert(QStringLiteral("sensory_score"), m_scoreSpin->value());
    payload.insert(QStringLiteral("heater_profile"), QStringLiteral("fixed_300c_100ms"));
    payload.insert(QStringLiteral("fan_pwm"), 50);
    payload.insert(QStringLiteral("started_at"), static_cast<double>(m_startedAtMs));
    payload.insert(QStringLiteral("ended_at"), static_cast<double>(QDateTime::currentMSecsSinceEpoch()));
    const QString note = m_noteEdit->text().trimmed();
    if (!note.isEmpty())
        payload.insert(QStringLiteral("note"), note);
    payload.insert(QStringLiteral("frames"), m_frames);
    return payload;
}

void DatasetPage::onTick()
{
    if (m_phase == Phase::Idle || m_phase == Phase::Uploading)
        return;

    if (!m_manual) {
        const qint64 baseMs = qint64(phaseSeconds(Phase::Baseline)) * 1000;
        const qint64 expMs = qint64(phaseSeconds(Phase::Exposure)) * 1000;
        const qint64 recMs = qint64(phaseSeconds(Phase::Recovery)) * 1000;
        const qint64 elapsed = m_clock.elapsed();

        if (elapsed >= baseMs + expMs + recMs) {
            finishRecording(true);
            return;
        }
        Phase target = Phase::Baseline;
        if (elapsed >= baseMs + expMs)
            target = Phase::Recovery;
        else if (elapsed >= baseMs)
            target = Phase::Exposure;
        if (target != m_phase) {
            m_phase = target;
            m_phaseStartMs = elapsed;
            emit logMessage(QStringLiteral("数据集录制进入 %1 阶段").arg(phaseLabel(m_phase)));
        }
    }

    updatePhaseUi();
    updateLiveValues();
}

void DatasetPage::updatePhaseUi()
{
    const bool idle = (m_phase == Phase::Idle);
    const double elapsedSec = idle ? 0.0 : double(m_clock.elapsed()) / 1000.0;

    if (!idle && m_phase != Phase::Uploading) {
        const int planned = phaseSeconds(m_phase);
        // 阶段内已采秒数：扣除前面阶段的耗时（手动模式下以切阶段的时间点为准）
        double inPhaseSec = double(m_clock.elapsed() - m_phaseStartMs) / 1000.0;
        inPhaseSec = qMax(0.0, inPhaseSec);
        const bool showPlanned = !m_manual && planned > 0;
        if (showPlanned)
            inPhaseSec = qMin(inPhaseSec, double(planned));
        m_phaseLabel->setText(showPlanned
                                  ? QStringLiteral("%1采集 · %2 s / %3 s")
                                        .arg(phaseLabel(m_phase))
                                        .arg(inPhaseSec, 0, 'f', 1)
                                        .arg(planned)
                                  : QStringLiteral("%1采集 · %2 s")
                                        .arg(phaseLabel(m_phase))
                                        .arg(inPhaseSec, 0, 'f', 1));
        m_progress->setValue(qRound(overallProgress()));
    } else if (idle) {
        m_phaseLabel->setText(QStringLiteral("待开始"));
    }
    m_frameCountLabel->setText(QStringLiteral("%1 帧").arg(static_cast<int>(m_frames.size())));
    m_elapsedLabel->setText(QStringLiteral("%1 s").arg(elapsedSec, 0, 'f', 1));
}

double DatasetPage::overallProgress() const
{
    const double total = double(phaseSeconds(Phase::Baseline) + phaseSeconds(Phase::Exposure)
                                + phaseSeconds(Phase::Recovery))
        * 1000.0;
    if (total <= 0.0)
        return 0.0;
    return qBound(0.0, double(m_clock.elapsed()) / total * 100.0, 100.0);
}

void DatasetPage::appendSensorFrame(const QJsonObject &sensor)
{
    m_lastSensor = sensor;
    updateLiveValues();

    if (!recording())
        return;

    QJsonObject frame;
    frame.insert(QStringLiteral("rel_ms"), static_cast<double>(m_clock.elapsed()));
    frame.insert(QStringLiteral("phase"), phaseName(m_phase));

    const auto putNumber = [&frame, &sensor](const QString &key, const QString &sourceKey = QString()) {
        const QJsonValue value = sensor.value(sourceKey.isEmpty() ? key : sourceKey);
        frame.insert(key, value.isDouble() ? value : QJsonValue(QJsonValue::Null));
    };
    putNumber(QStringLiteral("temp_c"));
    putNumber(QStringLiteral("humidity_pct"));
    putNumber(QStringLiteral("pressure_hpa"));
    putNumber(QStringLiteral("gas_kohm"));
    putNumber(QStringLiteral("co2_ppm"));
    putNumber(QStringLiteral("scd41_temp_c"));
    putNumber(QStringLiteral("scd41_humi_pct"));
    putNumber(QStringLiteral("nh3_kohm"), QStringLiteral("nh3_rs_kohm"));

    const bool heatStable = sensor.contains(QStringLiteral("heat_stable"))
        ? sensor.value(QStringLiteral("heat_stable")).toBool()
        : true;
    frame.insert(QStringLiteral("heat_stable"), heatStable);
    // 温度调制多步序列：设备带了就原样透传，没有就写 null（服务端按 null 建列）
    frame.insert(QStringLiteral("tm_steps"),
                 sensor.contains(QStringLiteral("tm_steps"))
                     ? sensor.value(QStringLiteral("tm_steps"))
                     : QJsonValue(QJsonValue::Null));

    m_frames.append(frame);
    m_frameCountLabel->setText(QStringLiteral("%1 帧").arg(static_cast<int>(m_frames.size())));
}

void DatasetPage::updateLiveValues()
{
    if (!m_liveLine)
        return;
    const QJsonObject &sensor = m_lastSensor;
    if (sensor.isEmpty()) {
        m_liveLine->setText(QStringLiteral("Rs -- · CO₂ -- · T -- · RH --"));
        m_heatWarn->setVisible(false);
        return;
    }
    const auto number = [&sensor](const QString &key, int decimals) {
        const QJsonValue value = sensor.value(key);
        return value.isDouble() ? QString::number(value.toDouble(), 'f', decimals)
                                : QStringLiteral("--");
    };
    m_liveLine->setText(QStringLiteral("Rs %1 kΩ · CO₂ %2 ppm · T %3 °C · RH %4 %RH")
                            .arg(number(QStringLiteral("gas_kohm"), 2),
                                 number(QStringLiteral("co2_ppm"), 0),
                                 number(QStringLiteral("temp_c"), 2),
                                 number(QStringLiteral("humidity_pct"), 2)));

    const bool gasValid = sensor.value(QStringLiteral("gas_valid")).toBool();
    const bool heatStable = sensor.contains(QStringLiteral("heat_stable"))
        ? sensor.value(QStringLiteral("heat_stable")).toBool()
        : true;
    const bool warn = gasValid && !heatStable;
    m_heatWarn->setVisible(warn);
    if (warn) {
        m_heatWarn->setText(QStringLiteral("加热未稳定：本帧 Rs 会被服务器标记为非稳定"));
        m_heatWarn->setStyleSheet(m_dark ? QStringLiteral("color:#FDB022;font-size:11px;")
                                         : QStringLiteral("color:#B54708;font-size:11px;"));
    }
}

// ---------------------------------------------------------------- 上传

void DatasetPage::onUploadFinished(bool ok, const QJsonObject &result, const QString &error)
{
    qDebug() << "[ds] uploadFinished ok=" << ok << "err=" << error;
    m_lastUploadOk = ok;
    m_lastUploadResult = result;
    m_lastUploadError = error;
    m_scriptedDone = true;

    if (ok) {
        m_phase = Phase::Idle;
        showResult(result);
        setResultState(QStringLiteral("上传成功，已写入数据集"), QStringLiteral("ok"));
        m_phaseLabel->setText(QStringLiteral("已完成"));
        m_progress->setValue(100);
        emit logMessage(QStringLiteral("数据集上传成功：%1")
                            .arg(result.value(QStringLiteral("sample_code")).toString()));
        emit datasetChanged();
        refreshBatches();
    } else {
        QString savedPath;
        const bool queued = m_client->enqueue(m_lastPayload, &savedPath);
        m_phase = Phase::Idle;
        if (queued) {
            setResultState(QStringLiteral("上传失败：%1。已存入离线队列，可稍后一键补传。").arg(error),
                           QStringLiteral("warn"));
            emit logMessage(QStringLiteral("数据集上传失败（已缓存待补传）：%1").arg(error));
        } else {
            setResultState(QStringLiteral("上传失败：%1；本地缓存写入失败（%2）")
                               .arg(error, m_client->queueDir()),
                           QStringLiteral("err"));
        }
        m_phaseLabel->setText(QStringLiteral("待补传"));
    }
    updateQueueLabel();
    updateActionState();
}

void DatasetPage::showResult(const QJsonObject &result)
{
    const QString code = result.value(QStringLiteral("sample_code")).toString();
    m_resultCode->setText(code);
    m_resultCode->setStyleSheet(m_dark ? QStringLiteral("color:#F5F7FA;font-size:13px;font-weight:650;")
                                       : QStringLiteral("color:#101828;font-size:13px;font-weight:650;"));

    const QString batchCode = result.value(QStringLiteral("batch_code")).toString();
    const bool created = result.value(QStringLiteral("batch_created")).toBool();
    m_resultBatch->setText(QStringLiteral("批次 %1%2").arg(batchCode, created ? QStringLiteral("（新建）")
                                                                            : QString()));

    const QJsonObject features = result.value(QStringLiteral("features")).toObject();
    const auto text = [&features](const QString &key, int decimals) {
        return numberText(features.value(key), decimals);
    };
    const double stableRatio = features.value(QStringLiteral("heat_stable_ratio")).toDouble();
    m_resultFeatures->setText(
        QStringLiteral("帧数 %1 · R0 %2 kΩ · Rs 均值 %3 kΩ · Rs/R0 min %4 · Rs 斜率 %5 kΩ/s\n"
                       "CO₂ 均值 %6 ppm · 峰值 %7 ppm · 绝对湿度 %8 g/m³ · 加热稳定 %9%")
            .arg(features.value(QStringLiteral("frame_count")).toInt())
            .arg(text(QStringLiteral("r0_gas_kohm"), 2),
                 text(QStringLiteral("gas_kohm_mean"), 2),
                 text(QStringLiteral("gas_ratio_min"), 3),
                 text(QStringLiteral("gas_slope"), 4),
                 text(QStringLiteral("co2_ppm_mean"), 1),
                 text(QStringLiteral("co2_ppm_max"), 0),
                 text(QStringLiteral("abs_humidity_gm3"), 2),
                 QString::number(stableRatio * 100.0, 'f', 1)));
}

void DatasetPage::clearResult()
{
    m_resultCode->clear();
    m_resultBatch->clear();
    m_resultFeatures->clear();
    m_resultState->setText(QStringLiteral("录制完成后自动上传"));
    m_resultState->setStyleSheet(QString());
}

void DatasetPage::setResultState(const QString &text, const QString &kind)
{
    if (!m_resultState)
        return;
    m_resultState->setText(text);
    QString color;
    if (kind == QStringLiteral("ok"))
        color = m_dark ? QStringLiteral("#4ADE9F") : QStringLiteral("#0E9F6E");
    else if (kind == QStringLiteral("warn"))
        color = m_dark ? QStringLiteral("#FDB022") : QStringLiteral("#B54708");
    else if (kind == QStringLiteral("err"))
        color = m_dark ? QStringLiteral("#FF8A8F") : QStringLiteral("#D92D20");
    else
        color = m_dark ? QStringLiteral("#98A2B3") : QStringLiteral("#667085");
    m_resultState->setStyleSheet(QStringLiteral("color:%1;font-size:12px;font-weight:600;").arg(color));
}

void DatasetPage::updateQueueLabel()
{
    if (!m_queueLabel)
        return;
    const int pending = m_client->pendingCount();
    m_queueLabel->setText(QStringLiteral("待补传 %1 条").arg(pending));
    m_flushButton->setEnabled(pending > 0 && !m_client->flushing());
    m_openQueueButton->setEnabled(true);
}

void DatasetPage::updateActionState()
{
    const bool idle = (m_phase == Phase::Idle);
    const bool uploading = (m_phase == Phase::Uploading);
    const bool busy = !idle;

    m_startButton->setEnabled(idle && m_linkConnected);
    m_advanceButton->setEnabled(m_manual && busy && !uploading && m_phase != Phase::Recovery);
    m_finishButton->setEnabled(m_manual && busy && !uploading);
    m_cancelButton->setEnabled(busy && !uploading);

    m_baselineSpin->setEnabled(idle && !m_manual);
    m_exposureSpin->setEnabled(idle && !m_manual);
    m_recoverySpin->setEnabled(idle && !m_manual);
    m_manualCheck->setEnabled(idle);

    m_batchCombo->setEnabled(idle);
    m_newBatchButton->setEnabled(idle);
    m_refreshBatchesButton->setEnabled(idle);
    m_freshnessCombo->setEnabled(idle);
    m_edibilityCombo->setEnabled(idle);
    m_storageSpin->setEnabled(idle);
    m_scoreSpin->setEnabled(idle);
    m_noteEdit->setEnabled(idle);

    m_startButton->setText(busy ? (uploading ? QStringLiteral("上传中…") : QStringLiteral("录制中…"))
                               : QStringLiteral("开始录制"));
}

// ---------------------------------------------------------------- 主题

void DatasetPage::applyTheme(bool dark)
{
    m_dark = dark;
    // 数值与结果用主题文字色，避免深色模式下看不见
    const QString ink = dark ? QStringLiteral("#F5F7FA") : QStringLiteral("#101828");
    if (m_liveLine) {
        m_liveLine->setStyleSheet(QStringLiteral("color:%1; font-size:13px; font-weight:650;").arg(ink));
    }
    if (m_phaseLabel) {
        m_phaseLabel->setStyleSheet(QStringLiteral("color:%1;font-size:12px;font-weight:600;").arg(ink));
    }
    if (m_resultCode && !m_resultCode->text().isEmpty()) {
        m_resultCode->setStyleSheet(QStringLiteral("color:%1;font-size:13px;font-weight:650;").arg(ink));
    }
    // 已显示的胶囊 / 结果提示按新主题重上一遍色
    if (m_statusPill) {
        setStatusPill(m_statusPill->text(), m_statusPillKind);
    }
    updateLiveValues();
}

// ---------------------------------------------------------------- 验收钩子

void DatasetPage::configureForScriptedRun(const QString &token, int batchId, const QString &apiUrl,
                                          int baselineSec, int exposureSec, int recoverySec)
{
    // 验收参数只作用于本次运行，不能触发 valueChanged -> saveSettings()
    const QSignalBlocker blockBaseline(m_baselineSpin);
    const QSignalBlocker blockExposure(m_exposureSpin);
    const QSignalBlocker blockRecovery(m_recoverySpin);
    const QSignalBlocker blockManual(m_manualCheck);
    m_scriptedMode = true;

    if (!apiUrl.isEmpty())
        m_urlEdit->setText(apiUrl);
    if (!token.isEmpty())
        m_tokenEdit->setText(token);
    m_client->setBaseUrl(m_urlEdit->text());
    m_client->setToken(m_tokenEdit->text());

    m_baselineSpin->setValue(qMax(0, baselineSec));
    m_exposureSpin->setValue(qMax(0, exposureSec));
    m_recoverySpin->setValue(qMax(0, recoverySec));
    m_manualCheck->setChecked(false);
    m_manual = false;

    if (batchId > 0) {
        // 批次列表可能尚未返回：记下目标 id，等 onBatches() 时自动选中
        m_scriptedBatchId = batchId;
        const int index = m_batchCombo->findData(batchId);
        if (index >= 0)
            m_batchCombo->setCurrentIndex(index);
    }
    m_scriptedDone = false;
    refreshBatches();
}

bool DatasetPage::startScriptedRecording()
{
    if (m_batchCombo->count() > 0 && currentBatchId() <= 0)
        m_batchCombo->setCurrentIndex(0);
    if (currentBatchId() <= 0 || !m_linkConnected)
        return false;
    startRecording();
    return m_phase != Phase::Idle;
}

void DatasetPage::flushQueueNow()
{
    m_client->flushQueue();
}

QString DatasetPage::queueDirPath() const
{
    return m_client->queueDir();
}

int DatasetPage::queuePending() const
{
    return m_client->pendingCount();
}
