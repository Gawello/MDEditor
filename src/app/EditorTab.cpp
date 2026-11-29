#include "app/EditorTab.h"

#include "app/AppSettings.h"
#include "app/Background.h"
#include "app/ExternalChangeBar.h"
#include "app/FileActions.h"
#include "app/FindBar.h"
#include "bases/BaseView.h"
#include "canvas/CanvasView.h"
#include "document/Encodings.h"
#include "editor/MarkdownEditor.h"
#include "pdf/PdfPages.h"
#include "pdf/PdfViewer.h"
#include "plugins/PluginManager.h"

#include <QFileInfo>
#include <QKeyEvent>
#include <QLineEdit>
#include <QTextBrowser>
#include <QTextFrame>
#include <QTextCursor>
#include <QTextDocument>
#include <QVBoxLayout>

EditorTab::EditorTab(QWidget *parent)
    : QWidget(parent)
    , m_editor(new MarkdownEditor(this))
    , m_findBar(new FindBar(m_editor, this))
    , m_changeBar(new ExternalChangeBar(this))
    , m_title(new QLineEdit(this))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_changeBar);
    layout->addWidget(m_findBar);
    layout->addWidget(m_title);
    layout->addWidget(m_editor);
    setFocusProxy(m_editor);

    m_title->setFrame(false);
    m_title->setBackgroundRole(QPalette::Base);
    m_title->setAutoFillBackground(true);
    m_title->setToolTip(tr("The note's name: edit it to rename the file"));
    m_title->installEventFilter(this);
    connect(m_title, &QLineEdit::editingFinished, this, [this] {
        const QString name = m_title->text().trimmed();
        const QString current = QFileInfo(filePath()).completeBaseName();
        if (name.isEmpty() || name == current || isUntitled()) {
            m_title->setText(current);
            return;
        }
        const QString fileName = name + u'.' + QFileInfo(filePath()).suffix();
        if (const QString problem = FileActions::checkName(fileName); !problem.isEmpty()) {
            emit statusMessage(problem); // not a dialog for something typed in place
            m_title->setText(current);
            return;
        }
        emit renameRequested(fileName);
        m_title->setText(QFileInfo(filePath()).completeBaseName()); // renamed (or refused): the name it has now
    });
    connect(m_title, &QLineEdit::returnPressed, m_editor, [this] { m_editor->setFocus(); });
    connect(this, &EditorTab::stateChanged, this, &EditorTab::updateTitle);
    connect(m_editor, &MarkdownEditor::markdownModeChanged, this, &EditorTab::updateTitle);
    connect(&AppSettings::instance(), &AppSettings::changed, this, [this](const QString &key) {
        if (key == QLatin1String(AppSettings::inlineTitleKey) || key == QLatin1String(AppSettings::fontSizeKey)
            || key == QLatin1String(AppSettings::fontFamilyKey) || key == QLatin1String(AppSettings::readableWidthKey))
            updateTitle();
    });
    updateTitle();

    connect(m_editor->document(), &QTextDocument::modificationChanged, this, &EditorTab::stateChanged);
    connect(m_editor->document(), &QTextDocument::contentsChange, this, &EditorTab::mirror);
    connect(&m_diskCheck, &QFutureWatcher<DiskCheck>::finished, this, &EditorTab::handleDiskCheck);
    connect(m_changeBar, &ExternalChangeBar::reloadRequested, this, [this] {
        QString error;
        if (!reload(error))
            emit statusMessage(tr("Cannot reload %1: %2").arg(displayName(), error));
    });
    connect(m_changeBar, &ExternalChangeBar::keepRequested, this, &EditorTab::keepMyVersion);
}

void EditorTab::showReader(QTextDocument *document)
{
    if (!document) {
        if (m_reader)
            m_reader->hide();
        if (m_pdf || (m_canvas && !m_canvas->isHidden()) || (m_base && !m_base->isHidden()))
            return; // no reading view for PDFs and canvases: the editor stays hidden
        m_editor->show();
        m_editor->setFocus();
        return;
    }
    if (!m_reader) {
        m_reader = new QTextBrowser(this);
        m_reader->setFrameShape(QFrame::NoFrame);
        m_reader->setOpenLinks(false);
        connect(m_reader, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
            emit readerLinkClicked(url.scheme().size() > 1 ? url.toString() : QUrl::fromPercentEncoding(url.toString().toUtf8()));
        });
        static_cast<QVBoxLayout *>(layout())->insertWidget(layout()->indexOf(m_editor), m_reader, 1);
    }
    // The tab owns the documents, not the browser: the browser (made first) goes first when the tab is destroyed,
    // while its text control still points at its document.
    // Ours is checked before the swap: setDocument() deletes the browser's own first document.
    QTextDocument *old = m_reader->document();
    const bool ours = old && old != document && old->parent() == this;
    document->setParent(this);
    m_reader->setDocument(document);
    if (ours)
        old->deleteLater();
    // The text column of the editor: the same margins and font.
    document->setDocumentMargin(m_editor->document()->documentMargin());
    QTextFrameFormat frame = document->rootFrame()->frameFormat();
    const int side = m_editor->viewport()->geometry().left() + int(m_editor->document()->documentMargin());
    frame.setLeftMargin(side);
    frame.setRightMargin(side);
    document->rootFrame()->setFrameFormat(frame);
    m_editor->hide();
    m_reader->show();
    m_reader->setFocus();
}

bool EditorTab::isReading() const
{
    return m_reader && m_reader->isVisible();
}

void EditorTab::updateTitle()
{
    const bool shown = AppSettings::instance().inlineTitle() && !isUntitled() && m_editor->markdownMode();
    m_title->setVisible(shown);
    if (!shown)
        return;
    if (!m_title->hasFocus())
        m_title->setText(QFileInfo(filePath()).completeBaseName());
    QFont font = m_editor->font();
    font.setPointSizeF(font.pointSizeF() * 1.8); // about a level-1 heading
    font.setBold(true);
    m_title->setFont(font);
    alignTitle();
}

void EditorTab::alignTitle()
{
    // Over the text column (the editor centers it with viewport margins).
    // QLineEdit pads its text by 2 px of its own.
    const int left = m_editor->viewport()->geometry().left() + int(m_editor->document()->documentMargin()) - 2;
    m_title->setTextMargins(std::max(0, left), 12, 0, 4);
}

bool EditorTab::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_title && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Escape) { // back to the name it has, into the text
            m_title->setText(QFileInfo(filePath()).completeBaseName());
            m_editor->setFocus();
            return true;
        }
        if (key == Qt::Key_Down) {
            m_editor->moveCursor(QTextCursor::Start);
            m_editor->setFocus();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void EditorTab::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (m_title->isVisible())
        QMetaObject::invokeMethod(this, &EditorTab::alignTitle, Qt::QueuedConnection); // after the editor's margins
}

bool EditorTab::isModified() const
{
    return m_editor->document()->isModified();
}

bool EditorTab::isPristine() const
{
    return !m_pinned && isUntitled() && !isModified() && m_editor->document()->isEmpty();
}

QString EditorTab::waitLabel() const
{
    return tr("Waiting for %1…").arg(displayName());
}

// PDFs: the bytes are read off the GUI thread like text, then shown by a PdfViewer in the editor's place.
bool EditorTab::loadPdf(const QString &path, QString &error, bool reloading)
{
    const auto file = runAndWait([path] { return Document::readBytes(path); },
                                 tr("Waiting for %1…").arg(QFileInfo(path).fileName()), this);
    if (!file) {
        error = tr("Stopped waiting for the drive.");
        return false;
    }
    if (!file->ok) {
        error = file->error;
        return false;
    }
    if (!showPdf(file->bytes, error))
        return false;
    if (!reloading)
        m_document.reset();
    m_document.setFilePath(file->path);
    m_document.setStamp(file->stamp);
    m_changeBar->hide();
    emit stateChanged();
    if (reloading)
        shareFileState();
    return true;
}

bool EditorTab::showPdf(const QByteArray &data, QString &error)
{
    if (!m_pdf) {
        m_pdf = new PdfViewer(this);
        connect(m_pdf, &PdfViewer::statusMessage, this, &EditorTab::statusMessage);
        static_cast<QVBoxLayout *>(layout())->insertWidget(layout()->indexOf(m_editor), m_pdf, 1);
    }
    if (!m_pdf->open(data, error))
        return false;
    // Nothing can be typed into the hidden editor, so the tab is never modified and never saves text over the PDF.
    m_editor->setMarkdownMode(false);
    m_editor->setMarkdown(QString());
    m_editor->setReadOnly(true);
    m_editor->document()->setModified(false);
    m_editor->hide();
    m_title->hide();
    m_findBar->hide();
    m_pdf->show();
    setFocusProxy(m_pdf);
    return true;
}

bool EditorTab::isCanvasFile(const QString &path)
{
    return QFileInfo(path).suffix().compare(QStringLiteral("canvas"), Qt::CaseInsensitive) == 0;
}

void EditorTab::showCanvas()
{
    if (!m_canvas) {
        m_canvas = new CanvasView(this);
        m_canvas->setRootFolder(QFileInfo(filePath()).absolutePath());
        static_cast<QVBoxLayout *>(layout())->insertWidget(layout()->indexOf(m_editor), m_canvas, 1);
        connect(m_canvas, &CanvasView::statusMessage, this, &EditorTab::statusMessage);
        connect(m_canvas, &CanvasView::convertToFileRequested, this, &EditorTab::canvasCardToFile);
        connect(m_canvas, &CanvasView::openFileRequested, this, [this](const QString &path, const QString &subpath) {
            emit openFileRequested(path, subpath.startsWith(u'#') ? subpath.mid(1) : subpath);
        });
        connect(m_canvas, &CanvasView::changed, this, [this](const QString &json) {
            m_canvasWriting = true;
            m_editor->applyText(json); // one undo step; the tab is modified like any edit
            m_canvasWriting = false;
        });
        connect(m_editor->document(), &QTextDocument::contentsChanged, this, &EditorTab::canvasTextChanged);
    }
    canvasTextChanged();
}

void EditorTab::canvasTextChanged()
{
    if (!m_canvas || m_canvasWriting)
        return;
    QString error;
    if (m_canvas->setSource(m_editor->document()->toPlainText(), &error)) {
        m_editor->hide();
        m_title->hide();
        m_canvas->show();
        setFocusProxy(m_canvas);
        return;
    }
    // Not a canvas (yet): the text, to be fixed by hand.
    m_canvas->hide();
    m_editor->show();
    setFocusProxy(m_editor);
    emit statusMessage(tr("%1 isn't a valid canvas: %2").arg(displayName(), error));
}

bool EditorTab::isBaseFile(const QString &path)
{
    return QFileInfo(path).suffix().compare(QStringLiteral("base"), Qt::CaseInsensitive) == 0;
}

void EditorTab::showBase()
{
    if (!m_base) {
        m_base = new BaseView(this);
        static_cast<QVBoxLayout *>(layout())->insertWidget(layout()->indexOf(m_editor), m_base, 1);
        connect(m_base, &BaseView::statusMessage, this, &EditorTab::statusMessage);
        connect(m_base, &BaseView::openFileRequested, this, [this](const QString &path) { emit openFileRequested(path, {}); });
        connect(m_base, &BaseView::propertyEdited, this, &EditorTab::propertyEditRequested);
        connect(m_base, &BaseView::changed, this, [this](const QString &yaml) {
            m_canvasWriting = true;
            m_editor->applyText(yaml);
            m_canvasWriting = false;
        });
        connect(m_editor->document(), &QTextDocument::contentsChanged, this, &EditorTab::baseTextChanged);
    }
    baseTextChanged();
    emit baseShown();
}

void EditorTab::baseTextChanged()
{
    if (!m_base || m_canvasWriting)
        return;
    QString error;
    if (m_base->setSource(m_editor->document()->toPlainText(), &error)) {
        m_editor->hide();
        m_title->hide();
        m_base->show();
        setFocusProxy(m_base);
        return;
    }
    m_base->hide();
    m_editor->show();
    setFocusProxy(m_editor);
    emit statusMessage(tr("%1 isn't a valid base: %2").arg(displayName(), error));
}

bool EditorTab::load(const QString &path, QString &error, bool *binary)
{
    if (PdfPages::isAvailable() && PdfPages::isPdf(path))
        return loadPdf(path, error, false);

    const QString fallback = AppSettings::instance().fallbackEncoding();
    const auto file = runAndWait([path, fallback] { return Document::read(path, fallback); },
                                 tr("Waiting for %1…").arg(QFileInfo(path).fileName()), this);
    if (!file) {
        error = tr("Stopped waiting for the drive.");
        return false;
    }
    if (!file->ok) {
        error = file->error;
        if (binary)
            *binary = file->binary;
        return false;
    }

    m_document.adopt(*file);
    // Path and mode first, so relative image paths resolve during the first highlight, and a big
    // non-Markdown file is never parsed as Markdown.
    m_editor->setDocumentPath(m_document.filePath());
    m_editor->setMarkdownMode(MarkdownEditor::isMarkdownFile(m_document.filePath()));
    m_editor->setMarkdown(file->text);
    m_editor->document()->setModified(false);
    m_changeBar->hide();
    if (isCanvasFile(path))
        showCanvas();
    else if (isBaseFile(path))
        showBase();
    emit stateChanged();
    if (file->lossy)
        emit statusMessage(tr("%1 has bytes that aren't valid %2: saving will replace them")
                               .arg(displayName(), Encodings::label(file->encoding, false)));
    PluginManager::instance().notifyOpen(m_document.filePath());
    return true;
}

bool EditorTab::reload(QString &error, const QString &encoding)
{
    if (m_pdf)
        return loadPdf(filePath(), error, true);
    const QString path = filePath();
    const QString forced = encoding; // otherwise detected again: the file may have been rewritten as UTF-8
    const QString fallback = AppSettings::instance().fallbackEncoding();
    const auto file = runAndWait([path, fallback, forced] { return Document::read(path, fallback, forced); },
                                 waitLabel(), this);
    if (!file) {
        error = tr("Stopped waiting for the drive.");
        return false;
    }
    if (!file->ok) {
        error = file->error;
        return false;
    }

    m_document.adopt(*file);
    m_editor->replaceAll(file->text); // through the undo stack: the discarded text is one Ctrl+Z away
    m_editor->document()->setModified(false);
    m_changeBar->hide();
    emit stateChanged();
    shareFileState();
    return true;
}

EditorTab::SaveResult EditorTab::save(const QString &path, QString &error, bool overwrite, bool hooks)
{
    if (m_pdf) { // never changed here: saving is a copy (Save As) or nothing
        if (QFileInfo(path).absoluteFilePath() == filePath())
            return SaveResult::Saved;
        const QByteArray data = m_pdf->data();
        const auto file = runAndWait([path, data] { return Document::write(path, data); }, waitLabel(), this);
        if (!file || !file->ok) {
            error = file ? file->error : tr("Stopped waiting for the drive.");
            return SaveResult::Failed;
        }
        m_document.adopt(*file);
        emit stateChanged();
        return SaveResult::Saved;
    }
    // Save As targets a different file, and the file dialog already asked about replacing it.
    if (!overwrite && !isUntitled() && QFileInfo(path).absoluteFilePath() == filePath()) {
        const FileStamp known = m_document.stamp();
        const auto check = runAndWait([path, known] { return Document::check(path, known); }, waitLabel(), this);
        if (!check) {
            error = tr("Stopped waiting for the drive. Nothing was saved.");
            return SaveResult::Failed;
        }
        if (check->state == DiskState::Changed || check->state == DiskState::Missing) {
            m_conflictState = check->state;
            return SaveResult::Conflict;
        }
    }

    if (hooks && AppSettings::instance().formatOnSave())
        m_editor->formatDocument(true);
    // Plugins may adjust the text before it's written (e.g. update a "modified" date).
    if (hooks)
        m_editor->replaceAll(PluginManager::instance().notifyBeforeSave(path, m_editor->markdown()));

    bool encodable = true;
    const QByteArray data = m_document.encode(m_editor->markdown(), &encodable);
    if (!encodable) {
        error = tr("Some characters can't be written in %1.").arg(Encodings::label(m_document.encoding(), false));
        return SaveResult::Unencodable;
    }
    const auto file = runAndWait([path, data] { return Document::write(path, data); }, waitLabel(), this);
    if (!file) {
        // The write can't be cancelled, so the tab stays modified and the next save checks the disk again.
        error = tr("Stopped waiting for the drive. The file may still be written later: check it before relying on it.");
        return SaveResult::Failed;
    }
    if (!file->ok) {
        error = file->error;
        return SaveResult::Failed;
    }

    const bool renamed = m_document.filePath() != file->path;
    m_document.adopt(*file);
    m_editor->document()->setModified(false);
    m_editor->setDocumentPath(m_document.filePath());
    if (renamed) // Save As may have changed the type: notes.md -> script.py
        m_editor->setMarkdownMode(MarkdownEditor::isMarkdownFile(m_document.filePath()));
    m_changeBar->hide();
    emit stateChanged();
    shareFileState();
    if (hooks)
        PluginManager::instance().notifySave(m_document.filePath());
    return SaveResult::Saved;
}

void EditorTab::setFilePath(const QString &path)
{
    const bool typeChanged =
        MarkdownEditor::isMarkdownFile(path) != MarkdownEditor::isMarkdownFile(m_document.filePath());
    m_document.setFilePath(path);
    m_editor->setDocumentPath(path);
    if (typeChanged)
        m_editor->setMarkdownMode(MarkdownEditor::isMarkdownFile(path));
    emit stateChanged();
}

void EditorTab::setEncoding(const QString &encoding, bool bom)
{
    if (encoding == m_document.encoding() && bom == m_document.hasBom())
        return;
    m_document.setEncoding(encoding, bom);
    m_editor->document()->setModified(true);
    emit stateChanged();
    shareFileState();
}

void EditorTab::setCrlf(bool crlf)
{
    if (crlf == m_document.usesCrlf())
        return;
    m_document.setCrlf(crlf);
    m_editor->document()->setModified(true);
    emit stateChanged();
    shareFileState();
}

void EditorTab::openTwin(EditorTab *copy)
{
    if (copy == this)
        return;
    copy->unlinkTwin();
    if (m_pdf) { // nothing to mirror: another view of the same bytes
        QString error;
        if (copy->showPdf(m_pdf->data(), error)) {
            copy->m_document = m_document;
            copy->m_pdf->goToPage(m_pdf->currentPage());
        }
        if (!m_group)
            m_group = std::make_shared<QList<QPointer<EditorTab>>>(QList<QPointer<EditorTab>>{this});
        m_group->append(copy);
        copy->m_group = m_group;
        emit copy->stateChanged();
        return;
    }
    copy->m_document = m_document;
    copy->m_editor->setDocumentPath(filePath());
    copy->m_editor->setMarkdownMode(m_editor->markdownMode());
    copy->m_editor->setMarkdown(m_editor->markdown());
    copy->m_editor->document()->setModified(isModified());
    if (m_canvas)
        copy->showCanvas();
    if (m_base)
        copy->showBase();
    if (!m_group)
        m_group = std::make_shared<QList<QPointer<EditorTab>>>(QList<QPointer<EditorTab>>{this});
    m_group->append(copy);
    copy->m_group = m_group;
    emit copy->stateChanged();
}

QList<EditorTab *> EditorTab::twins() const
{
    QList<EditorTab *> result;
    if (m_group) {
        for (const QPointer<EditorTab> &tab : std::as_const(*m_group)) {
            if (tab && tab != this)
                result << tab;
        }
    }
    return result;
}

EditorTab *EditorTab::twin() const
{
    const QList<EditorTab *> others = twins();
    return others.isEmpty() ? nullptr : others.front();
}

void EditorTab::unlinkTwin()
{
    if (!m_group)
        return;
    const std::shared_ptr<QList<QPointer<EditorTab>>> group = std::exchange(m_group, nullptr);
    group->removeIf([this](const QPointer<EditorTab> &tab) { return !tab || tab == this; });
    if (group->size() == 1)
        group->front()->m_group.reset(); // alone again
}

// Applies an edit of this tab's text to the twin's. Highlighters change formats only, which emits the same
// signal with unchanged text: those are skipped by comparing.
void EditorTab::mirror(int position, int removed, int added)
{
    if (m_mirroring) // this edit came from another view
        return;
    for (EditorTab *other : twins()) {
        if (!other->m_mirroring)
            mirrorTo(other, position, removed, added);
    }
}

void EditorTab::mirrorTo(EditorTab *other, int position, int removed, int added)
{
    QTextDocument *from = m_editor->document();
    QTextDocument *to = other->m_editor->document();
    // At the end of the document Qt counts the final paragraph separator too: clamp to the real text.
    const int fromEnd = from->characterCount() - 1;
    const int toEnd = to->characterCount() - 1;
    QTextCursor source(from);
    source.setPosition(std::min(position, fromEnd));
    source.setPosition(std::min(position + added, fromEnd), QTextCursor::KeepAnchor);
    QString text = source.selectedText();
    text.replace(QChar::ParagraphSeparator, u'\n');

    QTextCursor target(to);
    target.setPosition(std::min(position, toEnd));
    target.setPosition(std::min(position + removed, toEnd), QTextCursor::KeepAnchor);
    QString current = target.selectedText();
    current.replace(QChar::ParagraphSeparator, u'\n');
    if (current == text)
        return;
    other->m_mirroring = true;
    target.insertText(text);
    other->m_mirroring = false;
    // Edits can be anywhere: if both documents ever differ in length, start the copy over from this text.
    if (to->characterCount() != from->characterCount()) {
        other->m_mirroring = true;
        other->m_editor->replaceAll(m_editor->markdown());
        other->m_mirroring = false;
    }
}

void EditorTab::shareFileState()
{
    for (EditorTab *other : twins()) {
        if (m_pdf && other->m_pdf) { // reloaded: the new version in every view
            QString error;
            other->m_pdf->open(m_pdf->data(), error);
        }
        other->m_document = m_document;
        other->m_editor->setDocumentPath(filePath());
        other->m_editor->document()->setModified(isModified());
        other->m_changeBar->hide();
        emit other->stateChanged();
    }
}

void EditorTab::checkDisk()
{
    if (isUntitled() || m_diskCheck.isRunning())
        return; // one at a time: on a hung drive this would pile up a thread per check
    const QString path = filePath();
    const FileStamp known = m_document.stamp();
    m_checkedPath = path;
    m_checkedHash = known.hash;
    m_diskCheck.setFuture(runInBackground([path, known] { return Document::check(path, known); }));
}

void EditorTab::handleDiskCheck()
{
    const DiskCheck check = m_diskCheck.result();
    // Saved or reloaded meanwhile: the result is about an older version.
    if (m_checkedPath != filePath() || m_checkedHash != m_document.stamp().hash) {
        emit diskCheckFinished();
        return;
    }

    switch (check.state) {
    case DiskState::Unchanged:
        m_document.setStamp(check.stamp); // same content with a new date: don't read it again next time
        m_changeBar->hide();
        break;
    case DiskState::Changed:
        if (isModified()) {
            m_pendingStamp = check.stamp;
            m_changeBar->showChanged(displayName());
        } else if (QString error; reload(error)) {
            emit statusMessage(tr("Reloaded %1: it changed on disk").arg(displayName()));
        } else {
            emit statusMessage(tr("Cannot reload %1: %2").arg(displayName(), error));
        }
        break;
    case DiskState::Missing:
        m_pendingStamp = FileStamp();
        m_changeBar->showMissing(displayName());
        break;
    case DiskState::Unknown:
        break; // a temporary problem: the next check or a save will tell
    }
    emit diskCheckFinished();
}

void EditorTab::keepMyVersion()
{
    m_document.setStamp(m_pendingStamp); // the user has seen this version, so saving replaces it unasked
    m_changeBar->hide();
}
