#include "SelectionOverlay.h"

#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>

namespace {
constexpr int kMinSelection = 8;                 // ignore stray clicks
const QColor kAccent = QColor(0x3d, 0xae, 0xe9); // Breeze blue
const QColor kDim = QColor(0, 0, 0, 110);        // ~43% darkening

QPixmap makeDimmed(const QPixmap &source)
{
    QPixmap dim = source;
    QPainter p(&dim);
    p.fillRect(dim.rect(), kDim);
    return dim;
}

const char *kToolbarStyle = R"(
QWidget#toolbar { background: rgba(31,31,31,235); border-radius: 10px; }
QPushButton {
    color: #f0f0f0; background: transparent; border: none;
    padding: 7px 14px; border-radius: 7px; font-size: 13px;
}
QPushButton:hover { background: rgba(255,255,255,30); }
QPushButton:checked { background: #3daee9; color: #ffffff; }
QPushButton#cancel:hover { background: #c0392b; }
)";
} // namespace

SelectionOverlay::SelectionOverlay(const QImage &image, CaptureMode mode, QWidget *parent)
    : QWidget(parent)
    , m_image(image)
    , m_bright(QPixmap::fromImage(image))
    , m_dark(makeDimmed(m_bright))
    , m_mode(mode)
{
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setWindowTitle(QStringLiteral("VoltShot"));
    setFocusPolicy(Qt::StrongFocus);
    buildToolbar();
    setMode(mode);
}

void SelectionOverlay::buildToolbar()
{
    m_toolbar = new QWidget(this);
    m_toolbar->setObjectName(QStringLiteral("toolbar"));
    m_toolbar->setStyleSheet(QString::fromLatin1(kToolbarStyle));

    auto *layout = new QHBoxLayout(m_toolbar);
    layout->setContentsMargins(8, 6, 8, 6);
    layout->setSpacing(4);

    m_regionButton = new QPushButton(tr("▭  Region"), m_toolbar);
    m_fullButton = new QPushButton(tr("🖵  Full Screen"), m_toolbar);
    auto *cancelButton = new QPushButton(tr("✕  Cancel"), m_toolbar);
    cancelButton->setObjectName(QStringLiteral("cancel"));
    m_regionButton->setCheckable(true);
    m_fullButton->setCheckable(true);
    m_regionButton->setCursor(Qt::PointingHandCursor);
    m_fullButton->setCursor(Qt::PointingHandCursor);
    cancelButton->setCursor(Qt::PointingHandCursor);

    layout->addWidget(m_regionButton);
    layout->addWidget(m_fullButton);
    layout->addWidget(cancelButton);

    connect(m_regionButton, &QPushButton::clicked, this,
            [this]() { Q_EMIT modeChangeRequested(CaptureMode::Region); });
    connect(m_fullButton, &QPushButton::clicked, this,
            [this]() { Q_EMIT modeChangeRequested(CaptureMode::Fullscreen); });
    connect(cancelButton, &QPushButton::clicked, this,
            [this]() { Q_EMIT cancelled(); });
}

void SelectionOverlay::setMode(CaptureMode mode)
{
    m_mode = mode;
    m_dragging = false;
    if (m_regionButton)
        m_regionButton->setChecked(mode == CaptureMode::Region);
    if (m_fullButton)
        m_fullButton->setChecked(mode == CaptureMode::Fullscreen);
    setCursor(mode == CaptureMode::Region ? Qt::CrossCursor : Qt::ArrowCursor);
    update();
}

void SelectionOverlay::positionToolbar()
{
    if (!m_toolbar)
        return;
    m_toolbar->adjustSize();
    const int x = (width() - m_toolbar->width()) / 2;
    m_toolbar->move(qMax(0, x), 24);
    m_toolbar->raise();
}

void SelectionOverlay::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    positionToolbar();
    activateWindow();
    raise();
    setFocus();
}

void SelectionOverlay::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    positionToolbar();
}

QRect SelectionOverlay::mapToImage(const QRect &widgetRect) const
{
    if (width() <= 0 || height() <= 0)
        return widgetRect;
    const double sx = double(m_image.width()) / width();
    const double sy = double(m_image.height()) / height();
    QRect r(qRound(widgetRect.x() * sx), qRound(widgetRect.y() * sy),
            qRound(widgetRect.width() * sx), qRound(widgetRect.height() * sy));
    return r.intersected(m_image.rect());
}

QRect SelectionOverlay::normalizedSelection() const
{
    return QRect(m_dragStart, m_dragCurrent).normalized().intersected(rect());
}

void SelectionOverlay::paintEvent(QPaintEvent *)
{
    QPainter p(this);

    if (m_mode == CaptureMode::Fullscreen) {
        p.drawPixmap(rect(), m_bright);
        const QString hint =
            tr("Click anywhere or press Enter to capture this screen   ·   Esc to cancel");
        QFont f = p.font();
        f.setPointSize(12);
        p.setFont(f);
        QRect box = QFontMetrics(f).boundingRect(hint).adjusted(-12, -8, 12, 8);
        box.moveCenter(QPoint(width() / 2, 90));
        p.setBrush(QColor(0, 0, 0, 160));
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(box, 8, 8);
        p.setPen(Qt::white);
        p.drawText(box, Qt::AlignCenter, hint);
        return;
    }

    // Region mode: dimmed everywhere, bright inside the current selection.
    p.drawPixmap(rect(), m_dark);

    const QRect sel = normalizedSelection();
    if (m_dragging && sel.width() >= 1 && sel.height() >= 1) {
        p.drawPixmap(sel, m_bright, mapToImage(sel));

        QPen pen(kAccent);
        pen.setWidth(2);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawRect(sel);

        const QRect img = mapToImage(sel);
        const QString label = QStringLiteral("%1 × %2").arg(img.width()).arg(img.height());
        QFont f = p.font();
        f.setPointSize(11);
        f.setBold(true);
        p.setFont(f);
        QRect lbl = QFontMetrics(f).boundingRect(label).adjusted(-8, -4, 8, 4);
        lbl.moveBottomLeft(sel.topLeft() + QPoint(0, -6));
        if (lbl.top() < 0)
            lbl.moveTopLeft(sel.topLeft() + QPoint(6, 6));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 180));
        p.drawRoundedRect(lbl, 4, 4);
        p.setPen(Qt::white);
        p.drawText(lbl, Qt::AlignCenter, label);
    } else if (!m_dragging) {
        const QString hint = tr("Drag to select a region   ·   Esc to cancel");
        QFont f = p.font();
        f.setPointSize(12);
        p.setFont(f);
        QRect box = QFontMetrics(f).boundingRect(hint).adjusted(-12, -8, 12, 8);
        box.moveCenter(QPoint(width() / 2, 90));
        p.setBrush(QColor(0, 0, 0, 160));
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(box, 8, 8);
        p.setPen(QColor(230, 230, 230));
        p.drawText(box, Qt::AlignCenter, hint);
    }
}

void SelectionOverlay::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;
    if (m_mode == CaptureMode::Fullscreen) {
        confirmFullscreen();
        return;
    }
    m_dragging = true;
    m_dragStart = event->pos();
    m_dragCurrent = event->pos();
    update();
}

void SelectionOverlay::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_dragging)
        return;
    m_dragCurrent = event->pos();
    update();
}

void SelectionOverlay::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || !m_dragging)
        return;
    m_dragging = false;
    confirmSelection();
}

void SelectionOverlay::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Escape:
        Q_EMIT cancelled();
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (m_mode == CaptureMode::Fullscreen)
            confirmFullscreen();
        break;
    default:
        QWidget::keyPressEvent(event);
    }
}

void SelectionOverlay::confirmSelection()
{
    const QRect sel = normalizedSelection();
    if (sel.width() < kMinSelection || sel.height() < kMinSelection) {
        update(); // too small — treat as a miss and keep waiting
        return;
    }
    Q_EMIT imageChosen(m_image.copy(mapToImage(sel)));
}

void SelectionOverlay::confirmFullscreen()
{
    Q_EMIT imageChosen(m_image);
}
