#include "Installer.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>
#include <QThread>

// Integrating voltshot as the default screenshot tool on KDE Plasma 6 Wayland
// takes two coordinated steps, because KWin (not a separate kglobalacceld) owns
// global shortcuts and only reads kglobalshortcutsrc at login:
//
//   1. Live:    the kglobalaccel D-Bus API (setForeignShortcut) rebinds the keys
//               in the running session immediately — the same path System
//               Settings uses, so no logout is needed.
//   2. Persist: kglobalshortcutsrc is written in the same `[services]` form KDE
//               uses for application shortcuts, so the bindings survive a logout
//               (KWin recreates the launching KServiceActionComponent at startup).

namespace {

constexpr auto kAccelService = "org.kde.kglobalaccel";
constexpr auto kAccelPath = "/kglobalaccel";
constexpr auto kAccelIface = "org.kde.KGlobalAccel";

constexpr auto kShortcutsFile = "kglobalshortcutsrc";
constexpr auto kComponent = "voltshot.desktop";   // KService id of our .desktop
constexpr auto kComponentName = "VoltShot";

// Qt key codes in QKeySequence integer form, as used by kglobalaccel.
constexpr int kKeyPrint = 0x01000009;        // Qt::Key_Print
constexpr int kKeyShiftPrint = 0x03000009;   // Qt::ShiftModifier | Qt::Key_Print

struct Binding {
    const char *action;    // must match a [Desktop Action ...] in the .desktop
    const char *friendly;
    const char *keyName;   // config form, e.g. "Print"
    int key;
};
const Binding kBindings[] = {
    {"Region", "Capture Region", "Print", kKeyPrint},
    {"FullScreen", "Capture Full Screen", "Shift+Print", kKeyShiftPrint},
};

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

bool haveTool(const QString &name)
{
    return !QStandardPaths::findExecutable(name).isEmpty();
}

QString desktopFilePath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    return QDir(dir).filePath(QString::fromLatin1(kComponent));
}

QString backupFilePath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    return QDir(dir).filePath(QStringLiteral("shortcut-backup.ini"));
}

// --- kglobalaccel D-Bus helpers (live application) -----------------------

QStringList voltshotActionId(const Binding &b)
{
    return {QString::fromLatin1(kComponent), QString::fromLatin1(b.action),
            QString::fromLatin1(kComponentName), QString::fromLatin1(b.friendly)};
}

QDBusMessage accelCall(const QString &method, const QVariantList &args)
{
    QDBusMessage msg = QDBusMessage::createMethodCall(kAccelService, kAccelPath,
                                                      kAccelIface, method);
    msg.setArguments(args);
    return QDBusConnection::sessionBus().call(msg);
}

// Decodes an 'ai' reply whether QtDBus returns QList<int> or a raw QDBusArgument.
QList<int> toIntList(const QVariant &v)
{
    if (v.canConvert<QDBusArgument>()) {
        QList<int> out;
        QDBusArgument arg = v.value<QDBusArgument>();
        arg.beginArray();
        while (!arg.atEnd()) {
            int i = 0;
            arg >> i;
            out << i;
        }
        arg.endArray();
        return out;
    }
    return v.value<QList<int>>();
}

QStringList actionForKey(int key)
{
    const QDBusMessage r = accelCall(QStringLiteral("action"), {key});
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty())
        return {};
    return r.arguments().first().toStringList();
}

QList<int> keysForAction(const QStringList &actionId)
{
    const QDBusMessage r = accelCall(QStringLiteral("shortcut"), {QVariant(actionId)});
    if (r.type() != QDBusMessage::ReplyMessage || r.arguments().isEmpty())
        return {};
    return toIntList(r.arguments().first());
}

void setLiveShortcut(const QStringList &actionId, const QList<int> &keys)
{
    accelCall(QStringLiteral("setForeignShortcut"),
              {QVariant(actionId), QVariant::fromValue(keys)});
}

void registerComponent(const QStringList &actionId)
{
    accelCall(QStringLiteral("doRegister"), {QVariant(actionId)});
}

void clearLiveShortcut(const QStringList &actionId)
{
    // Only clear the keys; deliberately avoid unRegister, which churns the
    // component lifecycle and can leave a later re-bind failing.
    setLiveShortcut(actionId, {});
}

bool accelAvailable()
{
    auto *bus = QDBusConnection::sessionBus().interface();
    return bus && bus->isServiceRegistered(QString::fromLatin1(kAccelService));
}

// --- kglobalshortcutsrc helpers (persistence) ----------------------------

QStringList shortcutGroup(const QString &componentId)
{
    return {QStringLiteral("--file"), QString::fromLatin1(kShortcutsFile),
            QStringLiteral("--group"), QStringLiteral("services"),
            QStringLiteral("--group"), componentId};
}

void writeConfigShortcut(const QString &componentId, const QString &key, const QString &value)
{
    QStringList args = shortcutGroup(componentId);
    args << QStringLiteral("--key") << key << value;
    QProcess::execute(QStringLiteral("kwriteconfig6"), args);
}

void deleteConfigShortcut(const QString &componentId, const QString &key)
{
    QStringList args = shortcutGroup(componentId);
    args << QStringLiteral("--key") << key << QStringLiteral("--delete");
    QProcess::execute(QStringLiteral("kwriteconfig6"), args);
}

// --- desktop file + service cache ----------------------------------------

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

void rebuildServiceCache()
{
    // So KService (and therefore the launching shortcut) sees the .desktop now.
    if (haveTool(QStringLiteral("kbuildsycoca6")))
        QProcess::execute(QStringLiteral("kbuildsycoca6"), {QStringLiteral("--noincremental")});
}

} // namespace

int Installer::install()
{
    if (!accelAvailable()) {
        err() << "voltshot: org.kde.kglobalaccel is not available — this installer "
                 "targets KDE Plasma. Bind the shortcuts manually in System Settings.\n";
        return 1;
    }
    if (!haveTool(QStringLiteral("kwriteconfig6"))) {
        err() << "voltshot: kwriteconfig6 not found (needed to persist the shortcuts).\n";
        return 1;
    }

    out() << "Installing voltshot as the default screenshot tool…\n";

    if (!writeDesktopFile())
        return 1;
    rebuildServiceCache();

    QSettings backup(backupFilePath(), QSettings::IniFormat);
    bool ok = true;

    // Phase 1 — free each key from whoever currently holds it (e.g. Spectacle),
    // keeping its other shortcuts intact and backing it up for --uninstall. Done
    // up front so the keys have settled as free before we claim them.
    for (const Binding &b : kBindings) {
        const QStringList owner = actionForKey(b.key);
        if (owner.isEmpty() || owner.value(0) == QString::fromLatin1(kComponent))
            continue;

        const QList<int> ownerKeys = keysForAction(owner);
        QStringList savedKeys;
        for (int k : ownerKeys)
            savedKeys << QString::number(k);
        backup.beginGroup(QString::number(b.key));
        backup.setValue(QStringLiteral("actionId"), owner);
        backup.setValue(QStringLiteral("keys"), savedKeys);
        backup.endGroup();

        QList<int> remaining = ownerKeys;
        remaining.removeAll(b.key);
        setLiveShortcut(owner, remaining);                                     // live
        writeConfigShortcut(owner.value(0), owner.value(1),                    // persist
                            QStringLiteral("none,none,%1").arg(owner.value(3)));
        out() << "  • freed " << b.keyName << " from " << owner.value(3) << '\n';
    }
    backup.sync();

    // Phase 2 — bind voltshot. A just-freed key can briefly still read as taken,
    // so confirm the binding took and retry a couple of times if needed.
    for (const Binding &b : kBindings) {
        const QStringList mine = voltshotActionId(b);
        registerComponent(mine);
        writeConfigShortcut(QString::fromLatin1(kComponent), b.action,         // persist
                            QString::fromLatin1(b.keyName));

        bool bound = false;
        for (int attempt = 0; attempt < 4 && !bound; ++attempt) {
            setLiveShortcut(mine, {b.key});                                    // live
            bound = actionForKey(b.key).value(0) == QString::fromLatin1(kComponent);
            if (!bound)
                QThread::msleep(120);
        }

        if (bound) {
            const bool isFull = QString::fromLatin1(b.action) == QLatin1String("FullScreen");
            out() << "  • " << b.keyName << "  → voltshot --" << (isFull ? "full" : "region") << '\n';
        } else {
            err() << "  ! failed to bind " << b.keyName << '\n';
            ok = false;
        }
    }

    if (!ok)
        return 1;

    out() << "\nDone — active now, no logout needed. Press PrintScreen for the full\n"
             "screen or Shift+PrintScreen to select a region.\n"
             "The first capture asks for a one-time screenshot permission.\n"
             "Run with --uninstall to restore the previous bindings.\n";
    return 0;
}

int Installer::uninstall()
{
    if (!accelAvailable()) {
        err() << "voltshot: org.kde.kglobalaccel is not available.\n";
        return 1;
    }

    out() << "Removing voltshot screenshot bindings…\n";

    for (const Binding &b : kBindings) {
        clearLiveShortcut(voltshotActionId(b));
        deleteConfigShortcut(QString::fromLatin1(kComponent), b.action);
    }

    // Hand each key back to whoever had it, live and in the config.
    QSettings backup(backupFilePath(), QSettings::IniFormat);
    const QStringList groups = backup.childGroups();
    for (const QString &group : groups) {
        backup.beginGroup(group);
        const QStringList owner = backup.value(QStringLiteral("actionId")).toStringList();
        QList<int> keys;
        for (const QString &k : backup.value(QStringLiteral("keys")).toStringList())
            keys << k.toInt();
        backup.endGroup();
        if (!owner.isEmpty()) {
            setLiveShortcut(owner, keys);
            deleteConfigShortcut(owner.value(0), owner.value(1));
            out() << "  • restored " << owner.value(3) << '\n';
        }
    }
    QFile::remove(backupFilePath());

    const QString desktop = desktopFilePath();
    if (QFile::exists(desktop) && QFile::remove(desktop))
        out() << "  • removed " << desktop << '\n';
    rebuildServiceCache();

    out() << "\nDone. The previous PrintScreen bindings have been restored.\n";
    return 0;
}
