#include "EditorWindow.h"

#include <kImageAnnotator/KImageAnnotator.h>

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QGuiApplication>
#include <QImageWriter>
#include <QKeySequence>
#include <QMenuBar>
#include <QMessageBox>
#include <QScreen>
#include <QShowEvent>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QTimer>
#include <QToolBar>

using kImageAnnotator::KImageAnnotator;

namespace {
// Default place to offer in the save dialog: ~/Pictures/Screenshots.
QString defaultScreenshotDir()
{
    QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (pictures.isEmpty())
        pictures = QDir::homePath();
    return QDir(pictures).filePath(QStringLiteral("Screenshots"));
}

QString suggestedFileName()
{
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss"));
    return QStringLiteral("voltshot_%1.png").arg(stamp);
}
} // namespace

EditorWindow::EditorWindow(const QImage &image, QWidget *parent)
    : QMainWindow(parent)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("VoltShot — Editor"));

    m_annotator = new KImageAnnotator();
    // Reshape items right after drawing them; smoother freehand strokes.
    m_annotator->setSelectItemAfterDrawing(true);
    m_annotator->setSmoothPathEnabled(true);
    m_annotator->loadImage(QPixmap::fromImage(image));
    setCentralWidget(m_annotator);

    // The annotator embeds a QGraphicsView; watch it so the canvas is re-fitted
    // whenever it (and therefore the window) changes size.
    // The annotator keeps several QGraphicsViews (one per mode: cut, crop,
    // scale, ...). The drawing canvas is AnnotationView; fall back to whichever
    // view currently holds the loaded image.
    const auto views = m_annotator->findChildren<QGraphicsView *>();
    for (QGraphicsView *v : views) {
        if (QString::fromLatin1(v->metaObject()->className()).endsWith(QLatin1String("AnnotationView"))) {
            m_canvasView = v;
            break;
        }
    }
    if (!m_canvasView) {
        for (QGraphicsView *v : views) {
            if (v->scene() && !v->scene()->sceneRect().isEmpty()) {
                m_canvasView = v;
                break;
            }
        }
    }
    if (m_canvasView)
        m_canvasView->installEventFilter(this);

    buildActions();
    sizeToImage(image);

    // "Automatically copy it to the clipboard" — copy the raw capture on open.
    QGuiApplication::clipboard()->setImage(image);
    flashStatus(tr("Copied to clipboard — every edit updates it automatically."));

    // Re-copy the annotated image after each edit. Debounced so a burst of
    // changes (e.g. dragging a shape) results in a single clipboard update.
    m_copyDebounce = new QTimer(this);
    m_copyDebounce->setSingleShot(true);
    m_copyDebounce->setInterval(250);
    connect(m_copyDebounce, &QTimer::timeout, this, &EditorWindow::autoCopyToClipboard);
    connect(m_annotator, &KImageAnnotator::imageChanged, this,
            [this]() { m_copyDebounce->start(); });
}

void EditorWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    scheduleFit();
}

bool EditorWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_canvasView && event->type() == QEvent::Resize)
        scheduleFit();
    return QMainWindow::eventFilter(watched, event);
}

void EditorWindow::scheduleFit()
{
    if (m_fitPending)
        return;
    m_fitPending = true;
    // Defer to the next event-loop pass so we run after the annotator's own
    // resize handling, and coalesce bursts of resize events into one fit.
    QTimer::singleShot(0, this, [this]() {
        m_fitPending = false;
        fitToWindow();
    });
}

void EditorWindow::fitToWindow()
{
    if (!m_canvasView || !m_canvasView->scene())
        return;
    const QRectF bounds = m_canvasView->scene()->sceneRect();
    if (bounds.isEmpty())
        return;
    m_canvasView->fitInView(bounds, Qt::KeepAspectRatio);
}

void EditorWindow::buildActions()
{
    QStyle *s = style();

    auto *saveAct = new QAction(s->standardIcon(QStyle::SP_DialogSaveButton), tr("&Save…"), this);
    saveAct->setShortcut(QKeySequence::Save);
    connect(saveAct, &QAction::triggered, this, &EditorWindow::saveToDisk);

    auto *copyAct = new QAction(s->standardIcon(QStyle::SP_DialogYesButton), tr("&Copy to Clipboard"), this);
    copyAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+C")));
    connect(copyAct, &QAction::triggered, this, &EditorWindow::copyToClipboard);

    QAction *undoAct = m_annotator->undoAction();
    QAction *redoAct = m_annotator->redoAction();
    if (undoAct)
        undoAct->setShortcut(QKeySequence::Undo);
    if (redoAct)
        redoAct->setShortcut(QKeySequence::Redo);

    auto *quitAct = new QAction(s->standardIcon(QStyle::SP_DialogCloseButton), tr("&Close"), this);
    QList<QKeySequence> quitKeys{QKeySequence(Qt::Key_Escape), QKeySequence::Quit,
                                 QKeySequence(QStringLiteral("Ctrl+W"))};
    quitAct->setShortcuts(quitKeys);
    connect(quitAct, &QAction::triggered, this, &QWidget::close);

    auto *toolbar = addToolBar(tr("Main"));
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolbar->addAction(saveAct);
    toolbar->addAction(copyAct);
    toolbar->addSeparator();
    if (undoAct)
        toolbar->addAction(undoAct);
    if (redoAct)
        toolbar->addAction(redoAct);
    toolbar->addSeparator();
    toolbar->addAction(quitAct);

    QMenu *fileMenu = menuBar()->addMenu(tr("&File"));
    fileMenu->addAction(saveAct);
    fileMenu->addAction(copyAct);
    fileMenu->addSeparator();
    fileMenu->addAction(quitAct);

    QMenu *editMenu = menuBar()->addMenu(tr("&Edit"));
    if (undoAct)
        editMenu->addAction(undoAct);
    if (redoAct)
        editMenu->addAction(redoAct);

    statusBar();
}

void EditorWindow::saveToDisk()
{
    const QString dir = defaultScreenshotDir();
    QDir().mkpath(dir);
    const QString suggested = QDir(dir).filePath(suggestedFileName());

    const QString path = QFileDialog::getSaveFileName(
        this, tr("Save Screenshot"), suggested,
        tr("PNG image (*.png);;JPEG image (*.jpg *.jpeg);;WebP image (*.webp)"));
    if (path.isEmpty())
        return;

    const QImage result = m_annotator->image();
    QImageWriter writer(path);
    if (!writer.write(result)) {
        QMessageBox::warning(this, tr("Save Failed"),
                             tr("Could not save the screenshot:\n%1").arg(writer.errorString()));
        return;
    }

    m_lastSavePath = path;
    flashStatus(tr("Saved to %1").arg(path));
    setWindowTitle(tr("VoltShot — %1").arg(QFileInfo(path).fileName()));
}

void EditorWindow::copyToClipboard()
{
    QGuiApplication::clipboard()->setImage(m_annotator->image());
    flashStatus(tr("Annotated image copied to clipboard."));
}

void EditorWindow::autoCopyToClipboard()
{
    QGuiApplication::clipboard()->setImage(m_annotator->image());
    flashStatus(tr("Clipboard updated"));
}

void EditorWindow::sizeToImage(const QImage &image)
{
    QScreen *screen = QGuiApplication::primaryScreen();
    const QRect avail = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 720);

    // Image, plus room for the tool sidebar and the toolbar/menu, capped to the
    // available screen area so huge captures still fit on screen.
    const int chromeW = 280;
    const int chromeH = 140;
    const int w = qMin(image.width() + chromeW, int(avail.width() * 0.92));
    const int h = qMin(image.height() + chromeH, int(avail.height() * 0.92));
    resize(qMax(w, 720), qMax(h, 480));

    move(avail.center() - frameGeometry().center() + pos());
}

void EditorWindow::flashStatus(const QString &message)
{
    statusBar()->showMessage(message, 6000);
}
