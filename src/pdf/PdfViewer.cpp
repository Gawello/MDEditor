#include "pdf/PdfViewer.h"

#include <QApplication>
#include <QBoxLayout>
#include <QBuffer>
#include <QClipboard>
#include <QComboBox>
#include <QEvent>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QSplitter>
#include <QStandardItemModel>
#include <QToolButton>
#include <QTreeView>
#include <QWheelEvent>

#ifdef MDEDITOR_HAS_PDF
#include <QPdfBookmarkModel>
#include <QPdfDocument>
#include <QPdfLink>
#include <QPdfPageNavigator>
#include <QPdfSearchModel>
#include <QPdfSelection>
#include <QPdfView>
#endif

#include <algorithm>
#include <array>
#include <functional>
#include <vector>

#ifdef MDEDITOR_HAS_PDF
namespace {

constexpr std::array<qreal, 11> zoomSteps{0.25, 0.33, 0.5, 0.67, 0.75, 1.0, 1.25, 1.5, 2.0, 3.0, 4.0};

QToolButton *toolButton(const QString &text, const QString &tip, QWidget *parent)
{
    auto *button = new QToolButton(parent);
    button->setText(text);
    button->setToolTip(tip);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    return button;
}

} // namespace
#endif

struct PdfViewer::Private {
    QByteArray data;
    QBuffer *buffer = nullptr;
    QWidget *toolbar = nullptr;
    QToolButton *outlineButton = nullptr;
    QSpinBox *page = nullptr;
    QLabel *pageCount = nullptr;
    QComboBox *zoom = nullptr;
    QLineEdit *search = nullptr;
    QLabel *matches = nullptr;
    QWidget *lockBar = nullptr;
    QLineEdit *password = nullptr;
    QLabel *lockMessage = nullptr;
    QSplitter *splitter = nullptr;
    QTreeView *outline = nullptr;
    QStandardItemModel *outlineItems = nullptr;
    int currentMatch = -1;
    bool jumpToFirstMatch = false;
    bool locked = false;
#ifdef MDEDITOR_HAS_PDF
    QPdfDocument *document = nullptr;
    QPdfView *view = nullptr;
    QPdfSearchModel *searchModel = nullptr;
    QPdfBookmarkModel *bookmarks = nullptr;

    // QPdfView's navigator scrolls to the top of a page at most: this scrolls to a point on it (in the
    // page's points), with the point a third of the way down the view. The scale comes from the scrolled
    // height, which works in every zoom mode.
    void scrollTo(int page, QPointF location, qreal fromTop = -1)
    {
        view->pageNavigator()->jump(page, location, view->zoomFactor());
        const int count = document->pageCount();
        if (count == 0)
            return;
        qreal points = 0;
        std::vector<qreal> heights;
        for (int i = 0; i < count; ++i) {
            heights.push_back(document->pagePointSize(i).height());
            points += heights.back();
        }
        const QMargins margins = view->documentMargins();
        const qreal content = view->verticalScrollBar()->maximum() + view->viewport()->height();
        const qreal scale = (content - margins.top() - margins.bottom() - view->pageSpacing() * (count - 1)) / points;
        if (scale <= 0)
            return;
        qreal top = margins.top();
        for (int i = 0; i < page; ++i)
            top += heights[size_t(i)] * scale + view->pageSpacing();
        const qreal above = fromTop >= 0 ? fromTop : view->viewport()->height() / 3.0;
        const qreal target = location.isNull() ? top : top + location.y() * scale - above;
        view->verticalScrollBar()->setValue(int(target));
    }
#endif
};

PdfViewer::PdfViewer(QWidget *parent)
    : QWidget(parent)
    , d(std::make_unique<Private>())
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

#ifndef MDEDITOR_HAS_PDF
    auto *missing = new QLabel(tr("This build of MDEditor can't show PDF files."), this);
    missing->setAlignment(Qt::AlignCenter);
    layout->addWidget(missing);
#else
    // The toolbar: outline, page, zoom, search.
    d->toolbar = new QWidget(this);
    auto *bar = new QHBoxLayout(d->toolbar);
    bar->setContentsMargins(6, 3, 6, 3);
    bar->setSpacing(4);
    d->outlineButton = toolButton(QStringLiteral("☰"), tr("Outline"), d->toolbar);
    d->outlineButton->setCheckable(true);
    auto *previous = toolButton(QStringLiteral("‹"), tr("Previous Page"), d->toolbar);
    d->page = new QSpinBox(d->toolbar);
    d->page->setMinimum(1);
    d->page->setKeyboardTracking(false);
    d->page->setAccessibleName(tr("Page"));
    d->page->setObjectName(QStringLiteral("page"));
    d->pageCount = new QLabel(d->toolbar);
    auto *next = toolButton(QStringLiteral("›"), tr("Next Page"), d->toolbar);
    auto *zoomOutButton = toolButton(QStringLiteral("−"), tr("Zoom Out"), d->toolbar);
    d->zoom = new QComboBox(d->toolbar);
    d->zoom->setObjectName(QStringLiteral("zoom"));
    d->zoom->addItem(tr("Fit Width"));
    d->zoom->addItem(tr("Fit Page"));
    for (const qreal step : zoomSteps)
        d->zoom->addItem(QStringLiteral("%1%").arg(qRound(step * 100)), step);
    auto *zoomInButton = toolButton(QStringLiteral("+"), tr("Zoom In"), d->toolbar);
    auto *copy = toolButton(tr("Copy Text"), tr("Copy the text of this page"), d->toolbar);
    d->search = new QLineEdit(d->toolbar);
    d->search->setObjectName(QStringLiteral("search"));
    d->search->setPlaceholderText(tr("Find in PDF"));
    d->search->setClearButtonEnabled(true);
    d->search->setMaximumWidth(220);
    auto *up = toolButton(QStringLiteral("↑"), tr("Previous Match"), d->toolbar);
    auto *down = toolButton(QStringLiteral("↓"), tr("Next Match"), d->toolbar);
    d->matches = new QLabel(d->toolbar);
    d->matches->setForegroundRole(QPalette::PlaceholderText);
    bar->addWidget(d->outlineButton);
    bar->addSpacing(6);
    bar->addWidget(previous);
    bar->addWidget(d->page);
    bar->addWidget(d->pageCount);
    bar->addWidget(next);
    bar->addSpacing(10);
    bar->addWidget(zoomOutButton);
    bar->addWidget(d->zoom);
    bar->addWidget(zoomInButton);
    bar->addSpacing(10);
    bar->addWidget(copy);
    bar->addStretch(1);
    bar->addWidget(d->search);
    bar->addWidget(up);
    bar->addWidget(down);
    bar->addWidget(d->matches);
    layout->addWidget(d->toolbar);

    // Locked files ask here, not in a dialog.
    d->lockBar = new QWidget(this);
    auto *lock = new QHBoxLayout(d->lockBar);
    lock->setContentsMargins(12, 8, 12, 8);
    d->lockMessage = new QLabel(tr("This PDF is protected by a password."), d->lockBar);
    d->password = new QLineEdit(d->lockBar);
    d->password->setObjectName(QStringLiteral("password"));
    d->password->setEchoMode(QLineEdit::Password);
    d->password->setPlaceholderText(tr("Password"));
    auto *unlockButton = new QPushButton(tr("Open"), d->lockBar);
    lock->addWidget(d->lockMessage);
    lock->addWidget(d->password, 1);
    lock->addWidget(unlockButton);
    d->lockBar->hide();
    layout->addWidget(d->lockBar);

    d->document = new QPdfDocument(this);
    d->view = new QPdfView(this);
    d->view->setDocument(d->document);
    d->view->setPageMode(QPdfView::PageMode::MultiPage);
    d->view->setZoomMode(QPdfView::ZoomMode::FitToWidth);
    d->view->setPageSpacing(8);
    d->view->setFrameShape(QFrame::NoFrame);
    d->view->setBackgroundRole(QPalette::Window);
    d->view->viewport()->installEventFilter(this);
    setFocusProxy(d->view);

    d->outline = new QTreeView(this);
    d->outline->setHeaderHidden(true);
    d->outline->setFrameShape(QFrame::NoFrame);
    d->outline->setEditTriggers(QAbstractItemView::NoEditTriggers);
    d->outlineItems = new QStandardItemModel(this);
    d->outline->setModel(d->outlineItems);
    d->outline->hide();
    d->splitter = new QSplitter(this);
    d->splitter->addWidget(d->outline);
    d->splitter->addWidget(d->view);
    d->splitter->setStretchFactor(1, 1);
    d->splitter->setSizes({220, 800});
    layout->addWidget(d->splitter, 1);

    d->searchModel = new QPdfSearchModel(this);
    d->searchModel->setDocument(d->document);
    d->view->setSearchModel(d->searchModel);
    d->bookmarks = new QPdfBookmarkModel(this);
    d->bookmarks->setDocument(d->document);

    connect(d->outlineButton, &QToolButton::toggled, this, &PdfViewer::setOutlineVisible);
    connect(previous, &QToolButton::clicked, this, [this] { goToPage(currentPage() - 1); });
    connect(next, &QToolButton::clicked, this, [this] { goToPage(currentPage() + 1); });
    connect(d->page, &QSpinBox::valueChanged, this, [this](int page) {
        if (page - 1 != currentPage())
            goToPage(page - 1);
    });
    connect(d->view->pageNavigator(), &QPdfPageNavigator::currentPageChanged, this, [this](int page) {
        const QSignalBlocker blocker(d->page);
        d->page->setValue(page + 1);
        emit currentPageChanged(page);
    });
    connect(zoomOutButton, &QToolButton::clicked, this, &PdfViewer::zoomOut);
    connect(zoomInButton, &QToolButton::clicked, this, &PdfViewer::zoomIn);
    connect(d->zoom, &QComboBox::activated, this, [this](int index) {
        if (index == 0)
            fitWidth();
        else if (index == 1)
            fitPage();
        else {
            d->view->setZoomMode(QPdfView::ZoomMode::Custom);
            d->view->setZoomFactor(d->zoom->itemData(index).toReal());
        }
    });
    connect(d->view, &QPdfView::zoomFactorChanged, this, [this](qreal factor) {
        if (d->view->zoomMode() != QPdfView::ZoomMode::Custom)
            return;
        const int index = d->zoom->findData(factor);
        if (index >= 0) {
            const QSignalBlocker blocker(d->zoom);
            d->zoom->setCurrentIndex(index);
        }
    });
    connect(copy, &QToolButton::clicked, this, [this] {
        const QString text = pageText(currentPage());
        QApplication::clipboard()->setText(text);
        emit statusMessage(text.isEmpty() ? tr("This page has no text to copy (a scanned page?)")
                                          : tr("Copied the text of page %1").arg(currentPage() + 1));
    });
    connect(d->search, &QLineEdit::textChanged, this, [this](const QString &text) { find(text); });
    connect(d->search, &QLineEdit::returnPressed, this, [this] {
        if (QApplication::keyboardModifiers() & Qt::ShiftModifier)
            findPrevious();
        else
            findNext();
    });
    d->search->installEventFilter(this);
    connect(up, &QToolButton::clicked, this, &PdfViewer::findPrevious);
    connect(down, &QToolButton::clicked, this, &PdfViewer::findNext);
    // Matches arrive a page at a time.
    const auto matchesChanged = [this] {
        if (d->jumpToFirstMatch && matchCount() > 0) {
            d->jumpToFirstMatch = false;
            d->currentMatch = -1;
            findNext();
        }
        const int count = matchCount();
        d->matches->setText(d->search->text().isEmpty() ? QString()
                            : count == 0                 ? tr("No matches")
                                                         : tr("%1 of %2").arg(std::max(0, d->currentMatch) + 1).arg(count));
    };
    connect(d->searchModel, &QAbstractItemModel::rowsInserted, this, matchesChanged);
    connect(d->searchModel, &QAbstractItemModel::modelReset, this, matchesChanged);

    connect(d->outline, &QTreeView::clicked, this, [this](const QModelIndex &index) {
        const QVariant page = index.data(Qt::UserRole);
        if (!page.isValid())
            return;
        const QPointF location = index.data(Qt::UserRole + 1).toPointF();
        d->scrollTo(page.toInt(), location, 24); // the heading near the top
        const QSignalBlocker blocker(d->page);
        d->page->setValue(page.toInt() + 1);
    });
    const auto tryPassword = [this] { unlock(d->password->text()); };
    connect(unlockButton, &QPushButton::clicked, this, tryPassword);
    connect(d->password, &QLineEdit::returnPressed, this, tryPassword);
#endif
}

PdfViewer::~PdfViewer()
{
#ifdef MDEDITOR_HAS_PDF
    // What uses the document goes first; the document reads from the buffer until it's closed.
    delete d->view;
    delete d->searchModel;
    delete d->bookmarks;
    d->document->close();
#endif
}

bool PdfViewer::open(const QByteArray &data, QString &error)
{
#ifdef MDEDITOR_HAS_PDF
    const bool again = !d->data.isEmpty();
    const int page = again ? currentPage() : 0;
    const QString password = d->document->password();
    d->document->close();
    delete d->buffer;
    d->data = data;
    d->buffer = new QBuffer(&d->data, this);
    d->buffer->open(QIODevice::ReadOnly);
    d->document->setPassword(password);
    d->document->load(d->buffer);
    const QPdfDocument::Error result = d->document->error();
    d->locked = result == QPdfDocument::Error::IncorrectPassword;
    if (result != QPdfDocument::Error::None && !d->locked) {
        error = result == QPdfDocument::Error::UnsupportedSecurityScheme ? tr("Its encryption isn't supported.")
                                                                          : tr("It is not a valid PDF file.");
        return false;
    }
    d->lockBar->setVisible(d->locked);
    d->toolbar->setEnabled(!d->locked);
    d->pageCount->setText(tr("of %1").arg(pageCount()));
    d->page->setMaximum(std::max(1, pageCount()));
    // The outline as a tree of titles that know their page.
    d->outlineItems->clear();
    const std::function<void(const QModelIndex &, QStandardItem *)> copyOutline = [&](const QModelIndex &parent,
                                                                                       QStandardItem *into) {
        for (int row = 0; row < d->bookmarks->rowCount(parent); ++row) {
            const QModelIndex index = d->bookmarks->index(row, 0, parent);
            auto *item = new QStandardItem(index.data(int(QPdfBookmarkModel::Role::Title)).toString());
            item->setData(index.data(int(QPdfBookmarkModel::Role::Page)), Qt::UserRole);
            item->setData(index.data(int(QPdfBookmarkModel::Role::Location)), Qt::UserRole + 1);
            item->setToolTip(item->text());
            into->appendRow(item);
            copyOutline(index, item);
        }
    };
    copyOutline({}, d->outlineItems->invisibleRootItem());
    d->outlineButton->setEnabled(hasOutline());
    if (!hasOutline())
        setOutlineVisible(false);
    if (again)
        goToPage(std::min(page, pageCount() - 1));
    if (!d->search->text().isEmpty())
        find(d->search->text());
    return true;
#else
    Q_UNUSED(data);
    error = tr("This build of MDEditor can't show PDF files.");
    return false;
#endif
}

const QByteArray &PdfViewer::data() const
{
    return d->data;
}

bool PdfViewer::isLocked() const
{
    return d->locked;
}

void PdfViewer::unlock(const QString &password)
{
#ifdef MDEDITOR_HAS_PDF
    d->document->close();
    d->document->setPassword(password);
    d->buffer->seek(0);
    d->document->load(d->buffer);
    if (d->document->error() == QPdfDocument::Error::IncorrectPassword) {
        d->lockMessage->setText(tr("Wrong password. Try again:"));
        d->password->selectAll();
        return;
    }
    QString error;
    const QByteArray bytes = d->data;
    d->data.clear(); // a first open, not a reload
    open(bytes, error);
    d->password->clear();
    setFocus();
#else
    Q_UNUSED(password);
#endif
}

int PdfViewer::pageCount() const
{
#ifdef MDEDITOR_HAS_PDF
    return d->document->pageCount();
#else
    return 0;
#endif
}

int PdfViewer::currentPage() const
{
#ifdef MDEDITOR_HAS_PDF
    return d->view->pageNavigator()->currentPage();
#else
    return 0;
#endif
}

void PdfViewer::goToPage(int page)
{
#ifdef MDEDITOR_HAS_PDF
    if (pageCount() == 0)
        return;
    page = std::clamp(page, 0, pageCount() - 1);
    d->scrollTo(page, QPointF());
    const QSignalBlocker blocker(d->page);
    d->page->setValue(page + 1);
#else
    Q_UNUSED(page);
#endif
}

qreal PdfViewer::zoomFactor() const
{
#ifdef MDEDITOR_HAS_PDF
    return d->view->zoomFactor();
#else
    return 1;
#endif
}

void PdfViewer::zoomIn()
{
#ifdef MDEDITOR_HAS_PDF
    const qreal now = d->view->zoomFactor();
    const auto next = std::upper_bound(zoomSteps.begin(), zoomSteps.end(), now + 0.001);
    d->view->setZoomMode(QPdfView::ZoomMode::Custom);
    d->view->setZoomFactor(next == zoomSteps.end() ? zoomSteps.back() : *next);
#endif
}

void PdfViewer::resetZoom()
{
    fitWidth();
}

void PdfViewer::zoomOut()
{
#ifdef MDEDITOR_HAS_PDF
    const qreal now = d->view->zoomFactor();
    auto below = std::lower_bound(zoomSteps.begin(), zoomSteps.end(), now - 0.001);
    d->view->setZoomMode(QPdfView::ZoomMode::Custom);
    d->view->setZoomFactor(below == zoomSteps.begin() ? zoomSteps.front() : *(below - 1));
#endif
}

void PdfViewer::fitWidth()
{
#ifdef MDEDITOR_HAS_PDF
    d->view->setZoomMode(QPdfView::ZoomMode::FitToWidth);
    d->zoom->setCurrentIndex(0);
#endif
}

void PdfViewer::fitPage()
{
#ifdef MDEDITOR_HAS_PDF
    d->view->setZoomMode(QPdfView::ZoomMode::FitInView);
    d->zoom->setCurrentIndex(1);
#endif
}

void PdfViewer::openFind()
{
    if (!d->search)
        return;
    d->search->setFocus();
    d->search->selectAll();
}

void PdfViewer::find(const QString &text)
{
#ifdef MDEDITOR_HAS_PDF
    if (d->search->text() != text) {
        const QSignalBlocker blocker(d->search);
        d->search->setText(text);
    }
    d->currentMatch = -1;
    d->jumpToFirstMatch = !text.isEmpty();
    d->searchModel->setSearchString(text);
    d->view->setCurrentSearchResultIndex(-1);
    d->matches->setText(text.isEmpty() ? QString() : tr("Searching…"));
#else
    Q_UNUSED(text);
#endif
}

int PdfViewer::matchCount() const
{
#ifdef MDEDITOR_HAS_PDF
    return d->searchModel->rowCount({});
#else
    return 0;
#endif
}

int PdfViewer::currentMatch() const
{
    return d->currentMatch;
}

void PdfViewer::findNext()
{
#ifdef MDEDITOR_HAS_PDF
    const int count = matchCount();
    if (count == 0)
        return;
    d->currentMatch = (d->currentMatch + 1) % count;
    const QPdfLink match = d->searchModel->resultAtIndex(d->currentMatch);
    d->view->setCurrentSearchResultIndex(d->currentMatch);
    d->scrollTo(match.page(), match.location());
    d->matches->setText(tr("%1 of %2").arg(d->currentMatch + 1).arg(count));
#endif
}

void PdfViewer::findPrevious()
{
#ifdef MDEDITOR_HAS_PDF
    const int count = matchCount();
    if (count == 0)
        return;
    d->currentMatch = d->currentMatch <= 0 ? count - 1 : d->currentMatch - 1;
    const QPdfLink match = d->searchModel->resultAtIndex(d->currentMatch);
    d->view->setCurrentSearchResultIndex(d->currentMatch);
    d->scrollTo(match.page(), match.location());
    d->matches->setText(tr("%1 of %2").arg(d->currentMatch + 1).arg(count));
#endif
}

QString PdfViewer::pageText(int page) const
{
#ifdef MDEDITOR_HAS_PDF
    if (page < 0 || page >= pageCount())
        return {};
    return d->document->getAllText(page).text();
#else
    Q_UNUSED(page);
    return {};
#endif
}

void PdfViewer::setOutlineVisible(bool visible)
{
    if (!d->outline)
        return;
    visible = visible && hasOutline();
    d->outline->setVisible(visible);
    if (d->outline->isVisible() || visible)
        d->outline->expandToDepth(0);
    const QSignalBlocker blocker(d->outlineButton);
    d->outlineButton->setChecked(visible);
}

bool PdfViewer::isOutlineVisible() const
{
    return d->outline && !d->outline->isHidden();
}

bool PdfViewer::hasOutline() const
{
    return d->outlineItems && d->outlineItems->rowCount() > 0;
}

bool PdfViewer::eventFilter(QObject *watched, QEvent *event)
{
#ifdef MDEDITOR_HAS_PDF
    // Ctrl+wheel zooms, like in browsers and Obsidian.
    if (watched == d->view->viewport() && event->type() == QEvent::Wheel) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        if (wheel->modifiers() & Qt::ControlModifier) {
            if (wheel->angleDelta().y() > 0)
                zoomIn();
            else if (wheel->angleDelta().y() < 0)
                zoomOut();
            return true;
        }
    }
    if (watched == d->search && event->type() == QEvent::KeyPress
        && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        d->search->clear();
        d->view->setFocus();
        return true;
    }
#endif
    return QWidget::eventFilter(watched, event);
}
