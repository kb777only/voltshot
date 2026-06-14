#pragma once

#include <QImage>
#include <QMainWindow>

class QGraphicsView;
class QTimer;

namespace kImageAnnotator {
class KImageAnnotator;
}

// The post-capture editor. Embeds kImageAnnotator (region blur/pixelate,
// reshapable colored text, arrows, shapes, pen, crop, undo/redo) and adds
// voltshot's own actions: save-anywhere, copy-to-clipboard and quit.
//
// The freshly captured image is copied to the clipboard automatically on open.
class EditorWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit EditorWindow(const QImage &image, QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private Q_SLOTS:
    void saveToDisk();
    void copyToClipboard();
    void autoCopyToClipboard(); // debounced re-copy after each edit

private:
    void buildActions();
    void sizeToImage(const QImage &image);
    void flashStatus(const QString &message);

    // Scales the canvas so the whole screenshot fits the editor frame,
    // regardless of the capture's resolution. Deferred so it runs after the
    // annotator's own resize handling.
    void scheduleFit();
    void fitToWindow();

    kImageAnnotator::KImageAnnotator *m_annotator = nullptr;
    QGraphicsView *m_canvasView = nullptr;
    QTimer *m_copyDebounce = nullptr;
    bool m_fitPending = false;
    QString m_lastSavePath;
};
