#include "app/PresentationWindow.h"

#include <QAbstractTextDocumentLayout>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QScreen>
#include <QScrollBar>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTextFrame>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

PresentationWindow::PresentationWindow(std::vector<md::Slide> slides, int start, Renderer renderer, QWidget *parent)
    : QWidget(parent, Qt::Window)
    , m_slides(std::move(slides))
    , m_renderer(std::move(renderer))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setAttribute(Qt::WA_QuitOnClose, false);
    setWindowTitle(tr("Presentation"));
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Base);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_view = new QTextBrowser(this);
    m_view->setFrameShape(QFrame::NoFrame);
    m_view->setOpenLinks(false);
    m_view->setFocusPolicy(Qt::NoFocus); // keys belong to the window
    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_view->viewport()->installEventFilter(this);
    layout->addWidget(m_view, 1);

    auto *bar = new QHBoxLayout;
    bar->setContentsMargins(12, 4, 12, 8);
    bar->addStretch(1);
    const auto button = [this](const QString &text, const QString &tip) {
        auto *b = new QToolButton(this);
        b->setText(text);
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        return b;
    };
    QToolButton *back = button(QStringLiteral("‹"), tr("Previous Slide"));
    m_counter = new QLabel(this);
    m_counter->setForegroundRole(QPalette::PlaceholderText);
    QToolButton *forward = button(QStringLiteral("›"), tr("Next Slide"));
    QToolButton *end = button(QStringLiteral("✕"), tr("End Presentation (Esc)"));
    bar->addWidget(back);
    bar->addWidget(m_counter);
    bar->addWidget(forward);
    bar->addSpacing(12);
    bar->addWidget(end);
    layout->addLayout(bar);
    connect(back, &QToolButton::clicked, this, &PresentationWindow::previous);
    connect(forward, &QToolButton::clicked, this, &PresentationWindow::next);
    connect(end, &QToolButton::clicked, this, &QWidget::close);

    m_current = std::clamp(start, 0, std::max(0, slideCount() - 1));
    setFocusPolicy(Qt::StrongFocus);
}

void PresentationWindow::showSlide(int index)
{
    index = std::clamp(index, 0, std::max(0, slideCount() - 1));
    if (index == m_current && m_view->document() && !m_view->document()->isEmpty())
        return;
    m_current = index;
    render();
}

void PresentationWindow::render()
{
    if (m_slides.empty())
        return;
    const int width = std::max(200, int(m_view->viewport()->width() * 0.8));
    // Large enough to read across a room: about 18 lines on the screen.
    QFont font = this->font();
    font.setPixelSize(std::max(14, m_view->viewport()->height() / 18));
    QTextDocument *document = m_renderer(QString::fromStdU16String(m_slides[size_t(m_current)].text), font, width);
    document->setParent(this);
    // Whose it is must be asked before the swap: setDocument() deletes the browser's own first document.
    QTextDocument *old = m_view->document();
    const bool ours = old && old->parent() == this;
    m_view->setDocument(document);
    if (ours)
        old->deleteLater();
    // A column in the middle, vertically centered when it fits.
    document->setTextWidth(m_view->viewport()->width());
    QTextFrameFormat frame = document->rootFrame()->frameFormat();
    const qreal side = std::max<qreal>(0, (m_view->viewport()->width() - width) / 2.0);
    frame.setLeftMargin(side);
    frame.setRightMargin(side);
    document->rootFrame()->setFrameFormat(frame);
    const qreal height = document->documentLayout()->documentSize().height();
    frame.setTopMargin(std::max<qreal>(0, (m_view->viewport()->height() - height) / 2));
    document->rootFrame()->setFrameFormat(frame);
    m_view->verticalScrollBar()->setValue(0);
    m_counter->setText(QStringLiteral("%1 / %2").arg(m_current + 1).arg(slideCount()));
}

void PresentationWindow::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Right:
    case Qt::Key_Down:
    case Qt::Key_Space:
    case Qt::Key_PageDown:
    case Qt::Key_Return:
    case Qt::Key_Enter:
        next();
        return;
    case Qt::Key_Left:
    case Qt::Key_Up:
    case Qt::Key_Backspace:
    case Qt::Key_PageUp:
        previous();
        return;
    case Qt::Key_Home:
        showSlide(0);
        return;
    case Qt::Key_End:
        showSlide(slideCount() - 1);
        return;
    case Qt::Key_Escape:
        close();
        return;
    default:
        QWidget::keyPressEvent(event);
    }
}

void PresentationWindow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    render();
    // The view's own size follows once the layout has run: drawn again for it.
    if (!m_renderQueued) {
        m_renderQueued = true;
        QMetaObject::invokeMethod(this, [this] {
            m_renderQueued = false;
            render();
        }, Qt::QueuedConnection);
    }
}

void PresentationWindow::closeEvent(QCloseEvent *event)
{
    emit ended(m_current);
    QWidget::closeEvent(event);
}

bool PresentationWindow::eventFilter(QObject *watched, QEvent *event)
{
    // A click on the slide goes on, like a presenter's remote.
    if (watched == m_view->viewport() && event->type() == QEvent::MouseButtonRelease) {
        next();
        return true;
    }
    return QWidget::eventFilter(watched, event);
}
