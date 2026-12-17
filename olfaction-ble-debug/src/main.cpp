#include <QApplication>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QPainter>
#include <QImage>
#include <QPixmap>
#include <QScreen>
#include <QSettings>
#include <QTimer>
#include <QThread>
#include <QDir>
#include <QTextStream>

#include "MainWindow.h"

namespace {
// 用屏幕抓取而不是 QWidget::grab()：后者在某些图标/特效组合下会崩
QPixmap captureWindow(QWidget &window)
{
    // QWidget::grab() 在带图标/特效的界面上会崩，这里只用屏幕抓取；
    // 抓不到就短暂重试，再不行退回离屏 render()（纯控件绘制，不受遮挡影响）。
    for (int attempt = 0; attempt < 4; ++attempt) {
        if (QScreen *screen = window.screen()) {
            const QPixmap shot = screen->grabWindow(window.winId());
            if (!shot.isNull())
                return shot;
        }
        QThread::msleep(80);
    }

    // 桌面被别的窗口盖住 / 锁屏时 grabWindow 会返回空图，这里退到控件自身绘制
    const qreal dpr = window.devicePixelRatioF();
    QImage image(QSize(qRound(window.width() * dpr), qRound(window.height() * dpr)),
                 QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(dpr);
    image.fill(Qt::transparent);
    {
        QPainter painter(&image);
        window.render(&painter);
    }
    return QPixmap::fromImage(image);
}
}

int main(int argc, char *argv[])
{
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    // 诊断用：OLF_DS_LOG=<path> 时把 qDebug 落到文件（默认不写任何日志）
    static QFile s_logFile;
    static QMutex s_logMutex;
    if (qEnvironmentVariableIsSet("OLF_DS_LOG")) {
        s_logFile.setFileName(qEnvironmentVariable("OLF_DS_LOG"));
        if (s_logFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            qInstallMessageHandler([](QtMsgType type, const QMessageLogContext &ctx, const QString &msg) {
                Q_UNUSED(ctx);
                const char *level = type == QtDebugMsg ? "D" : type == QtInfoMsg ? "I"
                                    : type == QtWarningMsg ? "W" : "E";
                QMutexLocker locker(&s_logMutex);
                s_logFile.write(QStringLiteral("%1 [%2] %3\n")
                                    .arg(QDateTime::currentMSecsSinceEpoch())
                                    .arg(QString::fromLatin1(level), msg)
                                    .toUtf8());
                s_logFile.flush();
            });
        }
    }

    QApplication app(argc, argv);
    QApplication::setStyle(QStringLiteral("Fusion"));
    QCoreApplication::setOrganizationName(QStringLiteral("OlfactionLab"));
    QCoreApplication::setApplicationName(QStringLiteral("OlfactionBleDebug"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.3.0"));

    // 加载随程序附带的 Inter（英数）+ HarmonyOS Sans SC（中文）iOS 级双字体栈
    QString interFamily;
    QString cjkFamily;
    const QStringList fontSearchDirs{
        QCoreApplication::applicationDirPath() + QStringLiteral("/fonts"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../assets/fonts"),
        QCoreApplication::applicationDirPath() + QStringLiteral("/../dist/OlfactionBleDebug/fonts"),
    };
    for (const QString &dirPath : fontSearchDirs) {
        const QDir fontDir(dirPath);
        if (!fontDir.exists())
            continue;
        const QStringList files = fontDir.entryList({QStringLiteral("*.ttf"), QStringLiteral("*.otf")},
                                                    QDir::Files, QDir::Name);
        if (files.isEmpty())
            continue;
        for (const QString &file : files) {
            const int id = QFontDatabase::addApplicationFont(fontDir.filePath(file));
            if (id < 0)
                continue;
            for (const QString &fam : QFontDatabase::applicationFontFamilies(id)) {
                if (interFamily.isEmpty() && fam.startsWith(QStringLiteral("Inter"), Qt::CaseInsensitive))
                    interFamily = fam;
                if (cjkFamily.isEmpty() && fam.contains(QStringLiteral("HarmonyOS"), Qt::CaseInsensitive))
                    cjkFamily = fam;
            }
        }
        if (!interFamily.isEmpty() || !cjkFamily.isEmpty())
            break;
    }

    QStringList uiFamilies;
    if (!interFamily.isEmpty())
        uiFamilies << interFamily;
    if (!cjkFamily.isEmpty())
        uiFamilies << cjkFamily;
    uiFamilies << QStringLiteral("HarmonyOS Sans SC") << QStringLiteral("Inter")
               << QStringLiteral("Microsoft YaHei UI");

    QFont font;
    font.setFamilies(uiFamilies);
    font.setPointSizeF(9.8);
    font.setStyleStrategy(QFont::PreferAntialias);
    font.setHintingPreference(QFont::PreferNoHinting);
    font.setFeature(QFont::Tag("tnum"), 1);
    app.setFont(font);

    const QStringList args = app.arguments();
    if (args.contains(QStringLiteral("--dark")))
        QSettings().setValue(QStringLiteral("ui/dark"), true);
    if (args.contains(QStringLiteral("--light")))
        QSettings().setValue(QStringLiteral("ui/dark"), false);

    MainWindow window;

    const int sizeIndex = args.indexOf(QStringLiteral("--size"));
    if (sizeIndex >= 0 && sizeIndex + 1 < args.size()) {
        const QStringList parts = args.at(sizeIndex + 1).split(QLatin1Char('x'), Qt::SkipEmptyParts);
        if (parts.size() == 2)
            window.resize(parts.at(0).toInt(), parts.at(1).toInt());
    }

    window.show();

    if (args.contains(QStringLiteral("--demo")))
        QTimer::singleShot(250, &window, &MainWindow::showDemoSnapshot);
    if (args.contains(QStringLiteral("--serial-demo")))
        QTimer::singleShot(250, &window, &MainWindow::showSerialDemoSnapshot);

    const int serialConnectIndex = args.indexOf(QStringLiteral("--serial-connect"));
    const bool serialConnect = serialConnectIndex >= 0 && serialConnectIndex + 1 < args.size();
    if (serialConnect) {
        const QString portName = args.at(serialConnectIndex + 1);
        const int baudIndex = args.indexOf(QStringLiteral("--baud"));
        const qint32 baudRate = (baudIndex >= 0 && baudIndex + 1 < args.size())
                                    ? args.at(baudIndex + 1).toInt()
                                    : 115200;
        QTimer::singleShot(350, &window, [&window, portName, baudRate]() {
            window.autoConnectSerial(portName, baudRate);
        });
    }

    const bool autoConnect = args.contains(QStringLiteral("--autoconnect"));
    if (autoConnect)
        QTimer::singleShot(400, &window, &MainWindow::autoScanAndConnect);

    const int demoStreamIndex = args.indexOf(QStringLiteral("--demo-stream"));
    if (demoStreamIndex >= 0) {
        const int frames = (demoStreamIndex + 1 < args.size()) ? args.at(demoStreamIndex + 1).toInt() : 300;
        QTimer::singleShot(300, &window, [&window, frames]() { window.feedDemoStream(qMax(2, frames)); });
    }

    // 验收用：启动后延时把日志页的"暂停"按下
    if (args.contains(QStringLiteral("--pause-log"))) {
        QTimer::singleShot(1200, &window, [&window]() {
            QMetaObject::invokeMethod(&window, "toggleLogPause", Q_ARG(bool, true));
        });
    }

    const int tabIndex = args.indexOf(QStringLiteral("--tab"));
    if (tabIndex >= 0 && tabIndex + 1 < args.size()) {
        const int page = args.at(tabIndex + 1).toInt();
        QTimer::singleShot(250, &window, [&window, page]() { window.showPage(page); });
    }

    const int toggleIndex = args.indexOf(QStringLiteral("--toggle-sidebar"));
    if (toggleIndex >= 0) {
        const int delay = (toggleIndex + 1 < args.size())
                              ? args.at(toggleIndex + 1).toInt()
                              : 400;
        QTimer::singleShot(qMax(0, delay), &window, &MainWindow::toggleSidebar);
    }

    const int animFramesIndex = args.indexOf(QStringLiteral("--anim-frames"));
    if (animFramesIndex >= 0 && animFramesIndex + 1 < args.size()) {
        const QString dir = args.at(animFramesIndex + 1);
        QTimer::singleShot(500, &app, [&window, &app, dir]() {
            QDir().mkpath(dir);
            window.toggleSidebar();
            auto *timer = new QTimer(&window);
            auto *index = new int(0);
            QObject::connect(timer, &QTimer::timeout, &window, [&window, &app, dir, timer, index]() {
                const QPixmap shot = captureWindow(window);
                shot.save(QStringLiteral("%1/frame_%2.png")
                              .arg(dir)
                              .arg(*index, 2, 10, QLatin1Char('0')));
                if (++(*index) >= 16) {
                    timer->stop();
                    app.quit();
                }
            });
            timer->start(35);
        });
    }

    // 验收用：把关键控件几何写到文件，用来确认"日志条显隐不影响上方卡片"
    const int dumpIndex = args.indexOf(QStringLiteral("--dump-layout"));    if (dumpIndex >= 0 && dumpIndex + 1 < args.size()) {
        const QString path = args.at(dumpIndex + 1);
        QFile::remove(path);
        for (int t : {2000, 8000}) {
            QTimer::singleShot(t, &window, [&window, path, t]() {
                window.dumpLayout(path, t);
            });
        }
    }
    // 验收用：脚本化跑一次「设备连接 → 三阶段录制 → 直传数据集」，结果写 JSON 后退出。
    //   环境变量：OLF_DATASET_TOKEN=...  OLF_DATASET_BATCH=<id>  [OLF_DATASET_API=...]
    //   示例：OlfactionBleDebug.exe --serial-connect COM12 --tab 3 --dataset-run result.json
    const int datasetRunIndex = args.indexOf(QStringLiteral("--dataset-run"));
    const int datasetFlushIndex = args.indexOf(QStringLiteral("--dataset-flush"));
    const bool datasetRun = datasetRunIndex >= 0 && datasetRunIndex + 1 < args.size();
    const bool datasetFlush = datasetFlushIndex >= 0 && datasetFlushIndex + 1 < args.size();
    if (datasetRun || datasetFlush) {
        const QString outPath = datasetRun ? args.at(datasetRunIndex + 1)
                                           : args.at(datasetFlushIndex + 1);
        QFile::remove(outPath);

        DatasetPage *page = window.datasetPage();
        page->configureForScriptedRun(qEnvironmentVariable("OLF_DATASET_TOKEN"),
                                      qEnvironmentVariableIntValue("OLF_DATASET_BATCH"),
                                      qEnvironmentVariable("OLF_DATASET_API"),
                                      4, 4, 3);

        auto *timer = new QTimer(&window);
        // 按值持有：QElapsedTimer 可拷贝，lambda 捕获副本即可，避免 new 出来没人释放
        QElapsedTimer clock;
        clock.start();
        bool started = false;

        QObject::connect(timer, &QTimer::timeout, &window,
                         [&window, &app, page, timer, clock, started, outPath, datasetRun]() mutable {
                             const qint64 elapsed = clock.elapsed();
                             if (datasetRun && !started && page->linkConnected() && page->batchReady()
                                 && elapsed > 4000) {
                                 started = page->startScriptedRecording();
                                 qDebug() << "[ds] scripted start attempt ->" << started
                                          << "link=" << page->linkConnected()
                                          << "batchReady=" << page->batchReady();
                             }
                             const bool finished = page->scriptedRunDone();
                             const qint64 limit = datasetRun ? 60000 : 25000;
                             if (!finished && elapsed < limit)
                                 return;

                             QJsonObject out;
                             out.insert(QStringLiteral("mode"),
                                        datasetRun ? QStringLiteral("run") : QStringLiteral("flush"));
                             out.insert(QStringLiteral("finished"), finished);
                             out.insert(QStringLiteral("uploaded"), page->lastUploadOk());
                             out.insert(QStringLiteral("error"), page->lastUploadError());
                             out.insert(QStringLiteral("result"), page->lastUploadResult());
                             out.insert(QStringLiteral("queueDir"), page->queueDirPath());
                             out.insert(QStringLiteral("queuePending"), page->queuePending());
                             out.insert(QStringLiteral("elapsedMs"), static_cast<double>(elapsed));

                             QFile file(outPath);
                             if (file.open(QIODevice::WriteOnly))
                                 file.write(QJsonDocument(out).toJson(QJsonDocument::Indented));
                             file.close();
                             timer->stop();
                             app.quit();
                         });
        timer->start(300);

        if (datasetFlush) {
            QTimer::singleShot(1500, &window, [page]() { page->flushQueueNow(); });
        }
    }

    const int screenshotIndex = args.indexOf(QStringLiteral("--screenshot"));
    if (screenshotIndex >= 0 && screenshotIndex + 1 < args.size()) {
        const QString path = args.at(screenshotIndex + 1);
        int delay = (autoConnect || serialConnect) ? 9000 : 900;
        const int delayIndex = args.indexOf(QStringLiteral("--screenshot-delay"));
        if (delayIndex >= 0 && delayIndex + 1 < args.size())
            delay = args.at(delayIndex + 1).toInt();
        QTimer::singleShot(delay, &app,
                           [&window, &app, path]() {
                               const QPixmap shot = captureWindow(window);
                               shot.save(path);
                               app.quit();
                           });
    }

    return app.exec();
}

