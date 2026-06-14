#pragma once

#include <QObject>
#include <QImage>
#include <QString>
#include <QVariantMap>

// Captures the screen through the XDG Desktop Portal
// (org.freedesktop.portal.Screenshot). This is the only screenshot path that
// works on KWin/KDE Wayland (wlr-screencopy is not implemented there) and it is
// also portable to GNOME and wlroots compositors.
//
// With interactive=false the portal returns a full capture immediately; with
// interactive=true the compositor shows its native region selector and returns
// the cropped image.
class ScreenshotPortal : public QObject
{
    Q_OBJECT

public:
    explicit ScreenshotPortal(QObject *parent = nullptr);

    // Starts an asynchronous capture. Exactly one of captured()/cancelled()/
    // failed() is emitted later.
    void capture(bool interactive);

Q_SIGNALS:
    void captured(const QImage &image);
    void cancelled();
    void failed(const QString &message);

private Q_SLOTS:
    void onResponse(uint code, const QVariantMap &results);

private:
    void disconnectResponse();

    QString m_requestPath;
};
