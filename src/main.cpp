#include "EditorWindow.h"
#include "Installer.h"
#include "ScreenshotPortal.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QTextStream>
#include <QTimer>

namespace {
enum class Mode { Full, Region };

void warn(const QString &message)
{
    QTextStream(stderr) << "voltshot: " << message << '\n';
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
                               QStringLiteral("Capture the full screen (default)."));
    QCommandLineOption regionOpt({QStringLiteral("r"), QStringLiteral("region")},
                                 QStringLiteral("Select a region interactively."));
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
    const Mode mode = parser.isSet(regionOpt) ? Mode::Region : Mode::Full;

    auto *portal = new ScreenshotPortal(&app);

    QObject::connect(portal, &ScreenshotPortal::captured, &app, [](const QImage &image) {
        qInfo("voltshot: captured %dx%d, opening editor", image.width(), image.height());
        // EditorWindow owns itself (WA_DeleteOnClose); quitOnLastWindowClosed
        // ends the app when the user closes it.
        auto *editor = new EditorWindow(image);
        editor->show();
        editor->raise();
        editor->activateWindow();
    });

    QObject::connect(portal, &ScreenshotPortal::cancelled, &app, []() {
        QCoreApplication::exit(0);
    });

    QObject::connect(portal, &ScreenshotPortal::failed, &app, [](const QString &message) {
        warn(message);
        QCoreApplication::exit(1);
    });

    QTimer::singleShot(0, portal, [portal, mode]() {
        portal->capture(mode == Mode::Region);
    });

    return app.exec();
}
