#include <QApplication>
#include <QDir>
#include <QFont>
#include <QGuiApplication>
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
    // 抓不到就短暂重试，再不行返回空图（截图钩子会跳过），绝不退回 grab()。
    for (int attempt = 0; attempt < 4; ++attempt) {
        if (QScreen *screen = window.screen()) {
            const QPixmap shot = screen->grabWindow(window.winId());
            if (!shot.isNull())
                return shot;
        }
        QThread::msleep(80);
    }
    return QPixmap();
}
}

int main(int argc, char *argv[])
{
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    QApplication app(argc, argv);
    QApplication::setStyle(QStringLiteral("Fusion"));
    QCoreApplication::setOrganizationName(QStringLiteral("OlfactionLab"));
    QCoreApplication::setApplicationName(QStringLiteral("OlfactionBleDebug"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.3.0"));

    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPointSizeF(10.0);
    font.setStyleStrategy(QFont::PreferAntialias);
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

