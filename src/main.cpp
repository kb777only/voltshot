#include "EditorWindow.h"
#include "Installer.h"
#include "OverlayController.h"
#include "ScreenshotPortal.h"
#include "SelectionOverlay.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QTextStream>
#include <QTimer>

namespace {
void warn(const QString &message)
{
    QTextStream(stderr) << "voltshot: " << message << '\n';
}

void openEditor(const QImage &image)
{
    // EditorWindow owns itself (WA_DeleteOnClose); quitOnLastWindowClosed ends
    // the app when the user closes it.
    auto *editor = new EditorWindow(image);
    editor->show();
    editor->raise();
    editor->activateWindow();
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("voltshot"));
    QApplication::setApplicationDisplayName(QStringLiteral("VoltShot"));
    QApplication::setApplicationVersion(QStringLiteral(VOLTSHOT_VERSION));
    QApplication::setDesktopFileName(QStringLiteral("voltshot"));

    QCommandLineParser parser;
    parser.setApplicationDescription(
        QStringLiteral("Wayland screenshot tool: capture, annotate, copy and save.\n"
                       "On KDE Plasma, run --install to bind it to PrintScreen."));
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption fullOpt({QStringLiteral("f"), QStringLiteral("full")},
                               QStringLiteral("Open the overlay in full-screen mode."));
    QCommandLineOption regionOpt({QStringLiteral("r"), QStringLiteral("region")},
                                 QStringLiteral("Open the overlay in region mode (default)."));
    QCommandLineOption installOpt(QStringLiteral("install"),
                                  QStringLiteral("Set voltshot as the default screenshot tool (KDE)."));
    QCommandLineOption uninstallOpt(QStringLiteral("uninstall"),
                                    QStringLiteral("Undo --install and restore Spectacle."));
    parser.addOption(fullOpt);
    parser.addOption(regionOpt);
    parser.addOption(installOpt);
    parser.addOption(uninstallOpt);
    parser.process(app);

    if (parser.isSet(installOpt))
        return Installer::install();
    if (parser.isSet(uninstallOpt))
        return Installer::uninstall();

    if (parser.isSet(fullOpt) && parser.isSet(regionOpt)) {
        warn(QStringLiteral("--full and --region are mutually exclusive."));
        return 2;
    }
    const CaptureMode overlayMode =
        parser.isSet(fullOpt) ? CaptureMode::Fullscreen : CaptureMode::Region;

    auto *portal = new ScreenshotPortal(&app);

    // Always grab the whole screen; the overlay handles region vs. full and lets
    // the user switch between them.
    QObject::connect(portal, &ScreenshotPortal::captured, &app, [overlayMode](const QImage &image) {
        qInfo("voltshot: captured %dx%d, showing overlay", image.width(), image.height());
        auto *controller = new OverlayController(image, overlayMode, qApp);
        QObject::connect(controller, &OverlayController::finished, qApp,
                         [controller](const QImage &result) {
                             openEditor(result);
                             controller->deleteLater();
                         });
        QObject::connect(controller, &OverlayController::cancelled, qApp, [controller]() {
            controller->deleteLater();
            QCoreApplication::exit(0);
        });
        controller->start();
    });

    QObject::connect(portal, &ScreenshotPortal::cancelled, &app, []() {
        QCoreApplication::exit(0);
    });

    QObject::connect(portal, &ScreenshotPortal::failed, &app, [](const QString &message) {
        warn(message);
        QCoreApplication::exit(1);
    });

    QTimer::singleShot(0, portal, [portal]() { portal->capture(false); });

    return app.exec();
}
