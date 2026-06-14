#include "ScreenshotPortal.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QUrl>

namespace {
constexpr auto kPortalService = "org.freedesktop.portal.Desktop";
constexpr auto kPortalPath = "/org/freedesktop/portal/desktop";
constexpr auto kScreenshotIface = "org.freedesktop.portal.Screenshot";
constexpr auto kRequestIface = "org.freedesktop.portal.Request";
} // namespace

ScreenshotPortal::ScreenshotPortal(QObject *parent)
    : QObject(parent)
{
}

void ScreenshotPortal::capture(bool interactive)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        Q_EMIT failed(tr("No session D-Bus connection available."));
        return;
    }

    // Build a unique handle token and predict the Request object path the portal
    // will create, so we can subscribe to its Response signal before the call
    // and avoid a race. See the XDG portal Request lifecycle documentation.
    const QString token = QStringLiteral("voltshot_%1_%2")
                              .arg(QCoreApplication::applicationPid())
                              .arg(QRandomGenerator::global()->generate());

    QString sender = bus.baseService(); // e.g. ":1.42"
    if (sender.startsWith(QLatin1Char(':')))
        sender.remove(0, 1);
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));

    m_requestPath = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2")
                        .arg(sender, token);

    // Connect with an empty sender: the portal delivers Response as a directed
    // signal from its unique name (e.g. :1.46), and matching that against the
    // well-known service name is unreliable in QtDBus's dispatcher. The request
    // path + interface + member already uniquely identify our response.
    const bool connected = bus.connect(QString(), m_requestPath, kRequestIface,
                                       QStringLiteral("Response"), this,
                                       SLOT(onResponse(uint, QVariantMap)));
    if (!connected) {
        Q_EMIT failed(tr("Could not subscribe to the screenshot portal response."));
        return;
    }

    QVariantMap options;
    options.insert(QStringLiteral("handle_token"), token);
    options.insert(QStringLiteral("interactive"), interactive);
    options.insert(QStringLiteral("modal"), true);

    QDBusMessage call = QDBusMessage::createMethodCall(kPortalService, kPortalPath,
                                                       kScreenshotIface,
                                                       QStringLiteral("Screenshot"));
    call << QString() << options; // parent_window (none), options

    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this](QDBusPendingCallWatcher *w) {
                QDBusPendingReply<QDBusObjectPath> reply = *w;
                w->deleteLater();
                if (reply.isError()) {
                    disconnectResponse();
                    Q_EMIT failed(reply.error().message());
                }
                // On success we simply wait for the Response signal.
            });
}

void ScreenshotPortal::onResponse(uint code, const QVariantMap &results)
{
    disconnectResponse();

    // 0 = success, 1 = user cancelled, 2 = ended some other way.
    if (code == 1) {
        Q_EMIT cancelled();
        return;
    }
    if (code != 0) {
        Q_EMIT failed(tr("The screenshot request was not completed."));
        return;
    }

    const QString uri = results.value(QStringLiteral("uri")).toString();
    const QString path = QUrl(uri).toLocalFile();
    if (path.isEmpty()) {
        Q_EMIT failed(tr("The portal returned no screenshot file."));
        return;
    }

    QImage image(path);

    // The portal saved this capture to disk (on KDE that is ~/Pictures). voltshot
    // owns the save flow through the editor, so we delete the portal's throwaway
    // copy to avoid cluttering the pictures folder with un-annotated duplicates.
    const QFileInfo info(path);
    if (info.exists() && info.isFile())
        QFile::remove(path);

    if (image.isNull()) {
        Q_EMIT failed(tr("Could not read the captured image."));
        return;
    }

    Q_EMIT captured(image);
}

void ScreenshotPortal::disconnectResponse()
{
    if (m_requestPath.isEmpty())
        return;
    QDBusConnection::sessionBus().disconnect(QString(), m_requestPath, kRequestIface,
                                             QStringLiteral("Response"), this,
                                             SLOT(onResponse(uint, QVariantMap)));
    m_requestPath.clear();
}
