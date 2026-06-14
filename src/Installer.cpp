#include "Installer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTextStream>

namespace {

constexpr auto kShortcutsFile = "kglobalshortcutsrc";
constexpr auto kSpectacleId = "org.kde.spectacle.desktop";
constexpr auto kVoltshotId = "voltshot.desktop";

QTextStream &out()
{
    static QTextStream s(stdout);
    return s;
}

QTextStream &err()
{
    static QTextStream s(stderr);
    return s;
}

// Runs a command, returns true on exit code 0. Output is captured (not echoed)
// so the report stays clean; failures are surfaced by the caller.
bool run(const QString &program, const QStringList &args, QString *output = nullptr)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(program, args);
    if (!p.waitForStarted(5000))
        return false;
    p.waitForFinished(15000);
    if (output)
        *output = QString::fromUtf8(p.readAll()).trimmed();
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

bool haveTool(const QString &name)
{
    return !QStandardPaths::findExecutable(name).isEmpty();
}

QString desktopFilePath()
{
    const QString dir =
        QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    return QDir(dir).filePath(QString::fromLatin1(kVoltshotId));
}

// Writes the .desktop file with absolute Exec paths to *this* binary, plus the
// Full/Region actions that KDE's global shortcuts launch.
bool writeDesktopFile()
{
    const QString exe = QCoreApplication::applicationFilePath();
    const QString path = desktopFilePath();
    QDir().mkpath(QFileInfo(path).absolutePath());

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        err() << "  ! could not write " << path << '\n';
        return false;
    }

    QTextStream s(&f);
    s << "[Desktop Entry]\n"
      << "Type=Application\n"
      << "Name=VoltShot\n"
      << "GenericName=Screenshot Tool\n"
      << "Comment=Capture, annotate and copy screenshots\n"
      << "Exec=" << exe << " --region\n"
      << "TryExec=" << exe << "\n"
      << "Icon=applets-screenshooter\n"
      << "Terminal=false\n"
      << "Categories=Utility;Graphics;\n"
      << "Keywords=screenshot;capture;snip;screen;\n"
      << "StartupNotify=true\n"
      << "Actions=FullScreen;Region;\n"
      << "\n"
      << "[Desktop Action FullScreen]\n"
      << "Name=Capture Full Screen\n"
      << "Exec=" << exe << " --full\n"
      << "\n"
      << "[Desktop Action Region]\n"
      << "Name=Capture Region\n"
      << "Exec=" << exe << " --region\n";
    s.flush();
    f.close();

    out() << "  • desktop file: " << path << '\n';
    return true;
}

QFileInfo desktopFileInfo()
{
    return QFileInfo(desktopFilePath());
}

// kwriteconfig6 --file kglobalshortcutsrc --group services --group <id> ...
QStringList shortcutGroupArgs(const QString &componentId)
{
    return {QStringLiteral("--file"), QString::fromLatin1(kShortcutsFile),
            QStringLiteral("--group"), QStringLiteral("services"),
            QStringLiteral("--group"), componentId};
}

bool writeShortcut(const QString &componentId, const QString &key, const QString &value)
{
    QStringList args = shortcutGroupArgs(componentId);
    args << QStringLiteral("--key") << key << value;
    return run(QStringLiteral("kwriteconfig6"), args);
}

bool deleteShortcut(const QString &componentId, const QString &key)
{
    QStringList args = shortcutGroupArgs(componentId);
    args << QStringLiteral("--key") << key << QStringLiteral("--delete");
    return run(QStringLiteral("kwriteconfig6"), args);
}

// Reloads KDE so the new desktop file and shortcuts take effect without a
// re-login. Best effort: rebuild the service cache, then restart the global
// shortcuts daemon.
void reloadKde()
{
    if (haveTool(QStringLiteral("kbuildsycoca6")))
        run(QStringLiteral("kbuildsycoca6"), {QStringLiteral("--noincremental")});

    const bool restarted =
        run(QStringLiteral("systemctl"),
            {QStringLiteral("--user"), QStringLiteral("restart"),
             QStringLiteral("plasma-kglobalaccel.service")});
    if (restarted) {
        out() << "  • reloaded plasma-kglobalaccel\n";
        return;
    }

    // Fallback if the systemd user unit is unavailable.
    if (haveTool(QStringLiteral("kquitapp6")) &&
        run(QStringLiteral("kquitapp6"), {QStringLiteral("kglobalaccel")})) {
        run(QStringLiteral("kstart"), {QStringLiteral("kglobalaccel6")});
        out() << "  • restarted kglobalaccel\n";
        return;
    }

    out() << "  ! could not reload kglobalaccel automatically — log out/in to "
             "apply the shortcuts.\n";
}

bool ensureKdeEnvironment()
{
    if (!haveTool(QStringLiteral("kwriteconfig6"))) {
        err() << "voltshot: kwriteconfig6 not found — this installer targets KDE "
                 "Plasma. Bind the shortcuts manually in System Settings instead.\n";
        return false;
    }
    return true;
}

} // namespace

int Installer::install()
{
    if (!ensureKdeEnvironment())
        return 1;

    out() << "Installing voltshot as the default screenshot tool…\n";

    if (!writeDesktopFile())
        return 1;

    bool ok = true;

    // Step Spectacle aside: it owns Print (_launch) and Shift+Print
    // (FullScreenScreenShot). "none" disables a binding; the default key is kept
    // in the second field so --uninstall can hand it back.
    ok &= writeShortcut(kSpectacleId, QStringLiteral("_launch"),
                        QStringLiteral("none,Print,Launch Spectacle"));
    ok &= writeShortcut(kSpectacleId, QStringLiteral("FullScreenScreenShot"),
                        QStringLiteral("none,Shift+Print,Capture Entire Desktop"));

    // Bind the PrintScreen keys to voltshot's desktop actions.
    ok &= writeShortcut(kVoltshotId, QStringLiteral("_launch"),
                        QStringLiteral("none,none,VoltShot"));
    ok &= writeShortcut(kVoltshotId, QStringLiteral("FullScreen"),
                        QStringLiteral("Print,Print,Capture Full Screen"));
    ok &= writeShortcut(kVoltshotId, QStringLiteral("Region"),
                        QStringLiteral("Shift+Print,Shift+Print,Capture Region"));

    if (!ok) {
        err() << "voltshot: failed to write one or more global shortcuts.\n";
        return 1;
    }

    out() << "  • Print        → voltshot --full\n"
          << "  • Shift+Print  → voltshot --region\n";

    reloadKde();

    out() << "\nDone. Press PrintScreen to capture the full screen, or "
             "Shift+PrintScreen to select a region.\n"
             "Run with --uninstall to restore Spectacle's bindings.\n";
    return 0;
}

int Installer::uninstall()
{
    if (!ensureKdeEnvironment())
        return 1;

    out() << "Removing voltshot screenshot bindings…\n";

    deleteShortcut(kVoltshotId, QStringLiteral("FullScreen"));
    deleteShortcut(kVoltshotId, QStringLiteral("Region"));
    deleteShortcut(kVoltshotId, QStringLiteral("_launch"));

    // Drop our overrides so Spectacle's compiled-in defaults (Print, Shift+Print)
    // come back on the next daemon start.
    deleteShortcut(kSpectacleId, QStringLiteral("_launch"));
    deleteShortcut(kSpectacleId, QStringLiteral("FullScreenScreenShot"));

    const QFileInfo desktop = desktopFileInfo();
    if (desktop.exists() && QFile::remove(desktop.absoluteFilePath()))
        out() << "  • removed " << desktop.absoluteFilePath() << '\n';

    reloadKde();

    out() << "\nDone. Spectacle's PrintScreen bindings have been restored.\n";
    return 0;
}
