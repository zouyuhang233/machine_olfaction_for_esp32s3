#include "DatasetPage.h"

#include "DatasetClient.h"
#include "ModernCombo.h"
#include "MonitorPage.h"

#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDebug>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGraphicsOpacityEffect>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QMouseEvent>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QtMath>

namespace {

const QString kDefaultApi = QStringLiteral("https://zouyuhang.online/olfaction/api");
const QString kSiteUrl = QStringLiteral("https://zouyuhang.online/olfaction/");
constexpr int kMinMultiStages = 2;
constexpr int kMaxMultiStages = 8;
constexpr int kMaxPhotos = 12;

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

QString categoryLabel(const QString &code)
{
    if (code == QStringLiteral("meat")) return QStringLiteral("肉类");
    if (code == QStringLiteral("fruit")) return QStringLiteral("水果");
    if (code == QStringLiteral("vegetable")) return QStringLiteral("蔬菜");
    if (code == QStringLiteral("blank")) return QStringLiteral("空白对照");
    if (code == QStringLiteral("mixed")) return QStringLiteral("混合");
    return code;
}

QString envDomainBaseLabel(const QString &code)
{
    if (code == QStringLiteral("fridge_4c")) return QStringLiteral("冰箱存储");
    if (code == QStringLiteral("room_25c")) return QStringLiteral("常温存储");
    return code;
}

QString formatBatchEnv(const QJsonObject &batch)
{
    const QString note = batch.value(QStringLiteral("origin_note")).toString();
    if (!note.isEmpty()) {
        static const QRegularExpression envRe(QStringLiteral("环境[：:]\\s*([^；;\\n]+)"));
        const QRegularExpressionMatch m = envRe.match(note);
        if (m.hasMatch()) {
            const QString extracted = m.captured(1).trimmed();
            if (!extracted.isEmpty())
                return extracted;
        }
    }
    const QString base = envDomainBaseLabel(batch.value(QStringLiteral("env_domain")).toString());
    const QJsonValue targetT = batch.value(QStringLiteral("storage_temp_target_c"));
    if (targetT.isDouble()) {
        const QString tStr = QString::number(targetT.toDouble(), 'f', 1) + QStringLiteral("℃");
        return base.isEmpty() ? tStr : (base + QStringLiteral(" ") + tStr);
    }
    return base.isEmpty() ? QStringLiteral("未标注环境") : base;
}

QString phaseDisplayName(const QString &phase)
{
    if (phase == QStringLiteral("baseline")) return QStringLiteral("基线");
    if (phase == QStringLiteral("recovery")) return QStringLiteral("恢复");
    return QStringLiteral("暴露");
}

bool isSupportedImagePath(const QString &path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    return ext == QStringLiteral("jpg") || ext == QStringLiteral("jpeg")
        || ext == QStringLiteral("png") || ext == QStringLiteral("webp")
        || ext == QStringLiteral("gif");
}

bool isJsonFilePath(const QString &path)
{
    return QFileInfo(path).suffix().toLower() == QStringLiteral("json");
}

QString stripMarkdownJsonFence(QString text)
{
    text = text.trimmed();
    if (text.startsWith(QStringLiteral("```"))) {
        const int nl = text.indexOf(QLatin1Char('\n'));
        if (nl >= 0)
            text = text.mid(nl + 1);
        if (text.endsWith(QStringLiteral("```")))
            text.chop(3);
        text = text.trimmed();
    }
    return text;
}

bool parseTestConfigText(const QString &raw, QJsonObject *outObj, QString *errOut)
{
    const QString cleaned = stripMarkdownJsonFence(raw);
    if (cleaned.isEmpty()) {
        if (errOut) *errOut = QStringLiteral("请输入或粘贴测试配置 JSON");
        return false;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(cleaned.toUtf8(), &pe);
    if (pe.error != QJsonParseError::NoError) {
        if (errOut) {
            *errOut = QStringLiteral("JSON 语法错误（位置 %1）：%2")
                          .arg(pe.offset)
                          .arg(pe.errorString());
        }
        return false;
    }
    if (!doc.isObject()) {
        if (errOut) *errOut = QStringLiteral("顶层必须是 JSON 对象（形如 { \"batch_code\": ... }）");
        return false;
    }
    if (outObj)
        *outObj = doc.object();
    return true;
}

bool looksLikeTestConfigObject(const QJsonObject &obj)
{
    static const QStringList kKnownKeys = {
        QStringLiteral("batch"), QStringLiteral("batch_code"), QStringLiteral("batch_id"),
        QStringLiteral("freshness"), QStringLiteral("freshness_label"),
        QStringLiteral("edibility"), QStringLiteral("edibility_label"),
        QStringLiteral("storage_days"), QStringLiteral("storage_hours"),
        QStringLiteral("sensory_score"), QStringLiteral("score"),
        QStringLiteral("note"), QStringLiteral("notes"), QStringLiteral("remark"),
        QStringLiteral("record_mode"), QStringLiteral("mode"),
        QStringLiteral("manual_mode"), QStringLiteral("manual"),
        QStringLiteral("baseline_s"), QStringLiteral("exposure_s"), QStringLiteral("recovery_s"),
        QStringLiteral("single_phase"), QStringLiteral("single_seconds"), QStringLiteral("stages"),
        QStringLiteral("heater_profile"), QStringLiteral("heater"),
    };
    for (const QString &k : kKnownKeys) {
        if (obj.contains(k))
            return true;
    }
    return false;
}

QString normalizeFreshnessCode(const QString &raw)
{
    const QString s = raw.trimmed().toLower();
    if (s == QStringLiteral("fresh") || s == QStringLiteral("新鲜")) return QStringLiteral("fresh");
    if (s == QStringLiteral("sub_fresh") || s == QStringLiteral("subfresh")
        || s == QStringLiteral("次新鲜") || s == QStringLiteral("较新鲜") || s == QStringLiteral("一般"))
        return QStringLiteral("sub_fresh");
    if (s == QStringLiteral("spoiled") || s == QStringLiteral("rotten")
        || s == QStringLiteral("腐败") || s == QStringLiteral("变质") || s == QStringLiteral("已变质"))
        return QStringLiteral("spoiled");
    if (s == QStringLiteral("na") || s == QStringLiteral("none")
        || s == QStringLiteral("不适用") || s == QStringLiteral("无"))
        return QStringLiteral("na");
    return {};
}

QString normalizeEdibilityCode(const QString &raw)
{
    const QString s = raw.trimmed().toLower();
    if (s == QStringLiteral("edible") || s == QStringLiteral("可食用")) return QStringLiteral("edible");
    if (s == QStringLiteral("eat_soon") || s == QStringLiteral("eatsoon")
        || s == QStringLiteral("尽快食用"))
        return QStringLiteral("eat_soon");
    if (s == QStringLiteral("inedible") || s == QStringLiteral("不可食用"))
        return QStringLiteral("inedible");
    if (s == QStringLiteral("na") || s == QStringLiteral("none")
        || s == QStringLiteral("不适用") || s == QStringLiteral("无"))
        return QStringLiteral("na");
    return {};
}

QString normalizePhaseCode(const QString &raw)
{
    const QString s = raw.trimmed().toLower();
    if (s == QStringLiteral("baseline") || s == QStringLiteral("基线") || s == QStringLiteral("静置基线"))
        return QStringLiteral("baseline");
    if (s == QStringLiteral("recovery") || s == QStringLiteral("恢复") || s == QStringLiteral("吹扫恢复"))
        return QStringLiteral("recovery");
    if (s == QStringLiteral("exposure") || s == QStringLiteral("暴露") || s == QStringLiteral("连续暴露"))
        return QStringLiteral("exposure");
    return {};
}

QString normalizeRecordModeCode(const QString &raw)
{
    const QString s = raw.trimmed().toLower();
    if (s == QStringLiteral("single") || s == QStringLiteral("单阶段") || s == QStringLiteral("1"))
        return QStringLiteral("single");
    if (s == QStringLiteral("three") || s == QStringLiteral("三阶段") || s == QStringLiteral("3"))
        return QStringLiteral("three");
    if (s == QStringLiteral("multi") || s == QStringLiteral("多阶段"))
        return QStringLiteral("multi");
    return {};
}

QString normalizeHeaterProfileCode(const QString &raw)
{
    const QString s = raw.trimmed().toLower();
    if (s.isEmpty()) return {};
    if (s.contains(QStringLiteral("6step")) || s.contains(QStringLiteral("6步"))
        || s.contains(QStringLiteral("180_220")))
        return QStringLiteral("tm_6step_180_220_260_300_340_380");
    if (s.contains(QStringLiteral("4step")) || s.contains(QStringLiteral("4步"))
        || s.contains(QStringLiteral("200_260")))
        return QStringLiteral("tm_4step_200_260_320_380");
    if (s.contains(QStringLiteral("fixed")) || s.contains(QStringLiteral("300c"))
        || s.contains(QStringLiteral("单点")))
        return QStringLiteral("fixed_300c_100ms");
    return {};
}

QString buildJsonPreviewSummary(const QJsonObject &obj)
{
    QStringList parts;
    if (obj.contains(QStringLiteral("batch_code")))
        parts << QStringLiteral("批次 %1").arg(obj.value(QStringLiteral("batch_code")).toString());
    else if (obj.contains(QStringLiteral("batch")))
        parts << QStringLiteral("批次 %1").arg(obj.value(QStringLiteral("batch")).toString());
    else if (obj.value(QStringLiteral("batch_id")).toInt() > 0)
        parts << QStringLiteral("批次 #%1").arg(obj.value(QStringLiteral("batch_id")).toInt());

    const QString fRaw = obj.contains(QStringLiteral("freshness"))
        ? obj.value(QStringLiteral("freshness")).toString()
        : obj.value(QStringLiteral("freshness_label")).toString();
    if (!fRaw.isEmpty())
        parts << QStringLiteral("新鲜度 %1").arg(fRaw);

    if (obj.contains(QStringLiteral("storage_days")) && obj.value(QStringLiteral("storage_days")).isDouble())
        parts << QStringLiteral("存放 %1 天").arg(QString::number(obj.value(QStringLiteral("storage_days")).toDouble(), 'f', 1));
    else if (obj.contains(QStringLiteral("storage_hours")) && obj.value(QStringLiteral("storage_hours")).isDouble())
        parts << QStringLiteral("存放 %1 h").arg(QString::number(obj.value(QStringLiteral("storage_hours")).toDouble(), 'f', 1));

    const QString mRaw = obj.contains(QStringLiteral("record_mode"))
        ? obj.value(QStringLiteral("record_mode")).toString()
        : obj.value(QStringLiteral("mode")).toString();
    const QString mNorm = normalizeRecordModeCode(mRaw);
    if (mNorm == QStringLiteral("single"))
        parts << QStringLiteral("单阶段");
    else if (mNorm == QStringLiteral("multi"))
        parts << QStringLiteral("多阶段(%1段)").arg(obj.value(QStringLiteral("stages")).toArray().size());
    else if (mNorm == QStringLiteral("three") || obj.contains(QStringLiteral("baseline_s"))
             || obj.contains(QStringLiteral("exposure_s")) || obj.contains(QStringLiteral("recovery_s")))
        parts << QStringLiteral("三阶段");

    const QString hRaw = obj.contains(QStringLiteral("heater_profile"))
        ? obj.value(QStringLiteral("heater_profile")).toString()
        : obj.value(QStringLiteral("heater")).toString();
    const QString hNorm = normalizeHeaterProfileCode(hRaw);
    if (hNorm.startsWith(QStringLiteral("tm_6step")))
        parts << QStringLiteral("6步温调");
    else if (hNorm.startsWith(QStringLiteral("tm_4step")))
        parts << QStringLiteral("4步温调");
    else if (hNorm.startsWith(QStringLiteral("fixed")))
        parts << QStringLiteral("单点300°C");

    if (obj.contains(QStringLiteral("note")) || obj.contains(QStringLiteral("notes"))
        || obj.contains(QStringLiteral("remark")))
        parts << QStringLiteral("含备注");

    return parts.isEmpty() ? QStringLiteral("JSON 格式有效（未识别到已知表单字段）")
                           : (QStringLiteral("将自动填入：") + parts.join(QStringLiteral(" · ")));
}

QString guessFoodSubCode(const QString &subName)
{
    const QString n = subName.trimmed().toLower();
    if (n.isEmpty()) return {};
    if (n.contains(QStringLiteral("苹果"))) return QStringLiteral("apple");
    if (n.contains(QStringLiteral("脐橙")) || n.contains(QStringLiteral("橙"))) return QStringLiteral("orange");
    if (n.contains(QStringLiteral("橘")) || n.contains(QStringLiteral("柑"))) return QStringLiteral("tangerine");
    if (n.contains(QStringLiteral("香蕉"))) return QStringLiteral("banana");
    if (n.contains(QStringLiteral("草莓"))) return QStringLiteral("strawberry");
    if (n.contains(QStringLiteral("葡萄"))) return QStringLiteral("grape");
    if (n.contains(QStringLiteral("梨"))) return QStringLiteral("pear");
    if (n.contains(QStringLiteral("桃"))) return QStringLiteral("peach");
    if (n.contains(QStringLiteral("芒果"))) return QStringLiteral("mango");
    if (n.contains(QStringLiteral("番茄")) || n.contains(QStringLiteral("西红柿"))) return QStringLiteral("tomato");
    if (n.contains(QStringLiteral("猪肉")) || n.contains(QStringLiteral("五花")) || n.contains(QStringLiteral("里脊"))) return QStringLiteral("pork");
    if (n.contains(QStringLiteral("牛肉"))) return QStringLiteral("beef");
    if (n.contains(QStringLiteral("鸡肉")) || n.contains(QStringLiteral("鸡胸"))) return QStringLiteral("chicken");
    if (n.contains(QStringLiteral("鱼"))) return QStringLiteral("fish");
    if (n.contains(QStringLiteral("虾"))) return QStringLiteral("shrimp");
    if (n.contains(QStringLiteral("生菜"))) return QStringLiteral("lettuce");
    if (n.contains(QStringLiteral("白菜")) || n.contains(QStringLiteral("青菜"))) return QStringLiteral("greens");
    if (n.contains(QStringLiteral("黄瓜"))) return QStringLiteral("cucumber");
    if (n.contains(QStringLiteral("空气")) || n.contains(QStringLiteral("空白"))) return QStringLiteral("air");
    return {};
}

// 支持拖拽文件、点击浏览、以及 Ctrl+V 粘贴截图的实测照片管理弹窗
class PhotoDropDialog : public QDialog
{
public:
    PhotoDropDialog(const QStringList &initialPaths, bool dark, int maxPhotos, QWidget *parent = nullptr)
        : QDialog(parent)
        , m_paths(initialPaths)
        , m_dark(dark)
        , m_maxPhotos(maxPhotos)
    {
        setWindowTitle(QStringLiteral("添加实测照片"));
        setMinimumSize(540, 440);
        setAcceptDrops(true);

        const QString bg = dark ? QStringLiteral("#141922") : QStringLiteral("#FFFFFF");
        const QString ink = dark ? QStringLiteral("#F5F7FA") : QStringLiteral("#101828");
        const QString muted = dark ? QStringLiteral("#98A2B3") : QStringLiteral("#667085");
        setStyleSheet(QStringLiteral("QDialog { background:%1; color:%2; }").arg(bg, ink));

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(20, 18, 20, 18);
        root->setSpacing(12);

        auto *title = new QLabel(QStringLiteral("添加实测现场照片"), this);
        title->setObjectName(QStringLiteral("sectionTitle"));
        root->addWidget(title);

        auto *subtitle = new QLabel(
            QStringLiteral("记录食材状态、摆放位置或设备环境 · 样本上传时自动一并同步到网站"),
            this);
        subtitle->setObjectName(QStringLiteral("mutedText"));
        subtitle->setStyleSheet(QStringLiteral("color:%1; font-size:12px;").arg(muted));
        root->addWidget(subtitle);

        // 大号圆角虚线拖拽区
        m_dropZone = new QFrame(this);
        m_dropZone->setMinimumHeight(148);
        m_dropZone->setCursor(Qt::PointingHandCursor);
        m_dropZone->installEventFilter(this);

        auto *dzLay = new QVBoxLayout(m_dropZone);
        dzLay->setContentsMargins(20, 18, 20, 18);
        dzLay->setSpacing(6);
        dzLay->setAlignment(Qt::AlignCenter);

        auto *dzIcon = new QLabel(QStringLiteral("拖入图片"), m_dropZone);
        dzIcon->setAlignment(Qt::AlignCenter);
        dzIcon->setStyleSheet(QStringLiteral("color:%1; font-size:16px; font-weight:650; background:transparent; border:none;")
                                  .arg(ink));
        dzLay->addWidget(dzIcon);

        auto *dzHint = new QLabel(
            QStringLiteral("直接将 JPG / PNG / WebP / GIF 拖到此处，或点击选择文件（支持 Ctrl+V 粘贴截图）"),
            m_dropZone);
        dzHint->setAlignment(Qt::AlignCenter);
        dzHint->setWordWrap(true);
        dzHint->setStyleSheet(QStringLiteral("color:%1; font-size:12px; background:transparent; border:none;")
                                  .arg(muted));
        dzLay->addWidget(dzHint);

        auto *pasteRow = new QHBoxLayout;
        pasteRow->setSpacing(8);
        pasteRow->setAlignment(Qt::AlignCenter);
        auto *browseBtn = new QPushButton(QStringLiteral("选择文件"), m_dropZone);
        browseBtn->setObjectName(QStringLiteral("secondaryButton"));
        browseBtn->setFixedHeight(32);
        browseBtn->setCursor(Qt::PointingHandCursor);
        connect(browseBtn, &QPushButton::clicked, this, &PhotoDropDialog::browseFiles);
        pasteRow->addWidget(browseBtn);

        auto *pasteBtn = new QPushButton(QStringLiteral("粘贴剪贴板图片"), m_dropZone);
        pasteBtn->setObjectName(QStringLiteral("ghostButton"));
        pasteBtn->setFixedHeight(32);
        pasteBtn->setCursor(Qt::PointingHandCursor);
        connect(pasteBtn, &QPushButton::clicked, this, &PhotoDropDialog::pasteFromClipboard);
        pasteRow->addWidget(pasteBtn);
        dzLay->addLayout(pasteRow);

        root->addWidget(m_dropZone);
        applyDropZoneStyle(false);

        // 状态与数量提示
        auto *metaRow = new QHBoxLayout;
        m_countLabel = new QLabel(this);
        m_countLabel->setStyleSheet(QStringLiteral("color:%1; font-size:12px; font-weight:600;").arg(muted));
        metaRow->addWidget(m_countLabel);
        metaRow->addStretch();
        m_clearBtn = new QPushButton(QStringLiteral("清空全部"), this);
        m_clearBtn->setObjectName(QStringLiteral("ghostButton"));
        m_clearBtn->setFixedHeight(28);
        m_clearBtn->setCursor(Qt::PointingHandCursor);
        connect(m_clearBtn, &QPushButton::clicked, this, [this]() {
            m_paths.clear();
            rebuildGrid();
        });
        metaRow->addWidget(m_clearBtn);
        root->addLayout(metaRow);

        // 缩略图滚动网格
        auto *scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setMinimumHeight(140);
        scroll->setStyleSheet(QStringLiteral(
            "QScrollArea { background:transparent; border:none; }"
            "QScrollArea > QWidget > QWidget { background:transparent; }"));
        m_gridHost = new QWidget(scroll);
        m_grid = new QGridLayout(m_gridHost);
        m_grid->setContentsMargins(0, 2, 4, 2);
        m_grid->setHorizontalSpacing(10);
        m_grid->setVerticalSpacing(10);
        scroll->setWidget(m_gridHost);
        root->addWidget(scroll, 1);

        // 底部操作按钮
        auto *foot = new QHBoxLayout;
        foot->setSpacing(10);
        foot->addStretch();
        auto *cancelBtn = new QPushButton(QStringLiteral("取消"), this);
        cancelBtn->setObjectName(QStringLiteral("secondaryButton"));
        cancelBtn->setFixedHeight(36);
        cancelBtn->setCursor(Qt::PointingHandCursor);
        connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
        foot->addWidget(cancelBtn);

        m_okBtn = new QPushButton(QStringLiteral("确认添加"), this);
        m_okBtn->setObjectName(QStringLiteral("primaryButton"));
        m_okBtn->setFixedHeight(36);
        m_okBtn->setMinimumWidth(116);
        m_okBtn->setCursor(Qt::PointingHandCursor);
        connect(m_okBtn, &QPushButton::clicked, this, &QDialog::accept);
        foot->addWidget(m_okBtn);
        root->addLayout(foot);

        auto *pasteShortcut = new QShortcut(QKeySequence::Paste, this);
        connect(pasteShortcut, &QShortcut::activated, this, &PhotoDropDialog::pasteFromClipboard);

        rebuildGrid();
    }

    QStringList selectedPaths() const { return m_paths; }

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override
    {
        if (obj == m_dropZone && ev->type() == QEvent::MouseButtonRelease) {
            auto *me = static_cast<QMouseEvent *>(ev);
            if (me->button() == Qt::LeftButton) {
                browseFiles();
                return true;
            }
        }
        return QDialog::eventFilter(obj, ev);
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (hasAcceptableImage(event->mimeData())) {
            event->acceptProposedAction();
            applyDropZoneStyle(true);
        } else {
            event->ignore();
        }
    }

    void dragLeaveEvent(QDragLeaveEvent *) override
    {
        applyDropZoneStyle(false);
    }

    void dropEvent(QDropEvent *event) override
    {
        applyDropZoneStyle(false);
        const QMimeData *mime = event->mimeData();
        if (!mime) {
            event->ignore();
            return;
        }
        int added = 0;
        if (mime->hasUrls()) {
            for (const QUrl &url : mime->urls()) {
                if (!url.isLocalFile()) continue;
                const QString path = url.toLocalFile();
                if (isSupportedImagePath(path)) {
                    addPath(path);
                    ++added;
                }
            }
        } else if (mime->hasImage()) {
            const QImage img = qvariant_cast<QImage>(mime->imageData());
            if (!img.isNull() && saveTempImage(img))
                ++added;
        }
        if (added > 0) {
            event->acceptProposedAction();
            rebuildGrid();
        } else {
            event->ignore();
        }
    }

private:
    bool hasAcceptableImage(const QMimeData *mime) const
    {
        if (!mime) return false;
        if (mime->hasImage()) return true;
        if (!mime->hasUrls()) return false;
        for (const QUrl &url : mime->urls()) {
            if (url.isLocalFile() && isSupportedImagePath(url.toLocalFile()))
                return true;
        }
        return false;
    }

    void addPath(const QString &path)
    {
        if (m_paths.size() >= m_maxPhotos || m_paths.contains(path))
            return;
        m_paths.append(path);
    }

    bool saveTempImage(const QImage &img)
    {
        if (m_paths.size() >= m_maxPhotos)
            return false;
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
            + QStringLiteral("/clipboard_photos");
        QDir().mkpath(dir);
        const QString path = QStringLiteral("%1/paste_%2.png")
                                 .arg(dir, QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz")));
        if (!img.save(path, "PNG"))
            return false;
        addPath(path);
        return true;
    }

    void browseFiles()
    {
        const QStringList picked = QFileDialog::getOpenFileNames(
            this,
            QStringLiteral("选择本次测试的实拍照片"),
            QString(),
            QStringLiteral("图片文件 (*.jpg *.jpeg *.png *.webp *.gif)"));
        if (picked.isEmpty())
            return;
        for (const QString &p : picked)
            addPath(p);
        rebuildGrid();
    }

    void pasteFromClipboard()
    {
        const QClipboard *cb = QGuiApplication::clipboard();
        if (!cb) return;
        const QMimeData *mime = cb->mimeData();
        if (mime && mime->hasUrls()) {
            int added = 0;
            for (const QUrl &u : mime->urls()) {
                if (u.isLocalFile() && isSupportedImagePath(u.toLocalFile())) {
                    addPath(u.toLocalFile());
                    ++added;
                }
            }
            if (added > 0) {
                rebuildGrid();
                return;
            }
        }
        const QImage img = cb->image();
        if (!img.isNull() && saveTempImage(img))
            rebuildGrid();
    }

    void applyDropZoneStyle(bool hovering)
    {
        QString border;
        QString bg;
        if (hovering) {
            border = m_dark ? QStringLiteral("#34D399") : QStringLiteral("#059669");
            bg = m_dark ? QStringLiteral("rgba(16, 185, 129, 0.12)") : QStringLiteral("rgba(5, 150, 105, 0.08)");
        } else {
            border = m_dark ? QStringLiteral("rgba(255, 255, 255, 0.22)") : QStringLiteral("#CBD5E1");
            bg = m_dark ? QStringLiteral("rgba(255, 255, 255, 0.03)") : QStringLiteral("#F8FAFC");
        }
        m_dropZone->setStyleSheet(QStringLiteral(
            "QFrame { background:%1; border:2px dashed %2; border-radius:14px; }").arg(bg, border));
    }

    void rebuildGrid()
    {
        while (QLayoutItem *item = m_grid->takeAt(0)) {
            if (QWidget *w = item->widget())
                w->deleteLater();
            delete item;
        }

        const int n = m_paths.size();
        m_countLabel->setText(QStringLiteral("已选照片：%1 / %2").arg(n).arg(m_maxPhotos));
        m_clearBtn->setVisible(n > 0);
        m_okBtn->setText(n > 0 ? QStringLiteral("确认添加（%1）").arg(n) : QStringLiteral("确定"));

        if (n == 0) {
            auto *empty = new QLabel(QStringLiteral("尚未添加图片，可拖入文件或点击上方按钮"), m_gridHost);
            empty->setAlignment(Qt::AlignCenter);
            empty->setStyleSheet(QStringLiteral("color:%1; font-size:12px; padding:24px;")
                                     .arg(m_dark ? QStringLiteral("#64748B") : QStringLiteral("#94A3B8")));
            m_grid->addWidget(empty, 0, 0, 1, 4);
            return;
        }

        constexpr int kCols = 4;
        for (int i = 0; i < n; ++i) {
            const QString path = m_paths[i];
            QFileInfo info(path);

            auto *card = new QFrame(m_gridHost);
            const QString cardBg = m_dark ? QStringLiteral("rgba(255,255,255,0.04)") : QStringLiteral("#F8FAFC");
            const QString cardBd = m_dark ? QStringLiteral("rgba(255,255,255,0.10)") : QStringLiteral("#E2E8F0");
            card->setStyleSheet(QStringLiteral(
                "QFrame { background:%1; border:1px solid %2; border-radius:10px; }").arg(cardBg, cardBd));
            auto *cl = new QVBoxLayout(card);
            cl->setContentsMargins(6, 6, 6, 6);
            cl->setSpacing(4);

            auto *thumb = new QLabel(card);
            thumb->setFixedSize(104, 72);
            thumb->setAlignment(Qt::AlignCenter);
            thumb->setStyleSheet(QStringLiteral("border:none; border-radius:6px; background:rgba(0,0,0,0.06);"));
            QPixmap pm(path);
            if (!pm.isNull()) {
                thumb->setPixmap(pm.scaled(thumb->size() * 2, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                                     .scaled(thumb->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            }
            cl->addWidget(thumb, 0, Qt::AlignHCenter);

            auto *bottom = new QHBoxLayout;
            bottom->setContentsMargins(0, 0, 0, 0);
            bottom->setSpacing(4);
            auto *name = new QLabel(info.fileName(), card);
            name->setToolTip(path);
            name->setMaximumWidth(78);
            name->setStyleSheet(QStringLiteral("border:none; font-size:10.5px; color:%1;")
                                    .arg(m_dark ? QStringLiteral("#CBD5E1") : QStringLiteral("#475469")));
            bottom->addWidget(name, 1);

            auto *rm = new QPushButton(QStringLiteral("×"), card);
            rm->setFixedSize(20, 20);
            rm->setCursor(Qt::PointingHandCursor);
            rm->setStyleSheet(QStringLiteral(
                "QPushButton { border:none; border-radius:10px; background:rgba(225,29,72,0.12);"
                " color:#E11D48; font-size:12px; font-weight:700; }"
                "QPushButton:hover { background:#E11D48; color:#FFFFFF; }"));
            connect(rm, &QPushButton::clicked, this, [this, i]() {
                if (i >= 0 && i < m_paths.size()) {
                    m_paths.removeAt(i);
                    rebuildGrid();
                }
            });
            bottom->addWidget(rm);
            cl->addLayout(bottom);

            m_grid->addWidget(card, i / kCols, i % kCols);
        }
    }

    QStringList m_paths;
    bool m_dark = false;
    int m_maxPhotos = 12;
    QFrame *m_dropZone = nullptr;
    QLabel *m_countLabel = nullptr;
    QPushButton *m_clearBtn = nullptr;
    QPushButton *m_okBtn = nullptr;
    QWidget *m_gridHost = nullptr;
    QGridLayout *m_grid = nullptr;
};

// 支持粘贴、拖入 .json 文件、剪贴板自动识别与实时预览的测试配置 JSON 注入弹窗
class JsonInjectDialog : public QDialog
{
public:
    JsonInjectDialog(const QString &initialText, const QJsonObject &currentConfig, bool dark,
                     QWidget *parent = nullptr)
        : QDialog(parent)
        , m_currentConfig(currentConfig)
        , m_dark(dark)
    {
        setWindowTitle(QStringLiteral("JSON 一键注入测试配置"));
        setMinimumSize(580, 520);
        setAcceptDrops(true);

        const QString bg = dark ? QStringLiteral("#141922") : QStringLiteral("#FFFFFF");
        const QString ink = dark ? QStringLiteral("#F5F7FA") : QStringLiteral("#101828");
        const QString muted = dark ? QStringLiteral("#98A2B3") : QStringLiteral("#667085");

        setStyleSheet(QStringLiteral("QDialog { background:%1; color:%2; }").arg(bg, ink));

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(20, 18, 20, 18);
        root->setSpacing(10);

        auto *title = new QLabel(QStringLiteral("JSON 一键注入测试配置"), this);
        title->setObjectName(QStringLiteral("sectionTitle"));
        root->addWidget(title);

        auto *subtitle = new QLabel(
            QStringLiteral("粘贴或拖入 .json 文件（自动去除 ```json 围栏），一键填好批次、标注、备注、阶段与加热模式"),
            this);
        subtitle->setWordWrap(true);
        subtitle->setStyleSheet(QStringLiteral("color:%1; font-size:12px;").arg(muted));
        root->addWidget(subtitle);

        // 顶部快捷工具栏
        auto *tools = new QHBoxLayout;
        tools->setSpacing(8);

        auto *pasteBtn = new QPushButton(QStringLiteral("粘贴剪贴板"), this);
        pasteBtn->setObjectName(QStringLiteral("secondaryButton"));
        pasteBtn->setFixedHeight(30);
        pasteBtn->setCursor(Qt::PointingHandCursor);
        connect(pasteBtn, &QPushButton::clicked, this, [this]() {
            if (const QClipboard *cb = QGuiApplication::clipboard()) {
                const QString txt = cb->text().trimmed();
                if (!txt.isEmpty()) {
                    m_loadedFileName.clear();
                    m_editor->setPlainText(txt);
                }
            }
        });
        tools->addWidget(pasteBtn);

        auto *openBtn = new QPushButton(QStringLiteral("选择 .json 文件"), this);
        openBtn->setObjectName(QStringLiteral("ghostButton"));
        openBtn->setFixedHeight(30);
        openBtn->setCursor(Qt::PointingHandCursor);
        connect(openBtn, &QPushButton::clicked, this, &JsonInjectDialog::pickJsonFile);
        tools->addWidget(openBtn);

        auto *copyCurBtn = new QPushButton(QStringLiteral("复制当前配置"), this);
        copyCurBtn->setObjectName(QStringLiteral("ghostButton"));
        copyCurBtn->setFixedHeight(30);
        copyCurBtn->setCursor(Qt::PointingHandCursor);
        copyCurBtn->setToolTip(QStringLiteral("将当前页面已填的参数导出为 JSON 并复制到剪贴板"));
        connect(copyCurBtn, &QPushButton::clicked, this, [this]() {
            const QString txt = QString::fromUtf8(
                QJsonDocument(m_currentConfig).toJson(QJsonDocument::Indented));
            if (QClipboard *cb = QGuiApplication::clipboard())
                cb->setText(txt);
            m_loadedFileName.clear();
            m_editor->setPlainText(txt);
            setStatusText(QStringLiteral("已导出当前配置并复制到剪贴板"), QStringLiteral("ok"));
        });
        tools->addWidget(copyCurBtn);

        auto *sampleBtn = new QPushButton(QStringLiteral("填入示例"), this);
        sampleBtn->setObjectName(QStringLiteral("ghostButton"));
        sampleBtn->setFixedHeight(30);
        sampleBtn->setCursor(Qt::PointingHandCursor);
        connect(sampleBtn, &QPushButton::clicked, this, [this]() {
            m_loadedFileName.clear();
            m_editor->setPlainText(QStringLiteral(
                "{\n"
                "  \"batch_code\": \"FRUIT-ORANGE-20261220161532-ZL\",\n"
                "  \"freshness\": \"sub_fresh\",\n"
                "  \"edibility\": \"eat_soon\",\n"
                "  \"storage_days\": 22.0,\n"
                "  \"sensory_score\": 3,\n"
                "  \"note\": \"整果2颗，12/2购常温存放22天，保鲜盒蓄气5min，探头距盒口6-8cm\",\n"
                "  \"record_mode\": \"three\",\n"
                "  \"manual_mode\": true,\n"
                "  \"baseline_s\": 60,\n"
                "  \"exposure_s\": 150,\n"
                "  \"recovery_s\": 180,\n"
                "  \"heater_profile\": \"tm_6step\"\n"
                "}"));
        });
        tools->addWidget(sampleBtn);
        tools->addStretch();
        root->addLayout(tools);

        // 虚线文件拖拽区（点击可选文件，拖入整个弹窗任意区域均自动高亮接管）
        m_dropZone = new QFrame(this);
        m_dropZone->setFixedHeight(58);
        m_dropZone->setCursor(Qt::PointingHandCursor);
        m_dropZone->installEventFilter(this);

        auto *dzLay = new QHBoxLayout(m_dropZone);
        dzLay->setContentsMargins(16, 10, 16, 10);
        dzLay->setSpacing(10);
        dzLay->setAlignment(Qt::AlignCenter);

        m_dropHint = new QLabel(
            QStringLiteral("将 .json 配置文件拖入此处或下方窗口 · 点击也可选择文件"),
            m_dropZone);
        m_dropHint->setAlignment(Qt::AlignCenter);
        m_dropHint->setStyleSheet(QStringLiteral("background:transparent; border:none; font-size:12.5px; font-weight:600; color:%1;")
                                      .arg(muted));
        dzLay->addWidget(m_dropHint);
        root->addWidget(m_dropZone);

        // JSON 编辑器（关闭自身 acceptDrops，确保拖入编辑器区域也由弹窗统一读取 .json 文件）
        m_editor = new QPlainTextEdit(this);
        m_editor->setAcceptDrops(false);
        if (m_editor->viewport())
            m_editor->viewport()->setAcceptDrops(false);
        m_editor->setPlaceholderText(QStringLiteral(
            "在此粘贴测试配置 JSON，或直接把 .json 文件拖进窗口…\n"
            "支持字段：batch_code / freshness / edibility / storage_days / storage_hours\n"
            "sensory_score / note / record_mode / manual_mode / baseline_s / exposure_s / recovery_s / stages / heater_profile"));
        m_editor->setTabStopDistance(24);
        connect(m_editor, &QPlainTextEdit::textChanged, this, &JsonInjectDialog::revalidate);
        root->addWidget(m_editor, 1);

        applyDragHighlight(false);

        // 实时解析预览条
        m_statusLabel = new QLabel(this);
        m_statusLabel->setWordWrap(true);
        m_statusLabel->setMinimumHeight(22);
        root->addWidget(m_statusLabel);

        // 底部按钮
        auto *foot = new QHBoxLayout;
        foot->setSpacing(10);
        auto *shortcutHint = new QLabel(QStringLiteral("Ctrl+Enter 快速注入"), this);
        shortcutHint->setStyleSheet(QStringLiteral("color:%1; font-size:11px;").arg(muted));
        foot->addWidget(shortcutHint);
        foot->addStretch();

        auto *cancelBtn = new QPushButton(QStringLiteral("取消"), this);
        cancelBtn->setObjectName(QStringLiteral("secondaryButton"));
        cancelBtn->setFixedHeight(36);
        cancelBtn->setCursor(Qt::PointingHandCursor);
        connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
        foot->addWidget(cancelBtn);

        m_applyBtn = new QPushButton(QStringLiteral("一键注入"), this);
        m_applyBtn->setObjectName(QStringLiteral("primaryButton"));
        m_applyBtn->setFixedHeight(36);
        m_applyBtn->setMinimumWidth(116);
        m_applyBtn->setCursor(Qt::PointingHandCursor);
        connect(m_applyBtn, &QPushButton::clicked, this, &JsonInjectDialog::tryAccept);
        foot->addWidget(m_applyBtn);
        root->addLayout(foot);

        auto *submitShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Return")), this);
        connect(submitShortcut, &QShortcut::activated, this, &JsonInjectDialog::tryAccept);
        auto *submitShortcut2 = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Enter")), this);
        connect(submitShortcut2, &QShortcut::activated, this, &JsonInjectDialog::tryAccept);

        // 自动预填：优先传入文本，否则智能识别剪贴板里的合法测试配置 JSON
        if (!initialText.trimmed().isEmpty()) {
            m_editor->setPlainText(initialText.trimmed());
        } else if (const QClipboard *cb = QGuiApplication::clipboard()) {
            const QString cbText = cb->text().trimmed();
            QJsonObject parsed;
            if (!cbText.isEmpty() && parseTestConfigText(cbText, &parsed, nullptr)
                && looksLikeTestConfigObject(parsed)) {
                m_editor->setPlainText(stripMarkdownJsonFence(cbText));
                setStatusText(QStringLiteral("已自动识别剪贴板 JSON · ") + buildJsonPreviewSummary(parsed),
                              QStringLiteral("ok"));
                m_parsedObj = parsed;
                m_valid = true;
                m_applyBtn->setEnabled(true);
                return;
            }
        }
        revalidate();
    }

    QJsonObject parsedObject() const { return m_parsedObj; }

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override
    {
        if (obj == m_dropZone && ev->type() == QEvent::MouseButtonRelease) {
            auto *me = static_cast<QMouseEvent *>(ev);
            if (me->button() == Qt::LeftButton) {
                pickJsonFile();
                return true;
            }
        }
        return QDialog::eventFilter(obj, ev);
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (hasAcceptableDrop(event->mimeData())) {
            event->acceptProposedAction();
            applyDragHighlight(true);
        } else {
            event->ignore();
        }
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        if (hasAcceptableDrop(event->mimeData()))
            event->acceptProposedAction();
        else
            event->ignore();
    }

    void dragLeaveEvent(QDragLeaveEvent *) override
    {
        applyDragHighlight(false);
    }

    void dropEvent(QDropEvent *event) override
    {
        applyDragHighlight(false);
        const QMimeData *mime = event->mimeData();
        if (!mime) {
            event->ignore();
            return;
        }
        if (mime->hasUrls()) {
            for (const QUrl &u : mime->urls()) {
                if (!u.isLocalFile())
                    continue;
                const QString path = u.toLocalFile();
                if (isAcceptableJsonFile(path) && loadFromFile(path)) {
                    event->acceptProposedAction();
                    return;
                }
            }
        }
        if (mime->hasText()) {
            const QString txt = mime->text().trimmed();
            if (!txt.isEmpty()) {
                m_loadedFileName.clear();
                m_editor->setPlainText(txt);
                event->acceptProposedAction();
                return;
            }
        }
        event->ignore();
    }

private:
    static bool isAcceptableJsonFile(const QString &path)
    {
        const QFileInfo fi(path);
        if (!fi.isFile())
            return false;
        const QString ext = fi.suffix().toLower();
        return ext == QStringLiteral("json") || ext == QStringLiteral("txt");
    }

    bool hasAcceptableDrop(const QMimeData *mime) const
    {
        if (!mime)
            return false;
        if (mime->hasUrls()) {
            for (const QUrl &u : mime->urls()) {
                if (u.isLocalFile() && isAcceptableJsonFile(u.toLocalFile()))
                    return true;
            }
        }
        if (mime->hasText() && !mime->text().trimmed().isEmpty())
            return true;
        return false;
    }

    void applyDragHighlight(bool active)
    {
        const QString ink = m_dark ? QStringLiteral("#F5F7FA") : QStringLiteral("#101828");
        const QString muted = m_dark ? QStringLiteral("#98A2B3") : QStringLiteral("#667085");
        const QString accent = m_dark ? QStringLiteral("#4ADE9F") : QStringLiteral("#0E9F6E");
        const QString dzBg = active
            ? (m_dark ? QStringLiteral("rgba(74,222,159,0.12)") : QStringLiteral("rgba(14,159,110,0.08)"))
            : (m_dark ? QStringLiteral("rgba(255,255,255,0.03)") : QStringLiteral("#F8FAFC"));
        const QString dzBd = active
            ? accent
            : (m_dark ? QStringLiteral("rgba(255,255,255,0.18)") : QStringLiteral("#D0D5DD"));
        if (m_dropZone) {
            m_dropZone->setStyleSheet(QStringLiteral(
                "QFrame { background:%1; border:1.5px dashed %2; border-radius:10px; }").arg(dzBg, dzBd));
        }
        if (m_dropHint) {
            m_dropHint->setText(active
                ? QStringLiteral("松开鼠标，立即读取 JSON 配置文件")
                : QStringLiteral("将 .json 配置文件拖入此处或下方窗口 · 点击也可选择文件"));
            m_dropHint->setStyleSheet(QStringLiteral(
                "background:transparent; border:none; font-size:12.5px; font-weight:600; color:%1;")
                                          .arg(active ? accent : muted));
        }
        if (m_editor) {
            const QString editorBg = m_dark ? QStringLiteral("#0F131A") : QStringLiteral("#F8FAFC");
            const QString edBd = active
                ? accent
                : (m_dark ? QStringLiteral("rgba(255,255,255,0.12)") : QStringLiteral("#E4E7EC"));
            m_editor->setStyleSheet(QStringLiteral(
                "QPlainTextEdit { background:%1; color:%2; border:%3 solid %4; border-radius:10px;"
                " padding:10px 12px; font-family:'Cascadia Mono','Consolas','Microsoft YaHei UI',monospace;"
                " font-size:12px; }")
                                        .arg(editorBg, ink, active ? QStringLiteral("1.5px") : QStringLiteral("1px"), edBd));
        }
    }

    void pickJsonFile()
    {
        const QString path = QFileDialog::getOpenFileName(
            this,
            QStringLiteral("选择测试配置 JSON 文件"),
            QString(),
            QStringLiteral("JSON 文件 (*.json *.txt);;所有文件 (*.*)"));
        if (!path.isEmpty())
            loadFromFile(path);
    }

    bool loadFromFile(const QString &path)
    {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            setStatusText(QStringLiteral("无法读取文件：%1").arg(f.errorString()), QStringLiteral("err"));
            return false;
        }
        QByteArray raw = f.readAll();
        if (raw.startsWith("\xEF\xBB\xBF"))
            raw.remove(0, 3);
        m_loadedFileName = QFileInfo(path).fileName();
        m_editor->setPlainText(QString::fromUtf8(raw));
        return true;
    }

    void revalidate()
    {
        QJsonObject obj;
        QString err;
        if (parseTestConfigText(m_editor->toPlainText(), &obj, &err)) {
            m_parsedObj = obj;
            m_valid = true;
            m_applyBtn->setEnabled(true);
            const QString prefix = m_loadedFileName.isEmpty()
                ? QString()
                : QStringLiteral("已载入 %1 · ").arg(m_loadedFileName);
            setStatusText(prefix + buildJsonPreviewSummary(obj), QStringLiteral("ok"));
        } else {
            m_parsedObj = QJsonObject{};
            m_valid = false;
            m_applyBtn->setEnabled(false);
            setStatusText(err, m_editor->toPlainText().trimmed().isEmpty()
                                   ? QStringLiteral("muted")
                                   : QStringLiteral("err"));
        }
    }

    void setStatusText(const QString &text, const QString &kind)
    {
        QString color = m_dark ? QStringLiteral("#98A2B3") : QStringLiteral("#667085");
        if (kind == QStringLiteral("ok"))
            color = m_dark ? QStringLiteral("#4ADE9F") : QStringLiteral("#0E9F6E");
        else if (kind == QStringLiteral("err"))
            color = m_dark ? QStringLiteral("#FF8A8F") : QStringLiteral("#D92D20");
        m_statusLabel->setStyleSheet(QStringLiteral("color:%1; font-size:12px; font-weight:500;").arg(color));
        m_statusLabel->setText(text);
    }

    void tryAccept()
    {
        revalidate();
        if (m_valid)
            accept();
    }

    QJsonObject m_currentConfig;
    QJsonObject m_parsedObj;
    QString m_loadedFileName;
    bool m_dark = false;
    bool m_valid = false;
    QFrame *m_dropZone = nullptr;
    QLabel *m_dropHint = nullptr;
    QPlainTextEdit *m_editor = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPushButton *m_applyBtn = nullptr;
};

} // namespace

DatasetPage::DatasetPage(QWidget *parent)
    : QWidget(parent)
    , m_client(new DatasetClient(this))
{
    setAcceptDrops(true);
    buildUi();
    loadSettings();

    connect(m_client, &DatasetClient::pingFinished, this, &DatasetPage::onPing);
    connect(m_client, &DatasetClient::batchesFinished, this, &DatasetPage::onBatches);
    connect(m_client, &DatasetClient::batchCreated, this, &DatasetPage::onCreateBatch);
    connect(m_client, &DatasetClient::uploadFinished, this, &DatasetPage::onUploadFinished);
    connect(m_client, &DatasetClient::csvUploaded, this,
            [this](bool ok, int sampleId, const QString &filePath, const QString &error) {
                const QString name = QFileInfo(filePath).fileName();
                if (ok) {
                    emit logMessage(QStringLiteral("原始 CSV 已上传至网页数据库（样本 #%1）：%2")
                                        .arg(sampleId)
                                        .arg(name));
                    if (m_resultFeatures && m_resultFeatures->isVisible()) {
                        const QString cur = m_resultFeatures->text();
                        if (!cur.contains(QStringLiteral("已同步至云端"))) {
                            m_resultFeatures->setText(cur + QStringLiteral("（已同步至云端）"));
                        }
                    }
                } else {
                    emit logMessage(QStringLiteral("原始 CSV 上传失败（样本 #%1，%2）：%3")
                                        .arg(sampleId)
                                        .arg(name, error));
                }
            });
    connect(m_client, &DatasetClient::photoUploaded, this,
            [this](bool ok, int sampleId, const QString &filePath, const QString &error) {
                if (ok)
                    ++m_photoUploadOkCount;
                else {
                    ++m_photoUploadFailCount;
                    emit logMessage(QStringLiteral("照片上传失败（样本 #%1，%2）：%3")
                                        .arg(sampleId)
                                        .arg(QFileInfo(filePath).fileName(), error));
                }
                if (m_photoUploadRemaining > 0) {
                    --m_photoUploadRemaining;
                    if (m_photoUploadRemaining == 0) {
                        if (m_photoUploadFailCount == 0) {
                            setResultState(
                                QStringLiteral("上传成功，已写入数据集并附带 %1 张实测照片")
                                    .arg(m_photoUploadOkCount),
                                QStringLiteral("ok"));
                            m_photoPaths.clear();
                            rebuildPhotoStrip();
                        } else {
                            setResultState(
                                QStringLiteral("样本已入库；照片成功 %1 张，失败 %2 张")
                                    .arg(m_photoUploadOkCount)
                                    .arg(m_photoUploadFailCount),
                                QStringLiteral("warn"));
                        }
                    }
                }
            });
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
                if (sent > 0 && failed == 0) {
                    setResultState(QStringLiteral("补传完成：%1 条样本已入库").arg(sent), QStringLiteral("ok"));
                    emit datasetChanged();
                } else if (sent == 0 && failed == 0) {
                    setResultState(QStringLiteral("没有待补传的数据"), QStringLiteral("muted"));
                } else {
                    setResultState(QStringLiteral("补传 %1 条成功，%2 条失败%3")
                                       .arg(sent)
                                       .arg(failed)
                                       .arg(error.isEmpty() ? QString() : QStringLiteral("：") + error),
                                   QStringLiteral("warn"));
                }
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

QFrame *DatasetPage::makeCard(const QString &title, const QString &hint, QVBoxLayout **body,
                              QWidget *headerRight)
{
    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("panel"));
    auto *outer = new QVBoxLayout(card);
    outer->setContentsMargins(18, 14, 18, 16);
    outer->setSpacing(12);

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
    if (headerRight)
        head->addWidget(headerRight);
    outer->addLayout(head);

    auto *bodyLayout = new QVBoxLayout;
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(10);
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
    layout->setContentsMargins(0, 0, 16, 12);
    layout->setSpacing(14);

    // ---- 页头 ----
    auto *head = new QHBoxLayout;
    head->setContentsMargins(0, 0, 0, 0);
    head->setSpacing(12);
    auto *title = new QLabel(QStringLiteral("数据集采集"), content);
    title->setObjectName(QStringLiteral("sectionTitle"));
    head->addWidget(title);
    auto *headHint = new QLabel(QStringLiteral("单/三/多阶段实测 · 断线自动暂停续测 · 支持实测照片与离线补传"),
                                content);
    headHint->setObjectName(QStringLiteral("mutedText"));
    head->addWidget(headHint);
    head->addStretch();

    m_jsonInjectButton = new QPushButton(QStringLiteral("JSON 注入"), content);
    m_jsonInjectButton->setObjectName(QStringLiteral("secondaryButton"));
    m_jsonInjectButton->setFixedHeight(32);
    m_jsonInjectButton->setCursor(Qt::PointingHandCursor);
    m_jsonInjectButton->setToolTip(
        QStringLiteral("粘贴或拖入测试配置 JSON，一键填入批次、标注、备注、阶段时长与加热模式"));
    head->addWidget(m_jsonInjectButton);
    layout->addLayout(head);

    // ---- 1. 网站连接（已连接后自动折叠成精致单行状态条，省出大量首屏空间） ----
    auto *connHeaderRight = new QWidget(content);
    auto *connHeadLay = new QHBoxLayout(connHeaderRight);
    connHeadLay->setContentsMargins(0, 0, 0, 0);
    connHeadLay->setSpacing(8);

    m_statusPill = new QLabel(QStringLiteral("未测试"), connHeaderRight);
    m_statusPill->setObjectName(QStringLiteral("datasetStatusPill"));
    m_statusPill->setAlignment(Qt::AlignCenter);
    m_statusPill->setMinimumHeight(26);
    connHeadLay->addWidget(m_statusPill);

    m_openSiteButton = new QPushButton(QStringLiteral("打开网站"), connHeaderRight);
    m_openSiteButton->setObjectName(QStringLiteral("ghostButton"));
    m_openSiteButton->setFixedHeight(28);
    m_openSiteButton->setCursor(Qt::PointingHandCursor);
    m_openSiteButton->setToolTip(kSiteUrl);
    connHeadLay->addWidget(m_openSiteButton);

    m_connToggleBtn = new QPushButton(QStringLiteral("收起"), connHeaderRight);
    m_connToggleBtn->setObjectName(QStringLiteral("ghostButton"));
    m_connToggleBtn->setFixedHeight(28);
    m_connToggleBtn->setCursor(Qt::PointingHandCursor);
    connHeadLay->addWidget(m_connToggleBtn);

    QVBoxLayout *connBody = nullptr;
    QFrame *connCard = makeCard(QStringLiteral("网站连接"),
                                QStringLiteral("配置自动保存在本机"),
                                &connBody,
                                connHeaderRight);

    m_connDetails = new QWidget(connCard);
    m_connDetails->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *connDetailsLay = new QVBoxLayout(m_connDetails);
    connDetailsLay->setContentsMargins(0, 0, 0, 0);
    connDetailsLay->setSpacing(8);
    connDetailsLay->setSizeConstraint(QLayout::SetNoConstraint);

    auto *connGrid = new QGridLayout;
    connGrid->setContentsMargins(0, 0, 0, 0);
    connGrid->setHorizontalSpacing(10);
    connGrid->setVerticalSpacing(8);
    connGrid->setColumnStretch(1, 1);

    connGrid->addWidget(makeCaption(QStringLiteral("API 地址"), m_connDetails), 0, 0);
    m_urlEdit = new QLineEdit(m_connDetails);
    m_urlEdit->setObjectName(QStringLiteral("textInput"));
    m_urlEdit->setPlaceholderText(kDefaultApi);
    m_urlEdit->setMinimumHeight(34);
    m_urlEdit->setClearButtonEnabled(true);
    connGrid->addWidget(m_urlEdit, 0, 1);

    m_pingButton = new QPushButton(QStringLiteral("测试连接"), m_connDetails);
    m_pingButton->setObjectName(QStringLiteral("secondaryButton"));
    m_pingButton->setFixedHeight(34);
    m_pingButton->setMinimumWidth(88);
    m_pingButton->setCursor(Qt::PointingHandCursor);
    connGrid->addWidget(m_pingButton, 0, 2);

    connGrid->addWidget(makeCaption(QStringLiteral("上传密钥"), m_connDetails), 1, 0);
    m_tokenEdit = new QLineEdit(m_connDetails);
    m_tokenEdit->setObjectName(QStringLiteral("textInput"));
    m_tokenEdit->setPlaceholderText(QStringLiteral("X-Dataset-Token（管理员发放）"));
    m_tokenEdit->setEchoMode(QLineEdit::Password);
    m_tokenEdit->setClearButtonEnabled(true);
    m_tokenEdit->setMinimumHeight(34);
    connGrid->addWidget(m_tokenEdit, 1, 1, 1, 2);

    connDetailsLay->addLayout(connGrid);

    m_connHint = new QLabel(QStringLiteral("上传失败会自动存入本机 offline_queue/，联网后一键补传。"),
                            m_connDetails);
    m_connHint->setObjectName(QStringLiteral("mutedText"));
    m_connHint->setWordWrap(true);
    connDetailsLay->addWidget(m_connHint);

    m_connAnim = new QPropertyAnimation(m_connDetails, "maximumHeight", this);
    m_connAnim->setDuration(150);
    m_connAnim->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_connAnim, &QPropertyAnimation::finished, this, [this]() {
        if (!m_connDetails)
            return;
        if (m_connExpanded)
            m_connDetails->setMaximumHeight(QWIDGETSIZE_MAX);
        else
            m_connDetails->setVisible(false);
    });

    connBody->addWidget(m_connDetails);
    layout->addWidget(connCard);

    // ---- 2. 批次与标注（清爽圆角下拉框 + 自动联动 + 丝滑 天/时 切换） ----
    auto *batchHeaderRight = new QWidget(content);
    auto *bhLay = new QHBoxLayout(batchHeaderRight);
    bhLay->setContentsMargins(0, 0, 0, 0);
    bhLay->setSpacing(6);
    m_batchHint = new QLabel(QStringLiteral("未同步"), batchHeaderRight);
    m_batchHint->setObjectName(QStringLiteral("mutedText"));
    bhLay->addWidget(m_batchHint);

    QVBoxLayout *labelBody = nullptr;
    QFrame *labelCard = makeCard(QStringLiteral("批次与标注"),
                                 QString(),
                                 &labelBody,
                                 batchHeaderRight);

    auto *batchRow = new QHBoxLayout;
    batchRow->setContentsMargins(0, 0, 0, 0);
    batchRow->setSpacing(8);
    auto *capBatch = makeCaption(QStringLiteral("批次"), labelCard);
    capBatch->setFixedWidth(56);
    batchRow->addWidget(capBatch);

    m_batchCombo = new QComboBox(labelCard);
    m_batchCombo->setObjectName(QStringLiteral("deviceCombo"));
    m_batchCombo->setMinimumHeight(36);
    m_batchCombo->setMinimumWidth(280);
    batchRow->addWidget(m_batchCombo, 1);

    m_newBatchButton = new QPushButton(QStringLiteral("新建批次"), labelCard);
    m_newBatchButton->setObjectName(QStringLiteral("secondaryButton"));
    m_newBatchButton->setFixedHeight(36);
    m_newBatchButton->setCursor(Qt::PointingHandCursor);
    batchRow->addWidget(m_newBatchButton);

    m_refreshBatchesButton = new QPushButton(QStringLiteral("同步"), labelCard);
    m_refreshBatchesButton->setObjectName(QStringLiteral("ghostButton"));
    m_refreshBatchesButton->setFixedHeight(36);
    m_refreshBatchesButton->setCursor(Qt::PointingHandCursor);
    m_refreshBatchesButton->setToolTip(QStringLiteral("从服务器重新拉取批次列表"));
    batchRow->addWidget(m_refreshBatchesButton);
    labelBody->addLayout(batchRow);

    auto *labelGrid = new QGridLayout;
    labelGrid->setContentsMargins(0, 2, 0, 0);
    labelGrid->setHorizontalSpacing(14);
    labelGrid->setVerticalSpacing(10);

    // Row 0: 新鲜度 | 可食用性（下拉框，切换新鲜度自动联动可食用性与评分）
    auto *capFresh = makeCaption(QStringLiteral("新鲜度"), labelCard);
    capFresh->setFixedWidth(56);
    labelGrid->addWidget(capFresh, 0, 0);
    m_freshnessCombo = new QComboBox(labelCard);
    m_freshnessCombo->setObjectName(QStringLiteral("deviceCombo"));
    m_freshnessCombo->setMinimumHeight(36);
    m_freshnessCombo->addItem(QStringLiteral("新鲜"), QStringLiteral("fresh"));
    m_freshnessCombo->addItem(QStringLiteral("次新鲜"), QStringLiteral("sub_fresh"));
    m_freshnessCombo->addItem(QStringLiteral("腐败"), QStringLiteral("spoiled"));
    m_freshnessCombo->addItem(QStringLiteral("不适用"), QStringLiteral("na"));
    labelGrid->addWidget(m_freshnessCombo, 0, 1);

    auto *capEdib = makeCaption(QStringLiteral("可食用性"), labelCard);
    capEdib->setFixedWidth(56);
    labelGrid->addWidget(capEdib, 0, 2);
    m_edibilityCombo = new QComboBox(labelCard);
    m_edibilityCombo->setObjectName(QStringLiteral("deviceCombo"));
    m_edibilityCombo->setMinimumHeight(36);
    m_edibilityCombo->addItem(QStringLiteral("可食用"), QStringLiteral("edible"));
    m_edibilityCombo->addItem(QStringLiteral("尽快食用"), QStringLiteral("eat_soon"));
    m_edibilityCombo->addItem(QStringLiteral("不可食用"), QStringLiteral("inedible"));
    m_edibilityCombo->addItem(QStringLiteral("不适用"), QStringLiteral("na"));
    labelGrid->addWidget(m_edibilityCombo, 0, 3);

    // Row 1: 存放时长（输入 + 丝滑白色滑动 天/时 切换） | 感官评分（下拉框）
    auto *capStorage = makeCaption(QStringLiteral("存放时长"), labelCard);
    capStorage->setFixedWidth(56);
    labelGrid->addWidget(capStorage, 1, 0);

    auto *storageHost = new QWidget(labelCard);
    auto *storageLay = new QHBoxLayout(storageHost);
    storageLay->setContentsMargins(0, 0, 0, 0);
    storageLay->setSpacing(8);

    m_storageSpin = new QDoubleSpinBox(storageHost);
    m_storageSpin->setObjectName(QStringLiteral("numInput"));
    m_storageSpin->setFixedHeight(36);
    m_storageSpin->setDecimals(1);
    m_storageSpin->setSingleStep(1.0);
    m_storageSpin->setRange(-1.0, 999.0);
    m_storageSpin->setSuffix(QStringLiteral(" 天"));
    m_storageSpin->setSpecialValueText(QStringLiteral("未填写"));
    m_storageSpin->setValue(-1.0);
    storageLay->addWidget(m_storageSpin, 1);

    m_unitTabs = new SlidingTabBar({QStringLiteral("天"), QStringLiteral("时")}, storageHost);
    m_unitTabs->setButtonToolTip(0, QStringLiteral("按天输入，上传自动换算为小时"));
    m_unitTabs->setButtonToolTip(1, QStringLiteral("按小时输入"));
    storageLay->addWidget(m_unitTabs);
    labelGrid->addWidget(storageHost, 1, 1);

    auto *capScore = makeCaption(QStringLiteral("感官评分"), labelCard);
    capScore->setFixedWidth(56);
    labelGrid->addWidget(capScore, 1, 2);
    m_scoreCombo = new QComboBox(labelCard);
    m_scoreCombo->setObjectName(QStringLiteral("deviceCombo"));
    m_scoreCombo->setMinimumHeight(36);
    m_scoreCombo->addItem(QStringLiteral("未评分"), 0);
    m_scoreCombo->addItem(QStringLiteral("5 分 · 极新鲜"), 5);
    m_scoreCombo->addItem(QStringLiteral("4 分 · 较新鲜"), 4);
    m_scoreCombo->addItem(QStringLiteral("3 分 · 一般 / 次新鲜"), 3);
    m_scoreCombo->addItem(QStringLiteral("2 分 · 较差"), 2);
    m_scoreCombo->addItem(QStringLiteral("1 分 · 腐败"), 1);
    labelGrid->addWidget(m_scoreCombo, 1, 3);

    labelGrid->setColumnStretch(1, 1);
    labelGrid->setColumnStretch(3, 1);
    labelBody->addLayout(labelGrid);

    // Row 2: 简洁单行备注输入
    auto *noteRow = new QHBoxLayout;
    noteRow->setContentsMargins(0, 2, 0, 0);
    noteRow->setSpacing(8);
    auto *capNote = makeCaption(QStringLiteral("备注"), labelCard);
    capNote->setFixedWidth(56);
    noteRow->addWidget(capNote);
    m_noteEdit = new QLineEdit(labelCard);
    m_noteEdit->setObjectName(QStringLiteral("textInput"));
    m_noteEdit->setPlaceholderText(QStringLiteral("可选：样品状态、处理方式、气味记录等"));
    m_noteEdit->setClearButtonEnabled(true);
    m_noteEdit->setMinimumHeight(36);
    noteRow->addWidget(m_noteEdit, 1);
    labelBody->addLayout(noteRow);

    layout->addWidget(labelCard);

    // ---- 3. 阶段录制（全套 SlidingTabBar 丝滑滑动 + 内容区淡入动画） ----
    m_modeTabs = new SlidingTabBar(
        {QStringLiteral("单阶段"), QStringLiteral("三阶段"), QStringLiteral("多阶段")}, content);

    QVBoxLayout *recBody = nullptr;
    QFrame *recCard = makeCard(QStringLiteral("阶段录制"),
                               QStringLiteral("断线自动暂停保留已采帧，重连自动继续"),
                               &recBody,
                               m_modeTabs);

    // 模式配置区（切页带丝滑淡入动效；平时禁用 QGraphicsOpacityEffect 避免持续 CPU 离屏重绘）
    m_modeStack = new QStackedWidget(recCard);
    m_modeStack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    m_modeOpacity = new QGraphicsOpacityEffect(m_modeStack);
    m_modeOpacity->setOpacity(1.0);
    m_modeOpacity->setEnabled(false);
    m_modeStack->setGraphicsEffect(m_modeOpacity);
    m_modeFadeAnim = new QPropertyAnimation(m_modeOpacity, "opacity", this);
    m_modeFadeAnim->setDuration(150);
    m_modeFadeAnim->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_modeFadeAnim, &QPropertyAnimation::finished, this, [this]() {
        if (m_modeOpacity)
            m_modeOpacity->setEnabled(false);
    });

    // 3.1 单阶段
    auto *singlePage = new QWidget(m_modeStack);
    auto *singleRow = new QHBoxLayout(singlePage);
    singleRow->setContentsMargins(0, 2, 0, 2);
    singleRow->setSpacing(10);
    singleRow->addWidget(makeCaption(QStringLiteral("阶段类型"), singlePage));
    m_singlePhaseCombo = new QComboBox(singlePage);
    m_singlePhaseCombo->setObjectName(QStringLiteral("deviceCombo"));
    m_singlePhaseCombo->setMinimumHeight(34);
    m_singlePhaseCombo->setMinimumWidth(128);
    m_singlePhaseCombo->addItem(QStringLiteral("连续暴露"), QStringLiteral("exposure"));
    m_singlePhaseCombo->addItem(QStringLiteral("静置基线"), QStringLiteral("baseline"));
    m_singlePhaseCombo->addItem(QStringLiteral("吹扫恢复"), QStringLiteral("recovery"));
    singleRow->addWidget(m_singlePhaseCombo);

    singleRow->addWidget(makeCaption(QStringLiteral("时长"), singlePage));
    m_singleSecSpin = new QSpinBox(singlePage);
    m_singleSecSpin->setObjectName(QStringLiteral("numInput"));
    m_singleSecSpin->setMinimumHeight(34);
    m_singleSecSpin->setRange(1, 7200);
    m_singleSecSpin->setSuffix(QStringLiteral(" s"));
    m_singleSecSpin->setValue(300);
    m_singleSecSpin->setFixedWidth(104);
    singleRow->addWidget(m_singleSecSpin);
    singleRow->addStretch();
    m_modeStack->addWidget(singlePage);

    // 3.2 三阶段（极简三列输入）
    auto *threePage = new QWidget(m_modeStack);
    auto *threeRow = new QHBoxLayout(threePage);
    threeRow->setContentsMargins(0, 2, 0, 2);
    threeRow->setSpacing(10);
    const auto addThreeSpin = [threePage, threeRow](const QString &text, int seconds, QSpinBox **target) {
        threeRow->addWidget(makeCaption(text, threePage));
        auto *spin = new QSpinBox(threePage);
        spin->setObjectName(QStringLiteral("numInput"));
        spin->setMinimumHeight(34);
        spin->setRange(0, 900);
        spin->setSuffix(QStringLiteral(" s"));
        spin->setValue(seconds);
        spin->setFixedWidth(96);
        threeRow->addWidget(spin);
        *target = spin;
    };
    addThreeSpin(QStringLiteral("基线"), 60, &m_baselineSpin);
    addThreeSpin(QStringLiteral("暴露"), 120, &m_exposureSpin);
    addThreeSpin(QStringLiteral("恢复"), 120, &m_recoverySpin);
    auto *threeHint = new QLabel(QStringLiteral("设为 0 s 跳过该段"), threePage);
    threeHint->setObjectName(QStringLiteral("mutedText"));
    threeRow->addWidget(threeHint);
    threeRow->addStretch();
    m_modeStack->addWidget(threePage);

    // 3.3 多阶段
    auto *multiPage = new QWidget(m_modeStack);
    auto *multiLay = new QVBoxLayout(multiPage);
    multiLay->setContentsMargins(0, 2, 0, 2);
    multiLay->setSpacing(8);

    auto *multiTools = new QHBoxLayout;
    multiTools->setContentsMargins(0, 0, 0, 0);
    multiTools->setSpacing(8);
    m_addStageBtn = new QPushButton(QStringLiteral("+ 添加阶段"), multiPage);
    m_addStageBtn->setObjectName(QStringLiteral("secondaryButton"));
    m_addStageBtn->setMinimumHeight(32);
    m_addStageBtn->setCursor(Qt::PointingHandCursor);
    multiTools->addWidget(m_addStageBtn);

    m_presetCycleBtn = new QPushButton(QStringLiteral("双循环 5 段"), multiPage);
    m_presetCycleBtn->setObjectName(QStringLiteral("ghostButton"));
    m_presetCycleBtn->setMinimumHeight(32);
    m_presetCycleBtn->setCursor(Qt::PointingHandCursor);
    multiTools->addWidget(m_presetCycleBtn);

    m_presetWarmupBtn = new QPushButton(QStringLiteral("预热 + 三段"), multiPage);
    m_presetWarmupBtn->setObjectName(QStringLiteral("ghostButton"));
    m_presetWarmupBtn->setMinimumHeight(32);
    m_presetWarmupBtn->setCursor(Qt::PointingHandCursor);
    multiTools->addWidget(m_presetWarmupBtn);

    auto *multiHint = new QLabel(QStringLiteral("支持 2～8 段自由编排"), multiPage);
    multiHint->setObjectName(QStringLiteral("mutedText"));
    multiTools->addWidget(multiHint);
    multiTools->addStretch();
    multiLay->addLayout(multiTools);

    m_multiRowsLayout = new QVBoxLayout;
    m_multiRowsLayout->setContentsMargins(0, 0, 0, 0);
    m_multiRowsLayout->setSpacing(6);
    multiLay->addLayout(m_multiRowsLayout);
    m_modeStack->addWidget(multiPage);

    recBody->addWidget(m_modeStack);

    // 加热调制策略（清爽圆角下拉框 + 设备同步提示，录制期间锁定）
    auto *heaterRow = new QHBoxLayout;
    heaterRow->setContentsMargins(0, 2, 0, 2);
    heaterRow->setSpacing(10);
    heaterRow->addWidget(makeCaption(QStringLiteral("加热调制"), recCard));

    m_heaterCombo = new QComboBox(recCard);
    m_heaterCombo->setObjectName(QStringLiteral("deviceCombo"));
    m_heaterCombo->setMinimumHeight(34);
    m_heaterCombo->setMinimumWidth(268);
    m_heaterCombo->addItem(QStringLiteral("4 步温度调制 · 200~380°C (推荐)"),
                           QStringLiteral("tm_4step_200_260_320_380"));
    m_heaterCombo->addItem(QStringLiteral("6 步温度调制 · 180~380°C (精细)"),
                           QStringLiteral("tm_6step_180_220_260_300_340_380"));
    m_heaterCombo->addItem(QStringLiteral("单点固定 · 300°C (对照)"),
                           QStringLiteral("fixed_300c_100ms"));
    heaterRow->addWidget(m_heaterCombo);

    m_heaterHint = new QLabel(QStringLiteral("连接设备后可在线切换"), recCard);
    m_heaterHint->setObjectName(QStringLiteral("mutedText"));
    heaterRow->addWidget(m_heaterHint);
    heaterRow->addStretch();
    recBody->addLayout(heaterRow);

    // 独立按钮栏容器（固定最小高度，避免与实时数值行发生任何重叠）
    auto *btnHost = new QWidget(recCard);
    btnHost->setMinimumHeight(42);
    btnHost->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *btnRow = new QHBoxLayout(btnHost);
    btnRow->setContentsMargins(0, 2, 0, 2);
    btnRow->setSpacing(10);

    m_startButton = new QPushButton(QStringLiteral("开始录制"), btnHost);
    m_startButton->setObjectName(QStringLiteral("primaryButton"));
    m_startButton->setFixedHeight(38);
    m_startButton->setMinimumWidth(130);
    m_startButton->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(m_startButton);

    m_pauseButton = new QPushButton(QStringLiteral("暂停"), btnHost);
    m_pauseButton->setObjectName(QStringLiteral("secondaryButton"));
    m_pauseButton->setFixedHeight(38);
    m_pauseButton->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(m_pauseButton);

    m_resumeButton = new QPushButton(QStringLiteral("继续录制"), btnHost);
    m_resumeButton->setObjectName(QStringLiteral("primaryButton"));
    m_resumeButton->setFixedHeight(38);
    m_resumeButton->setMinimumWidth(116);
    m_resumeButton->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(m_resumeButton);

    m_advanceButton = new QPushButton(QStringLiteral("下一阶段"), btnHost);
    m_advanceButton->setObjectName(QStringLiteral("secondaryButton"));
    m_advanceButton->setFixedHeight(38);
    m_advanceButton->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(m_advanceButton);

    m_finishButton = new QPushButton(QStringLiteral("结束并上传"), btnHost);
    m_finishButton->setObjectName(QStringLiteral("secondaryButton"));
    m_finishButton->setFixedHeight(38);
    m_finishButton->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(m_finishButton);

    m_saveLocalButton = new QPushButton(QStringLiteral("存入本地补传"), btnHost);
    m_saveLocalButton->setObjectName(QStringLiteral("secondaryButton"));
    m_saveLocalButton->setFixedHeight(38);
    m_saveLocalButton->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(m_saveLocalButton);

    m_cancelButton = new QPushButton(QStringLiteral("取消"), btnHost);
    m_cancelButton->setObjectName(QStringLiteral("ghostButton"));
    m_cancelButton->setFixedHeight(38);
    m_cancelButton->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(m_cancelButton);

    m_manualTabs = new SlidingTabBar({QStringLiteral("定时"), QStringLiteral("手动")}, btnHost);
    m_manualTabs->setButtonToolTip(0, QStringLiteral("按设定秒数自动切换阶段并完成上传"));
    m_manualTabs->setButtonToolTip(1, QStringLiteral("手动控制何时切段与结束"));
    btnRow->addWidget(m_manualTabs, 0, Qt::AlignVCenter);
    btnRow->addStretch();
    recBody->addWidget(btnHost);

    // 录制进度面板：平滑伸缩展开 / 收起
    m_progressPanel = new QWidget(recCard);
    m_progressPanel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    m_progressAnim = new QPropertyAnimation(m_progressPanel, "maximumHeight", this);
    m_progressAnim->setDuration(220);
    m_progressAnim->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_progressAnim, &QPropertyAnimation::finished, this, [this]() {
        if (!m_progressPanel)
            return;
        if (m_progressPanel->maximumHeight() == 0)
            m_progressPanel->setVisible(false);
        else
            m_progressPanel->setMaximumHeight(QWIDGETSIZE_MAX);
    });
    auto *progPanelLay = new QVBoxLayout(m_progressPanel);
    progPanelLay->setContentsMargins(0, 4, 0, 4);
    progPanelLay->setSpacing(6);

    auto *progressHeadRow = new QHBoxLayout;
    progressHeadRow->setContentsMargins(0, 0, 0, 0);
    progressHeadRow->setSpacing(10);
    m_phaseLabel = new QLabel(QStringLiteral("准备中"), m_progressPanel);
    m_phaseLabel->setMinimumHeight(20);
    progressHeadRow->addWidget(m_phaseLabel);
    m_stageRouteLabel = new QLabel(QString(), m_progressPanel);
    m_stageRouteLabel->setObjectName(QStringLiteral("mutedText"));
    progressHeadRow->addWidget(m_stageRouteLabel);
    progressHeadRow->addStretch();
    m_frameCountLabel = new QLabel(QStringLiteral("0 帧"), m_progressPanel);
    m_frameCountLabel->setObjectName(QStringLiteral("mutedText"));
    progressHeadRow->addWidget(m_frameCountLabel);
    m_elapsedLabel = new QLabel(QStringLiteral("0.0 s"), m_progressPanel);
    m_elapsedLabel->setObjectName(QStringLiteral("mutedText"));
    progressHeadRow->addWidget(m_elapsedLabel);
    progPanelLay->addLayout(progressHeadRow);

    m_progress = new QProgressBar(m_progressPanel);
    m_progress->setObjectName(QStringLiteral("phaseProgress"));
    m_progress->setTextVisible(false);
    m_progress->setFixedHeight(8);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    progPanelLay->addWidget(m_progress);

    m_progressPanel->setVisible(false);
    recBody->addWidget(m_progressPanel);

    // 实时传感读数条（独立固定最小高度，绝不被上方元素遮挡）
    auto *liveHost = new QWidget(recCard);
    liveHost->setMinimumHeight(26);
    liveHost->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *liveRow = new QHBoxLayout(liveHost);
    liveRow->setContentsMargins(0, 2, 0, 2);
    liveRow->setSpacing(12);
    liveRow->addWidget(makeCaption(QStringLiteral("实时"), liveHost));
    m_liveLine = new QLabel(QStringLiteral("Rs -- · CO₂ -- · T -- · RH --"), liveHost);
    m_liveLine->setObjectName(QStringLiteral("datasetLiveValue"));
    m_liveLine->setMinimumHeight(22);
    liveRow->addWidget(m_liveLine);
    liveRow->addStretch();
    recBody->addWidget(liveHost);

    // 温度调制实时多温阶指纹条（收到 tm_steps 时自动展示，单点模式自动隐藏）
    m_tmLiveHost = new QWidget(recCard);
    m_tmLiveHost->setMinimumHeight(24);
    m_tmLiveHost->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *tmLiveRow = new QHBoxLayout(m_tmLiveHost);
    tmLiveRow->setContentsMargins(0, 0, 0, 2);
    tmLiveRow->setSpacing(12);
    tmLiveRow->addWidget(makeCaption(QStringLiteral("温调指纹"), m_tmLiveHost));
    m_tmLiveLine = new QLabel(QString(), m_tmLiveHost);
    m_tmLiveLine->setObjectName(QStringLiteral("mutedText"));
    m_tmLiveLine->setMinimumHeight(20);
    tmLiveRow->addWidget(m_tmLiveLine);
    tmLiveRow->addStretch();
    m_tmLiveHost->setVisible(false);
    recBody->addWidget(m_tmLiveHost);

    // 实测现场照片附加区
    auto *photoRow = new QHBoxLayout;
    photoRow->setContentsMargins(0, 2, 0, 0);
    photoRow->setSpacing(10);
    photoRow->addWidget(makeCaption(QStringLiteral("实测照片"), recCard));

    m_addPhotoBtn = new QPushButton(QStringLiteral("+ 添加照片"), recCard);
    m_addPhotoBtn->setObjectName(QStringLiteral("secondaryButton"));
    m_addPhotoBtn->setFixedHeight(30);
    m_addPhotoBtn->setCursor(Qt::PointingHandCursor);
    m_addPhotoBtn->setToolTip(QStringLiteral("记录本次测试现场、食材状态或硬件摆放照片，上传样本时自动一并上传"));
    photoRow->addWidget(m_addPhotoBtn);

    m_clearPhotoBtn = new QPushButton(QStringLiteral("清空"), recCard);
    m_clearPhotoBtn->setObjectName(QStringLiteral("ghostButton"));
    m_clearPhotoBtn->setFixedHeight(30);
    m_clearPhotoBtn->setCursor(Qt::PointingHandCursor);
    m_clearPhotoBtn->setVisible(false);
    photoRow->addWidget(m_clearPhotoBtn);

    m_photoCountLabel = new QLabel(QStringLiteral("未附加 · 支持拖入图片"), recCard);
    m_photoCountLabel->setObjectName(QStringLiteral("mutedText"));
    photoRow->addWidget(m_photoCountLabel);
    photoRow->addStretch();
    recBody->addLayout(photoRow);

    m_photoStripHost = new QWidget(recCard);
    m_photoStripHost->setVisible(false);
    m_photoStripLayout = new QHBoxLayout(m_photoStripHost);
    m_photoStripLayout->setContentsMargins(0, 2, 0, 2);
    m_photoStripLayout->setSpacing(8);
    recBody->addWidget(m_photoStripHost);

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

    // ---- 4. 上传结果与离线队列 ----
    QVBoxLayout *resBody = nullptr;
    QFrame *resCard = makeCard(QStringLiteral("上传与离线队列"), QString(), &resBody);

    m_resultState = new QLabel(QStringLiteral("尚未上传"), resCard);
    m_resultState->setObjectName(QStringLiteral("mutedText"));
    resBody->addWidget(m_resultState);

    m_resultCode = new QLabel(QString(), resCard);
    m_resultCode->setObjectName(QStringLiteral("datasetResultCode"));
    m_resultCode->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_resultCode->setWordWrap(true);
    m_resultCode->setVisible(false);
    resBody->addWidget(m_resultCode);

    m_resultBatch = new QLabel(QString(), resCard);
    m_resultBatch->setObjectName(QStringLiteral("mutedText"));
    m_resultBatch->setWordWrap(true);
    m_resultBatch->setVisible(false);
    resBody->addWidget(m_resultBatch);

    m_resultFeatures = new QLabel(QString(), resCard);
    m_resultFeatures->setObjectName(QStringLiteral("mutedText"));
    m_resultFeatures->setWordWrap(true);
    m_resultFeatures->setVisible(false);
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
    m_openCsvButton = new QPushButton(QStringLiteral("打开 CSV 目录"), resCard);
    m_openCsvButton->setObjectName(QStringLiteral("ghostButton"));
    m_openCsvButton->setMinimumHeight(34);
    m_openCsvButton->setCursor(Qt::PointingHandCursor);
    m_openCsvButton->setToolTip(QStringLiteral("每次录制测试都会自动实时写入一份 UTF-8 CSV 原始记录文件"));
    queueRow->addWidget(m_openCsvButton);
    queueRow->addStretch();
    resBody->addLayout(queueRow);
    layout->addWidget(resCard);

    layout->addStretch();
    scroll->setWidget(content);

    auto *pageLayout = new QVBoxLayout(this);
    pageLayout->setContentsMargins(0, 0, 0, 0);
    pageLayout->addWidget(scroll);

    // ---- 信号绑定 ----
    connect(m_pingButton, &QPushButton::clicked, this, &DatasetPage::testConnection);
    connect(m_openSiteButton, &QPushButton::clicked, this, &DatasetPage::openWebsite);
    connect(m_connToggleBtn, &QPushButton::clicked, this, [this]() {
        setConnectionExpanded(!m_connExpanded, true);
    });
    connect(m_refreshBatchesButton, &QPushButton::clicked, this, &DatasetPage::refreshBatches);
    connect(m_newBatchButton, &QPushButton::clicked, this, &DatasetPage::openNewBatchDialog);
    connect(m_jsonInjectButton, &QPushButton::clicked, this, [this]() { openJsonInjectDialog(); });
    connect(m_unitTabs, &SlidingTabBar::tabClicked, this, [this](int idx) {
        setStorageUnitDays(idx == 0, true, true);
        saveSettings();
    });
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

    connect(m_batchCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (idx < 0 || m_state != RunState::Idle)
            return;
        saveSettings();
        if (idx < m_batchesCache.size()) {
            const QString cat = m_batchesCache.at(idx).toObject().value(QStringLiteral("food_category")).toString();
            if (cat == QStringLiteral("blank")) {
                const int naF = m_freshnessCombo->findData(QStringLiteral("na"));
                if (naF >= 0) m_freshnessCombo->setCurrentIndex(naF);
                setStorageHours(-1.0, true);
            }
        }
    });

    connect(m_freshnessCombo, &QComboBox::currentIndexChanged, this, &DatasetPage::onFreshnessChanged);
    connect(m_edibilityCombo, &QComboBox::currentIndexChanged, this, [this]() { saveSettings(); });
    connect(m_scoreCombo, &QComboBox::currentIndexChanged, this, [this]() { saveSettings(); });

    connect(m_modeTabs, &SlidingTabBar::tabClicked, this, [this](int idx) {
        const RecordMode mode = (idx == 0) ? RecordMode::Single
                              : (idx == 2) ? RecordMode::Multi
                                           : RecordMode::Three;
        setRecordMode(mode, true, true);
    });

    connect(m_addStageBtn, &QPushButton::clicked, this, [this]() {
        if (m_multiStages.size() >= kMaxMultiStages)
            return;
        const int n = m_multiStages.size() + 1;
        const bool preferExposure = (m_multiStages.isEmpty() || m_multiStages.last().phase != QStringLiteral("exposure"));
        addMultiStage(StageDef{
            preferExposure ? QStringLiteral("暴露 %1").arg((n + 1) / 2) : QStringLiteral("恢复 %1").arg(n / 2),
            preferExposure ? QStringLiteral("exposure") : QStringLiteral("recovery"),
            60,
        });
    });
    connect(m_presetCycleBtn, &QPushButton::clicked, this, &DatasetPage::applyMultiPresetCycle);
    connect(m_presetWarmupBtn, &QPushButton::clicked, this, &DatasetPage::applyMultiPresetWarmup);

    connect(m_heaterCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (idx < 0 || m_state != RunState::Idle)
            return;
        const QString profile = m_heaterCombo->itemData(idx).toString();
        if (profile.isEmpty())
            return;
        if (!m_linkConnected) {
            if (m_heaterHint)
                m_heaterHint->setText(QStringLiteral("未连接设备，连接后可下发切换"));
            return;
        }
        if (m_heaterHint)
            m_heaterHint->setText(QStringLiteral("正在下发切换…"));
        emit heaterProfileRequested(profile);
    });

    // 实测照片
    connect(m_addPhotoBtn, &QPushButton::clicked, this, &DatasetPage::pickPhotos);
    connect(m_clearPhotoBtn, &QPushButton::clicked, this, &DatasetPage::clearPhotos);

    // 录制操作
    connect(m_manualTabs, &SlidingTabBar::tabClicked, this, [this](int idx) {
        m_manual = (idx == 1);
        if (!m_scriptedMode)
            QSettings().setValue(QStringLiteral("dataset/manual"), m_manual);
        updateActionState();
    });
    connect(m_startButton, &QPushButton::clicked, this, &DatasetPage::startRecording);
    connect(m_pauseButton, &QPushButton::clicked, this, [this]() { pauseRecording(false); });
    connect(m_resumeButton, &QPushButton::clicked, this, &DatasetPage::resumeRecording);
    connect(m_advanceButton, &QPushButton::clicked, this, &DatasetPage::advancePhase);
    connect(m_finishButton, &QPushButton::clicked, this, [this]() { finishRecording(true); });
    connect(m_saveLocalButton, &QPushButton::clicked, this, &DatasetPage::saveCurrentToLocalQueue);
    connect(m_cancelButton, &QPushButton::clicked, this, &DatasetPage::cancelRecording);

    // 离线队列
    connect(m_flushButton, &QPushButton::clicked, this, [this]() {
        if (!m_client->hasToken()) {
            setResultState(QStringLiteral("请先填写上传密钥，再补传"), QStringLiteral("warn"));
            setConnectionExpanded(true, true);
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
    connect(m_openCsvButton, &QPushButton::clicked, this, [this]() {
        const QString dir = csvDirPath();
        QDir().mkpath(dir);
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });

    const auto persist = [this]() { saveSettings(); };
    connect(m_storageSpin, &QDoubleSpinBox::valueChanged, this, persist);
    connect(m_singlePhaseCombo, &QComboBox::currentIndexChanged, this, persist);
    connect(m_singleSecSpin, &QSpinBox::valueChanged, this, persist);
    connect(m_baselineSpin, &QSpinBox::valueChanged, this, persist);
    connect(m_exposureSpin, &QSpinBox::valueChanged, this, persist);
    connect(m_recoverySpin, &QSpinBox::valueChanged, this, persist);
}

// ---------------------------------------------------------------- 实测照片

void DatasetPage::pickPhotos()
{
    PhotoDropDialog dialog(m_photoPaths, m_dark, kMaxPhotos, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    m_photoPaths = dialog.selectedPaths();
    rebuildPhotoStrip();
}

void DatasetPage::clearPhotos()
{
    m_photoPaths.clear();
    rebuildPhotoStrip();
}

void DatasetPage::rebuildPhotoStrip()
{
    if (!m_photoStripLayout || !m_photoStripHost)
        return;

    while (QLayoutItem *item = m_photoStripLayout->takeAt(0)) {
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }

    const int n = m_photoPaths.size();
    m_clearPhotoBtn->setVisible(n > 0);
    m_photoCountLabel->setText(
        n > 0
            ? QStringLiteral("已附加 %1 张").arg(n)
            : QStringLiteral("未附加 · 支持拖入图片"));

    if (n == 0) {
        m_photoStripHost->setVisible(false);
        return;
    }

    for (int i = 0; i < n; ++i) {
        const QString path = m_photoPaths[i];
        QFileInfo info(path);

        auto *chip = new QFrame(m_photoStripHost);
        chip->setObjectName(QStringLiteral("panel"));
        chip->setFixedHeight(44);
        auto *cl = new QHBoxLayout(chip);
        cl->setContentsMargins(6, 4, 6, 4);
        cl->setSpacing(6);

        auto *thumb = new QLabel(chip);
        thumb->setFixedSize(44, 34);
        thumb->setScaledContents(true);
        QPixmap pm(path);
        if (!pm.isNull())
            thumb->setPixmap(pm.scaled(88, 68, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
        cl->addWidget(thumb);

        auto *name = new QLabel(info.fileName(), chip);
        name->setToolTip(path);
        name->setMaximumWidth(120);
        name->setObjectName(QStringLiteral("mutedText"));
        cl->addWidget(name);

        auto *rm = new QPushButton(QStringLiteral("×"), chip);
        rm->setObjectName(QStringLiteral("ghostButton"));
        rm->setFixedSize(22, 22);
        rm->setCursor(Qt::PointingHandCursor);
        rm->setToolTip(QStringLiteral("移除这张照片"));
        connect(rm, &QPushButton::clicked, this, [this, i]() {
            if (i >= 0 && i < m_photoPaths.size()) {
                m_photoPaths.removeAt(i);
                rebuildPhotoStrip();
            }
        });
        cl->addWidget(rm);

        m_photoStripLayout->addWidget(chip);
    }
    m_photoStripLayout->addStretch();
    m_photoStripHost->setVisible(true);
}

void DatasetPage::uploadPendingPhotosForSample(int sampleId, const QStringList &paths)
{
    if (sampleId <= 0 || paths.isEmpty())
        return;
    m_photoUploadOkCount = 0;
    m_photoUploadFailCount = 0;
    m_photoUploadRemaining = paths.size();
    setResultState(QStringLiteral("样本已入库，正在上传 %1 张实测照片…").arg(paths.size()),
                   QStringLiteral("muted"));
    for (const QString &p : paths) {
        m_client->uploadSamplePhoto(sampleId, p);
    }
}

// ---------------------------------------------------------------- 模式与多阶段编排

void DatasetPage::setRecordMode(RecordMode mode, bool save, bool animate)
{
    const bool changed = (m_recordMode != mode);
    m_recordMode = mode;
    if (m_modeTabs)
        m_modeTabs->setCurrentIndex(static_cast<int>(mode), animate);
    if (m_modeStack) {
        m_modeStack->setCurrentIndex(static_cast<int>(mode));
        for (int i = 0; i < m_modeStack->count(); ++i) {
            QWidget *w = m_modeStack->widget(i);
            w->setSizePolicy(QSizePolicy::Expanding,
                             i == static_cast<int>(mode) ? QSizePolicy::Minimum : QSizePolicy::Ignored);
        }
        m_modeStack->updateGeometry();
        if (m_modeStack->parentWidget() && m_modeStack->parentWidget()->layout())
            m_modeStack->parentWidget()->layout()->activate();
        if (animate && changed && m_modeFadeAnim && m_modeOpacity) {
            m_modeFadeAnim->stop();
            m_modeOpacity->setEnabled(true);
            m_modeOpacity->setOpacity(0.22);
            m_modeFadeAnim->setStartValue(0.22);
            m_modeFadeAnim->setEndValue(1.0);
            m_modeFadeAnim->start();
        }
    }
    if (save)
        saveSettings();
    updateActionState();
}

void DatasetPage::setProgressPanelVisible(bool visible, bool animate)
{
    if (!m_progressPanel)
        return;
    if (!animate || !m_progressAnim) {
        if (m_progressAnim)
            m_progressAnim->stop();
        m_progressPanel->setMaximumHeight(QWIDGETSIZE_MAX);
        m_progressPanel->setVisible(visible);
        return;
    }

    m_progressAnim->stop();
    if (visible) {
        if (m_progressPanel->isVisible() && m_progressPanel->maximumHeight() >= m_progressPanel->sizeHint().height())
            return;
        m_progressPanel->setMaximumHeight(QWIDGETSIZE_MAX);
        m_progressPanel->setVisible(true);
        if (m_progressPanel->layout())
            m_progressPanel->layout()->activate();
        const int targetH = qMax(36, m_progressPanel->sizeHint().height());
        const int startH = m_progressPanel->height() < targetH ? qMax(0, m_progressPanel->height()) : 0;
        m_progressPanel->setMaximumHeight(startH);
        m_progressAnim->setStartValue(startH);
        m_progressAnim->setEndValue(targetH);
        m_progressAnim->start();
    } else {
        if (!m_progressPanel->isVisible())
            return;
        const int startH = qMax(0, m_progressPanel->height());
        m_progressPanel->setMaximumHeight(startH);
        m_progressAnim->setStartValue(startH);
        m_progressAnim->setEndValue(0);
        m_progressAnim->start();
    }
}

void DatasetPage::rebuildMultiStageRows()
{
    if (!m_multiRowsLayout)
        return;

    for (const auto &rw : m_multiRowWidgets) {
        if (rw.rowWidget) {
            m_multiRowsLayout->removeWidget(rw.rowWidget);
            rw.rowWidget->deleteLater();
        }
    }
    m_multiRowWidgets.clear();

    for (int i = 0; i < m_multiStages.size(); ++i) {
        const StageDef &st = m_multiStages[i];
        auto *rowW = new QWidget(m_modeStack);
        auto *rowL = new QHBoxLayout(rowW);
        rowL->setContentsMargins(0, 0, 0, 0);
        rowL->setSpacing(8);

        auto *idxLbl = new QLabel(QStringLiteral("#%1").arg(i + 1), rowW);
        idxLbl->setObjectName(QStringLiteral("fieldCaption"));
        idxLbl->setFixedWidth(24);
        rowL->addWidget(idxLbl);

        auto *nameEdit = new QLineEdit(st.name, rowW);
        nameEdit->setObjectName(QStringLiteral("textInput"));
        nameEdit->setPlaceholderText(QStringLiteral("阶段名称"));
        nameEdit->setMinimumHeight(34);
        nameEdit->setMinimumWidth(120);
        rowL->addWidget(nameEdit, 1);

        auto *phaseCombo = new QComboBox(rowW);
        phaseCombo->setObjectName(QStringLiteral("deviceCombo"));
        ModernCombo::install(phaseCombo);
        phaseCombo->setMinimumHeight(34);
        phaseCombo->setFixedWidth(98);
        phaseCombo->addItem(QStringLiteral("基线"), QStringLiteral("baseline"));
        phaseCombo->addItem(QStringLiteral("暴露"), QStringLiteral("exposure"));
        phaseCombo->addItem(QStringLiteral("恢复"), QStringLiteral("recovery"));
        const int phIdx = phaseCombo->findData(st.phase);
        if (phIdx >= 0)
            phaseCombo->setCurrentIndex(phIdx);
        rowL->addWidget(phaseCombo);

        auto *secSpin = new QSpinBox(rowW);
        secSpin->setObjectName(QStringLiteral("numInput"));
        secSpin->setMinimumHeight(34);
        secSpin->setRange(1, 3600);
        secSpin->setSuffix(QStringLiteral(" s"));
        secSpin->setValue(qMax(1, st.seconds));
        secSpin->setFixedWidth(96);
        rowL->addWidget(secSpin);

        auto *delBtn = new QPushButton(QStringLiteral("删除"), rowW);
        delBtn->setObjectName(QStringLiteral("ghostButton"));
        delBtn->setMinimumHeight(32);
        delBtn->setCursor(Qt::PointingHandCursor);
        delBtn->setEnabled(m_multiStages.size() > kMinMultiStages);
        rowL->addWidget(delBtn);

        connect(nameEdit, &QLineEdit::textChanged, this, [this, i](const QString &t) {
            if (i >= 0 && i < m_multiStages.size()) {
                m_multiStages[i].name = t;
                saveSettings();
            }
        });
        connect(phaseCombo, &QComboBox::currentIndexChanged, this, [this, i, phaseCombo]() {
            if (i >= 0 && i < m_multiStages.size()) {
                m_multiStages[i].phase = phaseCombo->currentData().toString();
                saveSettings();
            }
        });
        connect(secSpin, &QSpinBox::valueChanged, this, [this, i](int v) {
            if (i >= 0 && i < m_multiStages.size()) {
                m_multiStages[i].seconds = v;
                saveSettings();
            }
        });
        connect(delBtn, &QPushButton::clicked, this, [this, i]() { removeMultiStage(i); });

        m_multiRowsLayout->addWidget(rowW);
        m_multiRowWidgets.append(MultiStageRowWidgets{rowW, idxLbl, nameEdit, phaseCombo, secSpin, delBtn});
    }

    if (m_addStageBtn)
        m_addStageBtn->setEnabled(m_state == RunState::Idle && m_multiStages.size() < kMaxMultiStages);
    if (m_modeStack && m_recordMode == RecordMode::Multi)
        m_modeStack->updateGeometry();
    updateActionState();
}

void DatasetPage::addMultiStage(const StageDef &def, bool save)
{
    if (m_multiStages.size() >= kMaxMultiStages)
        return;
    m_multiStages.append(def);
    rebuildMultiStageRows();
    if (save)
        saveSettings();
}

void DatasetPage::removeMultiStage(int index)
{
    if (m_multiStages.size() <= kMinMultiStages || index < 0 || index >= m_multiStages.size())
        return;
    m_multiStages.removeAt(index);
    rebuildMultiStageRows();
    saveSettings();
}

void DatasetPage::applyMultiPresetCycle()
{
    m_multiStages = {
        StageDef{QStringLiteral("基线"), QStringLiteral("baseline"), 10},
        StageDef{QStringLiteral("暴露 1"), QStringLiteral("exposure"), 20},
        StageDef{QStringLiteral("恢复 1"), QStringLiteral("recovery"), 15},
        StageDef{QStringLiteral("暴露 2"), QStringLiteral("exposure"), 20},
        StageDef{QStringLiteral("恢复 2"), QStringLiteral("recovery"), 15},
    };
    rebuildMultiStageRows();
    saveSettings();
}

void DatasetPage::applyMultiPresetWarmup()
{
    m_multiStages = {
        StageDef{QStringLiteral("预热稳态"), QStringLiteral("baseline"), 15},
        StageDef{QStringLiteral("基线"), QStringLiteral("baseline"), 10},
        StageDef{QStringLiteral("暴露"), QStringLiteral("exposure"), 30},
        StageDef{QStringLiteral("恢复"), QStringLiteral("recovery"), 15},
    };
    rebuildMultiStageRows();
    saveSettings();
}

QVector<DatasetPage::StageDef> DatasetPage::buildActiveStagePlan() const
{
    QVector<StageDef> plan;
    if (m_recordMode == RecordMode::Single) {
        const QString ph = m_singlePhaseCombo->currentData().toString();
        plan.append(StageDef{m_singlePhaseCombo->currentText(), ph, m_singleSecSpin->value()});
        return plan;
    }

    if (m_recordMode == RecordMode::Three) {
        const QVector<StageDef> raw = {
            StageDef{QStringLiteral("基线"), QStringLiteral("baseline"), m_baselineSpin->value()},
            StageDef{QStringLiteral("暴露"), QStringLiteral("exposure"), m_exposureSpin->value()},
            StageDef{QStringLiteral("恢复"), QStringLiteral("recovery"), m_recoverySpin->value()},
        };
        for (const auto &st : raw) {
            if (m_manual || st.seconds > 0)
                plan.append(st);
        }
        if (plan.isEmpty())
            plan.append(StageDef{QStringLiteral("暴露"), QStringLiteral("exposure"), 30});
        return plan;
    }

    for (int i = 0; i < m_multiStages.size(); ++i) {
        StageDef st = m_multiStages[i];
        st.name = st.name.trimmed().isEmpty()
            ? QStringLiteral("%1 %2").arg(phaseDisplayName(st.phase)).arg(i + 1)
            : st.name.trimmed();
        if (m_manual || st.seconds > 0)
            plan.append(st);
    }
    if (plan.isEmpty())
        plan.append(StageDef{QStringLiteral("暴露"), QStringLiteral("exposure"), 30});
    return plan;
}

QString DatasetPage::recordModeCode() const
{
    switch (m_recordMode) {
    case RecordMode::Single: return QStringLiteral("single");
    case RecordMode::Multi: return QStringLiteral("multi");
    default: return QStringLiteral("three");
    }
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

    m_singleSecSpin->setValue(settings.value(QStringLiteral("dataset/singleSec"), 60).toInt());
    const int spIdx = m_singlePhaseCombo->findData(
        settings.value(QStringLiteral("dataset/singlePhase"), QStringLiteral("exposure")).toString());
    if (spIdx >= 0)
        m_singlePhaseCombo->setCurrentIndex(spIdx);

    m_baselineSpin->setValue(settings.value(QStringLiteral("dataset/baselineSec"), 60).toInt());
    m_exposureSpin->setValue(settings.value(QStringLiteral("dataset/exposureSec"), 120).toInt());
    m_recoverySpin->setValue(settings.value(QStringLiteral("dataset/recoverySec"), 120).toInt());

    m_multiStages.clear();
    const QByteArray multiJson = settings.value(QStringLiteral("dataset/multiStages")).toByteArray();
    if (!multiJson.isEmpty()) {
        const QJsonDocument doc = QJsonDocument::fromJson(multiJson);
        if (doc.isArray()) {
            for (const QJsonValue &v : doc.array()) {
                const QJsonObject o = v.toObject();
                m_multiStages.append(StageDef{
                    o.value(QStringLiteral("name")).toString(),
                    o.value(QStringLiteral("phase")).toString(QStringLiteral("exposure")),
                    qBound(1, o.value(QStringLiteral("seconds")).toInt(20), 3600),
                });
            }
        }
    }
    if (m_multiStages.size() < kMinMultiStages) {
        m_multiStages = {
            StageDef{QStringLiteral("基线"), QStringLiteral("baseline"), 10},
            StageDef{QStringLiteral("暴露 1"), QStringLiteral("exposure"), 20},
            StageDef{QStringLiteral("恢复 1"), QStringLiteral("recovery"), 15},
            StageDef{QStringLiteral("暴露 2"), QStringLiteral("exposure"), 20},
            StageDef{QStringLiteral("恢复 2"), QStringLiteral("recovery"), 15},
        };
    }
    rebuildMultiStageRows();

    const int modeInt = settings.value(QStringLiteral("dataset/recordMode"), static_cast<int>(RecordMode::Three)).toInt();
    const RecordMode mode = (modeInt == 0) ? RecordMode::Single
                          : (modeInt == 2) ? RecordMode::Multi
                                           : RecordMode::Three;
    setRecordMode(mode, false, false);

    m_manual = settings.value(QStringLiteral("dataset/manual"), false).toBool();
    if (m_manualTabs)
        m_manualTabs->setCurrentIndex(m_manual ? 1 : 0, false);

    {
        const QSignalBlocker b1(m_freshnessCombo);
        const QSignalBlocker b2(m_edibilityCombo);
        const QSignalBlocker b3(m_scoreCombo);
        const int fIdx = m_freshnessCombo->findData(
            settings.value(QStringLiteral("dataset/freshness"), QStringLiteral("fresh")).toString());
        if (fIdx >= 0) m_freshnessCombo->setCurrentIndex(fIdx);
        const int eIdx = m_edibilityCombo->findData(
            settings.value(QStringLiteral("dataset/edibility"), QStringLiteral("edible")).toString());
        if (eIdx >= 0) m_edibilityCombo->setCurrentIndex(eIdx);
        const int sIdx = m_scoreCombo->findData(
            qBound(0, settings.value(QStringLiteral("dataset/sensoryScore"), 0).toInt(), 5));
        if (sIdx >= 0) m_scoreCombo->setCurrentIndex(sIdx);
    }

    const bool useDays = settings.value(QStringLiteral("dataset/storageInDays"), true).toBool();
    setStorageUnitDays(useDays, false, false);
    setStorageHours(settings.value(QStringLiteral("dataset/storageHours"), -1.0).toDouble(), false);

    m_deviceId = settings.value(QStringLiteral("dataset/deviceId"), QStringLiteral("Olfaction-ESP32")).toString();
    m_fwVersion = settings.value(QStringLiteral("dataset/fwVersion")).toString();
}

void DatasetPage::saveSettings()
{
    if (m_scriptedMode)
        return;
    QSettings settings;
    settings.setValue(QStringLiteral("dataset/baseUrl"), m_urlEdit->text().trimmed());
    settings.setValue(QStringLiteral("dataset/token"), m_tokenEdit->text().trimmed());
    settings.setValue(QStringLiteral("dataset/recordMode"), static_cast<int>(m_recordMode));
    settings.setValue(QStringLiteral("dataset/singleSec"), m_singleSecSpin->value());
    settings.setValue(QStringLiteral("dataset/singlePhase"), m_singlePhaseCombo->currentData().toString());
    settings.setValue(QStringLiteral("dataset/baselineSec"), m_baselineSpin->value());
    settings.setValue(QStringLiteral("dataset/exposureSec"), m_exposureSpin->value());
    settings.setValue(QStringLiteral("dataset/recoverySec"), m_recoverySpin->value());
    settings.setValue(QStringLiteral("dataset/manual"), m_manual);
    settings.setValue(QStringLiteral("dataset/freshness"), m_freshnessCombo->currentData().toString());
    settings.setValue(QStringLiteral("dataset/edibility"), m_edibilityCombo->currentData().toString());
    settings.setValue(QStringLiteral("dataset/storageHours"), storageHoursValue());
    settings.setValue(QStringLiteral("dataset/storageInDays"), m_storageInDays);
    settings.setValue(QStringLiteral("dataset/sensoryScore"), m_scoreCombo->currentData().toInt());

    QJsonArray arr;
    for (const auto &st : m_multiStages) {
        arr.append(QJsonObject{
            {QStringLiteral("name"), st.name},
            {QStringLiteral("phase"), st.phase},
            {QStringLiteral("seconds"), st.seconds},
        });
    }
    settings.setValue(QStringLiteral("dataset/multiStages"),
                      QJsonDocument(arr).toJson(QJsonDocument::Compact));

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

void DatasetPage::dragEnterEvent(QDragEnterEvent *event)
{
    const QMimeData *mime = event->mimeData();
    if (mime && mime->hasUrls()) {
        for (const QUrl &url : mime->urls()) {
            if (!url.isLocalFile())
                continue;
            const QString path = url.toLocalFile();
            if (isSupportedImagePath(path) || (m_state == RunState::Idle && isJsonFilePath(path))) {
                event->acceptProposedAction();
                return;
            }
        }
    }
    event->ignore();
}

void DatasetPage::dropEvent(QDropEvent *event)
{
    const QMimeData *mime = event->mimeData();
    if (!mime || !mime->hasUrls()) {
        event->ignore();
        return;
    }
    int addedPhotos = 0;
    QString jsonPath;
    for (const QUrl &url : mime->urls()) {
        if (!url.isLocalFile())
            continue;
        const QString path = url.toLocalFile();
        if (isJsonFilePath(path) && jsonPath.isEmpty()) {
            jsonPath = path;
        } else if (isSupportedImagePath(path) && m_photoPaths.size() < kMaxPhotos
                   && !m_photoPaths.contains(path)) {
            m_photoPaths.append(path);
            ++addedPhotos;
        }
    }
    bool accepted = false;
    if (!jsonPath.isEmpty() && m_state == RunState::Idle) {
        QFile f(jsonPath);
        if (f.open(QIODevice::ReadOnly)) {
            const QString raw = QString::fromUtf8(f.readAll());
            QJsonObject obj;
            QString err;
            if (parseTestConfigText(raw, &obj, &err)) {
                QString summary, warn;
                if (applyTestConfigJson(obj, &summary, &warn)) {
                    emit logMessage(QStringLiteral("已通过拖入文件注入测试配置：%1").arg(summary));
                    accepted = true;
                }
            } else {
                openJsonInjectDialog(raw);
                accepted = true;
            }
        }
    }
    if (addedPhotos > 0) {
        rebuildPhotoStrip();
        emit logMessage(QStringLiteral("已通过拖拽附加 %1 张实测照片（共 %2 张）")
                            .arg(addedPhotos)
                            .arg(m_photoPaths.size()));
        accepted = true;
    }
    if (accepted)
        event->acceptProposedAction();
    else
        event->ignore();
}

// ---------------------------------------------------------------- 连接

void DatasetPage::setConnectionExpanded(bool expanded, bool animate)
{
    m_connExpanded = expanded;
    if (m_connToggleBtn)
        m_connToggleBtn->setText(expanded ? QStringLiteral("收起") : QStringLiteral("配置"));
    if (!m_connDetails)
        return;

    if (!animate || !m_connAnim) {
        if (m_connAnim)
            m_connAnim->stop();
        m_connDetails->setMaximumHeight(QWIDGETSIZE_MAX);
        m_connDetails->setVisible(expanded);
        return;
    }

    m_connAnim->stop();
    if (expanded) {
        m_connDetails->setMaximumHeight(QWIDGETSIZE_MAX);
        m_connDetails->setVisible(true);
        if (m_connDetails->layout())
            m_connDetails->layout()->activate();
        const int targetH = qMax(96, m_connDetails->sizeHint().height());
        const int startH = m_connDetails->height() < targetH ? qMax(0, m_connDetails->height()) : 0;
        m_connDetails->setMaximumHeight(startH);
        m_connAnim->setStartValue(startH);
        m_connAnim->setEndValue(targetH);
        m_connAnim->start();
    } else {
        if (!m_connDetails->isVisible())
            return;
        const int startH = qMax(0, m_connDetails->height());
        m_connDetails->setMaximumHeight(startH);
        m_connAnim->setStartValue(startH);
        m_connAnim->setEndValue(0);
        m_connAnim->start();
    }
}

void DatasetPage::testConnection()
{
    m_client->setBaseUrl(m_urlEdit->text());
    m_client->setToken(m_tokenEdit->text());
    saveSettings();

    m_pingButton->setEnabled(false);
    setStatusPill(QStringLiteral("连接中…"), QStringLiteral("muted"));
    m_client->ping();
}

void DatasetPage::onPing(bool ok, const QString &message, const QJsonObject &payload)
{
    m_pingButton->setEnabled(true);
    m_lastPing = payload;
    m_serverOnline = ok;
    if (!ok) {
        setStatusPill(QStringLiteral("连接失败"), QStringLiteral("err"));
        m_connHint->setText(QStringLiteral("连接失败：%1").arg(message));
        setConnectionExpanded(true);
        return;
    }
    setStatusPill(message, QStringLiteral("ok"));
    const bool authRequired = payload.value(QStringLiteral("authRequired")).toBool();
    const bool authOk = payload.value(QStringLiteral("authOk")).toBool();
    if (authRequired && !authOk) {
        m_connHint->setText(QStringLiteral("%1。上传前请填写正确的上传密钥。").arg(message));
        setConnectionExpanded(true);
    } else {
        m_connHint->setText(QStringLiteral("%1。上传失败会自动存入本机 offline_queue/，联网后一键补传。")
                                .arg(message));
        setConnectionExpanded(false);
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
    m_refreshBatchesButton->setEnabled(true);
    if (!ok) {
        m_batchHint->setText(QStringLiteral("批次同步失败：%1").arg(error));
        m_batchHint->setStyleSheet(m_dark ? QStringLiteral("color:#FF8A8F;") : QStringLiteral("color:#D92D20;"));
        return;
    }
    m_batchHint->setStyleSheet(QString());
    m_batchesCache = items;

    const int keepId = QSettings().value(QStringLiteral("dataset/lastBatchId"), 0).toInt();
    const int currentId = m_batchCombo->currentData().toInt();
    m_batchCombo->blockSignals(true);
    m_batchCombo->clear();

    int sampleTotal = 0;
    for (const QJsonValue &value : items) {
        const QJsonObject batch = value.toObject();
        const int id = batch.value(QStringLiteral("id")).toInt();
        const QString code = batch.value(QStringLiteral("batch_code")).toString();
        const QString subName = batch.value(QStringLiteral("food_sub_name")).toString();
        const QString category = subName.isEmpty()
            ? categoryLabel(batch.value(QStringLiteral("food_category")).toString())
            : QStringLiteral("%1·%2").arg(categoryLabel(batch.value(QStringLiteral("food_category")).toString()), subName);
        const QString env = formatBatchEnv(batch);
        const int samples = batch.value(QStringLiteral("sample_count")).toInt();
        sampleTotal += samples;
        m_batchCombo->addItem(
            QStringLiteral("%1 · %2 · %3 · %4 样本").arg(code, category, env).arg(samples),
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

    if (m_serverOnline || m_statusPillKind == QStringLiteral("ok")) {
        const QString summary = QStringLiteral("已连接 · %1 批次 / %2 样本")
                                    .arg(static_cast<int>(items.size()))
                                    .arg(sampleTotal);
        setStatusPill(summary, QStringLiteral("ok"));
        if (m_connHint && m_lastPing.value(QStringLiteral("authRequired")).toBool()
            && !m_lastPing.value(QStringLiteral("authOk")).toBool()) {
            m_connHint->setText(QStringLiteral("%1。上传前请填写正确的上传密钥。").arg(summary));
        } else if (m_connHint) {
            m_connHint->setText(QStringLiteral("%1。上传失败会自动存入本机 offline_queue/，联网后一键补传。")
                                    .arg(summary));
        }
    }

    if (items.isEmpty()) {
        m_batchHint->setText(QStringLiteral("服务器还没有批次：点「新建批次」创建第一个物理批次。"));
    } else {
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

void DatasetPage::onFreshnessChanged(int)
{
    const QString code = m_freshnessCombo->currentData().toString();
    const QSignalBlocker blockEdib(m_edibilityCombo);
    const QSignalBlocker blockScore(m_scoreCombo);

    const auto pickEdib = [this](const QString &val) {
        const int idx = m_edibilityCombo->findData(val);
        if (idx >= 0) m_edibilityCombo->setCurrentIndex(idx);
    };
    const auto pickScore = [this](int val) {
        const int idx = m_scoreCombo->findData(val);
        if (idx >= 0) m_scoreCombo->setCurrentIndex(idx);
    };
    const int curScore = m_scoreCombo->currentData().toInt();

    if (code == QStringLiteral("fresh")) {
        pickEdib(QStringLiteral("edible"));
        if (curScore == 0) pickScore(5);
    } else if (code == QStringLiteral("sub_fresh")) {
        pickEdib(QStringLiteral("eat_soon"));
        if (curScore == 0 || curScore == 5 || curScore == 1) pickScore(3);
    } else if (code == QStringLiteral("spoiled")) {
        pickEdib(QStringLiteral("inedible"));
        if (curScore == 0 || curScore >= 3) pickScore(1);
    } else if (code == QStringLiteral("na")) {
        pickEdib(QStringLiteral("na"));
        pickScore(0);
    }
    saveSettings();
}

void DatasetPage::setStorageUnitDays(bool useDays, bool convertValue, bool animate)
{
    const double curHours = convertValue ? storageHoursValue() : -1.0;
    m_storageInDays = useDays;
    if (m_unitTabs)
        m_unitTabs->setCurrentIndex(useDays ? 0 : 1, animate);

    if (m_storageSpin) {
        const QSignalBlocker block(m_storageSpin);
        if (useDays) {
            m_storageSpin->setRange(-1.0, 999.0);
            m_storageSpin->setSingleStep(0.5);
            m_storageSpin->setDecimals(1);
            m_storageSpin->setSuffix(QStringLiteral(" 天"));
        } else {
            m_storageSpin->setRange(-1.0, 20000.0);
            m_storageSpin->setSingleStep(1.0);
            m_storageSpin->setDecimals(1);
            m_storageSpin->setSuffix(QStringLiteral(" h"));
        }
        if (convertValue) {
            if (curHours < 0.0)
                m_storageSpin->setValue(-1.0);
            else
                m_storageSpin->setValue(useDays ? (curHours / 24.0) : curHours);
        }
    }
}

void DatasetPage::setStorageHours(double hours, bool save)
{
    if (!m_storageSpin)
        return;
    {
        const QSignalBlocker block(m_storageSpin);
        if (hours < 0.0)
            m_storageSpin->setValue(-1.0);
        else
            m_storageSpin->setValue(m_storageInDays ? (hours / 24.0) : hours);
    }
    if (save)
        saveSettings();
}

double DatasetPage::storageHoursValue() const
{
    if (!m_storageSpin)
        return -1.0;
    const double v = m_storageSpin->value();
    if (v < 0.0)
        return -1.0;
    return m_storageInDays ? (v * 24.0) : v;
}

void DatasetPage::openNewBatchDialog()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("新建批次"));
    dialog.setMinimumWidth(440);
    dialog.setStyleSheet(QStringLiteral("QDialog { background:%1; }"
                                        "QComboBox#deviceCombo::drop-down { border: none; width: 26px; }"
                                        "QComboBox#deviceCombo::down-arrow { image: url(:/assets/icons/chevron_down.svg);"
                                        " width: 12px; height: 12px; }")
                             .arg(m_dark ? QStringLiteral("#141922") : QStringLiteral("#FFFFFF")));

    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(20, 18, 20, 18);
    layout->setSpacing(12);

    auto *title = new QLabel(QStringLiteral("新建物理批次"), &dialog);
    title->setObjectName(QStringLiteral("sectionTitle"));
    layout->addWidget(title);
    auto *hint = new QLabel(QStringLiteral("输入中文子类名称会自动补全英文编码，同类样品请放在同一批次。"), &dialog);
    hint->setObjectName(QStringLiteral("mutedText"));
    hint->setWordWrap(true);
    layout->addWidget(hint);

    auto *form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignLeft);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(8);

    auto *categoryCombo = new QComboBox(&dialog);
    categoryCombo->setObjectName(QStringLiteral("deviceCombo"));
    ModernCombo::install(categoryCombo);
    categoryCombo->setMinimumHeight(34);
    categoryCombo->addItem(QStringLiteral("水果"), QStringLiteral("fruit"));
    categoryCombo->addItem(QStringLiteral("肉类"), QStringLiteral("meat"));
    categoryCombo->addItem(QStringLiteral("蔬菜"), QStringLiteral("vegetable"));
    categoryCombo->addItem(QStringLiteral("空白对照"), QStringLiteral("blank"));
    categoryCombo->addItem(QStringLiteral("混合"), QStringLiteral("mixed"));
    form->addRow(makeCaption(QStringLiteral("食物大类"), &dialog), categoryCombo);

    auto *subNameEdit = new QLineEdit(&dialog);
    subNameEdit->setObjectName(QStringLiteral("textInput"));
    subNameEdit->setPlaceholderText(QStringLiteral("如 苹果 / 脐橙 / 香蕉 / 空气（输入中文自动填编码）"));
    subNameEdit->setClearButtonEnabled(true);
    subNameEdit->setMinimumHeight(34);
    form->addRow(makeCaption(QStringLiteral("子类名称"), &dialog), subNameEdit);

    auto *subCodeEdit = new QLineEdit(&dialog);
    subCodeEdit->setObjectName(QStringLiteral("textInput"));
    subCodeEdit->setPlaceholderText(QStringLiteral("自动生成，如 apple / orange / air（可改）"));
    subCodeEdit->setClearButtonEnabled(true);
    subCodeEdit->setMinimumHeight(34);
    form->addRow(makeCaption(QStringLiteral("子类编码"), &dialog), subCodeEdit);

    bool subCodeManuallyEdited = false;
    connect(subCodeEdit, &QLineEdit::textEdited, &dialog, [&subCodeManuallyEdited]() {
        subCodeManuallyEdited = true;
    });
    connect(subNameEdit, &QLineEdit::textChanged, &dialog, [&](const QString &text) {
        if (subCodeManuallyEdited)
            return;
        const QString guessed = guessFoodSubCode(text);
        if (!guessed.isEmpty())
            subCodeEdit->setText(guessed);
    });

    auto *envCombo = new QComboBox(&dialog);
    envCombo->setObjectName(QStringLiteral("deviceCombo"));
    ModernCombo::install(envCombo);
    envCombo->setMinimumHeight(34);
    envCombo->setEditable(true);
    envCombo->setInsertPolicy(QComboBox::NoInsert);

    const QJsonValue liveTemp = m_lastSensor.value(QStringLiteral("temp_c"));
    const QJsonValue liveHumi = m_lastSensor.value(QStringLiteral("humidity_pct"));
    const bool hasLiveEnv = liveTemp.isDouble() && liveHumi.isDouble();
    QString liveEnvNumbers;
    if (hasLiveEnv) {
        liveEnvNumbers = QStringLiteral("%1℃ / %2%RH")
                             .arg(QString::number(liveTemp.toDouble(), 'f', 1),
                                  QString::number(liveHumi.toDouble(), 'f', 1));
        envCombo->addItem(QStringLiteral("实测 ") + liveEnvNumbers, QStringLiteral("measured"));
    }

    envCombo->addItem(QStringLiteral("常温存储"), QStringLiteral("room_25c"));
    envCombo->addItem(QStringLiteral("冰箱存储"), QStringLiteral("fridge_4c"));
    envCombo->lineEdit()->setPlaceholderText(QStringLiteral("选冰箱存储/常温存储，或直接填写实测温湿度"));
    envCombo->lineEdit()->setClearButtonEnabled(true);
    if (hasLiveEnv)
        envCombo->setCurrentIndex(0);
    form->addRow(makeCaption(QStringLiteral("存储环境"), &dialog), envCombo);

    auto *envHint = new QLabel(&dialog);
    envHint->setObjectName(QStringLiteral("mutedText"));
    envHint->setWordWrap(true);
    envHint->setText(hasLiveEnv
        ? QStringLiteral("已自动带入实时温湿度（%1），将直接作为该批次的存储环境与温度元数据。")
              .arg(liveEnvNumbers)
        : QStringLiteral("上位机暂未收到实时帧：点右侧箭头选「冰箱存储 / 常温存储」，或直接填写（如 常温存储 21.5℃ / 54%RH）。"));
    form->addRow(envHint);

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
    containerEdit->setPlaceholderText(QStringLiteral("如 透明塑料盒 / 保鲜盒 / 敞口盘（可空）"));
    containerEdit->setClearButtonEnabled(true);
    containerEdit->setMinimumHeight(34);
    form->addRow(makeCaption(QStringLiteral("容器"), &dialog), containerEdit);

    auto *noteEdit = new QLineEdit(&dialog);
    noteEdit->setObjectName(QStringLiteral("textInput"));
    noteEdit->setPlaceholderText(QStringLiteral("来源、处理方式等（可选）"));
    noteEdit->setClearButtonEnabled(true);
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

    const QString envText = envCombo->currentText().trimmed();
    QString envCode;
    bool envIsPreset = false;
    const int envIndex = envCombo->findText(envText);
    if (envIndex >= 0) {
        const QString data = envCombo->itemData(envIndex).toString();
        if (!data.isEmpty() && data != QStringLiteral("measured")) {
            envCode = data;
            envIsPreset = true;
        }
    }

    static const QRegularExpression numberRe(QStringLiteral("(-?\\d+(?:\\.\\d+)?)"));
    const QRegularExpressionMatch match = numberRe.match(envText);
    bool hasTempNum = false;
    const double parsedTemp = match.hasMatch() ? match.captured(1).toDouble(&hasTempNum) : 0.0;

    if (envCode.isEmpty()) {
        const QString lower = envText.toLower();
        if (lower.contains(QStringLiteral("冰箱")) || lower.contains(QStringLiteral("冷藏"))
            || lower.contains(QStringLiteral("fridge"))) {
            envCode = QStringLiteral("fridge_4c");
        } else if (lower.contains(QStringLiteral("室温")) || lower.contains(QStringLiteral("常温"))
                   || lower.contains(QStringLiteral("室内")) || lower.contains(QStringLiteral("room"))) {
            envCode = QStringLiteral("room_25c");
        } else {
            envCode = (hasTempNum && parsedTemp <= 12.0)
                ? QStringLiteral("fridge_4c")
                : QStringLiteral("room_25c");
        }
    }
    batch.insert(QStringLiteral("env_domain"), envCode);
    if (!envIsPreset && hasTempNum)
        batch.insert(QStringLiteral("storage_temp_target_c"), parsedTemp);

    if (weightSpin->value() > 0)
        batch.insert(QStringLiteral("weight_g"), weightSpin->value());
    const QString container = containerEdit->text().trimmed();
    if (!container.isEmpty())
        batch.insert(QStringLiteral("container_type"), container);

    QString note = noteEdit->text().trimmed();
    if (!envIsPreset && !envText.isEmpty()) {
        const QString envNote = QStringLiteral("环境：%1").arg(envText);
        note = note.isEmpty() ? envNote : (note + QStringLiteral("；") + envNote);
    }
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

QJsonObject DatasetPage::exportCurrentConfigJson() const
{
    QJsonObject obj;
    const int batchIdx = m_batchCombo ? m_batchCombo->currentIndex() : -1;
    if (batchIdx >= 0 && batchIdx < m_batchesCache.size()) {
        const QJsonObject b = m_batchesCache.at(batchIdx).toObject();
        const QString code = b.value(QStringLiteral("batch_code")).toString();
        if (!code.isEmpty())
            obj.insert(QStringLiteral("batch_code"), code);
    } else if (currentBatchId() > 0) {
        obj.insert(QStringLiteral("batch_id"), currentBatchId());
    }

    if (m_freshnessCombo)
        obj.insert(QStringLiteral("freshness"), m_freshnessCombo->currentData().toString());
    if (m_edibilityCombo)
        obj.insert(QStringLiteral("edibility"), m_edibilityCombo->currentData().toString());

    const double hrs = storageHoursValue();
    if (hrs >= 0.0) {
        if (m_storageInDays)
            obj.insert(QStringLiteral("storage_days"), qRound(hrs / 24.0 * 10.0) / 10.0);
        else
            obj.insert(QStringLiteral("storage_hours"), qRound(hrs * 10.0) / 10.0);
    }

    if (m_scoreCombo && m_scoreCombo->currentData().toInt() > 0)
        obj.insert(QStringLiteral("sensory_score"), m_scoreCombo->currentData().toInt());

    if (m_noteEdit && !m_noteEdit->text().trimmed().isEmpty())
        obj.insert(QStringLiteral("note"), m_noteEdit->text().trimmed());

    obj.insert(QStringLiteral("record_mode"), recordModeCode());
    obj.insert(QStringLiteral("manual_mode"), m_manual);

    if (m_recordMode == RecordMode::Single) {
        if (m_singlePhaseCombo)
            obj.insert(QStringLiteral("single_phase"), m_singlePhaseCombo->currentData().toString());
        if (m_singleSecSpin)
            obj.insert(QStringLiteral("single_seconds"), m_singleSecSpin->value());
    } else if (m_recordMode == RecordMode::Three) {
        if (m_baselineSpin) obj.insert(QStringLiteral("baseline_s"), m_baselineSpin->value());
        if (m_exposureSpin) obj.insert(QStringLiteral("exposure_s"), m_exposureSpin->value());
        if (m_recoverySpin) obj.insert(QStringLiteral("recovery_s"), m_recoverySpin->value());
    } else {
        QJsonArray arr;
        for (const auto &st : m_multiStages) {
            arr.append(QJsonObject{
                {QStringLiteral("name"), st.name},
                {QStringLiteral("phase"), st.phase},
                {QStringLiteral("seconds"), st.seconds},
            });
        }
        obj.insert(QStringLiteral("stages"), arr);
    }

    if (m_heaterCombo) {
        const QString prof = m_heaterCombo->currentData().toString();
        if (!prof.isEmpty())
            obj.insert(QStringLiteral("heater_profile"), prof);
    }
    return obj;
}

void DatasetPage::openJsonInjectDialog(const QString &initialText)
{
    if (m_state != RunState::Idle)
        return;
    JsonInjectDialog dialog(initialText, exportCurrentConfigJson(), m_dark, this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    QString summary;
    QString warn;
    if (applyTestConfigJson(dialog.parsedObject(), &summary, &warn)) {
        QString msg = QStringLiteral("JSON 已注入：%1").arg(summary);
        if (!warn.isEmpty())
            msg += QStringLiteral("（%1）").arg(warn);
        emit logMessage(msg);
    }
}

bool DatasetPage::applyTestConfigJson(const QJsonObject &obj, QString *summaryOut, QString *warnOut)
{
    if (m_state != RunState::Idle)
        return false;

    QStringList applied;
    QStringList warnings;

    // 1. 批次匹配（支持 batch_id / batch_code / batch 精确与关键词模糊匹配）
    int targetBatchIdx = -1;
    QString requestedBatch;
    if (obj.contains(QStringLiteral("batch_id")) && obj.value(QStringLiteral("batch_id")).toInt() > 0) {
        const int bid = obj.value(QStringLiteral("batch_id")).toInt();
        requestedBatch = QStringLiteral("#%1").arg(bid);
        targetBatchIdx = m_batchCombo->findData(bid);
    } else {
        requestedBatch = obj.contains(QStringLiteral("batch_code"))
            ? obj.value(QStringLiteral("batch_code")).toString().trimmed()
            : obj.value(QStringLiteral("batch")).toString().trimmed();
        if (!requestedBatch.isEmpty()) {
            const QString keyLower = requestedBatch.toLower();
            // 优先精确匹配 batch_code
            for (int i = 0; i < m_batchesCache.size() && i < m_batchCombo->count(); ++i) {
                const QString code = m_batchesCache.at(i).toObject().value(QStringLiteral("batch_code")).toString().trimmed();
                if (code.compare(requestedBatch, Qt::CaseInsensitive) == 0) {
                    targetBatchIdx = i;
                    break;
                }
            }
            // 其次包含匹配 batch_code / food_sub_name / 下拉文本
            if (targetBatchIdx < 0) {
                for (int i = 0; i < m_batchCombo->count(); ++i) {
                    const QString itemText = m_batchCombo->itemText(i).toLower();
                    if (itemText.contains(keyLower)) {
                        targetBatchIdx = i;
                        break;
                    }
                }
            }
        }
    }
    if (!requestedBatch.isEmpty()) {
        if (targetBatchIdx >= 0) {
            const QSignalBlocker blockBatch(m_batchCombo);
            m_batchCombo->setCurrentIndex(targetBatchIdx);
            applied << QStringLiteral("批次");
        } else {
            warnings << QStringLiteral("未找到批次「%1」，请先同步或新建批次").arg(requestedBatch);
        }
    }

    // 2. 新鲜度 / 可食用性 / 感官评分
    const bool hasExplicitEdibility = obj.contains(QStringLiteral("edibility"))
        || obj.contains(QStringLiteral("edibility_label"));
    const bool hasExplicitScore = obj.contains(QStringLiteral("sensory_score"))
        || obj.contains(QStringLiteral("score"));

    const QString freshRaw = obj.contains(QStringLiteral("freshness"))
        ? obj.value(QStringLiteral("freshness")).toString()
        : obj.value(QStringLiteral("freshness_label")).toString();
    if (!freshRaw.isEmpty()) {
        const QString code = normalizeFreshnessCode(freshRaw);
        const int idx = code.isEmpty() ? -1 : m_freshnessCombo->findData(code);
        if (idx >= 0) {
            {
                const QSignalBlocker blockF(m_freshnessCombo);
                m_freshnessCombo->setCurrentIndex(idx);
            }
            if (!hasExplicitEdibility && !hasExplicitScore)
                onFreshnessChanged(idx);
            applied << QStringLiteral("新鲜度");
        } else {
            warnings << QStringLiteral("无法识别新鲜度「%1」").arg(freshRaw);
        }
    }

    if (hasExplicitEdibility) {
        const QString edibRaw = obj.contains(QStringLiteral("edibility"))
            ? obj.value(QStringLiteral("edibility")).toString()
            : obj.value(QStringLiteral("edibility_label")).toString();
        const QString code = normalizeEdibilityCode(edibRaw);
        const int idx = code.isEmpty() ? -1 : m_edibilityCombo->findData(code);
        if (idx >= 0) {
            const QSignalBlocker blockE(m_edibilityCombo);
            m_edibilityCombo->setCurrentIndex(idx);
            applied << QStringLiteral("可食用性");
        } else if (!edibRaw.isEmpty()) {
            warnings << QStringLiteral("无法识别可食用性「%1」").arg(edibRaw);
        }
    }

    if (hasExplicitScore) {
        const QJsonValue v = obj.contains(QStringLiteral("sensory_score"))
            ? obj.value(QStringLiteral("sensory_score"))
            : obj.value(QStringLiteral("score"));
        const int sc = v.isNull() ? 0 : qBound(0, v.toInt(0), 5);
        const int idx = m_scoreCombo->findData(sc);
        if (idx >= 0) {
            const QSignalBlocker blockS(m_scoreCombo);
            m_scoreCombo->setCurrentIndex(idx);
            applied << QStringLiteral("感官评分");
        }
    }

    // 3. 存放时长（支持 storage_days / storage_hours / storage_unit）
    if (obj.contains(QStringLiteral("storage_days"))) {
        const QJsonValue v = obj.value(QStringLiteral("storage_days"));
        setStorageUnitDays(true, false, true);
        if (v.isNull() || (v.isDouble() && v.toDouble() < 0.0))
            setStorageHours(-1.0, false);
        else if (v.isDouble())
            setStorageHours(v.toDouble() * 24.0, false);
        applied << QStringLiteral("存放时长");
    } else if (obj.contains(QStringLiteral("storage_hours"))) {
        const QJsonValue v = obj.value(QStringLiteral("storage_hours"));
        const QString unitRaw = obj.value(QStringLiteral("storage_unit")).toString().trimmed().toLower();
        if (v.isNull() || (v.isDouble() && v.toDouble() < 0.0)) {
            setStorageHours(-1.0, false);
        } else if (v.isDouble()) {
            const double hrs = v.toDouble();
            bool useDays = m_storageInDays;
            if (unitRaw == QStringLiteral("hour") || unitRaw == QStringLiteral("h")
                || unitRaw == QStringLiteral("时"))
                useDays = false;
            else if (unitRaw == QStringLiteral("day") || unitRaw == QStringLiteral("d")
                     || unitRaw == QStringLiteral("天"))
                useDays = true;
            else
                useDays = (hrs >= 24.0);
            setStorageUnitDays(useDays, false, true);
            setStorageHours(hrs, false);
        }
        applied << QStringLiteral("存放时长");
    }

    // 4. 备注
    if (obj.contains(QStringLiteral("note")) || obj.contains(QStringLiteral("notes"))
        || obj.contains(QStringLiteral("remark"))) {
        const QString noteVal = obj.contains(QStringLiteral("note"))
            ? obj.value(QStringLiteral("note")).toString()
            : (obj.contains(QStringLiteral("notes"))
                   ? obj.value(QStringLiteral("notes")).toString()
                   : obj.value(QStringLiteral("remark")).toString());
        m_noteEdit->setText(noteVal);
        applied << QStringLiteral("备注");
    }

    // 5. 录制模式与各阶段时长
    const QString modeRaw = obj.contains(QStringLiteral("record_mode"))
        ? obj.value(QStringLiteral("record_mode")).toString()
        : obj.value(QStringLiteral("mode")).toString();
    QString modeNorm = normalizeRecordModeCode(modeRaw);

    const QJsonArray stagesArr = obj.value(QStringLiteral("stages")).toArray();
    const bool hasThreeFields = obj.contains(QStringLiteral("baseline_s"))
        || obj.contains(QStringLiteral("exposure_s"))
        || obj.contains(QStringLiteral("recovery_s"))
        || obj.contains(QStringLiteral("baseline_sec"))
        || obj.contains(QStringLiteral("exposure_sec"))
        || obj.contains(QStringLiteral("recovery_sec"))
        || obj.value(QStringLiteral("three_stage")).isObject();
    const bool hasSingleFields = obj.contains(QStringLiteral("single_phase"))
        || obj.contains(QStringLiteral("single_seconds"))
        || obj.contains(QStringLiteral("phase"))
        || obj.contains(QStringLiteral("duration_s"));

    if (modeNorm.isEmpty()) {
        if (stagesArr.size() >= kMinMultiStages)
            modeNorm = QStringLiteral("multi");
        else if (hasThreeFields)
            modeNorm = QStringLiteral("three");
        else if (hasSingleFields || stagesArr.size() == 1)
            modeNorm = QStringLiteral("single");
    }

    if (modeNorm == QStringLiteral("single")) {
        setRecordMode(RecordMode::Single, false, true);
        QString phRaw = obj.contains(QStringLiteral("single_phase"))
            ? obj.value(QStringLiteral("single_phase")).toString()
            : obj.value(QStringLiteral("phase")).toString();
        int sec = obj.contains(QStringLiteral("single_seconds"))
            ? obj.value(QStringLiteral("single_seconds")).toInt(-1)
            : obj.value(QStringLiteral("duration_s")).toInt(-1);
        if (stagesArr.size() == 1) {
            const QJsonObject st = stagesArr.at(0).toObject();
            if (phRaw.isEmpty())
                phRaw = st.contains(QStringLiteral("phase")) ? st.value(QStringLiteral("phase")).toString()
                                                             : st.value(QStringLiteral("type")).toString();
            if (sec < 0)
                sec = st.contains(QStringLiteral("seconds")) ? st.value(QStringLiteral("seconds")).toInt(-1)
                                                             : st.value(QStringLiteral("duration_s")).toInt(-1);
        }
        const QString phNorm = normalizePhaseCode(phRaw);
        if (!phNorm.isEmpty()) {
            const int idx = m_singlePhaseCombo->findData(phNorm);
            if (idx >= 0) {
                const QSignalBlocker b(m_singlePhaseCombo);
                m_singlePhaseCombo->setCurrentIndex(idx);
            }
        }
        if (sec > 0) {
            const QSignalBlocker b(m_singleSecSpin);
            m_singleSecSpin->setValue(qBound(1, sec, 7200));
        }
        applied << QStringLiteral("单阶段配置");
    } else if (modeNorm == QStringLiteral("three")) {
        setRecordMode(RecordMode::Three, false, true);
        const QJsonObject ts = obj.value(QStringLiteral("three_stage")).toObject();
        const auto pickSec = [&obj, &ts](const QString &k1, const QString &k2) -> int {
            if (obj.contains(k1)) return obj.value(k1).toInt(-1);
            if (obj.contains(k2)) return obj.value(k2).toInt(-1);
            if (ts.contains(k1)) return ts.value(k1).toInt(-1);
            if (ts.contains(k2)) return ts.value(k2).toInt(-1);
            return -1;
        };
        int bSec = pickSec(QStringLiteral("baseline_s"), QStringLiteral("baseline_sec"));
        int eSec = pickSec(QStringLiteral("exposure_s"), QStringLiteral("exposure_sec"));
        int rSec = pickSec(QStringLiteral("recovery_s"), QStringLiteral("recovery_sec"));
        if (stagesArr.size() == 3 && bSec < 0 && eSec < 0 && rSec < 0) {
            const auto getStSec = [](const QJsonObject &st) {
                return st.contains(QStringLiteral("seconds")) ? st.value(QStringLiteral("seconds")).toInt(-1)
                                                              : st.value(QStringLiteral("duration_s")).toInt(-1);
            };
            bSec = getStSec(stagesArr.at(0).toObject());
            eSec = getStSec(stagesArr.at(1).toObject());
            rSec = getStSec(stagesArr.at(2).toObject());
        }
        if (bSec >= 0) {
            const QSignalBlocker b(m_baselineSpin);
            m_baselineSpin->setValue(qBound(0, bSec, 900));
        }
        if (eSec >= 0) {
            const QSignalBlocker b(m_exposureSpin);
            m_exposureSpin->setValue(qBound(0, eSec, 900));
        }
        if (rSec >= 0) {
            const QSignalBlocker b(m_recoverySpin);
            m_recoverySpin->setValue(qBound(0, rSec, 900));
        }
        applied << QStringLiteral("三阶段配置");
    } else if (modeNorm == QStringLiteral("multi")) {
        setRecordMode(RecordMode::Multi, false, true);
        if (stagesArr.size() >= kMinMultiStages) {
            QVector<StageDef> parsedStages;
            for (int i = 0; i < stagesArr.size() && i < kMaxMultiStages; ++i) {
                const QJsonObject st = stagesArr.at(i).toObject();
                const QString phRaw = st.contains(QStringLiteral("phase"))
                    ? st.value(QStringLiteral("phase")).toString()
                    : st.value(QStringLiteral("type")).toString();
                QString ph = normalizePhaseCode(phRaw);
                if (ph.isEmpty())
                    ph = QStringLiteral("exposure");
                QString name = st.value(QStringLiteral("name")).toString().trimmed();
                if (name.isEmpty())
                    name = phaseDisplayName(ph);
                const int sec = st.contains(QStringLiteral("seconds"))
                    ? st.value(QStringLiteral("seconds")).toInt(60)
                    : st.value(QStringLiteral("duration_s")).toInt(60);
                parsedStages.append(StageDef{name, ph, qBound(1, sec, 3600)});
            }
            if (parsedStages.size() >= kMinMultiStages) {
                m_multiStages = parsedStages;
                rebuildMultiStageRows();
            }
        }
        applied << QStringLiteral("多阶段配置");
    }

    // 6. 手动 / 定时模式
    if (obj.contains(QStringLiteral("manual_mode")) || obj.contains(QStringLiteral("manual"))) {
        const QJsonValue mv = obj.contains(QStringLiteral("manual_mode"))
            ? obj.value(QStringLiteral("manual_mode"))
            : obj.value(QStringLiteral("manual"));
        bool manualVal = m_manual;
        if (mv.isBool()) {
            manualVal = mv.toBool();
        } else if (mv.isString()) {
            const QString s = mv.toString().trimmed().toLower();
            if (s == QStringLiteral("manual") || s == QStringLiteral("true") || s == QStringLiteral("手动"))
                manualVal = true;
            else if (s == QStringLiteral("timer") || s == QStringLiteral("auto")
                     || s == QStringLiteral("false") || s == QStringLiteral("定时"))
                manualVal = false;
        }
        m_manual = manualVal;
        if (m_manualTabs)
            m_manualTabs->setCurrentIndex(m_manual ? 1 : 0, true);
        applied << (m_manual ? QStringLiteral("手动切段") : QStringLiteral("定时切段"));
    }

    // 7. 加热调制模式（若设备已连接则自动下发切换）
    const QString heaterRaw = obj.contains(QStringLiteral("heater_profile"))
        ? obj.value(QStringLiteral("heater_profile")).toString()
        : obj.value(QStringLiteral("heater")).toString();
    if (!heaterRaw.isEmpty()) {
        const QString prof = normalizeHeaterProfileCode(heaterRaw);
        const int idx = prof.isEmpty() ? -1 : m_heaterCombo->findData(prof);
        if (idx >= 0) {
            const bool needEmit = (m_heaterCombo->currentIndex() != idx || m_deviceHeaterProfile != prof);
            {
                const QSignalBlocker bh(m_heaterCombo);
                m_heaterCombo->setCurrentIndex(idx);
            }
            if (m_linkConnected && needEmit) {
                if (m_heaterHint)
                    m_heaterHint->setText(QStringLiteral("正在下发切换…"));
                emit heaterProfileRequested(prof);
            } else if (!m_linkConnected && m_heaterHint) {
                m_heaterHint->setText(QStringLiteral("未连接设备，连接后可下发切换"));
            }
            applied << QStringLiteral("加热调制");
        } else {
            warnings << QStringLiteral("无法识别加热模式「%1」").arg(heaterRaw);
        }
    }

    saveSettings();
    updateActionState();

    const QString summary = applied.isEmpty() ? QStringLiteral("无可应用字段")
                                              : applied.join(QStringLiteral("、"));
    const QString warn = warnings.join(QStringLiteral("；"));
    if (summaryOut) *summaryOut = summary;
    if (warnOut) *warnOut = warn;

    if (m_batchHint) {
        if (!warn.isEmpty()) {
            m_batchHint->setText(QStringLiteral("已注入 %1 · 注意：%2").arg(summary, warn));
            m_batchHint->setStyleSheet(m_dark ? QStringLiteral("color:#FDB022;")
                                              : QStringLiteral("color:#B54708;"));
        } else {
            m_batchHint->setText(QStringLiteral("JSON 已注入：%1").arg(summary));
            m_batchHint->setStyleSheet(m_dark ? QStringLiteral("color:#4ADE9F;")
                                              : QStringLiteral("color:#0E9F6E;"));
        }
    }
    return true;
}

// ---------------------------------------------------------------- 录制状态机（断线暂停续测 + 本地补传）

qint64 DatasetPage::effectiveElapsedMs() const
{
    if (m_state == RunState::Idle)
        return 0;
    const qint64 raw = (m_state == RunState::Paused) ? m_pausedAtMs : m_clock.elapsed();
    return qMax<qint64>(0, raw - m_totalPausedMs);
}

void DatasetPage::setLinkState(bool connected, const QString &text)
{
    m_linkConnected = connected;
    m_linkText = text;

    if (!connected && m_state == RunState::Recording) {
        // 断线绝不丢数据：自动暂停并保留所有已采帧，重连后自动恢复
        pauseRecording(true);
    } else if (connected && m_state == RunState::Paused && m_pausedByDisconnect) {
        // 设备重连：自动接着上次暂停的位置继续采集
        resumeRecording();
        emit logMessage(QStringLiteral("设备已重连，已自动恢复录制（继续保留 %1 帧）")
                            .arg(static_cast<int>(m_frames.size())));
    }

    if (m_linkHint) {
        if (connected) {
            m_linkHint->setText(QStringLiteral("设备已连接：%1 · 录制将采集真实帧").arg(text));
        } else if (m_state == RunState::Paused) {
            m_linkHint->setText(
                QStringLiteral("设备已断开 · 已自动暂停并保留 %1 帧；重连后将自动继续，也可点「存入本地补传」")
                    .arg(static_cast<int>(m_frames.size())));
        } else {
            m_linkHint->setText(QStringLiteral("设备未连接：请先在左侧连接 BLE 或串口"));
        }
    }
    if (!connected) {
        m_deviceHeaterProfile.clear();
        if (m_heaterHint)
            m_heaterHint->setText(QStringLiteral("连接设备后可在线切换"));
        if (m_tmLiveHost)
            m_tmLiveHost->setVisible(false);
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

void DatasetPage::setHeaterProfileFromDevice(const QString &profile)
{
    const QString cleaned = profile.trimmed();
    if (cleaned.isEmpty())
        return;
    m_deviceHeaterProfile = cleaned;
    if (recording())
        m_recordedHeaterProfile = cleaned;

    if (m_heaterCombo) {
        const QSignalBlocker block(m_heaterCombo);
        int idx = m_heaterCombo->findData(cleaned);
        if (idx < 0) {
            m_heaterCombo->addItem(cleaned, cleaned);
            idx = m_heaterCombo->count() - 1;
        }
        m_heaterCombo->setCurrentIndex(idx);
    }
    if (m_heaterHint) {
        if (cleaned == QStringLiteral("tm_4step_200_260_320_380"))
            m_heaterHint->setText(QStringLiteral("已同步 · 4 温阶 · 1.0 s/帧"));
        else if (cleaned == QStringLiteral("tm_6step_180_220_260_300_340_380"))
            m_heaterHint->setText(QStringLiteral("已同步 · 6 温阶 · 1.5 s/帧"));
        else if (cleaned == QStringLiteral("fixed_300c_100ms"))
            m_heaterHint->setText(QStringLiteral("已同步 · 单点 300°C · 1.0 s/帧"));
        else
            m_heaterHint->setText(QStringLiteral("已同步 · %1").arg(cleaned));
    }
}

void DatasetPage::startRecording()
{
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
        setConnectionExpanded(true);
        return;
    }

    saveSettings();
    m_runStages = buildActiveStagePlan();
    m_stageRecords.clear();
    m_activeStageIdx = 0;
    m_frames = QJsonArray();
    m_recordedHeaterProfile = m_deviceHeaterProfile;
    m_pausedByDisconnect = false;
    m_pausedAtMs = 0;
    m_totalPausedMs = 0;
    clearResult();

    m_startedAtMs = QDateTime::currentMSecsSinceEpoch();
    m_state = RunState::Recording;
    m_clock.start();
    m_phaseStartMs = 0;

    const StageDef &first = m_runStages.first();
    m_stageRecords.append(StageRunRecord{first.name, first.phase, first.seconds, 0, 0, 0});
    openCsvRecord();

    m_progress->setRange(0, m_manual ? 0 : 100);
    m_progress->setValue(0);
    setProgressPanelVisible(true, true);
    m_timer->start();

    updateActionState();
    updatePhaseUi();
    emit stageMarkerAdded(first.name, first.phase);
    emit logMessage(QStringLiteral("数据集录制开始（%1，共 %2 段）：批次 %3，进入 %4")
                        .arg(m_recordMode == RecordMode::Single ? QStringLiteral("单阶段")
                             : m_recordMode == RecordMode::Multi ? QStringLiteral("多阶段")
                                                                 : QStringLiteral("三阶段"))
                        .arg(m_runStages.size())
                        .arg(currentBatchName(), first.name));
}

void DatasetPage::pauseRecording(bool byDisconnect)
{
    if (m_state != RunState::Recording)
        return;
    m_timer->stop();
    m_pausedAtMs = m_clock.elapsed();
    m_pausedByDisconnect = byDisconnect;
    m_state = RunState::Paused;

    if (m_csvFile && m_csvFile->isOpen())
        m_csvFile->flush();
    m_csvRowsSinceFlush = 0;
    const int nFrames = static_cast<int>(m_frames.size());
    if (byDisconnect) {
        setResultState(
            QStringLiteral("设备已断开，已自动暂停并保留 %1 帧 · 重连后自动继续，也可先「存入本地补传」").arg(nFrames),
            QStringLiteral("warn"));
        emit logMessage(QStringLiteral("设备断开，录制已自动暂停（保留 %1 帧），等待重连…").arg(nFrames));
    } else {
        setResultState(
            QStringLiteral("已手动暂停（保留 %1 帧）· 可点「继续录制」或「结束并上传」").arg(nFrames),
            QStringLiteral("muted"));
        emit logMessage(QStringLiteral("数据集录制已暂停（保留 %1 帧）").arg(nFrames));
    }
    updatePhaseUi();
    updateActionState();
}

void DatasetPage::resumeRecording()
{
    if (m_state != RunState::Paused)
        return;
    if (!m_linkConnected) {
        setResultState(QStringLiteral("设备尚未重连，请先在左侧重新连接 BLE 或串口"), QStringLiteral("warn"));
        return;
    }

    const qint64 pauseDelta = qMax<qint64>(0, m_clock.elapsed() - m_pausedAtMs);
    m_totalPausedMs += pauseDelta;
    m_pausedByDisconnect = false;
    m_state = RunState::Recording;
    m_timer->start();

    setResultState(QStringLiteral("已恢复录制，正在继续采集…"), QStringLiteral("muted"));
    updatePhaseUi();
    updateActionState();
}

void DatasetPage::saveCurrentToLocalQueue()
{
    if (m_frames.isEmpty()) {
        setResultState(QStringLiteral("还没有采集到帧数据，无法存入本地队列"), QStringLiteral("warn"));
        return;
    }
    m_timer->stop();
    const qint64 endRel = effectiveElapsedMs();
    if (!m_stageRecords.isEmpty())
        m_stageRecords.last().endMs = endRel;

    const int frameCount = static_cast<int>(m_frames.size());
    closeCsvRecord(QStringLiteral("offline"));
    const QJsonObject payload = buildPayload(true);
    QString savedPath;
    if (m_client->enqueue(payload, &savedPath)) {
        m_state = RunState::Idle;
        m_pausedByDisconnect = false;
        setProgressPanelVisible(false, true);
        m_progress->setRange(0, 100);
        m_progress->setValue(0);
        setResultState(
            QStringLiteral("已将 %1 帧（及 %2 张照片索引）存入本地离线队列，随时可点「一键补传」")
                .arg(frameCount)
                .arg(m_photoPaths.size()),
            QStringLiteral("ok"));
        emit logMessage(QStringLiteral("已保存到本地补传队列：%1（%2 帧）").arg(savedPath).arg(frameCount));
        m_photoPaths.clear();
        rebuildPhotoStrip();
    } else {
        setResultState(QStringLiteral("保存本地离线队列失败，请检查磁盘权限"), QStringLiteral("err"));
    }
    updateQueueLabel();
    updateActionState();
}

void DatasetPage::advancePhase()
{
    if (m_state != RunState::Recording && m_state != RunState::Paused)
        return;

    const qint64 nowRel = effectiveElapsedMs();
    if (!m_stageRecords.isEmpty())
        m_stageRecords.last().endMs = nowRel;

    if (m_activeStageIdx + 1 >= m_runStages.size()) {
        finishRecording(true);
        return;
    }

    if (m_csvFile && m_csvFile->isOpen())
        m_csvFile->flush();
    m_csvRowsSinceFlush = 0;
    m_activeStageIdx += 1;
    m_phaseStartMs = nowRel;
    const StageDef &next = m_runStages[m_activeStageIdx];
    m_stageRecords.append(StageRunRecord{next.name, next.phase, next.seconds, nowRel, nowRel, 0});
    emit stageMarkerAdded(next.name, next.phase);
    emit logMessage(QStringLiteral("数据集录制进入第 %1/%2 段：%3")
                        .arg(m_activeStageIdx + 1)
                        .arg(m_runStages.size())
                        .arg(next.name));
    updateActionState();
    updatePhaseUi();
}

void DatasetPage::cancelRecording()
{
    finishRecording(false);
}

void DatasetPage::finishRecording(bool upload)
{
    if (m_state == RunState::Idle)
        return;
    m_timer->stop();

    const qint64 endRel = effectiveElapsedMs();
    if (!m_stageRecords.isEmpty())
        m_stageRecords.last().endMs = endRel;

    const int frameCount = static_cast<int>(m_frames.size());
    m_pausedByDisconnect = false;
    emit stageMarkerAdded(upload ? QStringLiteral("结束") : QStringLiteral("取消"), QStringLiteral("end"));

    if (!upload) {
        closeCsvRecord(QStringLiteral("cancel"));
        m_state = RunState::Idle;
        setProgressPanelVisible(false, true);
        m_progress->setRange(0, 100);
        m_progress->setValue(0);
        const QString csvNote = !m_lastCsvPath.isEmpty()
            ? QStringLiteral(" · 已保存 CSV：%1").arg(QFileInfo(m_lastCsvPath).fileName())
            : QString();
        setResultState(QStringLiteral("已取消本次录制（%1 帧未上传%2）").arg(frameCount).arg(csvNote), QStringLiteral("muted"));
        updateActionState();
        return;
    }

    if (frameCount <= 0) {
        closeCsvRecord(QStringLiteral("empty"));
        m_state = RunState::Idle;
        setProgressPanelVisible(false, true);
        m_progress->setRange(0, 100);
        m_progress->setValue(0);
        setResultState(QStringLiteral("未采集到传感器帧：请确认设备正在推送数据"), QStringLiteral("warn"));
        updateActionState();
        return;
    }

    closeCsvRecord();
    m_state = RunState::Uploading;
    m_lastPayload = buildPayload(false);
    setProgressPanelVisible(true, true);
    m_progress->setRange(0, 0);
    m_phaseLabel->setText(QStringLiteral("正在上传 %1 帧至服务器…").arg(frameCount));
    m_stageRouteLabel->clear();
    updateActionState();
    setResultState(QStringLiteral("正在上传 %1 帧…").arg(frameCount), QStringLiteral("muted"));
    emit logMessage(QStringLiteral("数据集上传：%1 帧，批次 %2").arg(frameCount).arg(currentBatchName()));
    m_client->uploadSample(m_lastPayload);
}

QJsonObject DatasetPage::buildPayload(bool includePendingPhotos) const
{
    QJsonObject payload;
    payload.insert(QStringLiteral("source_client"), QStringLiteral("qt-host"));
    payload.insert(QStringLiteral("device_id"), m_deviceId);
    if (!m_fwVersion.isEmpty())
        payload.insert(QStringLiteral("fw_version"), m_fwVersion);
    payload.insert(QStringLiteral("batch_id"), currentBatchId());
    payload.insert(QStringLiteral("freshness_level"), m_freshnessCombo->currentData().toString());
    payload.insert(QStringLiteral("edibility"), m_edibilityCombo->currentData().toString());
    const double hoursVal = storageHoursValue();
    if (hoursVal >= 0.0)
        payload.insert(QStringLiteral("storage_hours"), hoursVal);
    const int scoreVal = m_scoreCombo->currentData().toInt();
    if (scoreVal > 0)
        payload.insert(QStringLiteral("sensory_score"), scoreVal);
    const QString activeProfile = !m_recordedHeaterProfile.isEmpty()
        ? m_recordedHeaterProfile
        : (!m_deviceHeaterProfile.isEmpty() ? m_deviceHeaterProfile : QStringLiteral("fixed_300c_100ms"));
    payload.insert(QStringLiteral("heater_profile"), activeProfile);
    payload.insert(QStringLiteral("fan_pwm"), 50);
    payload.insert(QStringLiteral("started_at"), static_cast<double>(m_startedAtMs));
    payload.insert(QStringLiteral("ended_at"), static_cast<double>(QDateTime::currentMSecsSinceEpoch()));
    const QString note = m_noteEdit->text().trimmed();
    if (!note.isEmpty())
        payload.insert(QStringLiteral("note"), note);

    QJsonArray stagesJson;
    for (int i = 0; i < m_stageRecords.size(); ++i) {
        const auto &r = m_stageRecords[i];
        stagesJson.append(QJsonObject{
            {QStringLiteral("index"), i},
            {QStringLiteral("name"), r.name},
            {QStringLiteral("phase"), r.phase},
            {QStringLiteral("planned_sec"), r.plannedSec},
            {QStringLiteral("start_ms"), static_cast<double>(r.startMs)},
            {QStringLiteral("end_ms"), static_cast<double>(r.endMs)},
            {QStringLiteral("frames"), r.frames},
        });
    }
    payload.insert(QStringLiteral("extra_features_json"), QJsonObject{
        {QStringLiteral("record_mode"), recordModeCode()},
        {QStringLiteral("stage_count"), m_stageRecords.size()},
        {QStringLiteral("manual_mode"), m_manual},
        {QStringLiteral("stages"), stagesJson},
    });

    if (includePendingPhotos && !m_photoPaths.isEmpty()) {
        QJsonArray pArr;
        for (const QString &p : m_photoPaths)
            pArr.append(p);
        payload.insert(QStringLiteral("_pending_photos"), pArr);
    }
    if (includePendingPhotos && !m_lastCsvPath.isEmpty()) {
        payload.insert(QStringLiteral("_pending_csv"), m_lastCsvPath);
    }

    payload.insert(QStringLiteral("frames"), m_frames);
    return payload;
}

void DatasetPage::onTick()
{
    if (m_state != RunState::Recording)
        return;

    if (!m_manual && m_activeStageIdx < m_runStages.size()) {
        const qint64 elapsed = effectiveElapsedMs();
        const qint64 stageDurMs = qint64(m_runStages[m_activeStageIdx].seconds) * 1000;
        if (elapsed - m_phaseStartMs >= stageDurMs) {
            advancePhase();
            return;
        }
    }

    updatePhaseUi();
}

void DatasetPage::updatePhaseUi()
{
    if (m_state != RunState::Recording && m_state != RunState::Paused)
        return;

    const qint64 elapsedMs = effectiveElapsedMs();
    const double elapsedSec = double(elapsedMs) / 1000.0;
    const StageDef &cur = m_runStages[qBound(0, m_activeStageIdx, m_runStages.size() - 1)];
    double inPhaseSec = qMax(0.0, double(elapsedMs - m_phaseStartMs) / 1000.0);
    const bool showPlanned = !m_manual && cur.seconds > 0;
    if (showPlanned)
        inPhaseSec = qMin(inPhaseSec, double(cur.seconds));

    const QString stagePrefix = m_runStages.size() > 1
        ? QStringLiteral("阶段 %1/%2 · %3").arg(m_activeStageIdx + 1).arg(m_runStages.size()).arg(cur.name)
        : cur.name;

    const QString pausedTag = (m_state == RunState::Paused)
        ? (m_pausedByDisconnect ? QStringLiteral("（已断线暂停，等待重连）") : QStringLiteral("（已暂停）"))
        : QString();

    m_phaseLabel->setText(showPlanned
                              ? QStringLiteral("%1 · %2 s / %3 s%4")
                                    .arg(stagePrefix)
                                    .arg(inPhaseSec, 0, 'f', 1)
                                    .arg(cur.seconds)
                                    .arg(pausedTag)
                              : QStringLiteral("%1 · %2 s%3")
                                    .arg(stagePrefix)
                                    .arg(inPhaseSec, 0, 'f', 1)
                                    .arg(pausedTag));

    if (m_runStages.size() > 1) {
        QStringList route;
        for (int i = 0; i < m_runStages.size(); ++i) {
            if (i < m_activeStageIdx)
                route << (QStringLiteral("✓") + m_runStages[i].name);
            else if (i == m_activeStageIdx)
                route << (QStringLiteral("●") + m_runStages[i].name);
            else
                route << m_runStages[i].name;
        }
        m_stageRouteLabel->setText(route.join(QStringLiteral(" → ")));
        m_stageRouteLabel->setVisible(true);
    } else {
        m_stageRouteLabel->setVisible(false);
    }

    if (!m_manual) {
        if (m_progress->maximum() != 100)
            m_progress->setRange(0, 100);
        m_progress->setValue(qRound(overallProgress()));
    }

    m_frameCountLabel->setText(QStringLiteral("%1 帧").arg(static_cast<int>(m_frames.size())));
    m_elapsedLabel->setText(QStringLiteral("%1 s").arg(elapsedSec, 0, 'f', 1));
}

double DatasetPage::overallProgress() const
{
    double totalPlanned = 0.0;
    double finishedPlanned = 0.0;
    for (int i = 0; i < m_runStages.size(); ++i) {
        const double sec = qMax(1, m_runStages[i].seconds);
        totalPlanned += sec;
        if (i < m_activeStageIdx)
            finishedPlanned += sec;
    }
    if (totalPlanned <= 0.0)
        return 0.0;

    const double curPlanned = m_activeStageIdx < m_runStages.size()
        ? qMax(1, m_runStages[m_activeStageIdx].seconds)
        : 1.0;
    const double inStage = qBound(0.0, double(effectiveElapsedMs() - m_phaseStartMs) / 1000.0, curPlanned);
    return qBound(0.0, (finishedPlanned + inStage) / totalPlanned * 100.0, 100.0);
}

void DatasetPage::appendSensorFrame(const QJsonObject &sensor)
{
    m_lastSensor = sensor;
    const QString reportedProfile = sensor.value(QStringLiteral("heater_profile")).toString().trimmed();
    if (!reportedProfile.isEmpty()) {
        if (reportedProfile != m_deviceHeaterProfile)
            setHeaterProfileFromDevice(reportedProfile);
    } else if (m_deviceHeaterProfile.isEmpty() && m_heaterHint && m_linkConnected) {
        m_heaterHint->setText(QStringLiteral("旧固件 · 默认单点 300°C"));
    }
    updateLiveValues();

    if (!recording())
        return;

    const qint64 relMs = effectiveElapsedMs();
    const QString phaseCode = (m_activeStageIdx >= 0 && m_activeStageIdx < m_runStages.size())
        ? m_runStages[m_activeStageIdx].phase
        : QStringLiteral("exposure");

    QJsonObject frame;
    frame.insert(QStringLiteral("rel_ms"), static_cast<double>(relMs));
    frame.insert(QStringLiteral("phase"), phaseCode);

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
    frame.insert(QStringLiteral("tm_steps"),
                 sensor.contains(QStringLiteral("tm_steps"))
                     ? sensor.value(QStringLiteral("tm_steps"))
                     : QJsonValue(QJsonValue::Null));

    m_frames.append(frame);
    if (!m_stageRecords.isEmpty()) {
        m_stageRecords.last().frames += 1;
        m_stageRecords.last().endMs = relMs;
    }
    const QString stageName = (m_activeStageIdx >= 0 && m_activeStageIdx < m_runStages.size())
        ? m_runStages[m_activeStageIdx].name
        : phaseCode;
    appendCsvRow(frame, stageName);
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
    const QString liveText = QStringLiteral("Rs %1 kΩ · CO₂ %2 ppm · T %3 °C · RH %4 %RH")
                                 .arg(number(QStringLiteral("gas_kohm"), 2),
                                      number(QStringLiteral("co2_ppm"), 0),
                                      number(QStringLiteral("temp_c"), 2),
                                      number(QStringLiteral("humidity_pct"), 2));
    if (m_liveLine->text() != liveText)
        m_liveLine->setText(liveText);

    if (m_tmLiveHost && m_tmLiveLine) {
        const QJsonValue tmVal = sensor.value(QStringLiteral("tm_steps"));
        if (tmVal.isArray() && !tmVal.toArray().isEmpty()) {
            const QJsonArray arr = tmVal.toArray();
            QStringList parts;
            parts.reserve(arr.size());
            for (const QJsonValue &v : arr) {
                const QJsonObject step = v.toObject();
                const int tempC = step.value(QStringLiteral("t")).toInt();
                const QJsonValue rsVal = step.value(QStringLiteral("rs"));
                const bool ok = step.value(QStringLiteral("ok")).toInt(1) != 0;
                const QString rsStr = rsVal.isDouble()
                    ? QString::number(rsVal.toDouble(), 'f', 1)
                    : QStringLiteral("--");
                parts << QStringLiteral("%1°C %2%3")
                             .arg(tempC)
                             .arg(rsStr, ok ? QString() : QStringLiteral("*"));
            }
            const QString nextTm = parts.join(QStringLiteral("  ·  ")) + QStringLiteral(" kΩ");
            if (m_tmLiveLine->text() != nextTm)
                m_tmLiveLine->setText(nextTm);
            if (!m_tmLiveHost->isVisible())
                m_tmLiveHost->setVisible(true);
        } else if (m_tmLiveHost->isVisible()) {
            m_tmLiveHost->setVisible(false);
        }
    }

    const bool gasValid = sensor.value(QStringLiteral("gas_valid")).toBool();
    const bool heatStable = sensor.contains(QStringLiteral("heat_stable"))
        ? sensor.value(QStringLiteral("heat_stable")).toBool()
        : true;
    const bool warn = gasValid && !heatStable;
    if (m_heatWarn->isVisible() != warn)
        m_heatWarn->setVisible(warn);
    if (warn) {
        const QString warnText = QStringLiteral("加热未稳定：本帧 Rs 会被服务器标记为非稳定");
        if (m_heatWarn->text() != warnText)
            m_heatWarn->setText(warnText);
    }
}

// ---------------------------------------------------------------- 上传

void DatasetPage::onUploadFinished(bool ok, const QJsonObject &result, const QString &error)
{
    m_lastUploadOk = ok;
    m_lastUploadResult = result;
    m_lastUploadError = error;
    m_scriptedDone = true;

    m_state = RunState::Idle;
    setProgressPanelVisible(false, true);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);

    if (ok) {
        showResult(result);
        const int sampleId = result.value(QStringLiteral("sample_id")).toInt();
        const QStringList photosToUpload = m_photoPaths;
        if (sampleId > 0 && !m_lastCsvPath.isEmpty() && QFileInfo::exists(m_lastCsvPath)) {
            m_client->uploadSampleCsv(sampleId, m_lastCsvPath, static_cast<int>(m_frames.size()));
        }
        if (sampleId > 0 && !photosToUpload.isEmpty()) {
            uploadPendingPhotosForSample(sampleId, photosToUpload);
        } else {
            setResultState(QStringLiteral("上传成功，已写入数据集（可继续录制下一条）"), QStringLiteral("ok"));
        }
        emit logMessage(QStringLiteral("数据集上传成功：%1")
                            .arg(result.value(QStringLiteral("sample_code")).toString()));
        emit datasetChanged();
        refreshBatches();
    } else {
        QJsonObject queueObj = m_lastPayload;
        if (!m_photoPaths.isEmpty()) {
            QJsonArray pArr;
            for (const QString &p : m_photoPaths)
                pArr.append(p);
            queueObj.insert(QStringLiteral("_pending_photos"), pArr);
        }
        if (!m_lastCsvPath.isEmpty()) {
            queueObj.insert(QStringLiteral("_pending_csv"), m_lastCsvPath);
        }
        QString savedPath;
        const bool queued = m_client->enqueue(queueObj, &savedPath);
        if (queued) {
            setResultState(
                QStringLiteral("上传失败：%1。已自动存入本地离线队列，联网后点「一键补传」（含照片索引）。").arg(error),
                QStringLiteral("warn"));
            emit logMessage(QStringLiteral("数据集上传失败（已缓存待补传）：%1").arg(error));
            m_photoPaths.clear();
            rebuildPhotoStrip();
        } else {
            setResultState(QStringLiteral("上传失败：%1；本地缓存写入失败（%2）")
                               .arg(error, m_client->queueDir()),
                           QStringLiteral("err"));
        }
    }
    updateQueueLabel();
    updateActionState();
}

void DatasetPage::showResult(const QJsonObject &result)
{
    const QString code = result.value(QStringLiteral("sample_code")).toString();
    m_resultCode->setText(code);
    m_resultCode->setVisible(!code.isEmpty());
    m_resultCode->setStyleSheet(m_dark ? QStringLiteral("color:#F5F7FA;font-size:13px;font-weight:650;")
                                       : QStringLiteral("color:#101828;font-size:13px;font-weight:650;"));

    const QString batchCode = result.value(QStringLiteral("batch_code")).toString();
    const bool created = result.value(QStringLiteral("batch_created")).toBool();
    m_resultBatch->setText(QStringLiteral("批次 %1%2 · %3 段录制")
                               .arg(batchCode,
                                    created ? QStringLiteral("（新建）") : QString())
                               .arg(m_stageRecords.size()));
    m_resultBatch->setVisible(!batchCode.isEmpty());

    const QJsonObject features = result.value(QStringLiteral("features")).toObject();
    const auto text = [&features](const QString &key, int decimals) {
        return numberText(features.value(key), decimals);
    };
    const double stableRatio = features.value(QStringLiteral("heat_stable_ratio")).toDouble();
    const QString csvHint = !m_lastCsvPath.isEmpty()
        ? QStringLiteral("\n本地 CSV：%1").arg(QFileInfo(m_lastCsvPath).fileName())
        : QString();
    m_resultFeatures->setText(
        QStringLiteral("帧数 %1 · R0 %2 kΩ · Rs 均值 %3 kΩ · Rs/R0 min %4 · Rs 斜率 %5 kΩ/s\n"
                       "CO₂ 均值 %6 ppm · 峰值 %7 ppm · 绝对湿度 %8 g/m³ · 加热稳定 %9%%10")
            .arg(features.value(QStringLiteral("frame_count")).toInt())
            .arg(text(QStringLiteral("r0_gas_kohm"), 2),
                 text(QStringLiteral("gas_kohm_mean"), 2),
                 text(QStringLiteral("gas_ratio_min"), 3),
                 text(QStringLiteral("gas_slope"), 4),
                 text(QStringLiteral("co2_ppm_mean"), 1),
                 text(QStringLiteral("co2_ppm_max"), 0),
                 text(QStringLiteral("abs_humidity_gm3"), 2),
                 QString::number(stableRatio * 100.0, 'f', 1),
                 csvHint));
    m_resultFeatures->setVisible(true);
}

void DatasetPage::clearResult()
{
    m_resultCode->clear();
    m_resultCode->setVisible(false);
    m_resultBatch->clear();
    m_resultBatch->setVisible(false);
    m_resultFeatures->clear();
    m_resultFeatures->setVisible(false);
    m_resultState->setText(QStringLiteral("录制完成后将自动上传至数据集平台"));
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
    const bool idle = (m_state == RunState::Idle);
    const bool rec = (m_state == RunState::Recording);
    const bool paused = (m_state == RunState::Paused);
    const bool active = rec || paused;
    const bool uploading = (m_state == RunState::Uploading);
    const bool hasNextStage = active && (m_activeStageIdx + 1 < m_runStages.size());

    m_startButton->setVisible(idle || uploading);
    m_startButton->setEnabled(idle && m_linkConnected);
    m_startButton->setText(uploading ? QStringLiteral("上传中…") : QStringLiteral("开始录制"));

    m_pauseButton->setVisible(rec);
    m_pauseButton->setEnabled(rec);

    m_resumeButton->setVisible(paused);
    m_resumeButton->setEnabled(paused && m_linkConnected);

    m_advanceButton->setVisible(active && m_runStages.size() > 1);
    m_advanceButton->setEnabled(hasNextStage && rec);

    m_finishButton->setVisible(active);
    m_finishButton->setEnabled(active && !m_frames.isEmpty());
    m_finishButton->setText(m_manual ? QStringLiteral("结束并上传") : QStringLiteral("提前结束并上传"));

    m_saveLocalButton->setVisible(paused && !m_frames.isEmpty());
    m_saveLocalButton->setEnabled(paused && !m_frames.isEmpty());

    m_cancelButton->setVisible(active);
    m_cancelButton->setEnabled(active);

    if (m_manualTabs) {
        m_manualTabs->setVisible(idle);
        m_manualTabs->setEnabled(idle);
    }

    if (m_modeTabs)
        m_modeTabs->setEnabled(idle);
    if (m_heaterCombo)
        m_heaterCombo->setEnabled(idle && m_linkConnected);

    m_singlePhaseCombo->setEnabled(idle);
    m_singleSecSpin->setEnabled(idle && !m_manual);

    m_baselineSpin->setEnabled(idle && !m_manual);
    m_exposureSpin->setEnabled(idle && !m_manual);
    m_recoverySpin->setEnabled(idle && !m_manual);

    if (m_addStageBtn)
        m_addStageBtn->setEnabled(idle && m_multiStages.size() < kMaxMultiStages);
    if (m_presetCycleBtn)
        m_presetCycleBtn->setEnabled(idle);
    if (m_presetWarmupBtn)
        m_presetWarmupBtn->setEnabled(idle);
    for (const auto &rw : m_multiRowWidgets) {
        if (rw.nameEdit) rw.nameEdit->setEnabled(idle);
        if (rw.phaseCombo) rw.phaseCombo->setEnabled(idle);
        if (rw.secSpin) rw.secSpin->setEnabled(idle && !m_manual);
        if (rw.removeBtn) rw.removeBtn->setEnabled(idle && m_multiStages.size() > kMinMultiStages);
    }

    if (m_jsonInjectButton)
        m_jsonInjectButton->setEnabled(idle);
    m_batchCombo->setEnabled(idle);
    m_newBatchButton->setEnabled(idle);
    m_refreshBatchesButton->setEnabled(idle);
    m_freshnessCombo->setEnabled(idle);
    m_edibilityCombo->setEnabled(idle);
    m_scoreCombo->setEnabled(idle);
    if (m_unitTabs)
        m_unitTabs->setEnabled(idle);
    m_storageSpin->setEnabled(idle);
    m_noteEdit->setEnabled(idle);
}

// ---------------------------------------------------------------- 主题

void DatasetPage::applyTheme(bool dark)
{
    m_dark = dark;
    const QString ink = dark ? QStringLiteral("#F5F7FA") : QStringLiteral("#101828");
    if (m_liveLine)
        m_liveLine->setStyleSheet(QStringLiteral("color:%1; font-size:13px; font-weight:650;").arg(ink));
    if (m_tmLiveLine) {
        const QString tmColor = dark ? QStringLiteral("#7DD3FC") : QStringLiteral("#0369A1");
        m_tmLiveLine->setStyleSheet(QStringLiteral("color:%1; font-size:12px; font-weight:600;").arg(tmColor));
    }
    if (m_heatWarn) {
        m_heatWarn->setStyleSheet(dark ? QStringLiteral("color:#FDB022;font-size:11px;")
                                       : QStringLiteral("color:#B54708;font-size:11px;"));
    }
    if (m_phaseLabel)
        m_phaseLabel->setStyleSheet(QStringLiteral("color:%1; font-size:12px; font-weight:600;").arg(ink));
    if (m_resultCode && !m_resultCode->text().isEmpty())
        m_resultCode->setStyleSheet(QStringLiteral("color:%1; font-size:13px; font-weight:650;").arg(ink));
    if (m_statusPill)
        setStatusPill(m_statusPill->text(), m_statusPillKind);
    if (m_modeTabs)
        m_modeTabs->applyTheme(dark);
    if (m_unitTabs)
        m_unitTabs->applyTheme(dark);
    if (m_manualTabs)
        m_manualTabs->applyTheme(dark);
    updateLiveValues();
}

// ---------------------------------------------------------------- 验收钩子

void DatasetPage::configureForScriptedRun(const QString &token, int batchId, const QString &apiUrl,
                                          int baselineSec, int exposureSec, int recoverySec)
{
    const QSignalBlocker blockBaseline(m_baselineSpin);
    const QSignalBlocker blockExposure(m_exposureSpin);
    const QSignalBlocker blockRecovery(m_recoverySpin);
    m_scriptedMode = true;

    if (!apiUrl.isEmpty())
        m_urlEdit->setText(apiUrl);
    if (!token.isEmpty())
        m_tokenEdit->setText(token);
    m_client->setBaseUrl(m_urlEdit->text());
    m_client->setToken(m_tokenEdit->text());

    setRecordMode(RecordMode::Three, false, false);
    m_baselineSpin->setValue(qMax(0, baselineSec));
    m_exposureSpin->setValue(qMax(0, exposureSec));
    m_recoverySpin->setValue(qMax(0, recoverySec));
    m_manual = false;
    if (m_manualTabs)
        m_manualTabs->setCurrentIndex(0, false);

    if (batchId > 0) {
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
    return m_state != RunState::Idle;
}

void DatasetPage::flushQueueNow()
{
    m_client->flushQueue();
}

QString DatasetPage::queueDirPath() const
{
    return m_client->queueDir();
}

QString DatasetPage::csvDirPath() const
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return base + QStringLiteral("/csv_records");
}

static QString sanitizeCsvFilePart(QString s)
{
    s = s.trimmed();
    static const QRegularExpression bad(QStringLiteral("[\\\\/:*?\"<>|\\s]+"));
    s.replace(bad, QStringLiteral("_"));
    while (s.contains(QStringLiteral("__")))
        s.replace(QStringLiteral("__"), QStringLiteral("_"));
    s.remove(QRegularExpression(QStringLiteral("^_+|_+$")));
    if (s.size() > 36)
        s = s.left(36);
    return s;
}

static QString csvEscapeCell(const QString &value)
{
    if (value.contains(QLatin1Char(',')) || value.contains(QLatin1Char('"'))
        || value.contains(QLatin1Char('\n')) || value.contains(QLatin1Char('\r'))) {
        QString escaped = value;
        escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        return QLatin1Char('"') + escaped + QLatin1Char('"');
    }
    return value;
}

void DatasetPage::openCsvRecord()
{
    closeCsvRecord(QStringLiteral("prev"));

    const QString dirPath = csvDirPath();
    if (!QDir().mkpath(dirPath)) {
        emit logMessage(QStringLiteral("警告：无法创建本地 CSV 目录：%1").arg(dirPath));
        return;
    }

    QString labelPart = sanitizeCsvFilePart(currentBatchName());
    const int dotIdx = labelPart.indexOf(QStringLiteral("·"));
    if (dotIdx > 0)
        labelPart = labelPart.left(dotIdx);
    if (labelPart.isEmpty())
        labelPart = QStringLiteral("sample");

    const QString profPart = sanitizeCsvFilePart(
        !m_recordedHeaterProfile.isEmpty() ? m_recordedHeaterProfile : QStringLiteral("fixed_300c"));
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    m_csvActivePath = QDir(dirPath).filePath(
        QStringLiteral("%1_%2_%3.csv").arg(stamp, labelPart, profPart));
    m_csvHeaderWritten = false;
    m_csvRowsSinceFlush = 0;
    m_csvStepTemps.clear();

    m_csvFile = new QFile(m_csvActivePath, this);
    if (!m_csvFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit logMessage(QStringLiteral("警告：无法写入本地 CSV：%1").arg(m_csvFile->errorString()));
        delete m_csvFile;
        m_csvFile = nullptr;
        m_csvActivePath.clear();
        return;
    }
    // 写入 UTF-8 BOM，确保 Windows Excel 直接双击打开不乱码
    m_csvFile->write("\xEF\xBB\xBF", 3);
    m_csvFile->flush();
    emit logMessage(QStringLiteral("已开启本地 CSV 实时记录：%1").arg(QFileInfo(m_csvActivePath).fileName()));
}

void DatasetPage::appendCsvRow(const QJsonObject &frame, const QString &stageName)
{
    if (!m_csvFile || !m_csvFile->isOpen())
        return;

    const QJsonArray tmArr = frame.value(QStringLiteral("tm_steps")).toArray();

    if (!m_csvHeaderWritten) {
        m_csvStepTemps.clear();
        QStringList headers{
            QStringLiteral("timestamp_iso"),
            QStringLiteral("rel_ms"),
            QStringLiteral("stage_name"),
            QStringLiteral("phase"),
            QStringLiteral("heater_profile"),
            QStringLiteral("gas_kohm"),
            QStringLiteral("co2_ppm"),
            QStringLiteral("temp_c"),
            QStringLiteral("humidity_pct"),
            QStringLiteral("pressure_hpa"),
            QStringLiteral("scd41_temp_c"),
            QStringLiteral("scd41_humi_pct"),
            QStringLiteral("nh3_kohm"),
            QStringLiteral("heat_stable"),
        };
        for (const QJsonValue &v : tmArr) {
            const int tempC = v.toObject().value(QStringLiteral("t")).toInt();
            if (tempC > 0) {
                m_csvStepTemps.append(tempC);
                headers.append(QStringLiteral("tm_%1c_kohm").arg(tempC));
            }
        }
        const QByteArray headerLine = (headers.join(QLatin1Char(',')) + QStringLiteral("\r\n")).toUtf8();
        m_csvFile->write(headerLine);
        m_csvHeaderWritten = true;
    }

    const auto numCell = [&frame](const QString &key, int decimals = -1) {
        const QJsonValue v = frame.value(key);
        if (!v.isDouble())
            return QString();
        return decimals >= 0 ? QString::number(v.toDouble(), 'f', decimals)
                             : QString::number(v.toDouble(), 'g', 10);
    };

    const QString activeProfile = !m_recordedHeaterProfile.isEmpty()
        ? m_recordedHeaterProfile
        : (!m_deviceHeaterProfile.isEmpty() ? m_deviceHeaterProfile : QStringLiteral("fixed_300c_100ms"));

    QStringList cols{
        csvEscapeCell(QDateTime::currentDateTime().toString(Qt::ISODateWithMs)),
        numCell(QStringLiteral("rel_ms"), 0),
        csvEscapeCell(stageName),
        csvEscapeCell(frame.value(QStringLiteral("phase")).toString()),
        csvEscapeCell(activeProfile),
        numCell(QStringLiteral("gas_kohm"), 3),
        numCell(QStringLiteral("co2_ppm"), 0),
        numCell(QStringLiteral("temp_c"), 2),
        numCell(QStringLiteral("humidity_pct"), 2),
        numCell(QStringLiteral("pressure_hpa"), 2),
        numCell(QStringLiteral("scd41_temp_c"), 2),
        numCell(QStringLiteral("scd41_humi_pct"), 2),
        numCell(QStringLiteral("nh3_kohm"), 3),
        frame.value(QStringLiteral("heat_stable")).toBool(true) ? QStringLiteral("1") : QStringLiteral("0"),
    };

    for (int i = 0; i < m_csvStepTemps.size(); ++i) {
        QString cell;
        if (i < tmArr.size()) {
            const QJsonObject st = tmArr.at(i).toObject();
            if (st.value(QStringLiteral("ok")).toInt(1) != 0 && st.value(QStringLiteral("rs")).isDouble())
                cell = QString::number(st.value(QStringLiteral("rs")).toDouble(), 'f', 3);
        }
        cols.append(cell);
    }

    const QByteArray line = (cols.join(QLatin1Char(',')) + QStringLiteral("\r\n")).toUtf8();
    m_csvFile->write(line);
    if (++m_csvRowsSinceFlush >= 5) {
        m_csvFile->flush();
        m_csvRowsSinceFlush = 0;
    }
}

void DatasetPage::closeCsvRecord(const QString &suffix)
{
    if (!m_csvFile)
        return;

    const bool hasRows = m_csvHeaderWritten;
    const QString origPath = m_csvActivePath;
    if (m_csvFile->isOpen()) {
        m_csvFile->flush();
        m_csvFile->close();
    }
    delete m_csvFile;
    m_csvFile = nullptr;
    m_csvActivePath.clear();
    m_csvHeaderWritten = false;
    m_csvRowsSinceFlush = 0;
    m_csvStepTemps.clear();

    if (origPath.isEmpty())
        return;

    if (!hasRows) {
        QFile::remove(origPath);
        return;
    }

    QString finalPath = origPath;
    if (!suffix.isEmpty() && suffix != QStringLiteral("prev") && suffix != QStringLiteral("empty")) {
        const QFileInfo fi(origPath);
        finalPath = fi.dir().filePath(
            QStringLiteral("%1_%2.csv").arg(fi.completeBaseName(), suffix));
        if (QFile::exists(finalPath))
            QFile::remove(finalPath);
        if (!QFile::rename(origPath, finalPath))
            finalPath = origPath;
    }
    m_lastCsvPath = finalPath;
    emit logMessage(QStringLiteral("本地 CSV 已保存：%1").arg(finalPath));
}

int DatasetPage::queuePending() const
{
    return m_client->pendingCount();
}
