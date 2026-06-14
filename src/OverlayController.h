#pragma once

#include <QImage>
#include <QList>
#include <QObject>

#include "SelectionOverlay.h"

// Shows the frozen capture overlay across every screen and coordinates them:
// switching mode on one toolbar applies to all, and the first screen to produce
// a selection (or full capture) finishes the whole interaction.
class OverlayController : public QObject
{
    Q_OBJECT

public:
    OverlayController(const QImage &fullImage, CaptureMode mode, QObject *parent = nullptr);

    void start();

Q_SIGNALS:
    void finished(const QImage &image);
    void cancelled();

private:
    void closeAll();

    QImage m_full;
    CaptureMode m_mode;
    QList<SelectionOverlay *> m_overlays;
    bool m_done = false;
};
