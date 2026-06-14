#pragma once

#include <QImage>
#include <QPixmap>
#include <QRect>
#include <QWidget>

class QPushButton;

enum class CaptureMode { Region, Fullscreen };

// A frozen, full-screen capture overlay for one screen (Flameshot style):
// the captured image is shown dimmed, a toolbar at the top switches modes, and
// in Region mode dragging with the left mouse button reveals the selected area
// at full brightness with a live size readout.
//
// One overlay exists per screen; OverlayController coordinates them.
class SelectionOverlay : public QWidget
{
    Q_OBJECT

public:
    // image is this screen's slice of the capture, in native pixels.
    SelectionOverlay(const QImage &image, CaptureMode mode, QWidget *parent = nullptr);

    void setMode(CaptureMode mode);

Q_SIGNALS:
    void imageChosen(const QImage &image);     // final region or full-screen image
    void modeChangeRequested(CaptureMode mode); // user clicked a toolbar mode
    void cancelled();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void buildToolbar();
    void positionToolbar();
    void confirmSelection();
    void confirmFullscreen();
    QRect mapToImage(const QRect &widgetRect) const; // widget logical -> image px
    QRect normalizedSelection() const;

    QImage m_image;
    QPixmap m_bright;
    QPixmap m_dark;
    CaptureMode m_mode;

    bool m_dragging = false;
    QPoint m_dragStart;
    QPoint m_dragCurrent;

    QWidget *m_toolbar = nullptr;
    QPushButton *m_regionButton = nullptr;
    QPushButton *m_fullButton = nullptr;
};
