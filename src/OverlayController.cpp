#include "OverlayController.h"

#include <QGuiApplication>
#include <QScreen>
#include <QWindow>

OverlayController::OverlayController(const QImage &fullImage, CaptureMode mode, QObject *parent)
    : QObject(parent)
    , m_full(fullImage)
    , m_mode(mode)
{
}

void OverlayController::start()
{
    const QList<QScreen *> screens = QGuiApplication::screens();
    const QPoint origin = QGuiApplication::primaryScreen()
                              ? QGuiApplication::primaryScreen()->virtualGeometry().topLeft()
                              : QPoint(0, 0);

    for (QScreen *screen : screens) {
        // This screen's slice of the full virtual-desktop capture, in pixels.
        const qreal dpr = screen->devicePixelRatio();
        const QRect rel = screen->geometry().translated(-origin);
        const QRect imgRect = QRect(qRound(rel.x() * dpr), qRound(rel.y() * dpr),
                                    qRound(rel.width() * dpr), qRound(rel.height() * dpr))
                                  .intersected(m_full.rect());
        if (imgRect.isEmpty())
            continue;

        auto *overlay = new SelectionOverlay(m_full.copy(imgRect), m_mode);

        connect(overlay, &SelectionOverlay::imageChosen, this, [this](const QImage &image) {
            if (m_done)
                return;
            m_done = true;
            Q_EMIT finished(image);
            closeAll();
        });
        connect(overlay, &SelectionOverlay::cancelled, this, [this]() {
            if (m_done)
                return;
            m_done = true;
            Q_EMIT cancelled();
            closeAll();
        });
        connect(overlay, &SelectionOverlay::modeChangeRequested, this, [this](CaptureMode mode) {
            for (SelectionOverlay *o : m_overlays)
                o->setMode(mode);
        });

        overlay->setGeometry(screen->geometry());
        overlay->createWinId();
        if (overlay->windowHandle())
            overlay->windowHandle()->setScreen(screen);
        overlay->showFullScreen();

        m_overlays << overlay;
    }

    // No screens (shouldn't happen) — nothing to select.
    if (m_overlays.isEmpty()) {
        m_done = true;
        Q_EMIT cancelled();
    }
}

void OverlayController::closeAll()
{
    for (SelectionOverlay *o : m_overlays) {
        o->close();
        o->deleteLater();
    }
    m_overlays.clear();
}
