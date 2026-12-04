#pragma once

#include "app/Export.h"
#include "app/NavigationHistory.h"
#include "app/PaletteDialog.h"
#include "editor/CompletionPopup.h"
#include "editor/QueryBlock.h"

#include <QDate>
#include <QFutureWatcher>
#include <QMainWindow>
#include <QPointer>

#include <functional>
#include <optional>

class EditorTab;
class PopoutWindow;
class PresentationWindow;
namespace bases { struct Context; }
class FileSidebar;
class FolderPanel;
class MarkdownEditor;
class QMenu;
class QSplitter;
class QTabWidget;
class QToolButton;
class CloudDrive;
class SettingsDialog;
class SymbolPicker;
class UpdateController;
class NoteIndex;
class OutlinePanel;
class FootnotesPanel;
class QLabel;
class SearchPanel;
class SideBar;
class TagPanel;
class BacklinksPanel;
class OutgoingLinksPanel;
class PropertiesPanel;
class FilePropertiesPanel;
class GraphView;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    // Opens `files` if given, otherwise restores the tabs of the previous session.
    void restoreSession(const QStringList &files);
    QString vault() const;
    // A mdeditor:// link (open, new, search); false if it isn't one the app understands.
    bool openUri(const QString &uri);
    // Workspaces: named layouts (tabs of both panes, pins, the current tab, open folder, panels).
    static constexpr auto workspacesKey = "workspaces"; // QSettings: name -> layout map
    static QStringList workspaces();
    void saveWorkspace(const QString &name);
    bool loadWorkspace(const QString &name); // false: no such workspace, or Cancel on unsaved changes
    void deleteWorkspace(const QString &name);
    bool openFile(const QString &path);
    void openFolder(const QString &path);
    // A few seconds after startup, if enabled in Settings (Help → Check for Updates works any time).
    void checkForUpdatesOnStart();
    // Obsidian's note composer, on the current note. `name` empty: asks for one.
    bool extractToNote(bool heading, const QString &name = {});
    bool mergeInto(const QString &target, bool ask = true); // target empty: asks which
    // An explicit close: a pinned tab closes too (Ctrl+W and middle click leave pinned tabs alone).
    bool closeTab(EditorTab *tab);
    void setPinned(EditorTab *tab, bool pinned);
    QString headingAtCursor() const; // the heading of the section the cursor is in, empty if none
    void bookmarkHeading(const QString &heading); // of the current note
    // Closes the unpinned tabs of `pane` for which `which(tab)` is true, asking about unsaved changes; stops on Cancel.
    void closeTabs(QTabWidget *pane, const std::function<bool(EditorTab *)> &which);
    void moveToPane(EditorTab *tab, QTabWidget *target);
    // Pop-out windows: a pane of its own in a new window.
    void moveToNewWindow(EditorTab *tab);
    void openInNewWindow(EditorTab *tab); // another view of the same file
    QList<PopoutWindow *> popouts() const;
    // Obsidian's Slides: the note full screen, a slide at a time, from the slide the cursor is in.
    PresentationWindow *startPresentation(EditorTab *tab);
    // The heading on line `block` of `tab`'s note gets `text`; links to it ([[Note#Heading]], [x](Note.md#heading),
    // [[#Heading]]) follow, in other notes as Settings → Notes says. False if it isn't a heading.
    bool renameHeading(EditorTab *tab, int block, const QString &text);
    // #from (and #from/child) becomes #to in every note of the open folder; the number of notes changed.
    int renameTag(const QString &from, const QString &to);
    void openRandomNote();  // Go → Open Random Note: any other note of the open folder
    QString newUniqueNote(); // File → New Unique Note: named by the time (yyyyMMddHHmm); its path

protected:
    void changeEvent(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void createMenus();
    void applyStyle();
    EditorTab *currentTab() const;
    QList<EditorTab *> allTabs() const;      // in every pane
    QTabWidget *paneOf(const EditorTab *tab) const;
    QTabWidget *createPane();
    void setCurrentPane(QTabWidget *pane);
    // Shows `tab` in a second pane (created right of or below the first), as a twin of the same file.
    void splitTab(EditorTab *tab, Qt::Orientation orientation);
    void moveToOtherPane(EditorTab *tab); // the next pane
    void removePaneIfEmpty(QTabWidget *pane);
    MarkdownEditor *currentEditor() const;
    MarkdownEditor *markdownEditor() const; // the current editor if it shows Markdown, else null
    EditorTab *findTab(const QString &path) const; // the current pane's first
    void activate(EditorTab *tab);
    EditorTab *addTab(QTabWidget *pane = nullptr);
    void discardTab(EditorTab *tab); // no questions: its file is gone
    void showTabMenu(QTabWidget *pane, const QPoint &pos);
    void renameTab(EditorTab *tab);
    void renameFile(const QString &path); // in the folder panel when it's listed there, else with a dialog
    // A link followed in `from`'s editor: opens (or creates) `path`, in the other pane if `toTheRight`, and
    // scrolls to `anchor`. An empty path is `from` itself.
    void followLink(EditorTab *from, const QString &path, const QString &anchor, bool toTheRight, bool newName = false);
    void openToTheRight(EditorTab *from, const QString &path);
    static void scrollToLine(MarkdownEditor *editor, int line); // the line at the top, cursor on it
    // The app changes notes the user isn't editing (a linked mention, links after a rename). An open note is
    // changed in its tab, and saved if it had no unsaved changes; a closed one on disk, as it is encoded.
    // Returns the paths that couldn't be changed, with why.
    QStringList changeNotes(const QList<std::pair<QString, std::function<std::optional<QString>(const QString &)>>> &changes);
    void revealInFolderPanel(const QString &path);
    // File management, from the folder panel and the tab menu. Open tabs follow their files.
    void renamePath(const QString &path, const QString &newName);
    // `folder` empty: asks for one.
    void movePath(const QString &path, const QString &folder);
    // Renames or moves `path` to `target`, with tabs, the root folder, recent files and bookmarks following it.
    // `collect`: the moved files are added there and links are left to the caller (several moves, one question).
    bool relocate(const QString &path, const QString &target, const QString &title,
                  QHash<QString, QString> *collect = nullptr);
    void moveMany(const QStringList &paths, const QString &folder); // folder empty: ask
    void deleteMany(const QStringList &paths);
    // After a rename or move (old path -> new path for every file that moved): the links to them, and the
    // relative links of moved notes, are updated (asking first, per Settings → Notes).
    // `ownLinks`: the moved notes' own relative links follow too (off for a merge: the note is gone).
    void updateLinksAfterMove(const QHash<QString, QString> &moved, bool ownLinks = true);
    void deletePath(const QString &path);
    void newNote(const QString &folder);
    void newCanvas(const QString &folder); // File → New Canvas, the folder panel
    void newBase(const QString &folder);   // File → New Base, the folder panel
    void refreshBases(); // the open folder's files for every base shown, worked out in the background
    void runQueryBlock(const QString &query); // a ```query block's search, in the background
    void newFolder(const QString &folder);
    void duplicateFile(const QString &path);
    void newFile();
    void openFileDialog();
    void openFolderDialog();
    void openVaultDialog();
    // The vault (Settings `vault/path`; empty: none). The index follows it, or the Files folder without one.
    void setVault(const QString &path);
    void updateIndexRoot();
    void connectFolderTree(FolderPanel *panel);
    void openFiles(const QStringList &paths);
    bool save(EditorTab *tab);
    bool saveAs(EditorTab *tab);
    bool saveTo(EditorTab *tab, const QString &path, bool overwrite = false);
    bool resolveConflict(EditorTab *tab, const QString &path);
    bool maybeSave(EditorTab *tab);
    void updateTabTitle(EditorTab *tab);
    void installTabButton(QTabWidget *pane, int index, EditorTab *tab); // close button (a pin when pinned)
    void updateWindowTitle();
    void populateRecentMenu();
    void showTablePicker(const QPoint &globalPos, bool alignRight);
    void openPendingDriveItems();
    struct Layout {
        QList<QStringList> panes, pinned; // the files of each pane, in m_panes order
        QVariantMap tree;                 // how the panes are split: see paneTree
        QVariantList windows;             // pop-outs: {"pane": index, "geometry": bytes}
        int currentPane = 0;
        QByteArray splitter;
        QString current, folder, sidePage;
        bool folderPanel = true, sideBar = false;
        QVariantMap toMap() const;
        static Layout fromMap(const QVariantMap &map);
    };
    Layout captureLayout() const;
    void openTabs(const Layout &layout); // the panes and their files, pins, the current tab
    EditorTab *openInPane(const QString &path, QTabWidget *pane);
    QSplitter *createSplitter(Qt::Orientation orientation);
    QVariantMap paneTree(QSplitter *splitter) const;
    void arrangePanes(const QVariantMap &tree, QSplitter *splitter, const QList<QTabWidget *> &panes);
    void insertPane(QTabWidget *pane, QTabWidget *next, Qt::Orientation orientation);
    QTabWidget *createPopout(const QByteArray &geometry = {});
    PopoutWindow *popoutOf(QTabWidget *pane) const; // null for a pane in this window
    bool closePopout(PopoutWindow *window);         // closes its tabs, asking about unsaved changes
    void populateWorkspacesMenu();
    QMenu *m_workspacesMenu = nullptr;
    QString m_workspace; // the last one saved or opened
    QIcon tableIcon() const;
    QIcon symbolIcon() const;
    void toggleSymbolPicker();
    QString dialogDirectory() const;
    void about();
    void showSettings(const QString &page = {});
    void populatePluginsMenu();
    void updateMarkdownActions();
    void updateEncodingButton();
    void populateEncodingMenu(QMenu *menu);
    // Obsidian's navigation: quick switcher (Ctrl+O), command palette (Ctrl+P), the right sidebar.
    void showQuickSwitcher();
    void showCommandPalette();
    // Every enabled menu command, for the palette and the slash commands.
    QList<PaletteDialog::Item> commandItems();
public:
    QList<CompletionItem> slashCommands(const QString &query); // "/query" in the editor
    void addBlockId(const QString &path, int line, const QString &text, const QString &id); // " ^id" at the end
private:
    void toggleSidePage(QWidget *page); // shows the sidebar on `page`, or hides it if it's showing it already
    // Shows File Properties with a new row (empty key) or that property's value focused (added if missing).
    void editFileProperty(const QString &key);
    // Opens `path` and selects [column, column + length) on `line` (0-based).
    void openAt(const QString &path, int line, int column, int length);
    // A new note `name`.md in the folder (or next to the current file), opened in a tab.
    void createNamedNote(const QString &name);
    QString newNoteFolder() const; // Settings → Notes: the open folder, the current note's, or a given one
    void updateWordCount();
    void updateBacklinkCount();
    void exportNote(bool pdf); // File → Export to PDF / HTML
    Export::Options exportOptions(EditorTab *tab) const; // the note's name, folder, font, and its embeds' text
    void setReading(EditorTab *tab, bool reading);
    void recordSnapshot(EditorTab *tab, bool force); // version history, in the background
    void showVersionHistory(EditorTab *tab);
    void openDailyNote(const QDate &date = QDate::currentDate());
    void showGraph();
    void insertTemplate(MarkdownEditor *editor);
    QString notesRoot() const; // the open folder, or where dialogs start without one
    // Back / Forward. noteShown records the current tab's place (a new entry when `jump` or another file);
    // call rememberPosition first when the cursor is about to jump inside the same file.
    void noteShown(bool jump = false);
    void rememberPosition();
    void goBack();
    void goForward();
    void showPlace(bool forward);
    void updateHistoryActions();
    void reopenClosedTab();
    void goToTab(int index); // -1: the last one
    // Places a file at `position` (clamped) in the current tab's editor and scrolls to it.
    void placeCursor(int position);

    QTabWidget *m_tabs; // the current pane
    QList<QTabWidget *> m_panes; // one, or two when split
    QSplitter *m_paneSplitter;
    FileSidebar *m_fileSidebar;
    FolderPanel *m_folderPanel; // the sidebar's Files tree
    FolderPanel *m_vaultPanel;  // its Vault tree
    QSplitter *m_splitter;
    QMenu *m_recentMenu = nullptr;
    QMenu *m_pluginsMenu = nullptr;
    QList<QAction *> m_markdownActions; // enabled while the current tab shows Markdown
    QToolButton *m_tableButton = nullptr;
    QToolButton *m_symbolButton = nullptr;
    QToolButton *m_encodingButton = nullptr; // status bar: encoding and line endings of the current tab
    QToolButton *m_modeButton = nullptr;
    SymbolPicker *m_symbolPicker = nullptr;
    SettingsDialog *m_settingsDialog = nullptr;
    CloudDrive *m_cloudDrive;
    UpdateController *m_updates;
    NoteIndex *m_index;
    QFutureWatcher<std::shared_ptr<const bases::Context>> *m_baseBuild = nullptr;
    QTimer *m_baseRefresh = nullptr;
    bool m_basesAgain = false;
    bool m_basesWanted = false; // a note shows a ```base block: keep the files built
    std::shared_ptr<const bases::Context> m_baseContext;
    QHash<QString, QList<QueryBlock::Result>> m_queryResults;
    QSet<QString> m_runningQueries, m_staleQueries;
    SideBar *m_sideBar = nullptr;
    OutlinePanel *m_outline = nullptr;
    FootnotesPanel *m_footnotes = nullptr;
    class CalendarPanel *m_calendar = nullptr;
    SearchPanel *m_search = nullptr;
    TagPanel *m_tagPanel = nullptr;
    BacklinksPanel *m_backlinks = nullptr;
    OutgoingLinksPanel *m_outgoing = nullptr;
    PropertiesPanel *m_properties = nullptr;
    FilePropertiesPanel *m_fileProperties = nullptr;
    QToolButton *m_backlinkCount = nullptr; // status bar: "3 backlinks", opens the panel
    QLabel *m_wordCount = nullptr;
    QWidget *m_graphWindow = nullptr;
    GraphView *m_graph = nullptr;
    NavigationHistory m_history;
    QPointer<EditorTab> m_historyTab; // the tab whose place is the history's current entry
    int m_quietHistory = 0;           // > 0: opening files doesn't record places (session restore, Back)
    QAction *m_backAction = nullptr;
    QAction *m_forwardAction = nullptr;
    QAction *m_reopenAction = nullptr;
    struct ClosedTab {
        QString path;
        int position = 0;
        int pane = 0;
        bool pinned = false;
    };
    QList<ClosedTab> m_closedTabs; // most recent last
    static constexpr int maxClosedTabs = 20;
    // Session items on Google Drive, waiting for the mount.
    QString m_pendingFolder;
    QStringList m_pendingFiles;
    QString m_pendingCurrent;
};
