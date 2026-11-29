#pragma once

#include "document/Document.h"

#include <QFutureWatcher>
#include <QPointer>
#include <QWidget>

#include <memory>

class ExternalChangeBar;
class FindBar;
class QLineEdit;
class QTextBrowser;
class QTextDocument;
class MarkdownEditor;
class PdfViewer;
class CanvasView;
class BaseView;
struct LoadedFile;

// One open file: the editor widget plus the file it's bound to.
class EditorTab : public QWidget {
    Q_OBJECT

public:
    explicit EditorTab(QWidget *parent = nullptr);
    ~EditorTab() override { unlinkTwin(); }

    MarkdownEditor *editor() const { return m_editor; }
    // A PDF shown instead of the editor (when the build has Qt Pdf); the editor stays empty and read-only.
    PdfViewer *pdfViewer() const { return m_pdf; }
    // A .canvas file shown as a board. Its JSON stays in the (hidden) editor: saving, undo, reloads and other
    // views work as for text, and the board shows whatever the text says.
    CanvasView *canvasView() const { return m_canvas; }
    static bool isCanvasFile(const QString &path);
    // A .base file shown as its views, the same way: its YAML stays in the hidden editor.
    BaseView *baseView() const { return m_base; }
    static bool isBaseFile(const QString &path);
    FindBar *findBar() const { return m_findBar; }
    QString filePath() const { return m_document.filePath(); }
    QString displayName() const { return m_document.displayName(); }
    bool isUntitled() const { return m_document.isUntitled(); }
    bool isModified() const;
    // Untitled, unmodified and empty: opening a file may reuse this tab.
    bool isPristine() const;
    // Obsidian's pinned tabs: kept when tabs are closed in bulk (Close Others/All), Ctrl+W and middle click,
    // and never reused for another file.
    bool isPinned() const { return m_pinned; }
    void setPinned(bool pinned) { m_pinned = pinned; }

    enum class SaveResult {
        Saved,
        Failed,
        Conflict,   // nothing written: the file changed on disk, see conflictState()
        Unencodable // nothing written: some characters don't exist in the file's encoding
    };

    // Both keep the window alive while the disk works, and may show a "waiting" dialog.
    // `binary` is set when the file isn't text (and so wasn't loaded).
    bool load(const QString &path, QString &error, bool *binary = nullptr);
    // `overwrite` skips the check for changes made elsewhere.
    // `hooks`: format on save and the plugins' beforeSave; off for changes the app makes to other notes.
    SaveResult save(const QString &path, QString &error, bool overwrite = false, bool hooks = true);
    // With `encoding`, the file is read in that encoding whatever its bytes look like.
    bool reload(QString &error, const QString &encoding = {});

    QString encoding() const { return m_document.encoding(); }
    bool hasBom() const { return m_document.hasBom(); }
    bool usesCrlf() const { return m_document.usesCrlf(); }
    // Take effect on the next save, so they mark the document modified.
    void setEncoding(const QString &encoding, bool bom);
    void setCrlf(bool crlf);
    DiskState conflictState() const { return m_conflictState; }

    // The file was renamed or moved on disk by the app: keeps the contents and the modified state.
    void setFilePath(const QString &path);

    // Obsidian's reading view: the note rendered, read-only, links clickable. `document` replaces the shown one
    // (the tab owns it); null goes back to editing.
    void showReader(QTextDocument *document);
    bool isReading() const;
    QTextBrowser *reader() const { return m_reader; }

    // The same file shown in other panes: `copy` starts as a copy of this tab and joins its group; from then on
    // every edit in any of them is mirrored to the others, and a save or reload in one counts for all.
    void openTwin(EditorTab *copy);
    QList<EditorTab *> twins() const; // the other views of this file
    EditorTab *twin() const;          // one of them, or null
    void unlinkTwin();                // leaves the group

    // Compares the file with what this tab last read or wrote, without blocking. An unmodified tab
    // reloads by itself; one with unsaved changes asks through a bar above the editor.
    void checkDisk();

signals:
    void stateChanged(); // file path or modified flag changed
    void renameRequested(const QString &newName); // the inline title was edited: "Name.md"
    void readerLinkClicked(const QString &target); // a link in the reading view, as written
    void statusMessage(const QString &message);
    void openFileRequested(const QString &path, const QString &anchor); // a card on the canvas, a row of a base
    void baseShown(); // a base view appeared: it needs the folder's files
    void canvasCardToFile(const QString &id, const QString &name, const QString &text); // Convert to File…
    void propertyEditRequested(const QString &path, const QString &key, const QString &value, bool list);
    void diskCheckFinished();

protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // Obsidian's inline title: the note's name above its text, editable to rename it.
    void updateTitle();
    void alignTitle();
    void mirror(int position, int removed, int added);
    void mirrorTo(EditorTab *other, int position, int removed, int added);
    void shareFileState(); // after a save or reload: the twin has the same file version now
    bool showPdf(const QByteArray &data, QString &error);
    bool loadPdf(const QString &path, QString &error, bool reloading);
    void showCanvas();
    void canvasTextChanged();
    void showBase();
    void baseTextChanged();

    MarkdownEditor *m_editor;
    std::shared_ptr<QList<QPointer<EditorTab>>> m_group; // the views of this file, this one included
    bool m_mirroring = false;
    bool m_pinned = false;
    void handleDiskCheck();
    void keepMyVersion();
    QString waitLabel() const;

    FindBar *m_findBar;
    ExternalChangeBar *m_changeBar;
    QLineEdit *m_title;
    QTextBrowser *m_reader = nullptr;
    PdfViewer *m_pdf = nullptr;
    CanvasView *m_canvas = nullptr;
    BaseView *m_base = nullptr;
    bool m_canvasWriting = false; // the board's own edit going into the text
    Document m_document;
    QFutureWatcher<DiskCheck> m_diskCheck;
    QString m_checkedPath;
    QByteArray m_checkedHash;
    FileStamp m_pendingStamp; // the version on disk that the bar is about
    DiskState m_conflictState = DiskState::Unknown;
};
