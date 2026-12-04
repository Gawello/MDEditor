#include "app/MainWindow.h"

#include "app/AppSettings.h"
#include "app/AppUri.h"
#include "app/Background.h"
#include "app/Bookmarks.h"
#include "app/EditorTab.h"
#include "app/Export.h"
#include "app/Hotkeys.h"
#include "app/VersionHistoryDialog.h"
#include "app/FileActions.h"
#include "app/FindBar.h"
#include "app/RecentFiles.h"
#include "app/CloudDrive.h"
#include "app/SettingsDialog.h"
#include "app/SymbolPicker.h"
#include "app/TabCloseButton.h"
#include "app/TablePicker.h"
#include "app/PaletteDialog.h"
#include "app/PopoutWindow.h"
#include "app/PresentationWindow.h"
#include "bases/BaseData.h"
#include "bases/BaseView.h"
#include "editor/BaseBlock.h"
#include "editor/QueryBlock.h"
#include "canvas/CanvasView.h"
#include "app/UpdateController.h"
#include "document/Encodings.h"
#include "editor/EditorTheme.h"
#include "editor/MarkdownEditor.h"
#include "notes/Completions.h"
#include "editor/LivePreviewHighlighter.h"
#include "markdown/LineStyle.h"
#include "markdown/NoteScan.h"
#include "markdown/LinkRewrite.h"
#include "notes/NoteEdits.h"
#include "notes/Snapshots.h"
#include "notes/NoteIndex.h"
#include "pdf/PdfPages.h"
#include "pdf/PdfViewer.h"
#include "notes/Templates.h"
#include "panels/BookmarksPanel.h"
#include "panels/CalendarPanel.h"
#include "panels/FileSidebar.h"
#include "panels/FolderPanel.h"
#include "panels/FootnotesPanel.h"
#include "panels/GraphView.h"
#include "panels/LinksPanel.h"
#include "panels/PropertiesPanel.h"
#include "panels/FilePropertiesPanel.h"
#include "panels/OutlinePanel.h"
#include "panels/SearchPanel.h"
#include "panels/SideBar.h"
#include "panels/TagPanel.h"
#include "plugins/PluginManager.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QVBoxLayout>
#include <QCheckBox>
#include <QColorDialog>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPointer>
#include <QScopeGuard>
#include <QPushButton>
#include <QScrollBar>
#include <QRandomGenerator>
#include <QScreen>
#include <QSettings>
#include <QLineEdit>
#include <QSpinBox>
#include <QSlider>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QUrl>

#include <utility>

namespace {

// The mouse's back / forward side buttons anywhere in the window. The press goes to the widget under the mouse
// (an editor takes every button), so it's caught for the whole application before it gets there.
class SideButtonFilter : public QObject {
public:
    SideButtonFilter(QWidget *window, std::function<void(bool forward)> go)
        : QObject(window)
        , m_window(window)
        , m_go(std::move(go))
    {
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() != QEvent::MouseButtonPress)
            return false;
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() != Qt::BackButton && mouse->button() != Qt::ForwardButton)
            return false;
        const auto *widget = qobject_cast<QWidget *>(watched);
        if (!widget || widget->window() != m_window)
            return false;
        m_go(mouse->button() == Qt::ForwardButton);
        return true;
    }

private:
    QWidget *m_window;
    std::function<void(bool)> m_go;
};

// Any text file opens; saving a new document suggests Markdown.
const QString openFilter = QStringLiteral("All files (*);;Markdown (*.md *.markdown);;Text (*.txt)");
const QString saveFilter = QStringLiteral("Markdown (*.md *.markdown);;Text (*.txt);;All files (*)");

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , m_tabs(nullptr)
    , m_paneSplitter(new QSplitter(Qt::Horizontal, this))
    , m_fileSidebar(new FileSidebar(this))
    , m_folderPanel(m_fileSidebar->files())
    , m_vaultPanel(m_fileSidebar->vault())
    , m_splitter(new QSplitter(Qt::Horizontal, this))
{
    m_paneSplitter->setChildrenCollapsible(false);
    m_tabs = createPane();

    m_tableButton = new QToolButton(m_tabs);
    m_tableButton->setAutoRaise(true);
    m_tableButton->setToolTip(tr("Insert table"));
    m_tableButton->setFocusPolicy(Qt::NoFocus);
    connect(m_tableButton, &QToolButton::clicked, this, [this] {
        showTablePicker(m_tableButton->mapToGlobal(QPoint(m_tableButton->width(), m_tableButton->height())), true);
    });
    m_symbolButton = new QToolButton(m_tabs);
    m_symbolButton->setAutoRaise(true);
    m_symbolButton->setToolTip(tr("Insert symbol or emoji"));
    m_symbolButton->setFocusPolicy(Qt::NoFocus);
    connect(m_symbolButton, &QToolButton::clicked, this, &MainWindow::toggleSymbolPicker);

    auto *corner = new QWidget(m_tabs); // the corner takes one widget
    auto *cornerLayout = new QHBoxLayout(corner);
    cornerLayout->setContentsMargins(0, 0, 0, 0);
    cornerLayout->setSpacing(0);
    cornerLayout->addWidget(m_symbolButton);
    cornerLayout->addWidget(m_tableButton);
    // Obsidian's tab list: every tab of the current pane, and what to do with all of them.
    auto *tabList = new QToolButton(corner);
    tabList->setObjectName(QStringLiteral("tabList"));
    tabList->setText(QStringLiteral("⌄"));
    tabList->setToolTip(tr("Tab list"));
    tabList->setAutoRaise(true);
    tabList->setPopupMode(QToolButton::InstantPopup);
    tabList->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; width: 0; }"));
    auto *tabMenu = new QMenu(tabList);
    connect(tabMenu, &QMenu::aboutToShow, this, [this, tabMenu] {
        tabMenu->clear();
        QTabWidget *pane = m_tabs;
        for (int i = 0; i < pane->count(); ++i) {
            auto *tab = qobject_cast<EditorTab *>(pane->widget(i));
            if (!tab)
                continue;
            QString title = pane->tabText(i);
            QAction *entry = tabMenu->addAction(title.replace(u'&', QStringLiteral("&&")), this,
                                                [this, guard = QPointer<EditorTab>(tab)] {
                                                    if (guard)
                                                        activate(guard);
                                                });
            entry->setCheckable(true);
            entry->setChecked(i == pane->currentIndex());
        }
        tabMenu->addSeparator();
        tabMenu->addAction(tr("Bookmark All"), this, [this, pane = QPointer<QTabWidget>(pane)] {
            if (!pane)
                return;
            for (int i = 0; i < pane->count(); ++i) {
                if (auto *tab = qobject_cast<EditorTab *>(pane->widget(i)); tab && !tab->isUntitled() && !Bookmarks::contains(tab->filePath()))
                    Bookmarks::add(tab->filePath());
            }
        });
        tabMenu->addAction(tr("Close All"), this, [this, pane = QPointer<QTabWidget>(pane)] {
            QMetaObject::invokeMethod(this, [this, pane] {
                if (pane)
                    closeTabs(pane, [](EditorTab *) { return true; });
            }, Qt::QueuedConnection);
        });
    });
    tabList->setMenu(tabMenu);
    cornerLayout->addWidget(tabList);
    m_tabs->setCornerWidget(corner, Qt::TopRightCorner);
    applyStyle();

    m_index = new NoteIndex(this);
    m_sideBar = new SideBar(this);
    m_outline = new OutlinePanel(m_sideBar);
    m_footnotes = new FootnotesPanel(m_sideBar);
    m_footnotes->setObjectName(QStringLiteral("footnotes"));
    m_search = new SearchPanel(m_index, m_sideBar);
    m_tagPanel = new TagPanel(m_index, m_sideBar);
    m_backlinks = new BacklinksPanel(m_index, m_sideBar);
    m_outgoing = new OutgoingLinksPanel(m_index, m_sideBar);
    m_properties = new PropertiesPanel(m_index, m_sideBar);
    m_properties->setObjectName(QStringLiteral("properties"));
    m_fileProperties = new FilePropertiesPanel(m_index, m_sideBar);
    m_fileProperties->setObjectName(QStringLiteral("fileProperties"));
    connect(m_fileProperties, &FilePropertiesPanel::statusMessage, this,
            [this](const QString &message) { statusBar()->showMessage(message, 8000); });
    m_outline->setObjectName(QStringLiteral("outline"));
    m_search->setObjectName(QStringLiteral("search"));
    m_tagPanel->setObjectName(QStringLiteral("tags"));
    m_backlinks->setObjectName(QStringLiteral("backlinks"));
    m_outgoing->setObjectName(QStringLiteral("outgoing"));
    m_sideBar->addPage(tr("Outline"), m_outline);
    m_sideBar->addPage(tr("Footnotes"), m_footnotes);
    m_sideBar->addPage(tr("File Properties"), m_fileProperties);
    m_sideBar->addPage(tr("Backlinks"), m_backlinks);
    m_sideBar->addPage(tr("Outgoing"), m_outgoing);
    m_sideBar->addPage(tr("Search"), m_search);
    m_sideBar->addPage(tr("Tags"), m_tagPanel);
    m_sideBar->addPage(tr("All Properties"), m_properties);
    m_calendar = new CalendarPanel(m_index, [this](const QDate &date) {
        const AppSettings &settings = AppSettings::instance();
        return m_index->root().isEmpty() ? QString()
                                         : Templates::dailyNotePath(m_index->root(), settings.dailyFolder(), settings.dailyFormat(), date);
    }, m_sideBar);
    m_calendar->setObjectName(QStringLiteral("calendar"));
    connect(m_calendar, &CalendarPanel::dateActivated, this, [this](const QDate &date) { openDailyNote(date); });
    m_sideBar->addPage(tr("Calendar"), m_calendar);
    connect(m_outline, &OutlinePanel::bookmarkRequested, this, [this](const QString &heading) { bookmarkHeading(heading); });
    connect(m_properties, &PropertiesPanel::searchRequested, this, [this](const QString &query) {
        m_sideBar->showPage(m_search);
        m_search->focusSearch(query);
    });
    connect(m_backlinks, &BacklinksPanel::openRequested, this, &MainWindow::openAt);
    connect(m_backlinks, &BacklinksPanel::linkMentionRequested, this,
            [this](const BacklinksPanel::Mention &mention, const QString &target) {
                const QString link = m_index->linkText(target);
                const QString mentioned = mention.text.mid(mention.column, mention.length);
                // As written when that finds the note too (names match in any case), else with display text.
                const QString replacement = mentioned.compare(link, Qt::CaseInsensitive) == 0
                                                ? QStringLiteral("[[%1]]").arg(mentioned)
                                                : QStringLiteral("[[%1|%2]]").arg(link, mentioned);
                bool applied = false;
                const QStringList failures = changeNotes(
                    {{mention.source, [mention, mentioned, replacement, &applied](const QString &text) -> std::optional<QString> {
                          QStringList lines = text.split(u'\n');
                          if (mention.line >= lines.size() || lines[mention.line].mid(mention.column, mention.length) != mentioned)
                              return std::nullopt; // the note changed since: leave it
                          lines[mention.line].replace(mention.column, mention.length, replacement);
                          applied = true;
                          return lines.join(u'\n');
                      }}});
                if (!failures.isEmpty())
                    QMessageBox::warning(this, tr("Link Mention"), failures.join(u'\n'));
                else if (!applied)
                    statusBar()->showMessage(tr("That line has changed: nothing linked"), 5000);
                m_backlinks->refresh();
            });
    connect(m_index, &NoteIndex::changed, this, &MainWindow::updateBacklinkCount);
    // ```base blocks in notes: the files as built for bases; the first request starts a build.
    BaseBlock::setFilesProvider([this]() -> BaseBlock::Files {
        if (m_index->root().isEmpty())
            return {};
        if (!m_baseContext && !m_baseBuild->isRunning())
            QMetaObject::invokeMethod(this, [this] { m_basesWanted = true; refreshBases(); }, Qt::QueuedConnection);
        return {m_baseContext, m_index->root()};
    });
    // ```query blocks: searches run in the background; results are kept (shown while a newer search runs).
    QueryBlock::setResultsProvider([this](const QString &query) -> std::optional<QList<QueryBlock::Result>> {
        if (m_index->root().isEmpty())
            return QList<QueryBlock::Result>{};
        const auto found = m_queryResults.constFind(query);
        // Not while the index is read: its `changed` at the end asks again.
        if ((found == m_queryResults.constEnd() || m_staleQueries.contains(query)) && !m_runningQueries.contains(query)
            && !m_index->scanning())
            QMetaObject::invokeMethod(this, [this, query] { runQueryBlock(query); }, Qt::QueuedConnection);
        if (found == m_queryResults.constEnd())
            return std::nullopt;
        return *found;
    });
    connect(m_index, &NoteIndex::changed, this, [this] {
        for (auto it = m_queryResults.cbegin(); it != m_queryResults.cend(); ++it)
            m_staleQueries.insert(it.key());
        for (const QString &running : std::as_const(m_runningQueries))
            m_staleQueries.insert(running); // searched the old files: again when done
        for (EditorTab *tab : allTabs())
            tab->editor()->refreshDrawnBlocks();
    });
    m_baseRefresh = new QTimer(this);
    m_baseRefresh->setSingleShot(true);
    m_baseRefresh->setInterval(250);
    connect(m_baseRefresh, &QTimer::timeout, this, &MainWindow::refreshBases);
    connect(m_index, &NoteIndex::changed, m_baseRefresh, qOverload<>(&QTimer::start));
    m_baseBuild = new QFutureWatcher<std::shared_ptr<const bases::Context>>(this);
    connect(m_baseBuild, &QFutureWatcherBase::finished, this, [this] {
        const auto context = m_baseBuild->result();
        m_baseContext = context;
        for (EditorTab *tab : allTabs()) {
            if (BaseView *base = tab->baseView())
                base->setContext(context, m_index->root());
            tab->editor()->refreshDrawnBlocks();
        }
        if (std::exchange(m_basesAgain, false))
            refreshBases();
    });
    m_sideBar->hide();
    connect(m_search, &SearchPanel::openRequested, this, &MainWindow::openAt);
    connect(m_tagPanel, &TagPanel::renameRequested, this, [this](const QString &tag) {
        bool ok = false;
        QString to = QInputDialog::getText(this, tr("Rename Tag"), tr("New name for #%1:").arg(tag), QLineEdit::Normal, tag, &ok)
                         .trimmed();
        if (to.startsWith(u'#'))
            to.remove(0, 1);
        if (!ok || to.isEmpty() || to == tag)
            return;
        if (to.contains(u' ') || to.contains(u'#')) {
            QMessageBox::warning(this, tr("Rename Tag"), tr("A tag can't contain spaces or '#'."));
            return;
        }
        renameTag(tag, to);
    });
    connect(m_tagPanel, &TagPanel::tagActivated, this, [this](const QString &tag) {
        m_sideBar->showPage(m_search);
        m_search->showTag(tag);
    });
    m_index->setExcluded(AppSettings::instance().excluded());
    connect(&AppSettings::instance(), &AppSettings::changed, m_index, [this](const QString &key) {
        if (key == QLatin1String(AppSettings::excludedKey))
            m_index->setExcluded(AppSettings::instance().excluded());
    });
    // The index (links, backlinks, search, tags, graph): the vault, or the folder in Files without one.
    connect(m_folderPanel, &FolderPanel::rootChanged, this, &MainWindow::updateIndexRoot);
    m_fileSidebar->setVaultRoot(vault());
    updateIndexRoot();
    // [[Links]] and embeds find notes anywhere in the open folder, like in Obsidian.
    MarkdownEditor::setLinkResolver([index = QPointer<NoteIndex>(m_index)](const QString &target, bool wiki,
                                                                          const QString &from) {
        return index ? index->resolve(target, wiki, from) : QString();
    });
    MarkdownEditor::setCompletionProvider([window = QPointer<MainWindow>(this), index = QPointer<NoteIndex>(m_index)](
                                              const md::CompletionContext &context, const QString &from, const QString &text) {
        if (context.kind == md::CompletionKind::Command)
            return window && AppSettings::instance().slashCommands() ? window->slashCommands(QString::fromStdU16String(context.query))
                                                                     : QList<CompletionItem>();
        if (!index)
            return QList<CompletionItem>();
        // A block link to a paragraph without an id: the note gets " ^id" on that line.
        const auto addBlockId = [window](const QString &path, int line, const QString &text, const QString &id) {
            if (window)
                window->addBlockId(path, line, text, id);
        };
        return Completions::suggest(*index, context, from, text, addBlockId);
    });

    m_splitter->addWidget(m_fileSidebar);
    m_splitter->addWidget(m_paneSplitter);
    m_splitter->addWidget(m_sideBar);
    m_splitter->setStretchFactor(0, 0);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setStretchFactor(2, 0);
    m_splitter->setSizes({240, 800, 260});
    m_splitter->setChildrenCollapsible(false);
    setCentralWidget(m_splitter);
    setAcceptDrops(true);

    // The pane with the focus is the current one: menus and shortcuts act on its tab.
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *now) {
        for (QTabWidget *pane : std::as_const(m_panes)) {
            if (now && pane->isAncestorOf(now)) {
                setCurrentPane(pane);
                break;
            }
        }
    });
    connectFolderTree(m_folderPanel);
    connectFolderTree(m_vaultPanel);
    connect(m_folderPanel, &FolderPanel::openFolderRequested, this, &MainWindow::openFolderDialog);
    connect(m_fileSidebar, &FileSidebar::openVaultRequested, this, &MainWindow::openVaultDialog);
    BookmarksPanel *favorites = m_fileSidebar->favorites();
    connect(favorites, &BookmarksPanel::fileActivated, this, &MainWindow::openFile);
    connect(favorites, &BookmarksPanel::folderActivated, this, &MainWindow::openFolder);
    connect(favorites, &BookmarksPanel::headingRequested, this, [this](const QString &path, const QString &heading) {
        if (!QFileInfo::exists(path)) { // followLink would create it
            statusBar()->showMessage(tr("%1 no longer exists").arg(QDir::toNativeSeparators(path)), 5000);
            return;
        }
        followLink(currentTab(), path, heading, false, false);
    });
    connect(favorites, &BookmarksPanel::searchRequested, this, [this](const QString &query) {
        m_sideBar->show();
        m_sideBar->showPage(m_search);
        m_search->focusSearch(query);
    });

    m_cloudDrive = new CloudDrive(this);
    m_updates = new UpdateController(this);
    connect(m_cloudDrive, &CloudDrive::connected, this, [this](const QString &path, bool automatic) {
        statusBar()->showMessage(tr("Google Drive connected"), 8000);
        openPendingDriveItems();
        if (!automatic)
            openFolder(path);
    });
    connect(m_cloudDrive, &CloudDrive::failed, this,
            [this](const QString &message) { statusBar()->showMessage(message, 15000); });

    createMenus();
    Hotkeys::instance().registerMenus(menuBar()); // shortcuts changed in Settings → Hotkeys
    qApp->installEventFilter(new SideButtonFilter(this, [this](bool forward) { showPlace(forward); }));
    // Version history: copies older than the setting go (in the background, it's a folder walk).
    runInBackground([days = AppSettings::instance().snapshotDays(), base = Snapshots::root()] {
        Snapshots::prune(days, {}, base);
        return true;
    });
    statusBar()->setSizeGripEnabled(false);
    m_encodingButton = new QToolButton(this);
    m_encodingButton->setAutoRaise(true);
    m_encodingButton->setFocusPolicy(Qt::NoFocus);
    m_encodingButton->setToolTip(tr("Encoding and line endings"));
    m_encodingButton->setPopupMode(QToolButton::InstantPopup);
    m_encodingButton->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; width: 0; }"));
    auto *encodingMenu = new QMenu(m_encodingButton);
    connect(encodingMenu, &QMenu::aboutToShow, this, [this, encodingMenu] { populateEncodingMenu(encodingMenu); });
    m_encodingButton->setMenu(encodingMenu);
    m_backlinkCount = new QToolButton(this);
    m_backlinkCount->setAutoRaise(true);
    m_backlinkCount->setToolTip(tr("Show the backlinks of this note"));
    m_backlinkCount->hide();
    connect(m_backlinkCount, &QToolButton::clicked, this, [this] { toggleSidePage(m_backlinks); });
    statusBar()->addPermanentWidget(m_backlinkCount);
    m_wordCount = new QLabel(this);
    m_wordCount->setForegroundRole(QPalette::PlaceholderText);
    statusBar()->addPermanentWidget(m_wordCount);
    // Obsidian's editing mode switch: live preview, source mode or reading.
    m_modeButton = new QToolButton(this);
    m_modeButton->setObjectName(QStringLiteral("editingMode"));
    m_modeButton->setAutoRaise(true);
    m_modeButton->setFocusPolicy(Qt::NoFocus);
    m_modeButton->setToolTip(tr("Editing mode"));
    m_modeButton->setPopupMode(QToolButton::InstantPopup);
    m_modeButton->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; width: 0; }"));
    auto *modeMenu = new QMenu(m_modeButton);
    connect(modeMenu, &QMenu::aboutToShow, this, [this, modeMenu] {
        modeMenu->clear();
        EditorTab *tab = currentTab();
        if (!tab)
            return;
        const auto mode = [this, tab, modeMenu](const QString &text, int which) {
            QAction *action = modeMenu->addAction(text, this, [this, tab, which] {
                setReading(tab, which == 2);
                tab->editor()->setSourceMode(which == 1);
                updateEncodingButton();
            });
            action->setCheckable(true);
            const int now = tab->isReading() ? 2 : tab->editor()->sourceMode() ? 1 : 0;
            action->setChecked(now == which);
        };
        mode(tr("Live Preview"), 0);
        mode(tr("Source Mode"), 1);
        mode(tr("Reading"), 2);
    });
    m_modeButton->setMenu(modeMenu);
    statusBar()->addPermanentWidget(m_modeButton);
    statusBar()->addPermanentWidget(m_encodingButton);
    // Coming back to the window is when changes made elsewhere matter. No file watcher: they are
    // unreliable on network drives, and a watcher's stat calls could hang on a disconnected one.
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state != Qt::ApplicationActive)
            return;
        for (EditorTab *tab : allTabs())
            tab->checkDisk();
        m_index->refresh(); // notes may have been edited elsewhere
    });
    addTab();

    PluginManager &plugins = PluginManager::instance();
    plugins.setEditorProvider([this] { return currentEditor(); });
    plugins.setMessageSink([this](const QString &message) { statusBar()->showMessage(message, 8000); });
    connect(&plugins, &PluginManager::commandsChanged, this, &MainWindow::populatePluginsMenu);
    plugins.reload();

    QSettings settings;
    if (!restoreGeometry(settings.value("window/geometry").toByteArray()))
        resize(1100, 750);
    m_splitter->restoreState(settings.value("window/splitter").toByteArray());
    m_fileSidebar->setVisible(settings.value("window/folderPanel", true).toBool());
    m_fileSidebar->restoreLayout();
    m_sideBar->setVisible(settings.value("window/sideBar", false).toBool());
    if (QWidget *page = m_sideBar->findChild<QWidget *>(settings.value("window/sidePage").toString()))
        m_sideBar->showPage(page);
}

void MainWindow::createMenus()
{
    QMenu *file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&New Tab"), QKeySequence::New, this, &MainWindow::newFile);
    file->addAction(tr("New Unique Note"), this, [this] {
        // Obsidian's unique note creator: a timestamp for a name (Zettelkasten).
        QMetaObject::invokeMethod(this, [this] { newUniqueNote(); }, Qt::QueuedConnection);
    });
    file->addAction(tr("New Base"), this, [this] {
        QMetaObject::invokeMethod(this, [this] { newBase(newNoteFolder()); }, Qt::QueuedConnection);
    });
    file->addAction(tr("New Canvas"), this, [this] {
        QMetaObject::invokeMethod(this, [this] { newCanvas(newNoteFolder()); }, Qt::QueuedConnection);
    });
    // Ctrl+O is Obsidian's quick switcher; the file dialog moves to Ctrl+Alt+O.
    file->addAction(tr("Q&uick Switcher…"), QKeySequence(Qt::CTRL | Qt::Key_O), this, [this] {
        QMetaObject::invokeMethod(this, &MainWindow::showQuickSwitcher, Qt::QueuedConnection);
    });
    file->addAction(tr("&Open…"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_O), this, &MainWindow::openFileDialog);
    file->addAction(tr("Open To&day's Note"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D), this, [this] {
        QMetaObject::invokeMethod(this, [this] { openDailyNote(); }, Qt::QueuedConnection);
    });
    m_recentMenu = file->addMenu(tr("Open &Recent"));
    connect(m_recentMenu, &QMenu::aboutToShow, this, &MainWindow::populateRecentMenu);
    m_workspacesMenu = file->addMenu(tr("Wor&kspaces"));
    connect(m_workspacesMenu, &QMenu::aboutToShow, this, &MainWindow::populateWorkspacesMenu);
    file->addAction(tr("Open &Folder…"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O), this,
                    &MainWindow::openFolderDialog);
    file->addAction(tr("Open Vault…"), this, [this] { QMetaObject::invokeMethod(this, &MainWindow::openVaultDialog, Qt::QueuedConnection); });
    QAction *closeVault = file->addAction(tr("Close Vault"), this, [this] { setVault(QString()); });
    connect(file, &QMenu::aboutToShow, closeVault, [this, closeVault] { closeVault->setEnabled(!vault().isEmpty()); });
    file->addSeparator();
    file->addAction(tr("&Save"), QKeySequence::Save, this, [this] { save(currentTab()); });
    file->addAction(tr("Save &As…"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S), this,
                    [this] { saveAs(currentTab()); });
    file->addSeparator();
    file->addAction(tr("Version Histor&y…"), this, [this] {
        QMetaObject::invokeMethod(this, [this] { showVersionHistory(currentTab()); }, Qt::QueuedConnection);
    });
    QAction *exportPdf = file->addAction(tr("&Export to PDF…"), this, [this] {
        QMetaObject::invokeMethod(this, [this] { exportNote(true); }, Qt::QueuedConnection);
    });
    QAction *exportHtml = file->addAction(tr("Export to &HTML…"), this, [this] {
        QMetaObject::invokeMethod(this, [this] { exportNote(false); }, Qt::QueuedConnection);
    });
    // Obsidian's "Download attachments for current file".
    QAction *download = file->addAction(tr("Download Attachments"), this, [this] {
        if (MarkdownEditor *editor = markdownEditor())
            QMetaObject::invokeMethod(editor, &MarkdownEditor::downloadAttachments, Qt::QueuedConnection);
    });
    file->addSeparator();
    // F2 renames like in Obsidian: the current file, or what's selected in the folder panel if it has the focus.
    file->addAction(tr("Rena&me…"), QKeySequence(Qt::Key_F2), this, [this] {
        if (!m_folderPanel->renameCurrent() && !m_vaultPanel->renameCurrent() && !currentTab()->isUntitled())
            renameTab(currentTab());
    });
    file->addAction(tr("Mo&ve File To…"), this, [this] {
        if (!currentTab()->isUntitled())
            movePath(currentTab()->filePath(), QString());
    });
    file->addSeparator();
    file->addAction(tr("&Google Drive…"), this, [this] { showSettings(QStringLiteral("Google Drive")); });
    file->addAction(tr("Se&ttings…"), QKeySequence(Qt::CTRL | Qt::Key_Comma), this, [this] { showSettings(); });
    file->addSeparator();
    file->addAction(tr("&Close Tab"), QKeySequence(Qt::CTRL | Qt::Key_W), this, [this] {
        if (currentTab()->isPinned())
            statusBar()->showMessage(tr("The tab is pinned: unpin it, or close it from its menu"), 5000);
        else
            closeTab(currentTab());
    });
    // Full name: the command palette lists it without its menu.
    file->addAction(tr("Toggle Pin Tab"), this, [this] { setPinned(currentTab(), !currentTab()->isPinned()); });
    m_reopenAction = file->addAction(tr("Reopen Closed Ta&b"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_T), this,
                                     &MainWindow::reopenClosedTab);
    m_reopenAction->setEnabled(false);
    file->addAction(tr("&Quit"), QKeySequence::Quit, this, &QWidget::close);

    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    edit->addAction(tr("&Undo"), QKeySequence::Undo, this, [this] { currentEditor()->undo(); });
    edit->addAction(tr("&Redo"), QKeySequence::Redo, this, [this] { currentEditor()->redo(); });
    edit->addSeparator();
    edit->addAction(tr("Cu&t"), QKeySequence::Cut, this, [this] { currentEditor()->cut(); });
    edit->addAction(tr("&Copy"), QKeySequence::Copy, this, [this] { currentEditor()->copy(); });
    edit->addAction(tr("&Paste"), QKeySequence::Paste, this, [this] { currentEditor()->paste(); });
    edit->addAction(tr("Paste as Plain Te&xt"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V), this,
                    [this] { currentEditor()->insertPlainText(QGuiApplication::clipboard()->text()); });
    edit->addAction(tr("Select &All"), QKeySequence::SelectAll, this, [this] { currentEditor()->selectAll(); });
    edit->addSeparator();
    // Obsidian's line commands (its Ctrl+D deletes the paragraph, Ctrl+L toggles a checkbox).
    edit->addAction(tr("&Move Line Up"), QKeySequence(Qt::ALT | Qt::Key_Up), this, [this] { currentEditor()->moveLines(-1); });
    edit->addAction(tr("Move Line &Down"), QKeySequence(Qt::ALT | Qt::Key_Down), this,
                    [this] { currentEditor()->moveLines(1); });
    edit->addAction(tr("Delete &Line"), QKeySequence(Qt::CTRL | Qt::Key_D), this, [this] { currentEditor()->deleteLines(); });
    QAction *checkbox = edit->addAction(tr("Toggle Chec&kbox"), QKeySequence(Qt::CTRL | Qt::Key_L), this, [this] {
        if (MarkdownEditor *editor = markdownEditor())
            editor->transformLines(md::toggleCheckbox);
    });
    QAction *cycle = edit->addAction(tr("C&ycle List Item"), this, [this] {
        if (MarkdownEditor *editor = markdownEditor())
            editor->transformLines(md::cycleListItem);
    });
    edit->addSeparator();
    // Obsidian's note composer.
    QAction *extractSelection = edit->addAction(tr("Extract &Selection to New Note…"), this, [this] {
        QMetaObject::invokeMethod(this, [this] { extractToNote(false); }, Qt::QueuedConnection);
    });
    QAction *extractHeading = edit->addAction(tr("Extract &Heading to New Note…"), this, [this] {
        QMetaObject::invokeMethod(this, [this] { extractToNote(true); }, Qt::QueuedConnection);
    });
    QAction *merge = edit->addAction(tr("Merge Note &Into…"), this, [this] {
        QMetaObject::invokeMethod(this, [this] { mergeInto({}); }, Qt::QueuedConnection);
    });
    edit->addSeparator();
    // Obsidian's property commands: they open File Properties at the field.
    QAction *addProperty = edit->addAction(tr("Add File Property"), QKeySequence(Qt::CTRL | Qt::Key_Semicolon), this,
                                           [this] { editFileProperty({}); });
    QAction *addAlias = edit->addAction(tr("Add Alias"), this, [this] { editFileProperty(QStringLiteral("aliases")); });
    QAction *clearProperties = edit->addAction(tr("Clear File Properties"), this, [this] {
        m_fileProperties->setEditor(markdownEditor());
        m_fileProperties->clearProperties();
    });
    edit->addSeparator();
    edit->addAction(tr("&Find…"), QKeySequence::Find, this, [this] {
        if (PdfViewer *pdf = currentTab()->pdfViewer())
            pdf->openFind();
        else if (CanvasView *canvas = currentTab()->canvasView(); canvas && canvas->isVisible())
            statusBar()->showMessage(tr("Find isn't available on a canvas"), 4000);
        else
            currentTab()->findBar()->openFind();
    });
    edit->addAction(tr("R&eplace…"), QKeySequence(Qt::CTRL | Qt::Key_H), this,
                    [this] { currentTab()->findBar()->openReplace(); });
    edit->addAction(tr("Find &Next"), QKeySequence::FindNext, this, [this] {
        if (PdfViewer *pdf = currentTab()->pdfViewer())
            pdf->findNext();
        else
            currentTab()->findBar()->findNext();
    });
    edit->addAction(tr("Find Pre&vious"), QKeySequence::FindPrevious, this,
                    [this] {
                        if (PdfViewer *pdf = currentTab()->pdfViewer())
                            pdf->findPrevious();
                        else
                            currentTab()->findBar()->findPrevious();
                    });
    edit->addAction(tr("Search in F&older…"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F), this, [this] {
        m_sideBar->show();
        m_sideBar->showPage(m_search);
        const QTextCursor cursor = currentEditor()->textCursor();
        m_search->focusSearch(cursor.hasSelection() && !cursor.selectedText().contains(QChar::ParagraphSeparator)
                                  ? cursor.selectedText()
                                  : QString());
    });

    // Markdown commands act on Markdown only: in a plain text file their shortcuts do nothing.
    QMenu *format = menuBar()->addMenu(tr("F&ormat"));
    const MarkdownEditor::EditorGetter markdown = [this] { return markdownEditor(); };
    MarkdownEditor::addFormatActions(format, markdown, true);
    format->addSeparator();
    MarkdownEditor::addLinkActions(format, markdown, true);
    format->addSeparator();
    QMenu *paragraph = format->addMenu(tr("Pa&ragraph"));
    MarkdownEditor::addParagraphActions(paragraph, markdown);
    QMenu *insert = format->addMenu(tr("I&nsert"));
    MarkdownEditor::addInsertActions(insert, markdown);
    m_markdownActions = format->actions();
    m_markdownActions << checkbox << cycle << exportPdf << exportHtml << download << extractSelection << extractHeading << merge
                      << addProperty << addAlias << clearProperties;
    format->addSeparator();
    format->addAction(tr("&Prettify"), MarkdownEditor::prettifyShortcut(), this,
                      [this] { currentEditor()->formatAtCursor(); });
    format->addAction(tr("Prettify &Document"), MarkdownEditor::prettifyDocumentShortcut(), this,
                      [this] { currentEditor()->formatDocument(); });

    QMenu *view = menuBar()->addMenu(tr("&View"));
    QAction *togglePanel = view->addAction(tr("&Folder Panel"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E), this,
                                           [this] { m_fileSidebar->setVisible(!m_fileSidebar->isVisible()); });
    togglePanel->setCheckable(true);
    QAction *toggleSideBar = view->addAction(tr("Right Side&bar"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_B), this,
                                             [this] { m_sideBar->setVisible(!m_sideBar->isVisible()); });
    toggleSideBar->setCheckable(true);
    view->addAction(tr("O&utline"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_L), this,
                    [this] { toggleSidePage(m_outline); });
    view->addAction(tr("Footnotes"), this, [this] { toggleSidePage(m_footnotes); });
    view->addAction(tr("Calendar"), this, [this] { toggleSidePage(m_calendar); });
    view->addAction(tr("Ta&gs"), this, [this] { toggleSidePage(m_tagPanel); });
    view->addAction(tr("Bac&klinks"), this, [this] { toggleSidePage(m_backlinks); });
    view->addAction(tr("Outgoing Link&s"), this, [this] { toggleSidePage(m_outgoing); });
    view->addAction(tr("File Properties"), this, [this] { toggleSidePage(m_fileProperties); });
    view->addAction(tr("All Properties"), this, [this] { toggleSidePage(m_properties); });
    view->addAction(tr("Graph &View"), QKeySequence(Qt::CTRL | Qt::Key_G), this, &MainWindow::showGraph);
    // Obsidian's "Open local graph": the graph of the current note and its links.
    view->addAction(tr("Local Graph"), this, [this] {
        showGraph();
        if (auto *local = m_graphWindow->findChild<QCheckBox *>(QStringLiteral("localGraph")))
            local->setChecked(true);
    });
    view->addAction(tr("&Command Palette…"), QKeySequence(Qt::CTRL | Qt::Key_P), this, [this] {
        QMetaObject::invokeMethod(this, &MainWindow::showCommandPalette, Qt::QueuedConnection);
    });
    view->addSeparator();
    // Per tab: Markdown files start with the live preview, other text files without.
    QAction *livePreview = view->addAction(tr("&Live Preview"), QKeySequence(Qt::CTRL | Qt::Key_E), this, [this] {
        // Notes switch between live preview and source mode, as in Obsidian; other files between plain text and
        // Markdown.
        MarkdownEditor *editor = currentEditor();
        const EditorTab *tab = currentTab();
        if (editor->markdownMode() && tab && (tab->isUntitled() || MarkdownEditor::isMarkdownFile(tab->filePath()))) {
            editor->setSourceMode(!editor->sourceMode());
            statusBar()->showMessage(editor->sourceMode() ? tr("Source mode") : tr("Live preview"), 2000);
        } else if (!editor->markdownMode() && (!tab || tab->isUntitled() || MarkdownEditor::isMarkdownFile(tab->filePath()))) {
            editor->setMarkdownMode(true);
            editor->setSourceMode(false);
        } else {
            editor->setMarkdownMode(!editor->markdownMode());
        }
    });
    livePreview->setCheckable(true);
    QAction *wordWrap = view->addAction(tr("&Word Wrap"), QKeySequence(Qt::ALT | Qt::Key_Z), this, [this] {
        MarkdownEditor *editor = currentEditor();
        editor->setLineWrapMode(editor->lineWrapMode() == QPlainTextEdit::NoWrap ? QPlainTextEdit::WidgetWidth
                                                                                : QPlainTextEdit::NoWrap);
    });
    wordWrap->setCheckable(true);
    QAction *reading = view->addAction(tr("Reading &Mode"), this, [this] {
        if (EditorTab *tab = currentTab())
            setReading(tab, !tab->isReading());
    });
    reading->setCheckable(true);
    connect(view, &QMenu::aboutToShow, reading, [this, reading] {
        reading->setChecked(currentTab() && currentTab()->isReading());
        reading->setEnabled(markdownEditor() != nullptr);
    });
    QAction *presentation = view->addAction(tr("Start Presentation"), this, [this] {
        QMetaObject::invokeMethod(this, [this] { startPresentation(currentTab()); }, Qt::QueuedConnection);
    });
    connect(view, &QMenu::aboutToShow, presentation, [this, presentation] {
        presentation->setEnabled(markdownEditor() != nullptr);
    });
    QAction *lineNumbers = view->addAction(tr("Line Numb&ers"), this, [] {
        AppSettings &settings = AppSettings::instance();
        settings.setValue(QString::fromLatin1(AppSettings::lineNumbersKey), !settings.lineNumbers());
    });
    lineNumbers->setCheckable(true);
    connect(view, &QMenu::aboutToShow, lineNumbers, [lineNumbers] { lineNumbers->setChecked(AppSettings::instance().lineNumbers()); });
    connect(view, &QMenu::aboutToShow, this, [this, togglePanel, toggleSideBar, livePreview, wordWrap] {
        togglePanel->setChecked(m_fileSidebar->isVisible());
        toggleSideBar->setChecked(m_sideBar->isVisible());
        livePreview->setChecked(currentEditor()->markdownMode() && !currentEditor()->sourceMode());
        wordWrap->setChecked(currentEditor()->lineWrapMode() != QPlainTextEdit::NoWrap);
    });
    view->addSeparator();
    view->addAction(tr("&Next Tab"), QKeySequence::NextChild, this, [this] {
        m_tabs->setCurrentIndex((m_tabs->currentIndex() + 1) % m_tabs->count());
    });
    view->addAction(tr("&Previous Tab"), QKeySequence::PreviousChild, this, [this] {
        m_tabs->setCurrentIndex((m_tabs->currentIndex() + m_tabs->count() - 1) % m_tabs->count());
    });
    view->addSeparator();
    view->addAction(tr("Split &Right"), this, [this] { splitTab(currentTab(), Qt::Horizontal); });
    view->addAction(tr("Split &Down"), this, [this] { splitTab(currentTab(), Qt::Vertical); });
    // Full names: the command palette lists them without their menu.
    view->addAction(tr("Move Tab to New Window"), this, [this] {
        QMetaObject::invokeMethod(this, [this] { moveToNewWindow(currentTab()); }, Qt::QueuedConnection);
    });
    view->addAction(tr("Open Tab in New Window"), this, [this] {
        QMetaObject::invokeMethod(this, [this] { openInNewWindow(currentTab()); }, Qt::QueuedConnection);
    });
    view->addSeparator();
    view->addAction(tr("&Toggle Fold"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_BracketLeft), this, [this] {
        if (MarkdownEditor *editor = markdownEditor())
            editor->toggleFoldAtCursor();
    });
    view->addAction(tr("Fold All &Headings"), this, [this] {
        if (MarkdownEditor *editor = markdownEditor())
            editor->setAllFolded(true);
    });
    view->addAction(tr("Unfold &All"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_BracketRight), this, [this] {
        if (MarkdownEditor *editor = markdownEditor())
            editor->setAllFolded(false);
    });
    view->addSeparator();
    view->addAction(tr("Zoom &In"), QKeySequence::ZoomIn, this, [this] {
        if (PdfViewer *pdf = currentTab()->pdfViewer())
            pdf->zoomIn();
        else if (CanvasView *canvas = currentTab()->canvasView(); canvas && canvas->isVisible())
            canvas->zoomIn();
        else
            currentEditor()->zoomIn(1);
    });
    view->addAction(tr("Zoom &Out"), QKeySequence::ZoomOut, this, [this] {
        if (PdfViewer *pdf = currentTab()->pdfViewer())
            pdf->zoomOut();
        else if (CanvasView *canvas = currentTab()->canvasView(); canvas && canvas->isVisible())
            canvas->zoomOut();
        else
            currentEditor()->zoomOut(1);
    });
    view->addAction(tr("Reset &Zoom"), QKeySequence(Qt::CTRL | Qt::Key_0), this, [this] {
        if (PdfViewer *pdf = currentTab()->pdfViewer())
            pdf->resetZoom();
        else if (CanvasView *canvas = currentTab()->canvasView(); canvas && canvas->isVisible())
            canvas->zoomToFit();
        else
            currentEditor()->resetZoom(); // the size from Settings
    });
    view->addSeparator();
    QAction *fullScreen = view->addAction(tr("Full Screen"), QKeySequence::FullScreen, this, [this] {
        if (isFullScreen())
            showNormal();
        else
            showFullScreen();
    });
    fullScreen->setCheckable(true);
    QAction *onTop = view->addAction(tr("Always on Top"), this, [this](bool on) {
        setWindowFlag(Qt::WindowStaysOnTopHint, on);
        show(); // changing the flags hides the window
    });
    onTop->setCheckable(true);
    connect(view, &QMenu::aboutToShow, this, [this, fullScreen, onTop] {
        fullScreen->setChecked(isFullScreen());
        onTop->setChecked(windowFlags() & Qt::WindowStaysOnTopHint);
    });

    // Back / Forward like Obsidian (Ctrl+Alt+arrows) and browsers (Alt+arrows); the mouse's side buttons too.
    QMenu *go = menuBar()->addMenu(tr("&Go"));
    m_backAction = go->addAction(tr("&Back"), this, &MainWindow::goBack);
    m_backAction->setShortcuts({QKeySequence(Qt::ALT | Qt::Key_Left), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Left)});
    m_forwardAction = go->addAction(tr("&Forward"), this, &MainWindow::goForward);
    m_forwardAction->setShortcuts(
        {QKeySequence(Qt::ALT | Qt::Key_Right), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Right)});
    go->addSeparator();
    QMenu *tabsMenu = go->addMenu(tr("Go to &Tab"));
    for (int i = 0; i < 8; ++i) {
        // Full names: the command palette and slash commands list them without the menu around them.
        tabsMenu->addAction(tr("Go to Tab &%1").arg(i + 1), QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_1 + i)), this,
                           [this, i] { goToTab(i); });
    }
    tabsMenu->addAction(tr("Go to &Last Tab"), QKeySequence(Qt::CTRL | Qt::Key_9), this, [this] { goToTab(-1); });
    // Obsidian's bookmark commands; they show in the folder panel's Bookmarks list.
    go->addSeparator();
    go->addAction(tr("Bookmark &Current File"), this, [this] {
        if (!currentTab()->isUntitled())
            Bookmarks::toggle(currentTab()->filePath());
    });
    go->addAction(tr("Bookmark &Heading Under Cursor"), this, [this] {
        const QString heading = headingAtCursor();
        if (heading.isEmpty())
            statusBar()->showMessage(tr("The cursor is in no section with a heading"), 5000);
        else
            bookmarkHeading(heading);
    });
    go->addAction(tr("Bookmark Current &Search"), this, [this] {
        const QString query = m_search->text().trimmed();
        if (query.isEmpty()) {
            statusBar()->showMessage(tr("Nothing searched yet"), 5000);
            return;
        }
        Bookmarks::add(Bookmarks::searchKey(query));
        statusBar()->showMessage(tr("Bookmarked the search “%1”").arg(query), 5000);
    });
    go->addSeparator();
    go->addAction(tr("Open &Random Note"), this, [this] { openRandomNote(); });
    updateHistoryActions();

    m_pluginsMenu = menuBar()->addMenu(tr("&Plugins"));
    populatePluginsMenu();

    QMenu *help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("Check for &Updates…"), this, [this] {
        // Queued: the dialogs it opens shouldn't run inside the menu's event loop.
        QMetaObject::invokeMethod(m_updates, &UpdateController::checkNow, Qt::QueuedConnection);
    });
    help->addSeparator();
    help->addAction(tr("&About MDEditor"), this, &MainWindow::about);
}

// --- Back / Forward, closed tabs ----------------------------------------------------------------

void MainWindow::rememberPosition()
{
    if (m_historyTab && !m_historyTab->isUntitled())
        m_history.updatePosition(m_historyTab->filePath(), m_historyTab->editor()->textCursor().position());
}

void MainWindow::noteShown(bool jump)
{
    if (m_quietHistory > 0 || !m_tabs)
        return;
    EditorTab *tab = currentTab();
    if (m_historyTab != tab)
        rememberPosition(); // where the cursor was in the place being left
    m_historyTab = tab;
    if (tab && !tab->isUntitled())
        m_history.visit({tab->filePath(), tab->editor()->textCursor().position()}, jump);
    updateHistoryActions();
}

void MainWindow::updateHistoryActions()
{
    if (m_backAction)
        m_backAction->setEnabled(m_history.canGoBack());
    if (m_forwardAction)
        m_forwardAction->setEnabled(m_history.canGoForward());
}

void MainWindow::goBack()
{
    showPlace(false);
}

void MainWindow::goForward()
{
    showPlace(true);
}

void MainWindow::showPlace(bool forward)
{
    rememberPosition();
    for (;;) {
        const int target = m_history.index() + (forward ? 1 : -1);
        if (target < 0 || target >= m_history.places().size())
            break;
        const NavigationHistory::Place place = m_history.places().at(target);
        ++m_quietHistory;
        const bool opened = QFileInfo::exists(place.path) && openFile(place.path);
        --m_quietHistory;
        if (!opened) { // deleted, or not a text file any more: skip it
            m_history.remove(place.path);
            continue;
        }
        if (forward)
            m_history.forward();
        else
            m_history.back();
        placeCursor(place.position);
        m_historyTab = currentTab();
        break;
    }
    updateHistoryActions();
}

void MainWindow::placeCursor(int position)
{
    MarkdownEditor *editor = currentEditor();
    if (!editor)
        return;
    QTextCursor cursor(editor->document());
    cursor.setPosition(std::clamp(position, 0, editor->document()->characterCount() - 1));
    editor->setTextCursor(cursor);
    editor->centerCursor();
    editor->setFocus();
}

void MainWindow::reopenClosedTab()
{
    while (!m_closedTabs.isEmpty()) {
        const ClosedTab closed = m_closedTabs.takeLast();
        if (!QFileInfo::exists(closed.path))
            continue;
        if (closed.pane >= 0 && closed.pane < m_panes.size())
            setCurrentPane(m_panes.at(closed.pane));
        rememberPosition();
        ++m_quietHistory;
        const bool opened = openFile(closed.path);
        --m_quietHistory;
        if (!opened)
            continue;
        placeCursor(closed.position);
        if (closed.pinned)
            setPinned(currentTab(), true);
        noteShown(true);
        break;
    }
    m_reopenAction->setEnabled(!m_closedTabs.isEmpty());
}

QString MainWindow::headingAtCursor() const
{
    MarkdownEditor *editor = markdownEditor();
    if (!editor)
        return {};
    const QString text = editor->document()->toPlainText(); // '\n' between lines
    const int line = editor->textCursor().blockNumber();
    QString found;
    for (const md::Heading &heading : md::scanNote(toView(text)).headings) {
        if (heading.line > line)
            break;
        found = QString::fromStdU16String(heading.text);
    }
    return found;
}

void MainWindow::bookmarkHeading(const QString &heading)
{
    EditorTab *tab = currentTab();
    if (!tab || tab->isUntitled()) {
        statusBar()->showMessage(tr("Save the note first to bookmark its headings"), 5000);
        return;
    }
    Bookmarks::add(Bookmarks::headingKey(tab->filePath(), heading));
    statusBar()->showMessage(tr("Bookmarked “%1”").arg(heading), 5000);
}

void MainWindow::goToTab(int index)
{
    if (m_tabs->count() == 0)
        return;
    if (index < m_tabs->count()) // like Obsidian: no tab #5 with three tabs open
        m_tabs->setCurrentIndex(index < 0 ? m_tabs->count() - 1 : index);
}

void MainWindow::checkForUpdatesOnStart()
{
    QTimer::singleShot(3000, m_updates, &UpdateController::checkOnStart);
}

void MainWindow::populatePluginsMenu()
{
    m_pluginsMenu->clear();
    const QList<PluginManager::Command> commands = PluginManager::instance().commands();
    for (const PluginManager::Command &command : commands) {
        const QString plugin = command.plugin;
        const QString id = command.id;
        QAction *action = m_pluginsMenu->addAction(command.name, this, [plugin, id] {
            PluginManager::instance().runCommand(plugin, id);
        });
        action->setShortcut(command.shortcut);
    }
    if (commands.isEmpty())
        m_pluginsMenu->addAction(tr("No plugin commands"))->setEnabled(false);
    m_pluginsMenu->addSeparator();
    m_pluginsMenu->addAction(tr("&Manage Plugins…"), this, [this] { showSettings(QStringLiteral("Plugins")); });
    m_pluginsMenu->addAction(tr("&Reload Plugins"), this, [] { PluginManager::instance().reload(); });
}

void MainWindow::updateEncodingButton()
{
    EditorTab *tab = currentTab();
    if (!m_encodingButton || !tab)
        return;
    m_encodingButton->setVisible(!tab->pdfViewer()); // nothing to choose for a PDF
    if (m_modeButton) {
        const bool note = tab->editor()->markdownMode() && !tab->pdfViewer() && !tab->canvasView() && !tab->baseView();
        m_modeButton->setVisible(note);
        m_modeButton->setText(tab->isReading() ? tr("Reading") : tab->editor()->sourceMode() ? tr("Source Mode") : tr("Live Preview"));
    }
    m_encodingButton->setText(QStringLiteral("%1  ·  %2").arg(Encodings::label(tab->encoding(), tab->hasBom()),
                                                              tab->usesCrlf() ? QStringLiteral("CRLF") : QStringLiteral("LF")));
}

void MainWindow::populateEncodingMenu(QMenu *menu)
{
    menu->clear();
    EditorTab *tab = currentTab();
    if (!tab)
        return;
    const QPointer<EditorTab> guard(tab);
    const QStringList encodings = Encodings::common();

    QMenu *reopen = menu->addMenu(tr("&Reopen with Encoding"));
    reopen->setEnabled(!tab->isUntitled());
    for (const QString &encoding : encodings) {
        QAction *action = reopen->addAction(Encodings::label(encoding, false));
        action->setCheckable(true);
        action->setChecked(encoding == tab->encoding());
        connect(action, &QAction::triggered, this, [this, guard, encoding] {
            if (!guard)
                return;
            if (guard->isModified()
                && QMessageBox::question(this, tr("Reopen with Encoding"),
                                         tr("%1 has unsaved changes. Discard them and read the file again as %2?")
                                             .arg(guard->displayName(), Encodings::label(encoding, false)))
                    != QMessageBox::Yes)
                return;
            QString error;
            if (!guard->reload(error, encoding))
                QMessageBox::warning(this, tr("Reopen with Encoding"), error);
        });
    }

    QMenu *saveMenu = menu->addMenu(tr("&Save with Encoding"));
    const auto addSave = [&](const QString &encoding, bool bom) {
        QAction *action = saveMenu->addAction(Encodings::label(encoding, bom));
        action->setCheckable(true);
        action->setChecked(encoding == tab->encoding() && bom == tab->hasBom());
        connect(action, &QAction::triggered, this, [this, guard, encoding, bom] {
            if (!guard)
                return;
            const QString previous = guard->encoding();
            const bool previousBom = guard->hasBom();
            guard->setEncoding(encoding, bom);
            if (!save(guard) && guard)
                guard->setEncoding(previous, previousBom); // not saved: nothing changed
        });
    };
    for (const QString &encoding : encodings) {
        addSave(encoding, encoding.startsWith(u"UTF-16")); // UTF-16 without a BOM is hard for others to read
        if (encoding == Encodings::utf8)
            addSave(encoding, true);
    }

    menu->addSeparator();
    for (const bool crlf : {false, true}) {
        QAction *action = menu->addAction(crlf ? tr("Windows Line Endings (CRLF)") : tr("Unix Line Endings (LF)"));
        action->setCheckable(true);
        action->setChecked(tab->usesCrlf() == crlf);
        connect(action, &QAction::triggered, this, [guard, crlf] {
            if (guard)
                guard->setCrlf(crlf);
        });
    }
}

void MainWindow::updateMarkdownActions()
{
    const bool enabled = currentTab() && markdownEditor();
    for (QAction *action : std::as_const(m_markdownActions))
        action->setEnabled(enabled);
    // Called whenever the current tab or its mode changes: what follows the current editor follows here.
    if (m_outline)
        m_outline->setEditor(currentTab() ? currentEditor() : nullptr);
    if (m_footnotes)
        m_footnotes->setEditor(currentTab() ? currentEditor() : nullptr);
    if (m_fileProperties)
        m_fileProperties->setEditor(currentTab() ? currentEditor() : nullptr);
    if (m_backlinks)
        m_backlinks->setNote(currentTab() ? currentTab()->filePath() : QString());
    if (m_outgoing)
        m_outgoing->setEditor(currentTab() ? currentEditor() : nullptr);
    updateBacklinkCount();
    if (m_graph && currentTab())
        m_graph->setCurrent(currentTab()->filePath());
    updateWordCount();
}

// Flat, Obsidian-like tabs; colors are derived from the palette so light and dark modes both work.
void MainWindow::applyStyle()
{
    const QPalette p = palette();
    const QColor window = p.color(QPalette::Window);
    const QColor base = p.color(QPalette::Base);
    const QColor text = p.color(QPalette::Text);

    const QString style = QStringLiteral(R"(
        QTabWidget::pane { border: none; }
        QTabBar { background: %1; }
        QTabBar::tab {
            background: transparent;
            color: %4;
            border: none;
            border-top-left-radius: 7px;
            border-top-right-radius: 7px;
            margin: 5px 1px 0 1px;
            padding: 6px 4px 6px 12px;
            min-width: 60px;
            max-width: 220px;
        }
        QTabBar::tab:selected { background: %2; color: %3; }
        QTabBar::tab:hover:!selected { background: %5; color: %3; }
    )")
                              .arg(window.name(), base.name(), text.name(),
                                   EditorTheme::mix(window, text, 0.55).name(),
                                   EditorTheme::mix(window, text, 0.08).name());
    for (QTabWidget *pane : std::as_const(m_panes))
        pane->setStyleSheet(style);
    m_tableButton->setIcon(tableIcon());
    m_symbolButton->setIcon(symbolIcon());
}

void MainWindow::showTablePicker(const QPoint &globalPos, bool alignRight)
{
    auto *picker = new TablePicker(this);
    connect(picker, &TablePicker::picked, this, [this](int rows, int columns) {
        currentEditor()->insertTable(rows, columns);
    }, Qt::QueuedConnection); // back in the event loop, so the popup's X11 grab has been released
    picker->popup(alignRight ? globalPos - QPoint(picker->width(), 0) : globalPos);
}

void MainWindow::toggleSymbolPicker()
{
    if (!m_symbolPicker) {
        m_symbolPicker = new SymbolPicker(m_symbolButton, this);
        connect(m_symbolPicker, &SymbolPicker::symbolPicked, this, [this](const QString &symbol) {
            currentEditor()->insertPlainText(symbol); // the picker takes no focus, so typing just goes on
        });
    }
    if (m_symbolPicker->isVisible())
        m_symbolPicker->hide();
    else
        m_symbolPicker->showAt(m_symbolButton->mapToGlobal(QPoint(m_symbolButton->width(), m_symbolButton->height())));
}

// A small grid icon drawn in the current text color, so it fits light and dark themes.
QIcon MainWindow::tableIcon() const
{
    const qreal dpr = devicePixelRatioF();
    QPixmap pixmap(QSize(16, 16) * dpr);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    QColor color = palette().color(QPalette::WindowText);
    color.setAlphaF(0.75f);
    painter.setPen(QPen(color, 1.2));
    const QRectF frame(1.5, 2.5, 13, 11);
    painter.drawRoundedRect(frame, 2, 2);
    painter.drawLine(QPointF(frame.left(), 6.2), QPointF(frame.right(), 6.2));
    painter.drawLine(QPointF(frame.left(), 9.9), QPointF(frame.right(), 9.9));
    painter.drawLine(QPointF(6.0, frame.top()), QPointF(6.0, frame.bottom()));
    painter.drawLine(QPointF(10.5, frame.top()), QPointF(10.5, frame.bottom()));
    return QIcon(pixmap);
}

// An omega in the same muted text color as the table icon.
QIcon MainWindow::symbolIcon() const
{
    const qreal dpr = devicePixelRatioF();
    QPixmap pixmap(QSize(16, 16) * dpr);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    QColor color = palette().color(QPalette::WindowText);
    color.setAlphaF(0.75f);
    painter.setPen(color);
    QFont font = painter.font();
    font.setPixelSize(14);
    painter.setFont(font);
    painter.drawText(QRectF(0, 0, 16, 16), Qt::AlignCenter, QStringLiteral("Ω"));
    return QIcon(pixmap);
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::PaletteChange)
        applyStyle();
}

bool MainWindow::openUri(const QString &uri)
{
    const AppUri::Action action = AppUri::parse(uri, m_index->root());
    switch (action.kind) {
    case AppUri::Action::Kind::Open:
        if (!QFileInfo::exists(action.path)) {
            statusBar()->showMessage(tr("%1 doesn't exist").arg(QDir::toNativeSeparators(action.path)), 8000);
            return false;
        }
        followLink(nullptr, action.path, action.anchor, false);
        return true;
    case AppUri::Action::Kind::New: {
        QString path = action.path;
        const bool exists = QFileInfo::exists(path);
        if (exists && !action.append) { // Obsidian keeps the old note: the new one gets a number
            const QFileInfo info(path);
            for (int n = 1; QFileInfo::exists(path); ++n)
                path = info.dir().filePath(QStringLiteral("%1 %2.%3").arg(info.completeBaseName()).arg(n).arg(info.suffix()));
        }
        if (!QFileInfo::exists(path)) {
            QDir().mkpath(QFileInfo(path).absolutePath());
            const FileActions::Result created = FileActions::createFile(path, this);
            if (!created.ok) {
                QMessageBox::warning(this, tr("New Note"), tr("Cannot create %1:\n%2").arg(QDir::toNativeSeparators(path), created.error));
                return false;
            }
        }
        if (!openFile(path))
            return false;
        if (!action.content.isEmpty()) {
            MarkdownEditor *editor = currentEditor();
            const QString text = editor->markdown();
            const QString separator = text.isEmpty() || text.endsWith(u'\n') ? QString() : QStringLiteral("\n");
            editor->applyText(text + separator + action.content);
            save(currentTab());
        }
        m_index->update(path, currentEditor()->markdown());
        return true;
    }
    case AppUri::Action::Kind::Search:
        m_sideBar->show();
        m_sideBar->showPage(m_search);
        m_search->focusSearch(action.query);
        return true;
    case AppUri::Action::Kind::Invalid:
        break;
    }
    statusBar()->showMessage(tr("Not a link MDEditor can open: %1").arg(uri), 8000);
    return false;
}

void MainWindow::restoreSession(const QStringList &files)
{
    // Reopening the session isn't navigation: only the tab shown at the end is a place to go back to.
    ++m_quietHistory;
    const auto record = qScopeGuard([this] {
        --m_quietHistory;
        noteShown();
    });
    QSettings settings;
    const QString folder = settings.value("session/folder").toString();
    // The mount may not be up yet: such items wait for it instead of looking like deleted files. Even
    // checking them here could hang on a mount left behind by a lost connection.
    if (!folder.isEmpty() && m_cloudDrive->contains(folder))
        m_pendingFolder = folder;
    else if (!folder.isEmpty() && QFileInfo(folder).isDir())
        openFolder(folder);

    if (!files.isEmpty()) {
        for (const QString &argument : files) {
            if (AppUri::isAppUri(argument))
                openUri(argument);
            else if (argument.startsWith(QLatin1String("file:"), Qt::CaseInsensitive)) // %U in the menu entry
                openFile(QUrl(argument).toLocalFile());
            else
                openFile(argument);
        }
        m_cloudDrive->start();
        return;
    }

    // Settings → Notes: what opens besides the folder (Obsidian's "Default file to open").
    const AppSettings &app = AppSettings::instance();
    const QString startup = app.startup();
    const QString root = m_index->root();
    if (startup == u"new" || (startup == u"daily" && !root.isEmpty())) {
        if (startup == u"daily")
            QMetaObject::invokeMethod(this, [this] { openDailyNote(); }, Qt::QueuedConnection);
        m_cloudDrive->start();
        return;
    }
    if (startup == u"file" && !root.isEmpty() && !app.startupFile().isEmpty()) {
        const QString path = QDir(root).filePath(app.startupFile());
        if (QFileInfo(path).isFile()) {
            openFile(path);
            m_cloudDrive->start();
            return;
        }
    }

    QVariantMap map;
    for (const QString &key : settings.allKeys()) {
        if (key.startsWith(QLatin1String("session/")))
            map.insert(key.mid(8), settings.value(key));
    }
    openTabs(Layout::fromMap(map));
    m_cloudDrive->start();
}

void MainWindow::openTabs(const Layout &layout)
{
    // The panes first, arranged as they were; each starts with an empty tab that its first file reuses.
    QMap<int, QByteArray> windows; // pane index -> pop-out geometry
    for (const QVariant &window : layout.windows) {
        const QVariantMap map = window.toMap();
        if (const int index = map.value(QStringLiteral("pane")).toInt(); index > 0)
            windows.insert(index, map.value(QStringLiteral("geometry")).toByteArray());
    }
    QList<QTabWidget *> panes{m_panes.front()};
    QList<QTabWidget *> here{m_panes.front()}; // in this window: null for pop-outs
    while (panes.size() < layout.panes.size()) {
        const int index = int(panes.size());
        QTabWidget *pane = windows.contains(index) ? createPopout(windows.value(index)) : createPane();
        addTab(pane);
        panes << pane;
        here << (windows.contains(index) ? nullptr : pane);
    }
    if (panes.size() > 1) {
        arrangePanes(layout.tree, m_paneSplitter, here);
        m_panes = panes;
    }

    // Items on Google Drive wait for the mount unless it's up already (the first pane's only, as before).
    const bool driveUp = m_cloudDrive->state() == CloudDrive::State::Connected;
    for (qsizetype i = 0; i < panes.size(); ++i) {
        for (const QString &path : layout.panes.value(i)) {
            if (!driveUp && m_cloudDrive->contains(path)) {
                if (i == 0)
                    m_pendingFiles << path;
            } else if (QFileInfo::exists(path)) {
                if (EditorTab *tab = openInPane(path, panes[i]); tab && layout.pinned.value(i).contains(path))
                    setPinned(tab, true);
            }
        }
    }
    // A pane none of whose files is left goes (the first one stays).
    for (qsizetype i = panes.size() - 1; i > 0; --i) {
        auto *only = qobject_cast<EditorTab *>(panes[i]->widget(0));
        if (panes[i]->count() == 1 && only && only->isPristine())
            discardTab(only);
    }

    m_pendingCurrent = layout.current;
    QTabWidget *currentPane = panes.value(layout.currentPane);
    if (currentPane && m_panes.contains(currentPane))
        setCurrentPane(currentPane);
    else
        setCurrentPane(m_panes.front());
    if (EditorTab *tab = findTab(layout.current))
        activate(tab);
}

// Opens `path` in `pane`: a copy of its tab in another pane if it's open there, else read from disk.
EditorTab *MainWindow::openInPane(const QString &path, QTabWidget *pane)
{
    setCurrentPane(pane);
    for (EditorTab *tab : allTabs()) {
        if (!RecentFiles::samePath(tab->filePath(), path))
            continue;
        if (paneOf(tab) == pane)
            return tab;
        auto *current = qobject_cast<EditorTab *>(pane->currentWidget());
        EditorTab *copy = current && current->isPristine() ? current : addTab(pane);
        tab->openTwin(copy);
        updateTabTitle(copy);
        return copy;
    }
    return openFile(path) ? findTab(path) : nullptr;
}

void MainWindow::openPendingDriveItems()
{
    if (!m_pendingFolder.isEmpty())
        openFolder(std::exchange(m_pendingFolder, QString()));
    const QStringList files = std::exchange(m_pendingFiles, QStringList());
    for (const QString &path : files) {
        if (QFileInfo::exists(path))
            openFile(path);
    }
    if (EditorTab *tab = findTab(m_pendingCurrent))
        activate(tab);
}
bool MainWindow::openFile(const QString &path)
{
    const QString absolute = QFileInfo(path).absoluteFilePath();
    if (EditorTab *existing = findTab(absolute)) {
        activate(existing);
        noteShown();
        return true;
    }

    EditorTab *current = currentTab();
    EditorTab *tab = current && current->isPristine() ? current : addTab();
    QString error;
    bool binary = false;
    if (!tab->load(absolute, error, &binary)) {
        if (tab != current) {
            if (QTabWidget *pane = paneOf(tab))
                pane->removeTab(pane->indexOf(tab));
            tab->deleteLater();
        }
        if (binary) { // an image, a PDF...: what the system opens it with is more useful than an error
            FileActions::openInDefaultApp(absolute);
            statusBar()->showMessage(tr("%1 is not a text file: opened it in its default application")
                                         .arg(QFileInfo(absolute).fileName()), 8000);
            return false;
        }
        QMessageBox::warning(this, tr("Open File"),
                             tr("Cannot open %1:\n%2").arg(QDir::toNativeSeparators(absolute), error));
        return false;
    }

    activate(tab);
    noteShown(); // a reused empty tab changes its file without a tab change
    recordSnapshot(tab, true); // as it was found, before any edit
    RecentFiles::add(absolute);
    if (m_folderPanel->rootPath().isEmpty())
        openFolder(QFileInfo(absolute).absolutePath());
    m_fileSidebar->selectFile(absolute);
    return true;
}

void MainWindow::openFolder(const QString &path)
{
    m_folderPanel->setRootPath(path);
    RecentFiles::addFolder(path);
    m_fileSidebar->setVisible(true);
    m_fileSidebar->setOpen(FileSidebar::Section::Files, true);
    if (EditorTab *tab = currentTab(); tab && !tab->isUntitled())
        m_fileSidebar->selectFile(tab->filePath());
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    QList<EditorTab *> asked;
    for (EditorTab *tab : allTabs()) {
        if (std::any_of(asked.cbegin(), asked.cend(), [tab](EditorTab *seen) { return seen->twins().contains(tab); }))
            continue; // the same file, already saved or discarded
        asked << tab;
        if (!maybeSave(tab)) {
            event->ignore();
            return;
        }
    }

    const Layout layout = captureLayout();
    QSettings settings;
    settings.setValue("window/geometry", saveGeometry());
    settings.setValue("window/splitter", layout.splitter);
    settings.setValue("window/folderPanel", layout.folderPanel);
    m_fileSidebar->saveLayout();
    settings.setValue("window/sideBar", layout.sideBar);
    settings.setValue("window/sidePage", layout.sidePage);
    settings.remove(QStringLiteral("session"));
    const QVariantMap session = layout.toMap();
    for (auto it = session.cbegin(); it != session.cend(); ++it) {
        if (it.key() != u"folderPanel" && it.key() != u"sideBar" && it.key() != u"sidePage" && it.key() != u"splitter")
            settings.setValue(QStringLiteral("session/") + it.key(), it.value()); // those four are window/ keys
    }
    for (PopoutWindow *window : popouts())
        window->hide();
    event->accept();
}

MainWindow::Layout MainWindow::captureLayout() const
{
    const auto filesOf = [](QTabWidget *pane, bool pinnedOnly) {
        QStringList files;
        for (int i = 0; i < pane->count(); ++i) {
            const auto *tab = qobject_cast<EditorTab *>(pane->widget(i));
            if (tab && !tab->isUntitled() && (!pinnedOnly || tab->isPinned()))
                files << tab->filePath();
        }
        return files;
    };
    Layout layout;
    for (QTabWidget *pane : m_panes) {
        layout.panes << filesOf(pane, false);
        layout.pinned << filesOf(pane, true);
    }
    layout.panes.front() << m_pendingFiles; // the drive didn't connect: keep them for the next time
    layout.tree = paneTree(m_paneSplitter);
    for (PopoutWindow *window : popouts()) {
        layout.windows << QVariantMap{{QStringLiteral("pane"), int(m_panes.indexOf(window->pane()))},
                                      {QStringLiteral("geometry"), window->saveGeometry()}};
    }
    layout.current = currentTab()->filePath();
    layout.currentPane = int(m_panes.indexOf(m_tabs));
    layout.folder = m_pendingFolder.isEmpty() ? m_folderPanel->rootPath() : m_pendingFolder;
    layout.splitter = m_splitter->saveState();
    layout.folderPanel = m_fileSidebar->isVisible();
    layout.sideBar = m_sideBar->isVisible();
    layout.sidePage = m_sideBar->currentPage()->objectName();
    return layout;
}

// --- Workspaces (Obsidian's core plugin): named layouts of tabs, panes and panels ------------------

QVariantMap MainWindow::Layout::toMap() const
{
    QVariantList paneList, pinnedList;
    for (const QStringList &files : panes)
        paneList << files;
    for (const QStringList &files : pinned)
        pinnedList << files;
    return {{QStringLiteral("panes"), paneList},           {QStringLiteral("pinnedPanes"), pinnedList},
            {QStringLiteral("paneTree"), tree},            {QStringLiteral("currentPane"), currentPane},
            {QStringLiteral("windows"), windows},
            {QStringLiteral("files"), panes.value(0)}, // read by older versions
            {QStringLiteral("current"), current},          {QStringLiteral("folder"), folder},
            {QStringLiteral("splitter"), splitter},        {QStringLiteral("folderPanel"), folderPanel},
            {QStringLiteral("sideBar"), sideBar},          {QStringLiteral("sidePage"), sidePage}};
}

MainWindow::Layout MainWindow::Layout::fromMap(const QVariantMap &map)
{
    Layout layout;
    if (map.contains(QStringLiteral("panes"))) {
        for (const QVariant &files : map.value(QStringLiteral("panes")).toList())
            layout.panes << files.toStringList();
        for (const QVariant &files : map.value(QStringLiteral("pinnedPanes")).toList())
            layout.pinned << files.toStringList();
        layout.tree = map.value(QStringLiteral("paneTree")).toMap();
        layout.windows = map.value(QStringLiteral("windows")).toList();
        layout.currentPane = map.value(QStringLiteral("currentPane")).toInt();
    } else { // saved by a version with at most two panes
        layout.panes << map.value(QStringLiteral("files")).toStringList();
        layout.pinned << map.value(QStringLiteral("pinned")).toStringList();
        const QStringList second = map.value(QStringLiteral("files2")).toStringList();
        if (!second.isEmpty()) {
            layout.panes << second;
            layout.pinned << map.value(QStringLiteral("pinned2")).toStringList();
            layout.tree = {{QStringLiteral("vertical"), map.value(QStringLiteral("splitVertical")).toBool()},
                           {QStringLiteral("items"), QVariantList{0, 1}}};
        }
    }
    if (layout.panes.isEmpty())
        layout.panes << QStringList();
    layout.current = map.value(QStringLiteral("current")).toString();
    layout.folder = map.value(QStringLiteral("folder")).toString();
    layout.splitter = map.value(QStringLiteral("splitter")).toByteArray();
    layout.folderPanel = map.value(QStringLiteral("folderPanel"), true).toBool();
    layout.sideBar = map.value(QStringLiteral("sideBar")).toBool();
    layout.sidePage = map.value(QStringLiteral("sidePage")).toString();
    return layout;
}

QStringList MainWindow::workspaces()
{
    QStringList names = QSettings().value(QLatin1String(workspacesKey)).toMap().keys();
    names.sort(Qt::CaseInsensitive);
    return names;
}

void MainWindow::saveWorkspace(const QString &name)
{
    QSettings settings;
    QVariantMap all = settings.value(QLatin1String(workspacesKey)).toMap();
    all.insert(name, captureLayout().toMap());
    settings.setValue(QLatin1String(workspacesKey), all);
    m_workspace = name;
    statusBar()->showMessage(tr("Saved the workspace “%1”").arg(name), 5000);
}

void MainWindow::deleteWorkspace(const QString &name)
{
    QSettings settings;
    QVariantMap all = settings.value(QLatin1String(workspacesKey)).toMap();
    all.remove(name);
    settings.setValue(QLatin1String(workspacesKey), all);
    if (m_workspace == name)
        m_workspace.clear();
}

bool MainWindow::loadWorkspace(const QString &name)
{
    const QVariantMap all = QSettings().value(QLatin1String(workspacesKey)).toMap();
    if (!all.contains(name))
        return false;
    const Layout layout = Layout::fromMap(all.value(name).toMap());

    // The open tabs go first, asking about unsaved changes like closing the window does.
    QList<EditorTab *> asked;
    for (EditorTab *tab : allTabs()) {
        if (std::any_of(asked.cbegin(), asked.cend(), [tab](EditorTab *seen) { return seen->twins().contains(tab); }))
            continue;
        asked << tab;
        if (!maybeSave(tab))
            return false;
    }
    for (EditorTab *tab : allTabs())
        discardTab(tab); // the last one leaves an empty tab behind, which the first file reuses
    m_pendingFiles.clear();

    rememberPosition();
    ++m_quietHistory;
    const auto record = qScopeGuard([this] {
        --m_quietHistory;
        noteShown(true);
    });
    m_splitter->restoreState(layout.splitter);
    m_fileSidebar->setVisible(layout.folderPanel);
    m_sideBar->setVisible(layout.sideBar);
    if (QWidget *page = m_sideBar->findChild<QWidget *>(layout.sidePage))
        m_sideBar->showPage(page);
    if (!layout.folder.isEmpty() && m_cloudDrive->contains(layout.folder)
        && m_cloudDrive->state() != CloudDrive::State::Connected)
        m_pendingFolder = layout.folder;
    else if (!layout.folder.isEmpty() && QFileInfo(layout.folder).isDir())
        openFolder(layout.folder);
    openTabs(layout);
    m_workspace = name;
    statusBar()->showMessage(tr("Opened the workspace “%1”").arg(name), 5000);
    return true;
}

void MainWindow::populateWorkspacesMenu()
{
    m_workspacesMenu->clear();
    m_workspacesMenu->addAction(tr("&Save Workspace…"), this, [this] {
        QMetaObject::invokeMethod(this, [this] {
            bool ok = false;
            const QString name = QInputDialog::getText(this, tr("Save Workspace"), tr("Workspace name:"),
                                                       QLineEdit::Normal, m_workspace, &ok).trimmed();
            if (!ok || name.isEmpty())
                return;
            if (workspaces().contains(name) && name != m_workspace
                && QMessageBox::question(this, tr("Save Workspace"), tr("Replace the workspace “%1”?").arg(name))
                       != QMessageBox::Yes)
                return;
            saveWorkspace(name);
        }, Qt::QueuedConnection);
    });
    const QStringList names = workspaces();
    if (names.isEmpty())
        return;
    m_workspacesMenu->addSeparator();
    for (const QString &name : names) {
        QAction *open = m_workspacesMenu->addAction(QString(name).replace(u'&', QStringLiteral("&&")), this, [this, name] {
            QMetaObject::invokeMethod(this, [this, name] { loadWorkspace(name); }, Qt::QueuedConnection);
        });
        open->setCheckable(true);
        open->setChecked(name == m_workspace);
    }
    m_workspacesMenu->addSeparator();
    QMenu *remove = m_workspacesMenu->addMenu(tr("&Delete Workspace"));
    for (const QString &name : names)
        remove->addAction(QString(name).replace(u'&', QStringLiteral("&&")), this, [this, name] { deleteWorkspace(name); });
}
void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    QStringList paths;
    for (const QUrl &url : event->mimeData()->urls()) {
        if (url.isLocalFile())
            paths << url.toLocalFile();
    }
    openFiles(paths);
}

// Middle click closes a tab.
bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonRelease) {
        for (QTabWidget *pane : std::as_const(m_panes)) {
            if (watched != pane->tabBar())
                continue;
            const auto *mouse = static_cast<QMouseEvent *>(event);
            const int index = pane->tabBar()->tabAt(mouse->position().toPoint());
            if (mouse->button() == Qt::MiddleButton && index >= 0) {
                auto *tab = qobject_cast<EditorTab *>(pane->widget(index));
                if (tab && !tab->isPinned())
                    closeTab(tab);
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}
EditorTab *MainWindow::currentTab() const
{
    return qobject_cast<EditorTab *>(m_tabs->currentWidget());
}

QList<EditorTab *> MainWindow::allTabs() const
{
    QList<EditorTab *> tabs;
    for (QTabWidget *pane : m_panes) {
        for (int i = 0; i < pane->count(); ++i) {
            if (auto *tab = qobject_cast<EditorTab *>(pane->widget(i)))
                tabs << tab;
        }
    }
    return tabs;
}

QTabWidget *MainWindow::paneOf(const EditorTab *tab) const
{
    for (QTabWidget *pane : m_panes) {
        if (pane->indexOf(const_cast<EditorTab *>(tab)) >= 0)
            return pane;
    }
    return nullptr;
}

void MainWindow::setCurrentPane(QTabWidget *pane)
{
    if (!pane || pane == m_tabs)
        return;
    m_tabs = pane;
    updateWindowTitle();
    updateMarkdownActions();
    updateEncodingButton();
    noteShown();
}

void MainWindow::activate(EditorTab *tab)
{
    QTabWidget *pane = paneOf(tab);
    if (!pane)
        return;
    setCurrentPane(pane);
    pane->setCurrentWidget(tab);
    if (QWidget *window = pane->window(); window != this && window->isVisible() && !window->isActiveWindow()) {
        window->raise();
        window->activateWindow();
    }
    tab->setFocus();
}

QSplitter *MainWindow::createSplitter(Qt::Orientation orientation)
{
    auto *splitter = new QSplitter(orientation);
    splitter->setChildrenCollapsible(false);
    return splitter;
}

// {"vertical": bool, "sizes": [int], "items": [pane index (int) or a nested map]}
QVariantMap MainWindow::paneTree(QSplitter *splitter) const
{
    QVariantList items, sizes;
    for (int i = 0; i < splitter->count(); ++i) {
        QWidget *child = splitter->widget(i);
        if (auto *nested = qobject_cast<QSplitter *>(child))
            items << paneTree(nested);
        else if (auto *pane = qobject_cast<QTabWidget *>(child); pane && m_panes.contains(pane))
            items << int(m_panes.indexOf(pane));
    }
    for (const int size : splitter->sizes())
        sizes << size;
    return {{QStringLiteral("vertical"), splitter->orientation() == Qt::Vertical},
            {QStringLiteral("sizes"), sizes},
            {QStringLiteral("items"), items}};
}

// Puts `panes` into `splitter` as `tree` says; panes the tree doesn't place go at the end (a damaged setting).
void MainWindow::arrangePanes(const QVariantMap &tree, QSplitter *splitter, const QList<QTabWidget *> &panes)
{
    QList<QTabWidget *> placed;
    std::function<void(const QVariantMap &, QSplitter *)> place = [&](const QVariantMap &node, QSplitter *into) {
        into->setOrientation(node.value(QStringLiteral("vertical")).toBool() ? Qt::Vertical : Qt::Horizontal);
        for (const QVariant &item : node.value(QStringLiteral("items")).toList()) {
            if (item.typeId() == QMetaType::QVariantMap) {
                QSplitter *nested = createSplitter(Qt::Horizontal);
                into->addWidget(nested);
                place(item.toMap(), nested);
            } else if (QTabWidget *pane = panes.value(item.toInt()); pane && !placed.contains(pane)) {
                into->addWidget(pane); // moves it if it's in the splitter already
                placed << pane;
            }
        }
        QList<int> sizes;
        for (const QVariant &size : node.value(QStringLiteral("sizes")).toList())
            sizes << size.toInt();
        if (sizes.size() == into->count())
            into->setSizes(sizes);
    };
    place(tree, splitter);
    for (QTabWidget *pane : panes) {
        if (pane && !placed.contains(pane))
            splitter->addWidget(pane);
    }
}

QTabWidget *MainWindow::createPane()
{
    auto *pane = new QTabWidget; // put in its splitter by the caller (insertPane, arrangePanes)
    pane->setDocumentMode(true);
    pane->setMovable(true);
    pane->tabBar()->setElideMode(Qt::ElideMiddle);
    pane->tabBar()->setDrawBase(false);
    pane->tabBar()->setExpanding(false);
    pane->tabBar()->installEventFilter(this);
    pane->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(pane->tabBar(), &QWidget::customContextMenuRequested, this,
            [this, pane](const QPoint &pos) { showTabMenu(pane, pos); });
    // The tab bar takes no focus: a click on a tab of the other pane makes that pane current.
    connect(pane, &QTabWidget::tabBarClicked, this, [this, pane](int index) {
        setCurrentPane(pane);
        if (QWidget *tab = pane->widget(index))
            tab->setFocus();
    });
    connect(pane, &QTabWidget::currentChanged, this, [this, pane] {
        if (pane != m_tabs)
            return;
        updateWindowTitle();
        updateMarkdownActions();
        updateEncodingButton();
        if (EditorTab *tab = currentTab()) {
            if (!tab->isUntitled())
                m_fileSidebar->selectFile(tab->filePath());
            tab->setFocus();
        }
        noteShown();
    });
    if (m_panes.isEmpty())
        m_paneSplitter->addWidget(pane);
    m_panes << pane; // the caller puts it in place (insertPane)
    pane->setStyleSheet(m_panes.front()->styleSheet()); // styled like the first
    return pane;
}

QTabWidget *MainWindow::createPopout(const QByteArray &geometry)
{
    QTabWidget *pane = createPane();
    auto *window = new PopoutWindow(pane, this);
    // The menu commands' shortcuts work in there too: a window shortcut fires in every window its action is in.
    std::function<void(QMenu *)> collect = [&](QMenu *menu) {
        for (QAction *action : menu->actions()) {
            if (action->menu())
                collect(action->menu());
            else if (!action->isSeparator() && !action->shortcuts().isEmpty())
                window->addAction(action);
        }
    };
    for (QAction *top : menuBar()->actions()) {
        if (top->menu() && top->menu() != m_pluginsMenu)
            collect(top->menu());
    }
    const QPointer<PopoutWindow> guard(window);
    connect(window, &PopoutWindow::closeRequested, this, [this, guard] {
        QMetaObject::invokeMethod(this, [this, guard] {
            if (guard)
                closePopout(guard);
        }, Qt::QueuedConnection);
    });
    connect(pane, &QTabWidget::currentChanged, window, [window, pane] {
        if (auto *tab = qobject_cast<EditorTab *>(pane->currentWidget()))
            window->setWindowTitle(QStringLiteral("%1 - MDEditor").arg(tab->displayName()));
    });
    if (geometry.isEmpty() || !window->restoreGeometry(geometry))
        window->move(pos() + QPoint(60, 60));
    window->show();
    return pane;
}

PopoutWindow *MainWindow::popoutOf(QTabWidget *pane) const
{
    return pane ? qobject_cast<PopoutWindow *>(pane->window()) : nullptr;
}

QList<PopoutWindow *> MainWindow::popouts() const
{
    QList<PopoutWindow *> windows;
    for (QTabWidget *pane : m_panes) {
        if (PopoutWindow *window = popoutOf(pane))
            windows << window;
    }
    return windows;
}

bool MainWindow::closePopout(PopoutWindow *window)
{
    QTabWidget *pane = window->pane();
    while (pane->count() > 0) {
        if (!closeTab(qobject_cast<EditorTab *>(pane->widget(0)))) // Cancel keeps the rest
            return false;
    }
    return true;
}

void MainWindow::moveToNewWindow(EditorTab *tab)
{
    if (!paneOf(tab))
        return;
    QTabWidget *pane = createPopout();
    moveToPane(tab, pane);
    activate(tab);
}

void MainWindow::openInNewWindow(EditorTab *tab)
{
    if (!paneOf(tab))
        return;
    QTabWidget *pane = createPopout();
    EditorTab *copy = addTab(pane);
    if (!tab->isUntitled())
        tab->openTwin(copy);
    updateTabTitle(copy);
    activate(copy);
}

// Puts `pane` beside `next`: in its splitter when that runs the same way, else in a new one in its place.
void MainWindow::insertPane(QTabWidget *pane, QTabWidget *next, Qt::Orientation orientation)
{
    auto *parent = qobject_cast<QSplitter *>(next->parentWidget());
    const int index = parent->indexOf(next);
    QList<int> sizes = parent->sizes();
    const int size = sizes.value(index, orientation == Qt::Horizontal ? next->width() : next->height());
    m_panes.removeOne(pane);
    m_panes.insert(m_panes.indexOf(next) + 1, pane);
    if (parent->count() == 1 || parent->orientation() == orientation) {
        parent->setOrientation(orientation);
        parent->insertWidget(index + 1, pane);
        if (sizes.size() == parent->count() - 1) {
            sizes[index] = size - size / 2;
            sizes.insert(index + 1, size / 2);
            parent->setSizes(sizes);
        }
        return;
    }
    QSplitter *split = createSplitter(orientation);
    parent->replaceWidget(index, split);
    split->addWidget(next);
    split->addWidget(pane);
    parent->setSizes(sizes);
    const int across = orientation == Qt::Horizontal ? next->width() : next->height();
    split->setSizes({across - across / 2, across / 2});
}

void MainWindow::splitTab(EditorTab *tab, Qt::Orientation orientation)
{
    if (!tab)
        return;
    QTabWidget *source = paneOf(tab);
    if (!source)
        return;
    // Like Obsidian: every split makes a new pane next to this one, in this pane's direction or across it.
    QTabWidget *target = createPane();
    insertPane(target, source, orientation);
    EditorTab *copy = addTab(target);
    tab->openTwin(copy);
    activate(copy);
}

void MainWindow::moveToOtherPane(EditorTab *tab)
{
    QTabWidget *source = paneOf(tab);
    if (!source || m_panes.size() < 2)
        return;
    // The next pane, as the panes are ordered (left to right, top to bottom as they were made).
    moveToPane(tab, m_panes.at((m_panes.indexOf(source) + 1) % m_panes.size()));
}

void MainWindow::moveToPane(EditorTab *tab, QTabWidget *target)
{
    QTabWidget *source = paneOf(tab);
    if (!source || !target || source == target)
        return;
    for (EditorTab *twin : tab->twins()) {
        if (paneOf(twin) == target) { // already there: this copy goes
            tab->unlinkTwin();
            discardTab(tab);
            activate(twin);
            return;
        }
    }
    // Reparenting keeps the editor, its undo history and cursor.
    TabCloseButton *button = qobject_cast<TabCloseButton *>(source->tabBar()->tabButton(source->indexOf(tab), QTabBar::RightSide));
    source->removeTab(source->indexOf(tab));
    const int index = target->addTab(tab, tab->displayName());
    installTabButton(target, index, tab);
    if (button)
        button->deleteLater();
    updateTabTitle(tab);
    activate(tab);
    removePaneIfEmpty(source);
}

// The window keeps one pane with at least one tab; an empty second pane goes.
void MainWindow::removePaneIfEmpty(QTabWidget *pane)
{
    if (!pane || pane->count() > 0)
        return;
    if (PopoutWindow *window = popoutOf(pane)) { // a pop-out goes with its last tab
        m_panes.removeOne(pane);
        if (m_tabs == pane)
            m_tabs = nullptr;
        setCurrentPane(m_panes.front());
        window->hide();
        window->deleteLater();
        activateWindow();
        if (EditorTab *tab = currentTab())
            tab->setFocus();
        return;
    }
    const auto here = [this](QTabWidget *candidate) { return !popoutOf(candidate); };
    if (std::count_if(m_panes.cbegin(), m_panes.cend(), here) == 1) { // the last pane of this window stays
        addTab(pane);
        return;
    }
    const qsizetype index = m_panes.indexOf(pane);
    m_panes.removeOne(pane);
    if (m_tabs == pane)
        m_tabs = nullptr;
    QTabWidget *next = m_panes.value(std::max<qsizetype>(0, index - 1));
    setCurrentPane(popoutOf(next) ? m_panes.front() : next);
    // This window's panes come first (the first one holds the corner buttons), pop-outs after them.
    std::stable_partition(m_panes.begin(), m_panes.end(), here);
    if (QWidget *corner = pane->cornerWidget(Qt::TopRightCorner)) {
        // The table and symbol buttons live in the first pane; keep them when it closes.
        corner->setParent(m_panes.front());
        m_panes.front()->setCornerWidget(corner, Qt::TopRightCorner);
        corner->show();
    }
    // Out of its splitter now; a splitter left with one child gives its place to that child.
    auto *parent = qobject_cast<QSplitter *>(pane->parentWidget());
    pane->hide();
    pane->setParent(nullptr);
    pane->deleteLater();
    while (parent && parent != m_paneSplitter && parent->count() == 1) {
        auto *grand = qobject_cast<QSplitter *>(parent->parentWidget());
        grand->replaceWidget(grand->indexOf(parent), parent->widget(0));
        parent->hide();
        parent->setParent(nullptr);
        parent->deleteLater();
        parent = grand;
    }
    // The root keeps a single nested splitter's children itself.
    if (m_paneSplitter->count() == 1) {
        if (auto *nested = qobject_cast<QSplitter *>(m_paneSplitter->widget(0))) {
            m_paneSplitter->setOrientation(nested->orientation());
            const QList<int> sizes = nested->sizes();
            while (nested->count() > 0)
                m_paneSplitter->addWidget(nested->widget(0));
            m_paneSplitter->setSizes(sizes);
            nested->hide();
            nested->setParent(nullptr);
            nested->deleteLater();
        }
    }
    if (EditorTab *tab = currentTab())
        tab->setFocus();
}
MarkdownEditor *MainWindow::currentEditor() const
{
    return currentTab()->editor();
}

MarkdownEditor *MainWindow::markdownEditor() const
{
    MarkdownEditor *editor = currentTab() ? currentEditor() : nullptr;
    return editor && editor->markdownMode() ? editor : nullptr;
}

EditorTab *MainWindow::findTab(const QString &path) const
{
    if (path.isEmpty())
        return nullptr;
    EditorTab *found = nullptr;
    for (EditorTab *tab : allTabs()) {
        if (RecentFiles::samePath(tab->filePath(), path)) {
            if (paneOf(tab) == m_tabs)
                return tab;
            found = found ? found : tab;
        }
    }
    return found;
}
EditorTab *MainWindow::addTab(QTabWidget *pane)
{
    if (!pane)
        pane = m_tabs;
    auto *tab = new EditorTab(pane);
    tab->editor()->setBaseDirectory(m_index->root());
    connect(tab, &EditorTab::stateChanged, this, [this, tab] {
        updateTabTitle(tab);
        if (tab == currentTab()) {
            updateWindowTitle();
            updateEncodingButton();
            m_backlinks->setNote(tab->filePath()); // loaded into the empty tab, renamed, saved as
            updateBacklinkCount();
        }
    });
    connect(tab, &EditorTab::baseShown, m_baseRefresh, qOverload<>(&QTimer::start));
    connect(tab->editor(), &MarkdownEditor::sourceModeChanged, this, [this, tab] {
        if (tab == currentTab())
            updateEncodingButton();
    });
    connect(tab->editor(), &MarkdownEditor::markdownModeChanged, this, [this, tab] {
        if (tab == currentTab())
            updateEncodingButton();
    });
    connect(tab, &EditorTab::canvasCardToFile, this, [this, guard = QPointer<EditorTab>(tab)](const QString &id, const QString &name,
                                                                                              const QString &text) {
        if (!guard || !guard->canvasView())
            return;
        // Next to where new notes go; a free name.
        const QDir folder(newNoteFolder());
        QString path = folder.filePath(name + QStringLiteral(".md"));
        for (int n = 1; QFileInfo::exists(path); ++n)
            path = folder.filePath(QStringLiteral("%1 %2.md").arg(name).arg(n));
        const QByteArray data = text.toUtf8();
        const auto written = runAndWait([path, data] { return Document::write(path, data); }, tr("Writing %1…").arg(name), this);
        if (!written || !written->ok) {
            QMessageBox::warning(this, tr("Convert to File"),
                                 tr("Cannot create %1:\n%2").arg(QDir::toNativeSeparators(path), written ? written->error : QString()));
            return;
        }
        m_index->update(path, text);
        guard->canvasView()->convertToFile(id, path);
        statusBar()->showMessage(tr("Created %1").arg(QFileInfo(path).fileName()), 5000);
    });
    connect(tab, &EditorTab::propertyEditRequested, this,
            [this](const QString &path, const QString &key, const QString &value, bool list) {
                std::vector<std::u16string> values;
                if (list) {
                    for (const QString &item : value.split(u',', Qt::SkipEmptyParts))
                        values.push_back(item.trimmed().toStdU16String());
                } else {
                    values.push_back(value.toStdU16String());
                }
                const QStringList failed = changeNotes({{path, [key, values, list](const QString &text) -> std::optional<QString> {
                    return QString::fromStdU16String(md::setProperty(text.toStdU16String(), key.toStdU16String(), values, list, true));
                }}});
                if (!failed.isEmpty())
                    QMessageBox::warning(this, tr("Change Property"), failed.join(u'\n'));
                m_baseRefresh->start();
            });
    connect(tab, &EditorTab::openFileRequested, this, [this, tab](const QString &path, const QString &anchor) {
        followLink(tab, path, anchor, false);
    });
    connect(tab, &EditorTab::stateChanged, this, [this, tab] {
        // A canvas's file cards start at the open folder (Obsidian's vault root) when it's in there.
        if (CanvasView *canvas = tab->canvasView()) {
            const QString root = m_index->root();
            const QString folder = QFileInfo(tab->filePath()).absolutePath();
            const bool inside = !root.isEmpty() && !QDir(root).relativeFilePath(folder).startsWith(QStringLiteral(".."));
            canvas->setRootFolder(inside ? root : folder);
        }
    });
    connect(tab->editor(), &MarkdownEditor::linkRequested, this,
            [this, tab](const QString &path, const QString &anchor, bool toTheRight, bool newName) {
                followLink(tab, path, anchor, toTheRight, newName);
            });
    connect(tab->editor(), &MarkdownEditor::revealRequested, this, &MainWindow::revealInFolderPanel);
    connect(tab->editor(), &MarkdownEditor::renameHeadingRequested, this, [this, tab](int block) {
        const QTextBlock line = tab->editor()->document()->findBlockByNumber(block);
        const md::NoteScan scan = md::scanNote(tab->editor()->document()->toPlainText().toStdU16String());
        QString current;
        for (const md::Heading &heading : scan.headings) {
            if (heading.line == block)
                current = QString::fromStdU16String(heading.text);
        }
        if (!line.isValid() || current.isEmpty())
            return;
        bool ok = false;
        const QString text = QInputDialog::getText(this, tr("Rename Heading"), tr("Heading:"), QLineEdit::Normal, current, &ok)
                                 .trimmed();
        if (ok && !text.isEmpty() && text != current)
            renameHeading(tab, block, text);
    });
    connect(tab->editor(), &MarkdownEditor::renameRequested, this, &MainWindow::renameFile);
    connect(tab->editor(), &MarkdownEditor::deleteFileRequested, this, &MainWindow::deletePath);
    connect(tab, &EditorTab::readerLinkClicked, tab, [tab](const QString &target) { tab->editor()->openLink(target); });
    connect(tab, &EditorTab::renameRequested, this, [this, tab](const QString &name) {
        // Queued: the rename may ask about links, and the title field is still finishing its edit.
        QMetaObject::invokeMethod(this, [this, guard = QPointer<EditorTab>(tab), name] {
            if (guard && !guard->isUntitled())
                renamePath(guard->filePath(), name);
        }, Qt::QueuedConnection);
    });
    connect(tab->editor(), &MarkdownEditor::searchRequested, this, [this](const QString &text) {
        m_sideBar->show();
        m_sideBar->showPage(m_search);
        m_search->focusSearch(text);
    });
    connect(tab->editor(), &QPlainTextEdit::selectionChanged, this, [this, tab] {
        if (tab == currentTab())
            updateWordCount();
    });
    connect(tab->editor()->document(), &QTextDocument::contentsChanged, this, [this, tab] {
        if (tab == currentTab())
            updateWordCount();
    });
    connect(tab->editor(), &MarkdownEditor::filesDropped, this, &MainWindow::openFiles);
    connect(tab->editor(), &MarkdownEditor::markdownModeChanged, this, [this, tab] {
        if (tab == currentTab())
            updateMarkdownActions();
    });
    connect(tab->editor(), &MarkdownEditor::insertTableRequested, this,
            [this](const QPoint &globalPos) { showTablePicker(globalPos, false); });
    connect(tab->editor(), &MarkdownEditor::insertTemplateRequested, this, [this, tab] {
        QPointer<MarkdownEditor> editor = tab->editor();
        QMetaObject::invokeMethod(this, [this, editor] {
            if (editor)
                insertTemplate(editor);
        }, Qt::QueuedConnection);
    });
    connect(tab->editor(), &MarkdownEditor::insertSymbolRequested, this, [this] {
        if (!m_symbolPicker || !m_symbolPicker->isVisible())
            toggleSymbolPicker();
    });
    connect(tab->editor(), &MarkdownEditor::statusMessage, this,
            [this](const QString &message) { statusBar()->showMessage(message, 8000); });
    connect(tab, &EditorTab::statusMessage, this,
            [this](const QString &message) { statusBar()->showMessage(message, 8000); });

    const int index = pane->addTab(tab, QString());
    installTabButton(pane, index, tab);

    setCurrentPane(pane);
    pane->setCurrentIndex(index);
    updateTabTitle(tab);
    updateWindowTitle();
    tab->setFocus();
    return tab;
}

void MainWindow::installTabButton(QTabWidget *pane, int index, EditorTab *tab)
{
    auto *button = new TabCloseButton(pane->tabBar());
    button->setPinned(tab->isPinned());
    connect(button, &TabCloseButton::clicked, this, [this, tab] {
        if (tab->isPinned())
            setPinned(tab, false);
        else
            closeTab(tab);
    });
    pane->tabBar()->setTabButton(index, QTabBar::RightSide, button);
}

void MainWindow::setPinned(EditorTab *tab, bool pinned)
{
    QTabWidget *pane = paneOf(tab);
    if (!pane)
        return;
    tab->setPinned(pinned);
    if (auto *button = qobject_cast<TabCloseButton *>(pane->tabBar()->tabButton(pane->indexOf(tab), QTabBar::RightSide)))
        button->setPinned(pinned);
}

// The window always keeps at least one tab. An explicit close closes a pinned tab too.
bool MainWindow::closeTab(EditorTab *tab)
{
    QTabWidget *pane = paneOf(tab);
    if (!pane)
        return false;
    // A twin keeps the changes: only the last view of a file asks about them.
    if (!tab->twin() && !maybeSave(tab))
        return false;
    if (!tab->isUntitled()) {
        m_closedTabs.append({tab->filePath(), tab->editor()->textCursor().position(), int(m_panes.indexOf(pane)),
                             tab->isPinned()});
        if (m_closedTabs.size() > maxClosedTabs)
            m_closedTabs.removeFirst();
        if (m_reopenAction)
            m_reopenAction->setEnabled(true);
    }
    tab->unlinkTwin();
    pane->removeTab(pane->indexOf(tab));
    tab->deleteLater();
    removePaneIfEmpty(pane);
    return true;
}
void MainWindow::newFile()
{
    addTab();
}

void MainWindow::openFileDialog()
{
    const QStringList paths = QFileDialog::getOpenFileNames(this, tr("Open File"), dialogDirectory(), openFilter);
    for (const QString &path : paths)
        openFile(path);
}

void MainWindow::connectFolderTree(FolderPanel *panel)
{
    connect(panel, &FolderPanel::fileActivated, this, &MainWindow::openFile);
    connect(panel, &FolderPanel::renameRequested, this, &MainWindow::renamePath);
    connect(panel, &FolderPanel::deleteRequested, this, &MainWindow::deletePath);
    connect(panel, &FolderPanel::duplicateRequested, this, &MainWindow::duplicateFile);
    connect(panel, &FolderPanel::newNoteRequested, this, &MainWindow::newNote);
    connect(panel, &FolderPanel::newCanvasRequested, this, &MainWindow::newCanvas);
    connect(panel, &FolderPanel::newBaseRequested, this, &MainWindow::newBase);
    connect(panel, &FolderPanel::newFolderRequested, this, &MainWindow::newFolder);
    connect(panel, &FolderPanel::rootRequested, this, &MainWindow::openFolder); // into Files
    connect(panel, &FolderPanel::moveRequested, this, &MainWindow::movePath);
    connect(panel, &FolderPanel::moveManyRequested, this, &MainWindow::moveMany);
    connect(panel, &FolderPanel::deleteManyRequested, this, &MainWindow::deleteMany);
    connect(panel, &FolderPanel::searchInFolderRequested, this, [this](const QString &folder) {
        m_sideBar->show();
        m_sideBar->showPage(m_search);
        m_search->setScope(folder);
        m_search->focusSearch();
    });
}

QString MainWindow::vault() const
{
    const QString path = AppSettings::instance().value(QStringLiteral("vault/path")).toString();
    return path.isEmpty() ? QString() : QDir(path).absolutePath();
}

void MainWindow::setVault(const QString &path)
{
    AppSettings::instance().setValue(QStringLiteral("vault/path"), path.isEmpty() ? QString() : QDir(path).absolutePath());
    m_fileSidebar->setVaultRoot(vault());
    if (!path.isEmpty()) {
        m_fileSidebar->setVisible(true);
        m_fileSidebar->setOpen(FileSidebar::Section::Vault, true);
        RecentFiles::addFolder(path);
    }
    updateIndexRoot();
}

void MainWindow::updateIndexRoot()
{
    const QString root = vault().isEmpty() ? m_folderPanel->rootPath() : vault();
    if (m_index->root() != root)
        m_index->setRoot(root);
    MarkdownEditor::setNotesRoot(root);
    m_fileSidebar->favorites()->setRoot(root);
}

void MainWindow::openVaultDialog()
{
    const QString start = vault().isEmpty() ? dialogDirectory() : vault();
    const QString path = QFileDialog::getExistingDirectory(this, tr("Open Vault"), start);
    if (!path.isEmpty())
        setVault(path);
}

void MainWindow::openFolderDialog()
{
    const QString path = QFileDialog::getExistingDirectory(this, tr("Open Folder"), dialogDirectory());
    if (!path.isEmpty())
        openFolder(path);
}

void MainWindow::openFiles(const QStringList &paths)
{
    for (const QString &path : paths) {
        if (QFileInfo(path).isDir())
            openFolder(path);
        else
            openFile(path);
    }
}

bool MainWindow::save(EditorTab *tab)
{
    return tab->isUntitled() ? saveAs(tab) : saveTo(tab, tab->filePath());
}

bool MainWindow::saveAs(EditorTab *tab)
{
    activate(tab);
    QString path = QFileDialog::getSaveFileName(this, tr("Save As"), dialogDirectory(), saveFilter);
    if (path.isEmpty())
        return false;
    if (QFileInfo(path).suffix().isEmpty())
        path += QStringLiteral(".md");
    return saveTo(tab, path);
}

bool MainWindow::saveTo(EditorTab *tab, const QString &path, bool overwrite)
{
    QString error;
    const EditorTab::SaveResult result = tab->save(path, error, overwrite);
    if (result == EditorTab::SaveResult::Conflict)
        return resolveConflict(tab, path);
    if (result == EditorTab::SaveResult::Unencodable) {
        activate(tab);
        QMessageBox box(QMessageBox::Warning, tr("Save File"),
                        tr("%1 Saving in that encoding would lose them.\n\nSave %2 as UTF-8 instead?")
                            .arg(error, tab->displayName()),
                        QMessageBox::Cancel, this);
        QPushButton *utf8 = box.addButton(tr("Save as UTF-8"), QMessageBox::AcceptRole);
        box.setDefaultButton(utf8);
        box.exec();
        if (box.clickedButton() != utf8)
            return false;
        tab->setEncoding(Encodings::utf8, false);
        return saveTo(tab, path, overwrite);
    }
    if (result == EditorTab::SaveResult::Failed) {
        QMessageBox::warning(this, tr("Save File"),
                             tr("Cannot save %1:\n%2").arg(QDir::toNativeSeparators(path), error));
        return false;
    }
    RecentFiles::add(tab->filePath());
    m_index->update(tab->filePath(), tab->editor()->markdown());
    m_fileSidebar->selectFile(tab->filePath());
    recordSnapshot(tab, false);
    return true;
}

bool MainWindow::resolveConflict(EditorTab *tab, const QString &path)
{
    activate(tab);
    const bool missing = tab->conflictState() == DiskState::Missing;

    QMessageBox box(QMessageBox::Warning, tr("File Changed on Disk"),
                    missing ? tr("%1 is no longer available. It may have been deleted or moved, or its drive may be "
                                 "disconnected.").arg(tab->displayName())
                            : tr("%1 was changed outside MDEditor since you opened it. Saving now replaces those "
                                 "changes.").arg(tab->displayName()),
                    QMessageBox::Cancel, this);
    QPushButton *overwrite = box.addButton(missing ? tr("Save Anyway") : tr("Overwrite"), QMessageBox::DestructiveRole);
    QPushButton *saveCopy = box.addButton(tr("Save As…"), QMessageBox::ActionRole);
    QPushButton *reload = missing ? nullptr : box.addButton(tr("Discard Mine and Reload"), QMessageBox::ActionRole);
    box.setDefaultButton(saveCopy);
    box.exec();

    if (box.clickedButton() == overwrite)
        return saveTo(tab, path, true);
    if (box.clickedButton() == saveCopy)
        return saveAs(tab);
    if (reload && box.clickedButton() == reload) {
        QString error;
        if (tab->reload(error))
            return true;
        QMessageBox::warning(this, tr("Reload File"),
                             tr("Cannot reload %1:\n%2").arg(QDir::toNativeSeparators(path), error));
    }
    return false;
}

bool MainWindow::maybeSave(EditorTab *tab)
{
    if (!tab->isModified())
        return true;
    activate(tab);
    const auto answer = QMessageBox::warning(
        this, tr("Unsaved Changes"), tr("%1 has unsaved changes. Save them?").arg(tab->displayName()),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (answer == QMessageBox::Save)
        return save(tab);
    return answer == QMessageBox::Discard;
}

void MainWindow::updateTabTitle(EditorTab *tab)
{
    QTabWidget *pane = paneOf(tab);
    const int index = pane ? pane->indexOf(tab) : -1;
    if (index < 0)
        return;
    pane->setTabText(index, tab->displayName());
    if (auto *button = qobject_cast<TabCloseButton *>(pane->tabBar()->tabButton(index, QTabBar::RightSide)))
        button->setModified(tab->isModified());
    pane->setTabToolTip(index, tab->isUntitled() ? QString() : QDir::toNativeSeparators(tab->filePath()));
    if (PopoutWindow *window = popoutOf(pane); window && pane->currentWidget() == tab)
        window->setWindowTitle(QStringLiteral("%1 - MDEditor").arg(tab->displayName()));
}

void MainWindow::updateWindowTitle()
{
    EditorTab *tab = currentTab();
    if (!tab)
        return;
    setWindowTitle(QStringLiteral("%1[*] - MDEditor").arg(tab->displayName()));
    setWindowFilePath(tab->filePath());
    setWindowModified(tab->isModified());
}

void MainWindow::populateRecentMenu()
{
    m_recentMenu->clear();
    const QStringList files = RecentFiles::list();
    for (int i = 0; i < files.size(); ++i) {
        const QFileInfo info(files[i]);
        QString name = info.fileName();
        name.replace(u'&', QStringLiteral("&&"));
        const QString directory = m_recentMenu->fontMetrics().elidedText(
            QDir::toNativeSeparators(info.absolutePath()), Qt::ElideMiddle, 360);
        const QString label = QStringLiteral("%1%2   %3")
                                  .arg(i < 9 ? QStringLiteral("&%1  ").arg(i + 1) : QString(), name,
                                       QString(directory).replace(u'&', QStringLiteral("&&")));
        QAction *action = m_recentMenu->addAction(label);
        action->setEnabled(info.exists()); // keep files on unplugged drives, just disabled
        const QString path = files[i];
        connect(action, &QAction::triggered, this, [this, path] { openFile(path); });
    }

    if (files.isEmpty())
        m_recentMenu->addAction(tr("No Recent Files"))->setEnabled(false);

    // Folders: opened as the folder panel's folder. Not checked on disk (a network drive could hang the menu).
    const QStringList folders = RecentFiles::folders();
    if (!folders.isEmpty()) {
        m_recentMenu->addSection(tr("Folders"));
        for (const QString &folder : folders) {
            QString name = QDir(folder).dirName().isEmpty() ? folder : QDir(folder).dirName();
            const QString where = m_recentMenu->fontMetrics().elidedText(QDir::toNativeSeparators(folder), Qt::ElideMiddle, 360);
            QAction *action = m_recentMenu->addAction(QStringLiteral("%1   %2").arg(name.replace(u'&', QStringLiteral("&&")),
                                                                                     QString(where).replace(u'&', QStringLiteral("&&"))));
            connect(action, &QAction::triggered, this, [this, folder] { openFolder(folder); });
        }
    }
    m_recentMenu->addSeparator();
    QAction *clear = m_recentMenu->addAction(tr("&Clear Recent Files"), this, [] {
        RecentFiles::clear();
        RecentFiles::clearFolders();
    });
    clear->setEnabled(!files.isEmpty() || !folders.isEmpty());
}

QString MainWindow::dialogDirectory() const
{
    if (EditorTab *tab = currentTab(); tab && !tab->isUntitled())
        return QFileInfo(tab->filePath()).absolutePath();
    if (!m_folderPanel->rootPath().isEmpty())
        return m_folderPanel->rootPath();
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
}

void MainWindow::showSettings(const QString &page)
{
    if (!m_settingsDialog) {
        m_settingsDialog = new SettingsDialog(m_cloudDrive, this);
        connect(m_settingsDialog, &SettingsDialog::checkForUpdatesRequested, m_updates, &UpdateController::checkNow);
    }
    if (!page.isEmpty())
        m_settingsDialog->showPage(page);
    m_settingsDialog->show();
    m_settingsDialog->raise();
    m_settingsDialog->activateWindow();
}

void MainWindow::about()
{
    QMessageBox::about(this, tr("About MDEditor"),
                       tr("<h3>MDEditor %1</h3>"
                          "<p>A lightweight Markdown editor with live preview.</p>"
                          "<p>Released under the MIT License.</p>")
                           .arg(QApplication::applicationVersion()));
}

// --- Quick switcher, command palette, sidebar ------------------------------------------------------

void MainWindow::showQuickSwitcher()
{
    PaletteDialog dialog(this, tr("Find or create a note…"),
                         tr("↑↓ to move · Enter to open · Shift+Enter to create · # for headings"));
    const QString root = m_index->root();
    const QDir rootDir(root);
    QList<PaletteDialog::Item> items;
    QSet<QString> seen;
    const auto add = [&](const QString &path, const QString &badge) {
        if (path.isEmpty() || seen.contains(path))
            return;
        seen.insert(path);
        const QFileInfo info(path);
        const bool note = MarkdownEditor::isMarkdownFile(path);
        QString folder = !root.isEmpty() && path.startsWith(root + u'/') ? rootDir.relativeFilePath(info.absolutePath())
                                                                         : QDir::toNativeSeparators(info.absolutePath());
        if (folder == u".")
            folder.clear();
        items.append({note ? info.completeBaseName() : info.fileName(), folder, badge,
                      [this, path] { openFile(path); }});
    };
    // Open tabs and recent files first: with an empty query they're what you want.
    for (EditorTab *tab : allTabs()) {
        if (!tab->isUntitled())
            add(tab->filePath(), tr("open"));
    }
    for (const QString &path : RecentFiles::list())
        add(path, tr("recent"));
    for (const QString &path : m_index->files())
        add(path, {});
    // Aliases find their note too, shown as "alias → Note".
    for (const auto &note : m_index->notes()) {
        const QString path = note->path;
        for (const QString &alias : NoteIndex::aliasesIn(note->scan)) {
            items.append({alias, QStringLiteral("→ ") + QFileInfo(path).completeBaseName(), {},
                          [this, path] { openFile(path); }});
        }
    }
    dialog.setItems(items);
    // "Note#heading" lists the headings of the best matching note, "#heading" those of the current note.
    dialog.setScope([this](const QString &query) -> std::optional<std::pair<QList<PaletteDialog::Item>, QString>> {
        const qsizetype hash = query.indexOf(u'#');
        if (hash < 0)
            return std::nullopt;
        const QString name = query.left(hash).trimmed();
        QString path;
        md::NoteScan scan;
        if (name.isEmpty()) {
            EditorTab *tab = currentTab();
            if (!tab || !tab->editor()->markdownMode())
                return std::pair<QList<PaletteDialog::Item>, QString>{};
            path = tab->filePath();
            scan = md::scanNote(tab->editor()->document()->toPlainText().toStdU16String());
        } else {
            int best = -1;
            for (const auto &note : m_index->notes()) {
                const int score = PaletteDialog::score(name, QFileInfo(note->path).completeBaseName());
                if (score > best || (score == best && note->path < path)) {
                    best = score;
                    path = note->path;
                }
            }
            if (best < 0)
                return std::pair<QList<PaletteDialog::Item>, QString>{};
            // An open tab has the newest text.
            const QList<EditorTab *> tabs = allTabs();
            const auto open = std::find_if(tabs.cbegin(), tabs.cend(),
                                           [&](EditorTab *t) { return RecentFiles::samePath(t->filePath(), path); });
            scan = open != tabs.cend() ? md::scanNote((*open)->editor()->document()->toPlainText().toStdU16String())
                                       : m_index->notes().value(path)->scan;
        }
        QList<PaletteDialog::Item> headings;
        const QString note = QFileInfo(path).completeBaseName();
        const QPointer<MarkdownEditor> editor = currentTab() ? currentTab()->editor() : nullptr;
        for (const md::Heading &heading : scan.headings) {
            const int line = heading.line;
            headings.append({QString::fromStdU16String(heading.text), note, QStringLiteral("H%1").arg(heading.level),
                             [this, path, line, editor] {
                                 if (!path.isEmpty())
                                     openAt(path, line, 0, 0);
                                 else if (editor) // an untitled note
                                     scrollToLine(editor, line);
                             }});
        }
        return std::pair{headings, query.mid(hash + 1)};
    });
    dialog.setFallback([this](const QString &query) -> std::optional<PaletteDialog::Item> {
        if (query.contains(u'\\') || query.startsWith(u'.'))
            return std::nullopt;
        return PaletteDialog::Item{tr("Create note: %1").arg(query), {}, tr("Shift+Enter"),
                                   [this, query] { createNamedNote(query); }};
    });
    dialog.choose();
}

void MainWindow::showCommandPalette()
{
    PaletteDialog dialog(this, tr("Type a command…"));
    // Pinned commands first, then the recently used ones, as in Obsidian; each run moves to the top.
    QList<PaletteDialog::Item> items = commandItems();
    const QStringList recent = AppSettings::instance().value(QStringLiteral("palette/recent")).toStringList();
    const QStringList pinned = AppSettings::instance().value(QStringLiteral("palette/pinned")).toStringList();
    const auto keyOf = [](const PaletteDialog::Item &item) { return item.detail + QStringLiteral(" › ") + item.text; };
    std::stable_sort(items.begin(), items.end(), [&](const PaletteDialog::Item &a, const PaletteDialog::Item &b) {
        const qsizetype pa = pinned.indexOf(keyOf(a)), pb = pinned.indexOf(keyOf(b));
        if (pa != pb)
            return (pa < 0 ? pinned.size() : pa) < (pb < 0 ? pinned.size() : pb);
        const qsizetype ra = recent.indexOf(keyOf(a)), rb = recent.indexOf(keyOf(b));
        return (ra < 0 ? recent.size() : ra) < (rb < 0 ? recent.size() : rb);
    });
    for (PaletteDialog::Item &item : items) {
        if (pinned.contains(keyOf(item)))
            item.detail = QStringLiteral("📌 ") + item.detail;
    }
    const auto realKey = [keyOf](const PaletteDialog::Item &item) {
        PaletteDialog::Item plain = item;
        plain.detail.remove(QStringLiteral("📌 "));
        return keyOf(plain);
    };
    dialog.setContextMenu([this, realKey](QMenu *menu, const PaletteDialog::Item &item) {
        const QString key = realKey(item);
        const bool isPinned = AppSettings::instance().value(QStringLiteral("palette/pinned")).toStringList().contains(key);
        menu->addAction(isPinned ? tr("Unpin Command") : tr("Pin Command"), this, [key, isPinned] {
            QStringList list = AppSettings::instance().value(QStringLiteral("palette/pinned")).toStringList();
            list.removeAll(key);
            if (!isPinned)
                list << key;
            AppSettings::instance().setValue(QStringLiteral("palette/pinned"), list);
        });
    });
    for (PaletteDialog::Item &item : items) {
        item.run = [run = item.run, key = realKey(item)] {
            QStringList list = AppSettings::instance().value(QStringLiteral("palette/recent")).toStringList();
            list.removeAll(key);
            list.prepend(key);
            AppSettings::instance().setValue(QStringLiteral("palette/recent"), QStringList(list.mid(0, 20)));
            run();
        };
    }
    dialog.setItems(items);
    dialog.choose();
}

void MainWindow::openRandomNote()
{
    QStringList notes;
    for (const QString &path : m_index->files()) {
        if (MarkdownEditor::isMarkdownFile(path) && !RecentFiles::samePath(path, currentTab() ? currentTab()->filePath() : QString()))
            notes << path;
    }
    if (notes.isEmpty()) {
        statusBar()->showMessage(tr("No notes in the open folder"), 4000);
        return;
    }
    openFile(notes.at(QRandomGenerator::global()->bounded(int(notes.size()))));
}

QString MainWindow::newUniqueNote()
{
    const QDir folder(newNoteFolder());
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMddHHmm"));
    QString path = folder.filePath(stamp + QStringLiteral(".md"));
    for (int n = 1; QFileInfo::exists(path); ++n)
        path = folder.filePath(QStringLiteral("%1 %2.md").arg(stamp).arg(n));
    const FileActions::Result result = FileActions::createFile(path, this);
    if (!result.ok) {
        QMessageBox::warning(this, tr("New Unique Note"), tr("Cannot create %1:\n%2").arg(QDir::toNativeSeparators(path), result.error));
        return {};
    }
    openFile(result.path);
    return result.path;
}

QList<PaletteDialog::Item> MainWindow::commandItems()
{
    QList<PaletteDialog::Item> items;
    std::function<void(QMenu *, const QString &)> collect = [&](QMenu *menu, const QString &path) {
        emit menu->aboutToShow(); // menus that fill or update themselves when opened
        for (QAction *action : menu->actions()) {
            if (action->isSeparator() || !action->isVisible())
                continue;
            QString text = action->text().section(u'\t', 0, 0);
            text.remove(u'&');
            if (QMenu *sub = action->menu()) {
                collect(sub, path.isEmpty() ? text : path + QStringLiteral(" › ") + text);
                continue;
            }
            if (!action->isEnabled() || text.isEmpty())
                continue;
            QPointer<QAction> guard(action);
            items.append({text, path, action->shortcut().toString(QKeySequence::NativeText), [guard] {
                              if (guard)
                                  guard->trigger();
                          }});
        }
    };
    for (QAction *action : menuBar()->actions()) {
        if (QMenu *menu = action->menu())
            collect(menu, action->text().remove(u'&'));
    }
    return items;
}

void MainWindow::addBlockId(const QString &path, int line, const QString &text, const QString &id)
{
    // The line it was, or (the note changed since) the first line with that text.
    const QStringList failures = changeNotes({{path, [line, text, id](const QString &note) -> std::optional<QString> {
        QStringList lines = note.split(u'\n');
        const auto fits = [&text](const QString &candidate) { return candidate.trimmed().contains(text.left(60)); };
        int at = line >= 0 && line < lines.size() && fits(lines[line]) ? line : -1;
        for (int i = 0; at < 0 && i < lines.size(); ++i) {
            if (fits(lines[i]))
                at = i;
        }
        if (at < 0)
            return std::nullopt;
        while (lines[at].endsWith(u' '))
            lines[at].chop(1);
        lines[at] += QStringLiteral(" ^") + id;
        return lines.join(u'\n');
    }}});
    if (!failures.isEmpty())
        statusBar()->showMessage(failures.join(u' '), 8000);
}

QList<CompletionItem> MainWindow::slashCommands(const QString &query)
{
    struct Ranked {
        int score;
        int order;
        PaletteDialog::Item item;
    };
    QList<Ranked> ranked;
    const QList<PaletteDialog::Item> items = commandItems();
    for (int i = 0; i < items.size(); ++i) {
        const int own = PaletteDialog::score(query, items[i].text);
        const int withMenu = PaletteDialog::score(query, items[i].detail + u' ' + items[i].text);
        const int score = std::max(own, withMenu < 0 ? -1 : withMenu / 2);
        if (score >= 0)
            ranked.append({score, i, items[i]});
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const Ranked &a, const Ranked &b) { return a.score > b.score; });
    QList<CompletionItem> result;
    for (const Ranked &entry : std::as_const(ranked)) {
        if (result.size() >= Completions::maxSuggestions)
            break;
        result.append({entry.item.text, entry.item.shortcut.isEmpty() ? entry.item.detail : entry.item.shortcut, QString(),
                       entry.item.run});
    }
    return result;
}

MainWindow::~MainWindow()
{
    // The children go before QObject drops these connections: a focus change while they go (the focus was in a
    // sidebar field) would walk panes already deleted.
    disconnect(qApp, nullptr, this, nullptr);
}

void MainWindow::editFileProperty(const QString &key)
{
    MarkdownEditor *editor = markdownEditor();
    if (!editor)
        return;
    m_sideBar->show();
    m_sideBar->showPage(m_fileProperties);
    m_fileProperties->setEditor(editor);
    m_fileProperties->addProperty(key);
}

void MainWindow::toggleSidePage(QWidget *page)
{
    if (m_sideBar->isVisible() && m_sideBar->currentPage() == page) {
        m_sideBar->hide();
        return;
    }
    m_sideBar->show();
    m_sideBar->showPage(page);
}

void MainWindow::openAt(const QString &path, int line, int column, int length)
{
    rememberPosition();
    ++m_quietHistory;
    const bool opened = openFile(path);
    --m_quietHistory;
    if (!opened)
        return;
    const auto record = qScopeGuard([this] { noteShown(true); });
    MarkdownEditor *editor = currentEditor();
    const QTextBlock block = editor->document()->findBlockByNumber(line);
    if (!block.isValid())
        return;
    QTextCursor cursor(block);
    const int start = std::min(column, block.length() - 1);
    cursor.setPosition(block.position() + start);
    cursor.setPosition(block.position() + std::min(start + length, block.length() - 1), QTextCursor::KeepAnchor);
    editor->setTextCursor(cursor);
    editor->centerCursor();
    editor->setFocus();
}

QString MainWindow::newNoteFolder() const
{
    const AppSettings &settings = AppSettings::instance();
    const QString root = m_index->root().isEmpty() ? dialogDirectory() : m_index->root();
    if (settings.newNoteLocation() == u"current") {
        EditorTab *tab = m_tabs ? currentTab() : nullptr;
        if (tab && !tab->isUntitled())
            return QFileInfo(tab->filePath()).absolutePath();
    } else if (settings.newNoteLocation() == u"folder" && !settings.newNoteFolder().trimmed().isEmpty()) {
        return QDir::cleanPath(QDir(root).filePath(settings.newNoteFolder().trimmed()));
    }
    return root;
}

void MainWindow::createNamedNote(const QString &name)
{
    const QString folder = newNoteFolder();
    QString relative = name.trimmed();
    if (!relative.endsWith(QStringLiteral(".md"), Qt::CaseInsensitive))
        relative += QStringLiteral(".md");
    const QString path = QDir::cleanPath(QDir(folder).filePath(relative));
    if (QFileInfo::exists(path)) {
        openFile(path);
        return;
    }
    QDir().mkpath(QFileInfo(path).absolutePath());
    const FileActions::Result created = FileActions::createFile(path, this);
    if (!created.ok) {
        QMessageBox::warning(this, tr("Create Note"),
                             tr("Cannot create %1:\n%2").arg(QDir::toNativeSeparators(path), created.error));
        return;
    }
    if (openFile(path))
        m_index->update(path, QString());
}

void MainWindow::followLink(EditorTab *from, const QString &path, const QString &anchor, bool toTheRight, bool newName)
{
    QPointer<EditorTab> source = from;
    QString file = path.isEmpty() && from ? from->filePath() : path;
    if (newName && !QFileInfo::exists(file)) // [[New note]]: where new notes go (Settings → Notes)
        file = QDir::cleanPath(QDir(newNoteFolder()).filePath(QFileInfo(file).fileName()));
    rememberPosition();
    ++m_quietHistory;
    auto record = qScopeGuard([this] {
        --m_quietHistory;
        noteShown(true);
    });

    if (!file.isEmpty() && !QFileInfo::exists(file)) {
        // A link to a note that isn't there yet: Obsidian creates it on the click.
        QDir().mkpath(QFileInfo(file).absolutePath());
        const FileActions::Result created = FileActions::createFile(file, this);
        if (!created.ok) {
            QMessageBox::warning(this, tr("Create Note"),
                                 tr("Cannot create %1:\n%2").arg(QDir::toNativeSeparators(file), created.error));
            return;
        }
        m_index->update(file, QString());
        statusBar()->showMessage(tr("Created %1").arg(QFileInfo(file).fileName()), 5000);
    }

    if (toTheRight && source && !file.isEmpty())
        openToTheRight(source, file);
    else if (!path.isEmpty() && !openFile(file))
        return;
    else if (path.isEmpty() && source)
        activate(source);

    if (anchor.isEmpty())
        return;
    if (PdfViewer *pdf = currentTab() ? currentTab()->pdfViewer() : nullptr) { // [[doc.pdf#page=3]]
        if (const int page = PdfPages::pageFromAnchor(QUrl::fromPercentEncoding(anchor.toUtf8())); page >= 0)
            pdf->goToPage(page);
        return;
    }
    MarkdownEditor *editor = currentEditor();
    const int line = NoteIndex::findAnchor(editor->document()->toPlainText(), anchor); // '\n' between lines
    if (line < 0) {
        statusBar()->showMessage(tr("No heading or block “%1” in this note").arg(QUrl::fromPercentEncoding(anchor.toUtf8())),
                                 5000);
        return;
    }
    scrollToLine(editor, line);
}

void MainWindow::openToTheRight(EditorTab *from, const QString &path)
{
    QTabWidget *sourcePane = paneOf(from);
    // Already open over there: show it. Open on this side only: a twin goes over.
    for (EditorTab *tab : allTabs()) {
        if (RecentFiles::samePath(tab->filePath(), path) && paneOf(tab) != sourcePane) {
            activate(tab);
            return;
        }
    }
    // The pane after this one, or a new one to its right.
    if (!sourcePane)
        sourcePane = m_tabs;
    const qsizetype index = m_panes.indexOf(sourcePane);
    QTabWidget *target = index + 1 < m_panes.size() ? m_panes.at(index + 1) : nullptr;
    if (!target) {
        target = createPane();
        addTab(target);
        insertPane(target, sourcePane, Qt::Horizontal);
    }
    if (!openInPane(path, target)) { // a new pane that got nothing goes again
        auto *only = qobject_cast<EditorTab *>(target->widget(0));
        if (target->count() == 1 && only && only->isPristine() && m_panes.size() > 1)
            discardTab(only);
    }
}

QStringList MainWindow::changeNotes(
    const QList<std::pair<QString, std::function<std::optional<QString>(const QString &)>>> &changes)
{
    QStringList failures;
    QList<std::pair<QString, NoteEdits::Change>> onDisk;
    for (const auto &[path, change] : changes) {
        EditorTab *tab = nullptr;
        for (EditorTab *candidate : allTabs()) {
            if (RecentFiles::samePath(candidate->filePath(), path)) {
                tab = candidate; // a twin gets the edit mirrored
                break;
            }
        }
        if (!tab) {
            onDisk.append({path, change});
            continue;
        }
        const QString old = tab->editor()->markdown();
        const std::optional<QString> text = change(old);
        if (!text || *text == old)
            continue;
        const bool hadChanges = tab->isModified();
        tab->editor()->applyText(*text);
        m_index->update(path, *text);
        if (hadChanges)
            continue; // saved with the user's own changes
        QString error;
        if (tab->save(path, error, false, false) != EditorTab::SaveResult::Saved)
            failures << tr("%1: %2").arg(QDir::toNativeSeparators(path), error.isEmpty() ? tr("not saved") : error);
    }
    if (onDisk.isEmpty())
        return failures;

    const QString fallback = AppSettings::instance().fallbackEncoding();
    const auto outcomes = runAndWait(
        [onDisk, fallback] {
            QList<NoteEdits::Outcome> result;
            for (const auto &[path, change] : onDisk)
                result << NoteEdits::applyToFile(path, change, fallback);
            return result;
        },
        tr("Updating notes…"), this);
    if (!outcomes) {
        failures << tr("Stopped waiting for the drive: some notes may not be updated.");
        return failures;
    }
    for (const NoteEdits::Outcome &outcome : *outcomes) {
        if (!outcome.error.isEmpty())
            failures << tr("%1: %2").arg(QDir::toNativeSeparators(outcome.path), outcome.error);
        else if (outcome.changed)
            m_index->update(outcome.path, outcome.text);
    }
    return failures;
}

void MainWindow::scrollToLine(MarkdownEditor *editor, int line)
{
    const QTextBlock block = editor->document()->findBlockByNumber(line);
    if (!block.isValid())
        return;
    editor->setTextCursor(QTextCursor(block));
    // In a QPlainTextEdit the scroll bar counts layout lines: this puts the line at the top.
    editor->verticalScrollBar()->setValue(block.firstLineNumber());
    editor->setFocus();
}

QString MainWindow::notesRoot() const
{
    return m_index->root().isEmpty() ? dialogDirectory() : m_index->root();
}

void MainWindow::showGraph()
{
    if (!m_graphWindow) {
        m_graphWindow = new QWidget(this, Qt::Window);
        m_graphWindow->setWindowTitle(tr("Graph"));
        m_graphWindow->resize(980, 620);
        m_graph = new GraphView(m_index, m_graphWindow);
        auto *local = new QCheckBox(tr("Current note and its links only"), m_graphWindow);
        local->setObjectName(QStringLiteral("localGraph"));
        auto *hint = new QLabel(tr("Drag to move · wheel to zoom · click a note to open it"), m_graphWindow);
        hint->setForegroundRole(QPalette::PlaceholderText);
        // Obsidian's timelapse: notes appear in the order they were created (times read in the background).
        auto *animate = new QPushButton(tr("Animate"), m_graphWindow);
        connect(animate, &QPushButton::clicked, m_graph, [this, animate] {
            QStringList paths;
            for (const auto &note : m_index->notes())
                paths << note->path;
            animate->setEnabled(false);
            auto *watcher = new QFutureWatcher<QStringList>(this);
            connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, animate] {
                watcher->deleteLater();
                animate->setEnabled(true);
                if (m_graph)
                    m_graph->animate(watcher->result());
            });
            watcher->setFuture(runInBackground([paths] {
                std::vector<std::pair<QDateTime, QString>> dated;
                for (const QString &path : paths) {
                    const QFileInfo info(path);
                    dated.emplace_back(info.birthTime().isValid() ? info.birthTime() : info.lastModified(), path);
                }
                std::stable_sort(dated.begin(), dated.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
                QStringList order;
                for (const auto &[time, path] : dated)
                    order << path;
                return order;
            }));
        });
        auto *bar = new QHBoxLayout;
        bar->addWidget(local);
        bar->addWidget(animate);
        bar->addStretch();
        bar->addWidget(hint);

        // Obsidian's graph settings: filters, display, forces; kept between sessions.
        QSettings stored;
        GraphView::Settings settings;
        settings.filter = stored.value(QStringLiteral("graph/filter")).toString();
        settings.tags = stored.value(QStringLiteral("graph/tags"), false).toBool();
        settings.attachments = stored.value(QStringLiteral("graph/attachments"), false).toBool();
        settings.existingOnly = stored.value(QStringLiteral("graph/existingOnly"), true).toBool();
        settings.orphans = stored.value(QStringLiteral("graph/orphans"), true).toBool();
        settings.arrows = stored.value(QStringLiteral("graph/arrows"), false).toBool();
        settings.depth = stored.value(QStringLiteral("graph/depth"), 1).toInt();
        settings.centerForce = stored.value(QStringLiteral("graph/centerForce"), 1.0).toReal();
        settings.repelForce = stored.value(QStringLiteral("graph/repelForce"), 1.0).toReal();
        settings.linkForce = stored.value(QStringLiteral("graph/linkForce"), 1.0).toReal();
        settings.linkDistance = stored.value(QStringLiteral("graph/linkDistance"), 1.0).toReal();
        for (const QString &entry : stored.value(QStringLiteral("graph/groups")).toStringList()) // "#rrggbb|query"
            settings.groups.append({entry.section(u'|', 1), QColor(entry.section(u'|', 0, 0))});
        m_graph->setSettings(settings);

        auto *panel = new QWidget(m_graphWindow);
        panel->setFixedWidth(230);
        auto *form = new QVBoxLayout(panel);
        form->setContentsMargins(4, 0, 0, 0);
        auto *filter = new QLineEdit(settings.filter, panel);
        filter->setPlaceholderText(tr("Filter: words of the path, or tag:x"));
        filter->setClearButtonEnabled(true);
        form->addWidget(new QLabel(tr("<b>Filters</b>"), panel));
        form->addWidget(filter);
        const auto check = [&](const QString &text, bool on) {
            auto *box = new QCheckBox(text, panel);
            box->setChecked(on);
            form->addWidget(box);
            return box;
        };
        QCheckBox *tags = check(tr("Tags"), settings.tags);
        QCheckBox *attachments = check(tr("Attachments"), settings.attachments);
        QCheckBox *existing = check(tr("Existing files only"), settings.existingOnly);
        QCheckBox *orphans = check(tr("Orphans"), settings.orphans);
        auto *depthRow = new QHBoxLayout;
        auto *depth = new QSpinBox(panel);
        depth->setRange(1, 5);
        depth->setValue(settings.depth);
        depth->setEnabled(false);
        depthRow->addWidget(new QLabel(tr("Depth (current note only)"), panel), 1);
        depthRow->addWidget(depth);
        form->addLayout(depthRow);
        form->addSpacing(8);
        // Color groups: a query and a color each.
        form->addWidget(new QLabel(tr("<b>Groups</b>"), panel));
        auto *groupList = new QVBoxLayout;
        form->addLayout(groupList);
        auto *addGroup = new QPushButton(tr("New Group"), panel);
        form->addWidget(addGroup);
        const auto storeGroups = [this] {
            QStringList entries;
            for (const auto &[query, color] : m_graph->settings().groups)
                entries << color.name() + u'|' + query;
            QSettings().setValue(QStringLiteral("graph/groups"), entries);
        };
        std::function<void(const QString &, const QColor &)> addGroupRow;
        addGroupRow = [this, panel, groupList, storeGroups](const QString &query, const QColor &color) {
            auto *row = new QWidget(panel);
            auto *line = new QHBoxLayout(row);
            line->setContentsMargins(0, 0, 0, 0);
            auto *field = new QLineEdit(query, row);
            field->setPlaceholderText(tr("path words or tag:x"));
            auto *swatch = new QToolButton(row);
            swatch->setProperty("color", color);
            QPixmap pixmap(14, 14);
            pixmap.fill(color);
            swatch->setIcon(QIcon(pixmap));
            auto *remove = new QToolButton(row);
            remove->setText(QStringLiteral("✕"));
            remove->setAutoRaise(true);
            line->addWidget(field, 1);
            line->addWidget(swatch);
            line->addWidget(remove);
            groupList->addWidget(row);
            const auto collect = [this, groupList, storeGroups] {
                GraphView::Settings now = m_graph->settings();
                now.groups.clear();
                for (int i = 0; i < groupList->count(); ++i) {
                    QWidget *w = groupList->itemAt(i)->widget();
                    if (!w || w->property("removed").toBool())
                        continue;
                    const auto *f = w->findChild<QLineEdit *>();
                    const auto *b = w->findChild<QToolButton *>();
                    if (f && b)
                        now.groups.append({f->text(), b->property("color").value<QColor>()});
                }
                m_graph->setSettings(now);
                storeGroups();
            };
            connect(field, &QLineEdit::textChanged, m_graph, collect);
            connect(swatch, &QToolButton::clicked, m_graph, [swatch, collect] {
                const QColor chosen = QColorDialog::getColor(swatch->property("color").value<QColor>(), swatch);
                if (!chosen.isValid())
                    return;
                swatch->setProperty("color", chosen);
                QPixmap pixmap(14, 14);
                pixmap.fill(chosen);
                swatch->setIcon(QIcon(pixmap));
                collect();
            });
            connect(remove, &QToolButton::clicked, m_graph, [row, collect] {
                row->setProperty("removed", true);
                row->hide();
                row->deleteLater();
                collect();
            });
        };
        for (const auto &[query, color] : settings.groups)
            addGroupRow(query, color);
        connect(addGroup, &QPushButton::clicked, m_graph, [this, addGroupRow] {
            static const QColor palette[] = {QColor(0xe0, 0x5a, 0x5a), QColor(0x3d, 0x9a, 0xd8), QColor(0x4c, 0xb0, 0x5a),
                                             QColor(0xd8, 0x9a, 0x2b), QColor(0x9b, 0x6b, 0xd8)};
            addGroupRow(QString(), palette[m_graph->settings().groups.size() % 5]);
        });
        form->addSpacing(8);
        form->addWidget(new QLabel(tr("<b>Display</b>"), panel));
        QCheckBox *arrows = check(tr("Arrows"), settings.arrows);
        form->addSpacing(8);
        form->addWidget(new QLabel(tr("<b>Forces</b>"), panel));
        const auto slider = [&](const QString &text, qreal value) {
            form->addWidget(new QLabel(text, panel));
            auto *s = new QSlider(Qt::Horizontal, panel);
            s->setRange(10, 300); // 0.1× to 3×
            s->setValue(int(std::round(value * 100)));
            form->addWidget(s);
            return s;
        };
        QSlider *center = slider(tr("Center force"), settings.centerForce);
        QSlider *repel = slider(tr("Repel force"), settings.repelForce);
        QSlider *linkForce = slider(tr("Link force"), settings.linkForce);
        QSlider *distance = slider(tr("Link distance"), settings.linkDistance);
        auto *defaults = new QPushButton(tr("Restore Defaults"), panel);
        form->addWidget(defaults);
        form->addStretch();

        const auto apply = [this, filter, tags, attachments, existing, orphans, depth, arrows, center, repel, linkForce,
                            distance] {
            GraphView::Settings now;
            now.groups = m_graph->settings().groups;
            now.filter = filter->text();
            now.tags = tags->isChecked();
            now.attachments = attachments->isChecked();
            now.existingOnly = existing->isChecked();
            now.orphans = orphans->isChecked();
            now.depth = depth->value();
            now.arrows = arrows->isChecked();
            now.centerForce = center->value() / 100.0;
            now.repelForce = repel->value() / 100.0;
            now.linkForce = linkForce->value() / 100.0;
            now.linkDistance = distance->value() / 100.0;
            m_graph->setSettings(now);
            QSettings store;
            store.setValue(QStringLiteral("graph/filter"), now.filter);
            store.setValue(QStringLiteral("graph/tags"), now.tags);
            store.setValue(QStringLiteral("graph/attachments"), now.attachments);
            store.setValue(QStringLiteral("graph/existingOnly"), now.existingOnly);
            store.setValue(QStringLiteral("graph/orphans"), now.orphans);
            store.setValue(QStringLiteral("graph/depth"), now.depth);
            store.setValue(QStringLiteral("graph/arrows"), now.arrows);
            store.setValue(QStringLiteral("graph/centerForce"), now.centerForce);
            store.setValue(QStringLiteral("graph/repelForce"), now.repelForce);
            store.setValue(QStringLiteral("graph/linkForce"), now.linkForce);
            store.setValue(QStringLiteral("graph/linkDistance"), now.linkDistance);
        };
        connect(filter, &QLineEdit::textChanged, m_graph, apply);
        for (QCheckBox *box : {tags, attachments, existing, orphans, arrows})
            connect(box, &QCheckBox::toggled, m_graph, apply);
        connect(depth, &QSpinBox::valueChanged, m_graph, apply);
        for (QSlider *s : {center, repel, linkForce, distance})
            connect(s, &QSlider::valueChanged, m_graph, apply);
        connect(defaults, &QPushButton::clicked, m_graph, [=] {
            const GraphView::Settings plain;
            filter->clear();
            tags->setChecked(plain.tags);
            attachments->setChecked(plain.attachments);
            existing->setChecked(plain.existingOnly);
            orphans->setChecked(plain.orphans);
            arrows->setChecked(plain.arrows);
            depth->setValue(plain.depth);
            for (QSlider *s : {center, repel, linkForce, distance})
                s->setValue(100);
        });
        connect(local, &QCheckBox::toggled, depth, &QWidget::setEnabled);

        auto *content = new QHBoxLayout;
        content->addWidget(m_graph, 1);
        content->addWidget(panel);
        auto *layout = new QVBoxLayout(m_graphWindow);
        layout->setContentsMargins(6, 6, 6, 6);
        layout->addLayout(bar);
        layout->addLayout(content, 1);
        connect(local, &QCheckBox::toggled, m_graph, &GraphView::setLocal);
        connect(m_graph, &GraphView::noteActivated, this, [this](const QString &path) {
            openFile(path);
            activateWindow();
            raise();
        });
        connect(m_graph, &GraphView::tagActivated, this, [this](const QString &tag) {
            m_sideBar->show();
            m_sideBar->showPage(m_search);
            m_search->showTag(tag);
            activateWindow();
            raise();
        });
    }
    if (EditorTab *tab = currentTab())
        m_graph->setCurrent(tab->filePath());
    m_graphWindow->show();
    m_graphWindow->raise();
    m_graphWindow->activateWindow();
}

void MainWindow::openDailyNote(const QDate &date)
{
    const AppSettings &settings = AppSettings::instance();
    const QString root = notesRoot();
    const QString path = Templates::dailyNotePath(root, settings.dailyFolder(), settings.dailyFormat(), date);
    if (QFileInfo::exists(path)) {
        openFile(path);
        return;
    }
    QString text;
    if (const QString name = settings.dailyTemplate().trimmed(); !name.isEmpty()) {
        QString templatePath = QDir::isAbsolutePath(name) ? name : QDir(root).filePath(name);
        if (QFileInfo(templatePath).suffix().isEmpty())
            templatePath += QStringLiteral(".md");
        QFile file(templatePath);
        if (file.open(QIODevice::ReadOnly))
            text = Templates::expand(QString::fromUtf8(file.readAll()), QFileInfo(path).completeBaseName(),
                                     date == QDate::currentDate() ? QDateTime::currentDateTime() : date.startOfDay());
        else
            statusBar()->showMessage(tr("Daily note template %1 not found").arg(QDir::toNativeSeparators(templatePath)),
                                     8000);
    }
    QDir().mkpath(QFileInfo(path).absolutePath());
    const FileActions::Result created = FileActions::createFile(path, this);
    if (!created.ok) {
        QMessageBox::warning(this, tr("Daily Note"),
                             tr("Cannot create %1:\n%2").arg(QDir::toNativeSeparators(path), created.error));
        return;
    }
    if (!openFile(path))
        return;
    if (!text.isEmpty()) {
        currentEditor()->replaceAll(text);
        save(currentTab());
    }
    m_index->update(path, text);
}

void MainWindow::insertTemplate(MarkdownEditor *editor)
{
    const QString root = notesRoot();
    const QString folderSetting = AppSettings::instance().templatesFolder();
    const QString folder = QDir::isAbsolutePath(folderSetting) ? folderSetting : QDir(root).filePath(folderSetting);
    const QStringList files = Templates::templateFiles(folder);
    if (files.isEmpty()) {
        QMessageBox::information(this, tr("Insert Template"),
                                 tr("No templates found in %1.\n\nPut notes there to use them as templates, or choose "
                                    "another folder in Settings → Notes.")
                                     .arg(QDir::toNativeSeparators(folder)));
        return;
    }
    PaletteDialog dialog(this, tr("Choose a template…"));
    QList<PaletteDialog::Item> items;
    const QDir base(folder);
    QPointer<MarkdownEditor> target = editor;
    for (const QString &path : files) {
        const QString relative = base.relativeFilePath(QFileInfo(path).absolutePath());
        items.append({QFileInfo(path).completeBaseName(), relative == u"." ? QString() : relative, {}, [this, target, path] {
                          if (!target)
                              return;
                          QFile file(path);
                          if (!file.open(QIODevice::ReadOnly))
                              return;
                          const QString title = target->documentPath().isEmpty()
                              ? tr("Untitled")
                              : QFileInfo(target->documentPath()).completeBaseName();
                          target->insertPlainText(
                              Templates::expand(QString::fromUtf8(file.readAll()), title, QDateTime::currentDateTime()));
                          target->setFocus();
                      }});
    }
    dialog.setItems(items);
    dialog.choose();
}

void MainWindow::recordSnapshot(EditorTab *tab, bool force)
{
    const AppSettings &settings = AppSettings::instance();
    if (!tab || tab->isUntitled() || !settings.snapshots() || !MarkdownEditor::isMarkdownFile(tab->filePath()))
        return;
    // Fire and forget: the app's own data folder, a small file.
    runInBackground([path = tab->filePath(), text = tab->editor()->markdown(), minutes = settings.snapshotMinutes(), force,
                     base = Snapshots::root()] {
        return Snapshots::record(path, text, minutes, force, {}, base);
    });
}

void MainWindow::showVersionHistory(EditorTab *tab)
{
    if (!tab || tab->isUntitled()) {
        statusBar()->showMessage(tr("Save the note first: versions are kept for saved notes"), 5000);
        return;
    }
    const auto entries = runAndWait([path = tab->filePath(), base = Snapshots::root()] { return Snapshots::list(path, base); },
                                    tr("Reading versions…"), this);
    if (!entries)
        return;
    VersionHistoryDialog dialog(tab->filePath(), *entries, this);
    QPointer<EditorTab> guard(tab);
    connect(&dialog, &VersionHistoryDialog::restoreRequested, this, [this, guard](const QString &text) {
        if (!guard)
            return;
        guard->editor()->applyText(text); // undo takes it back; saving keeps it
        activate(guard);
        statusBar()->showMessage(tr("Restored an earlier version: save to keep it, or undo"), 8000);
    });
    dialog.exec();
}

void MainWindow::exportNote(bool pdf)
{
    EditorTab *tab = currentTab();
    MarkdownEditor *editor = markdownEditor();
    if (!tab || !editor)
        return;
    const Export::Options options = exportOptions(tab);
    const QString name = options.title;
    const QString folder = options.folder;
    const QString suffix = pdf ? QStringLiteral("pdf") : QStringLiteral("html");
    const QString path = QFileDialog::getSaveFileName(this, pdf ? tr("Export to PDF") : tr("Export to HTML"),
                                                      QDir(folder).filePath(name + u'.' + suffix),
                                                      pdf ? tr("PDF (*.pdf)") : tr("Web page (*.html *.htm)"));
    if (path.isEmpty())
        return;
    QString error;
    const bool ok = pdf ? Export::toPdf(editor->markdown(), options, path, &error)
                        : Export::toHtml(editor->markdown(), options, path, &error);
    if (!ok)
        QMessageBox::warning(this, pdf ? tr("Export to PDF") : tr("Export to HTML"),
                             tr("Cannot write %1:\n%2").arg(QDir::toNativeSeparators(path), error));
    else
        statusBar()->showMessage(tr("Exported to %1").arg(QDir::toNativeSeparators(path)), 8000);
}

void MainWindow::setReading(EditorTab *tab, bool reading)
{
    if (!tab)
        return;
    const auto refresh = qScopeGuard([this] { QMetaObject::invokeMethod(this, [this] { updateEncodingButton(); }, Qt::QueuedConnection); });
    if (!reading || !tab->editor()->markdownMode()) {
        tab->showReader(nullptr);
        return;
    }
    Export::Options options = exportOptions(tab);
    options.title.clear(); // the inline title shows it already
    options.links = true;
    options.pageWidth = std::max(200, tab->width() - 2 * tab->editor()->viewport()->geometry().left() - 60);
    tab->showReader(Export::document(tab->editor()->markdown(), options));
}

PresentationWindow *MainWindow::startPresentation(EditorTab *tab)
{
    if (!tab || !tab->editor()->markdownMode() || tab->pdfViewer())
        return nullptr;
    MarkdownEditor *editor = tab->editor();
    std::vector<md::Slide> slides = md::splitSlides(editor->document()->toPlainText().toStdU16String());
    const int start = md::slideAt(slides, editor->textCursor().blockNumber());
    const Export::Options base = exportOptions(tab);
    auto renderer = [base](const QString &markdown, const QFont &font, qreal width) {
        Export::Options options = base;
        options.title.clear();
        options.font = font;
        options.pageWidth = width;
        return Export::document(markdown, options);
    };
    auto *window = new PresentationWindow(slides, start, renderer, this);
    // Back in the note at the slide shown last.
    connect(window, &PresentationWindow::ended, this, [this, guard = QPointer<EditorTab>(tab), slides](int slide) {
        if (!guard || slide < 0 || size_t(slide) >= slides.size())
            return;
        const QTextBlock block = guard->editor()->document()->findBlockByNumber(slides[size_t(slide)].firstLine);
        if (block.isValid()) {
            QTextCursor cursor(block);
            guard->editor()->setTextCursor(cursor);
            guard->editor()->centerCursor();
        }
        activate(guard);
    });
    // The screen the note is on; the geometry too, for window managers (or none) that ignore full screen.
    if (QScreen *screen = this->screen())
        window->setGeometry(screen->geometry());
    window->showFullScreen();
    window->activateWindow();
    window->setFocus();
    return window;
}

Export::Options MainWindow::exportOptions(EditorTab *tab) const
{
    const QString name = tab->isUntitled() ? tr("Untitled") : QFileInfo(tab->filePath()).completeBaseName();
    const QString folder = tab->isUntitled() ? dialogDirectory() : QFileInfo(tab->filePath()).absolutePath();
    Export::Options options{name, folder, tab->editor()->font(), 0, {}};
    // Embedded notes go in with their text (found as links are: anywhere in the open folder).
    const QString from = tab->isUntitled() ? QDir(folder).filePath(QStringLiteral("untitled.md")) : tab->filePath();
    options.embed = [index = QPointer<NoteIndex>(m_index), from](const QString &target) -> QString {
        const QString path = index ? index->resolve(target.section(u'#', 0, 0), true, from) : QString();
        QFile file(path);
        if (path.isEmpty() || !MarkdownEditor::isMarkdownFile(path) || file.size() > 2 * 1024 * 1024
            || !file.open(QIODevice::ReadOnly))
            return {};
        QString text = QString::fromUtf8(file.readAll());
        text.remove(u'\r');
        return MarkdownEditor::excerpt(text, target.section(u'#', 1));
    };
    return options;
}

void MainWindow::updateBacklinkCount()
{
    if (!m_backlinkCount)
        return;
    EditorTab *tab = m_tabs ? currentTab() : nullptr;
    if (!tab || tab->isUntitled() || !MarkdownEditor::isMarkdownFile(tab->filePath()) || m_index->root().isEmpty()) {
        m_backlinkCount->hide();
        return;
    }
    QSet<QString> sources;
    for (const NoteIndex::Backlink &link : m_index->backlinks(tab->filePath()))
        sources.insert(link.source);
    const qsizetype count = sources.size();
    m_backlinkCount->setText(tr("%n backlink(s)", nullptr, count));
    m_backlinkCount->show();
}

void MainWindow::updateWordCount()
{
    if (!m_wordCount)
        return;
    EditorTab *tab = currentTab();
    if (!tab) {
        m_wordCount->clear();
        return;
    }
    if (const PdfViewer *pdf = tab->pdfViewer()) {
        m_wordCount->setText(tr("%n page(s)", nullptr, pdf->pageCount()));
        return;
    }
    if (const BaseView *base = tab->baseView(); base && !base->isHidden()) {
        m_wordCount->setText(tr("%n result(s)", nullptr, base->result().total));
        return;
    }
    if (const CanvasView *canvas = tab->canvasView(); canvas && !canvas->isHidden()) {
        m_wordCount->setText(tr("%n card(s)", nullptr, int(canvas->model().nodes.size())));
        return;
    }
    const QTextCursor cursor = tab->editor()->textCursor();
    const bool selection = cursor.hasSelection();
    // Selections and normal notes are counted at once; very long files only when the typing stops.
    const QString text = selection ? cursor.selectedText() : tab->editor()->document()->toRawText();
    int words = 0;
    bool inWord = false;
    for (const QChar c : text) {
        const bool letter = c.isLetterOrNumber() || c == u'\'' || c == u'-' || c == u'_';
        if (letter && !inWord)
            ++words;
        inWord = letter;
    }
    const int characters = int(text.size()) - int(text.count(QChar::ParagraphSeparator));
    // Plural forms come from the translations; English has its own (Translation::install always loads one).
    const QString wordText = tr("%n word(s)", nullptr, words);
    const QString characterText = tr("%n character(s)", nullptr, characters);
    m_wordCount->setText(selection ? tr("%1 selected").arg(wordText) : wordText + QStringLiteral(" · ") + characterText);
}

// --- Tab menu and file management ---------------------------------------------------------------

void MainWindow::closeTabs(QTabWidget *pane, const std::function<bool(EditorTab *)> &which)
{
    QList<QPointer<EditorTab>> tabs;
    for (int i = pane->count() - 1; i >= 0; --i)
        tabs << qobject_cast<EditorTab *>(pane->widget(i));
    for (const QPointer<EditorTab> &tab : tabs) {
        if (tab && !tab->isPinned() && which(tab) && !closeTab(tab))
            return; // Cancel stops the whole operation (pinned tabs stay, as in Obsidian)
    }
}
void MainWindow::discardTab(EditorTab *tab)
{
    QTabWidget *pane = paneOf(tab);
    if (!pane)
        return;
    tab->unlinkTwin();
    pane->removeTab(pane->indexOf(tab));
    tab->deleteLater();
    removePaneIfEmpty(pane);
}
void MainWindow::showTabMenu(QTabWidget *pane, const QPoint &pos)
{
    const int index = pane->tabBar()->tabAt(pos);
    auto *tab = qobject_cast<EditorTab *>(pane->widget(index));
    if (!tab)
        return;
    setCurrentPane(pane);
    const QString path = tab->filePath();
    const auto label = [](const QString &text, const QKeySequence &shortcut) {
        return text + u'\t' + shortcut.toString(QKeySequence::NativeText);
    };
    // Queued, like every menu here that may open a dialog: the menu is gone and its event loop is done.
    const auto later = [this](std::function<void()> run) {
        return [this, run] { QMetaObject::invokeMethod(this, run, Qt::QueuedConnection); };
    };
    const QPointer<EditorTab> guard(tab);

    QMenu menu(this);
    menu.addAction(label(tr("&Close"), QKeySequence(Qt::CTRL | Qt::Key_W)), this, later([this, guard] {
        if (guard)
            closeTab(guard);
    }));
    const QPointer<QTabWidget> where(pane);
    menu.addAction(tr("Close &Others"), this, later([this, guard, where] {
        if (where)
            closeTabs(where, [guard](EditorTab *t) { return t != guard; });
    }))->setEnabled(pane->count() > 1);
    menu.addAction(tr("Close Tabs to the &Right"), this, later([this, guard, where] {
        if (!where || !guard)
            return;
        const int from = where->indexOf(guard);
        closeTabs(where, [where, from](EditorTab *t) { return where->indexOf(t) > from; });
    }))->setEnabled(index + 1 < pane->count());
    menu.addAction(tr("Close &All"), this, later([this, where] {
        if (where)
            closeTabs(where, [](EditorTab *) { return true; });
    }));
    menu.addSeparator();
    menu.addAction(tab->isPinned() ? tr("Unpin") : tr("Pin"), this, [this, guard] {
        if (guard)
            setPinned(guard, !guard->isPinned());
    });
    menu.addSeparator();

    menu.addAction(tr("Split Ri&ght"), this, [this, guard] {
        if (guard)
            splitTab(guard, Qt::Horizontal);
    });
    menu.addAction(tr("Split &Down"), this, [this, guard] {
        if (guard)
            splitTab(guard, Qt::Vertical);
    });
    if (m_panes.size() == 2) {
        menu.addAction(tr("Move to Other Pan&e"), this, later([this, guard] {
            if (guard)
                moveToOtherPane(guard);
        }));
    }
    menu.addAction(tr("Mo&ve to New Window"), this, later([this, guard] {
        if (guard)
            moveToNewWindow(guard);
    }));
    menu.addAction(tr("Open in New Window"), this, later([this, guard] {
        if (guard)
            openInNewWindow(guard);
    }));
    if (tab->editor()->markdownMode() && !tab->pdfViewer()) {
        menu.addAction(tr("Start Presentation"), this, later([this, guard] {
            if (guard)
                startPresentation(guard);
        }));
    }
    if (m_panes.size() > 2) {
        QMenu *move = menu.addMenu(tr("Move to Pan&e"));
        for (qsizetype i = 0; i < m_panes.size(); ++i) {
            QPointer<QTabWidget> target = m_panes[i];
            const auto *shown = qobject_cast<EditorTab *>(target->currentWidget());
            QAction *entry = move->addAction(tr("Pane &%1 (%2)").arg(i + 1).arg(shown ? shown->displayName() : QString()),
                                             this, later([this, guard, target] {
                                                 if (guard && target)
                                                     moveToPane(guard, target);
                                             }));
            entry->setEnabled(target != pane);
        }
    }
    menu.addSeparator();

    QAction *preview = menu.addAction(label(tr("&Live Preview"), QKeySequence(Qt::CTRL | Qt::Key_E)), this, [guard] {
        if (guard)
            guard->editor()->setMarkdownMode(!guard->editor()->markdownMode());
    });
    preview->setCheckable(true);
    preview->setChecked(tab->editor()->markdownMode());
    if (tab->editor()->markdownMode()) {
        menu.addAction(label(tr("Add File Propert&y"), QKeySequence(Qt::CTRL | Qt::Key_Semicolon)), this, later([this, guard] {
            if (!guard)
                return;
            if (auto *pane = qobject_cast<QTabWidget *>(guard->parentWidget() ? guard->parentWidget()->parentWidget() : nullptr)) {
                setCurrentPane(pane);
                pane->setCurrentWidget(guard);
            }
            editFileProperty({});
        }));
    }

    if (!tab->isUntitled()) {
        menu.addSeparator();
        FileActions::addCopyPathMenu(menu.addMenu(tr("Copy &Path")), path, m_index->root());
        menu.addAction(tr("Reveal in &Folder Panel"), this, [this, path] { revealInFolderPanel(path); });
        menu.addAction(FileActions::showInFileManagerLabel(), this, [path] { FileActions::showInFileManager(path); });
        menu.addAction(tr("Open &in Default App"), this, [path] { FileActions::openInDefaultApp(path); });
        menu.addAction(Bookmarks::contains(path) ? tr("Remove &Bookmark") : tr("&Bookmark"), this,
                       [path] { Bookmarks::toggle(path); });
        menu.addSeparator();
        menu.addAction(tr("Re&name…"), this, later([this, guard] {
            if (guard)
                renameTab(guard);
        }));
        menu.addAction(tr("&Move File To…"), this, later([this, path] { movePath(path, QString()); }));
        menu.addAction(tr("Dele&te File"), this, later([this, path] { deletePath(path); }));
    }
    menu.exec(pane->tabBar()->mapToGlobal(pos));
}

void MainWindow::revealInFolderPanel(const QString &path)
{
    m_fileSidebar->setVisible(true);
    if (!vault().isEmpty() && FileActions::isSameOrInside(path, vault())) {
        m_fileSidebar->setOpen(FileSidebar::Section::Vault, true);
        m_vaultPanel->selectFile(path);
        return;
    }
    if (!FileActions::isSameOrInside(path, m_folderPanel->rootPath()))
        m_folderPanel->setRootPath(QFileInfo(path).absolutePath());
    m_fileSidebar->setOpen(FileSidebar::Section::Files, true);
    m_folderPanel->selectFile(path);
}

void MainWindow::renameTab(EditorTab *tab)
{
    renameFile(tab->filePath());
}

void MainWindow::renameFile(const QString &path)
{
    // In place in the folder panel, as Obsidian does, when the file is listed there.
    if (m_fileSidebar->isVisible()
        && ((m_folderPanel->isVisible() && m_folderPanel->startRename(path)) || (m_vaultPanel->isVisible() && m_vaultPanel->startRename(path))))
        return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Rename"), tr("New name:"), QLineEdit::Normal,
                                               QFileInfo(path).fileName(), &ok);
    if (ok)
        renamePath(path, name.trimmed());
}

void MainWindow::renamePath(const QString &path, const QString &newName)
{
    const QFileInfo info(path);
    if (newName == info.fileName())
        return;
    if (const QString problem = FileActions::checkName(newName); !problem.isEmpty()) {
        QMessageBox::warning(this, tr("Rename"), problem);
        return;
    }
    if (relocate(path, info.dir().filePath(newName), tr("Rename")))
        statusBar()->showMessage(tr("Renamed to %1").arg(newName), 5000);
}

void MainWindow::movePath(const QString &path, const QString &folder)
{
    QString destination = folder;
    if (destination.isEmpty()) {
        const QString start = m_folderPanel->rootPath().isEmpty() ? QFileInfo(path).absolutePath() : m_folderPanel->rootPath();
        destination = QFileDialog::getExistingDirectory(this, tr("Move %1 To").arg(QFileInfo(path).fileName()), start);
        if (destination.isEmpty())
            return;
    }
    if (FileActions::isSameOrInside(destination, path)) {
        QMessageBox::warning(this, tr("Move"), tr("A folder can't be moved into itself."));
        return;
    }
    const QString target = QDir(destination).filePath(QFileInfo(path).fileName());
    if (RecentFiles::samePath(QDir::cleanPath(target), QDir::cleanPath(path)))
        return;
    if (relocate(path, target, tr("Move")))
        statusBar()->showMessage(tr("Moved %1 to %2").arg(QFileInfo(path).fileName(), QDir::toNativeSeparators(destination)), 5000);
}

bool MainWindow::relocate(const QString &path, const QString &target, const QString &title, QHash<QString, QString> *collect)
{
    const bool sameFolder = QFileInfo(path).absolutePath() == QFileInfo(target).absolutePath();
    const FileActions::Result result = sameFolder ? FileActions::rename(path, target, this)
                                                  : FileActions::move(path, target, this);
    if (!result.ok) {
        QMessageBox::warning(this, title,
                             (sameFolder ? tr("Cannot rename %1:\n%2") : tr("Cannot move %1:\n%2"))
                                 .arg(QDir::toNativeSeparators(path), result.error));
        return false;
    }

    // Tabs of the file, or of files in the moved folder, follow it.
    for (EditorTab *tab : allTabs()) {
        if (FileActions::isSameOrInside(tab->filePath(), path))
            tab->setFilePath(result.path + tab->filePath().mid(QDir::cleanPath(path).size()));
    }
    // Links follow too. The index still knows the old paths: it says who links where.
    const QString oldClean = QDir::cleanPath(path);
    if (!m_index->root().isEmpty() && FileActions::isSameOrInside(oldClean, m_index->root()) && oldClean != m_index->root()) {
        QHash<QString, QString> moved;
        for (const QString &file : m_index->files()) {
            if (file == oldClean || file.startsWith(oldClean + u'/'))
                moved.insert(file, result.path + file.mid(oldClean.size()));
        }
        if (collect) {
            collect->insert(moved);
        } else {
            updateLinksAfterMove(moved);
            m_index->refresh();
        }
    }
    if (FileActions::isSameOrInside(m_folderPanel->rootPath(), path))
        m_folderPanel->setRootPath(result.path + m_folderPanel->rootPath().mid(QDir::cleanPath(path).size()));
    if (!vault().isEmpty() && FileActions::isSameOrInside(vault(), path)) // the vault itself, or a folder above it
        setVault(result.path + vault().mid(QDir::cleanPath(path).size()));
    if (RecentFiles::list().contains(path)) {
        RecentFiles::remove(path);
        RecentFiles::add(result.path);
    }
    Bookmarks::moved(path, result.path);
    m_history.rename(QDir::cleanPath(path), result.path);
    for (ClosedTab &closed : m_closedTabs) {
        if (FileActions::isSameOrInside(closed.path, path))
            closed.path = result.path + closed.path.mid(QDir::cleanPath(path).size());
    }
    updateWindowTitle();
    m_fileSidebar->selectFile(result.path);
    return true;
}

void MainWindow::updateLinksAfterMove(const QHash<QString, QString> &moved, bool ownLinks)
{
    const QString mode = AppSettings::instance().updateLinks();
    if (moved.isEmpty() || mode == u"never")
        return;

    // Names after the move, to know when a bare [[Name]] is still enough.
    QHash<QString, int> nameCounts;
    for (const NoteIndex::FileEntry &entry : m_index->entries()) {
        const QFileInfo now(moved.value(entry.path, entry.path));
        ++nameCounts[(entry.note ? now.completeBaseName() : now.fileName()).toLower()];
    }
    const QDir root(m_index->root());
    const auto wikiTarget = [&](const QString &written, const QString &oldTarget, const QString &newTarget) {
        const bool note = MarkdownEditor::isMarkdownFile(newTarget);
        QString writtenName = QFileInfo(written).fileName();
        if (note && writtenName.endsWith(QStringLiteral(".md"), Qt::CaseInsensitive))
            writtenName.chop(3);
        const QString oldName = note ? QFileInfo(oldTarget).completeBaseName() : QFileInfo(oldTarget).fileName();
        if (writtenName.compare(oldName, Qt::CaseInsensitive) != 0)
            return written; // found through an alias, which moves with the note
        const QFileInfo now(newTarget);
        const QString name = note ? now.completeBaseName() : now.fileName();
        QString result = name;
        if (nameCounts.value(name.toLower()) > 1 || !FileActions::isSameOrInside(newTarget, root.path())) {
            result = root.relativeFilePath(newTarget); // another file has that name: the path tells them apart
            if (note)
                result.chop(now.suffix().size() + 1);
        }
        if (note && written.endsWith(QStringLiteral(".md"), Qt::CaseInsensitive))
            result += QStringLiteral(".md");
        return result;
    };

    struct Plan {
        QString path; // where the note is now
        QHash<std::pair<QString, bool>, QString> targets; // (as written, wiki) -> new target
    };
    QList<Plan> plans;
    int linkCount = 0;
    QSet<QString> notes;
    for (auto it = moved.cbegin(); it != moved.cend(); ++it) {
        for (const NoteIndex::Backlink &link : m_index->backlinks(it.key()))
            notes.insert(link.source);
        if (ownLinks && MarkdownEditor::isMarkdownFile(it.key()))
            notes.insert(it.key()); // its own relative links may change
    }
    for (const QString &oldFrom : std::as_const(notes)) {
        const auto note = m_index->notes().value(oldFrom);
        if (!note)
            continue;
        const QString newFrom = moved.value(oldFrom, oldFrom);
        Plan plan{newFrom, {}};
        for (const md::NoteLink &link : note->scan.links) {
            const QString written = QString::fromStdU16String(link.target);
            const QString oldTarget = m_index->resolveIndexed(written, link.wiki, oldFrom);
            if (oldTarget.isEmpty())
                continue;
            const QString newTarget = moved.value(oldTarget, oldTarget);
            if (newTarget == oldTarget && newFrom == oldFrom)
                continue;
            const QString replacement = link.wiki ? wikiTarget(written, oldTarget, newTarget)
                                                  : QFileInfo(newFrom).dir().relativeFilePath(newTarget);
            const QString current = link.wiki ? written : QUrl::fromPercentEncoding(written.toUtf8());
            if (replacement == current)
                continue;
            plan.targets.insert({written, link.wiki}, replacement); // one entry for every link written alike
            ++linkCount;
        }
        if (!plan.targets.isEmpty())
            plans.append(plan);
    }
    if (plans.isEmpty())
        return;

    if (mode != u"always") {
        QMessageBox box(QMessageBox::Question, tr("Update Links"),
                        plans.size() == 1 ? tr("Update the links in “%1” to match?").arg(QFileInfo(plans[0].path).completeBaseName())
                                          : tr("Update the links in %n note(s) to match?", nullptr, int(plans.size())),
                        QMessageBox::NoButton, this);
        box.setInformativeText(tr("%n link(s) point to the old name or place.", nullptr, linkCount));
        QPushButton *update = box.addButton(tr("Update Links"), QMessageBox::AcceptRole);
        box.addButton(tr("Don't Update"), QMessageBox::RejectRole);
        box.setDefaultButton(update);
        auto *remember = new QCheckBox(tr("Don't ask again"), &box);
        box.setCheckBox(remember);
        box.exec();
        const bool yes = box.clickedButton() == update;
        if (remember->isChecked())
            AppSettings::instance().setValue(QString::fromLatin1(AppSettings::updateLinksKey),
                                             yes ? QStringLiteral("always") : QStringLiteral("never"));
        if (!yes)
            return;
    }

    QList<std::pair<QString, std::function<std::optional<QString>(const QString &)>>> changes;
    for (const Plan &plan : std::as_const(plans)) {
        changes.append({plan.path, [targets = plan.targets](const QString &text) -> std::optional<QString> {
            const std::u16string result = md::rewriteLinks(text.toStdU16String(), [&targets](const md::LinkToRewrite &link)
                                                               -> std::optional<std::u16string> {
                const auto it = targets.constFind({QString::fromStdU16String(link.target), link.wiki});
                if (it == targets.cend())
                    return std::nullopt;
                QString value = *it;
                if (!link.wiki && !link.angle) { // what would end or break a Markdown link target
                    value.replace(u'%', QStringLiteral("%25")).replace(u' ', QStringLiteral("%20"));
                    value.replace(u'(', QStringLiteral("%28")).replace(u')', QStringLiteral("%29"));
                }
                return value.toStdU16String();
            });
            return QString::fromStdU16String(result);
        }});
    }
    const QStringList failures = changeNotes(changes);
    if (!failures.isEmpty())
        QMessageBox::warning(this, tr("Update Links"), tr("Some links couldn't be updated:\n%1").arg(failures.join(u'\n')));
    else
        statusBar()->showMessage(tr("Updated %n link(s)", nullptr, linkCount), 5000);
}

bool MainWindow::extractToNote(bool heading, const QString &givenName)
{
    EditorTab *tab = currentTab();
    MarkdownEditor *editor = markdownEditor();
    if (!tab || !editor)
        return false;
    QTextCursor range = editor->textCursor();
    QString suggested;
    if (heading) { // the section under the heading at or above the cursor
        const QStringList lines = editor->markdown().split(u'\n');
        std::vector<std::u16string_view> views;
        for (const QString &line : lines)
            views.push_back(toView(line));
        const std::vector<md::BlockInfo> blocks = md::parseBlocks(views);
        int line = range.blockNumber();
        while (line >= 0 && blocks[size_t(line)].type != md::BlockType::Heading)
            --line;
        if (line < 0) {
            statusBar()->showMessage(tr("No heading above the cursor"), 5000);
            return false;
        }
        const int end = md::foldEnd(blocks, line);
        const QTextBlock first = editor->document()->findBlockByNumber(line);
        const QTextBlock last = editor->document()->findBlockByNumber(end);
        range.setPosition(first.position());
        range.setPosition(last.position() + last.length() - 1, QTextCursor::KeepAnchor);
        suggested = QString::fromStdU16String(md::stripInlineFormatting(views[size_t(line)].substr(size_t(blocks[size_t(line)].contentStart))))
                        .trimmed();
    } else if (!range.hasSelection()) {
        statusBar()->showMessage(tr("Select the text to extract first"), 5000);
        return false;
    }
    QString name = givenName;
    if (name.isEmpty()) {
        bool ok = false;
        name = QInputDialog::getText(this, heading ? tr("Extract Heading") : tr("Extract Selection"), tr("New note's name:"),
                                     QLineEdit::Normal, suggested, &ok).trimmed();
        if (!ok || name.isEmpty())
            return false;
    }
    if (const QString problem = FileActions::checkName(name + QStringLiteral(".md")); !problem.isEmpty()) {
        QMessageBox::warning(this, tr("Extract"), problem);
        return false;
    }
    const QString path = QDir::cleanPath(QDir(newNoteFolder()).filePath(name + QStringLiteral(".md")));
    if (QFileInfo::exists(path)) {
        QMessageBox::warning(this, tr("Extract"), tr("%1 already exists.").arg(QDir::toNativeSeparators(path)));
        return false;
    }
    const QString content = range.selectedText().replace(QChar::ParagraphSeparator, u'\n') + u'\n';
    QDir().mkpath(QFileInfo(path).absolutePath());
    const FileActions::Result created = FileActions::createFile(path, this);
    if (!created.ok) {
        QMessageBox::warning(this, tr("Extract"), tr("Cannot create %1:\n%2").arg(QDir::toNativeSeparators(path), created.error));
        return false;
    }
    const QStringList failures = changeNotes({{path, [content](const QString &) -> std::optional<QString> { return content; }}});
    if (!failures.isEmpty()) {
        QMessageBox::warning(this, tr("Extract"), failures.join(u'\n'));
        return false;
    }
    // In its place, a link to it (one undo step).
    QString link = QStringLiteral("[[%1]]").arg(m_index->linkText(path).isEmpty() ? name : m_index->linkText(path));
    range.insertText(link);
    statusBar()->showMessage(tr("Extracted to %1").arg(QFileInfo(path).fileName()), 5000);
    return true;
}

bool MainWindow::mergeInto(const QString &givenTarget, bool ask)
{
    EditorTab *tab = currentTab();
    if (!tab || tab->isUntitled() || !MarkdownEditor::isMarkdownFile(tab->filePath()))
        return false;
    const QString source = tab->filePath();
    QString target = givenTarget;
    if (target.isEmpty()) { // which note: a list like the quick switcher's
        PaletteDialog dialog(this, tr("Merge “%1” into…").arg(QFileInfo(source).completeBaseName()));
        QList<PaletteDialog::Item> items;
        for (const NoteIndex::FileEntry &entry : m_index->entries()) {
            if (entry.note && entry.path != QDir::cleanPath(source))
                items.append({entry.name, entry.folder, {}, [&target, path = entry.path] { target = path; }});
        }
        dialog.setItems(items);
        if (!dialog.choose() || target.isEmpty())
            return false;
    }
    if (ask && QMessageBox::question(this, tr("Merge Notes"),
                                     tr("Add “%1” to the end of “%2”, point its links there and move it to the trash?")
                                         .arg(QFileInfo(source).completeBaseName(), QFileInfo(target).completeBaseName()))
                   != QMessageBox::Yes)
        return false;
    // Its text without its front matter goes at the end of the target.
    const QString note = tab->editor()->markdown();
    const md::NoteScan scan = md::scanNote(toView(note));
    const QString text = note.split(u'\n').mid(scan.frontmatterEnd + 1).join(u'\n').trimmed();
    const QStringList failures = changeNotes({{target, [text](const QString &existing) -> std::optional<QString> {
        QString merged = existing;
        while (merged.endsWith(u'\n'))
            merged.chop(1);
        return merged + QStringLiteral("\n\n") + text + u'\n';
    }}});
    if (!failures.isEmpty()) {
        QMessageBox::warning(this, tr("Merge Notes"), failures.join(u'\n'));
        return false;
    }
    updateLinksAfterMove({{QDir::cleanPath(source), QDir::cleanPath(target)}}, false);
    tab->editor()->document()->setModified(false);
    for (EditorTab *each : allTabs()) {
        if (RecentFiles::samePath(each->filePath(), source))
            discardTab(each);
    }
    const FileActions::Result trashed = FileActions::remove(source, m_index->root(), this);
    if (!trashed.ok)
        QMessageBox::warning(this, tr("Merge Notes"), tr("Merged, but %1 couldn't be deleted:\n%2")
                                                          .arg(QDir::toNativeSeparators(source), trashed.error));
    RecentFiles::remove(source);
    Bookmarks::removed(source);
    m_history.remove(QDir::cleanPath(source));
    updateHistoryActions();
    m_index->refresh();
    openFile(target);
    statusBar()->showMessage(tr("Merged into %1").arg(QFileInfo(target).fileName()), 5000);
    return true;
}

void MainWindow::moveMany(const QStringList &paths, const QString &folder)
{
    if (paths.isEmpty())
        return;
    const QString start = m_folderPanel->rootPath().isEmpty() ? QFileInfo(paths.front()).absolutePath() : m_folderPanel->rootPath();
    const QString destination = !folder.isEmpty() ? folder
                                                  : QFileDialog::getExistingDirectory(this, tr("Move %n Item(s) To", nullptr, int(paths.size())), start);
    if (destination.isEmpty())
        return;
    QHash<QString, QString> moved;
    int done = 0;
    for (const QString &path : paths) {
        if (FileActions::isSameOrInside(destination, path))
            continue; // a folder into itself
        const QString target = QDir(destination).filePath(QFileInfo(path).fileName());
        if (RecentFiles::samePath(QDir::cleanPath(target), QDir::cleanPath(path)))
            continue;
        if (!QFileInfo::exists(path))
            continue; // inside a folder moved just before
        if (relocate(path, target, tr("Move"), &moved))
            ++done;
    }
    updateLinksAfterMove(moved); // one question for all of them
    m_index->refresh();
    statusBar()->showMessage(tr("Moved %n item(s) to %1", nullptr, done).arg(QDir::toNativeSeparators(destination)), 5000);
}

void MainWindow::deleteMany(const QStringList &paths)
{
    if (paths.isEmpty())
        return;
    bool unsaved = false;
    for (EditorTab *tab : allTabs()) {
        for (const QString &path : paths)
            unsaved = unsaved || (FileActions::isSameOrInside(tab->filePath(), path) && tab->isModified());
    }
    const QString root = m_index->root();
    QString question = tr("Delete %n item(s)?", nullptr, int(paths.size())) + u' ' + FileActions::removeExplanation(paths.first(), root);
    if (unsaved)
        question += QStringLiteral("\n\n") + tr("Unsaved changes in their open tabs will be lost.");
    // Settings → Files: without confirmation, unless something unsaved would go too.
    if (AppSettings::instance().confirmDelete() || unsaved) {
        QMessageBox box(QMessageBox::Question, tr("Delete"), question, QMessageBox::Cancel, this);
        box.setDetailedText(paths.join(u'\n'));
        QPushButton *remove = box.addButton(tr("Delete"), QMessageBox::DestructiveRole);
        box.setDefaultButton(QMessageBox::Cancel);
        box.exec();
        if (box.clickedButton() != remove)
            return;
    }
    QStringList failed;
    for (const QString &path : paths) {
        if (!QFileInfo::exists(path))
            continue; // inside a folder deleted just before
        const FileActions::Result result = FileActions::remove(path, root, this);
        if (!result.ok) {
            failed << tr("%1: %2").arg(QDir::toNativeSeparators(path), result.error);
            continue;
        }
        for (EditorTab *tab : allTabs()) {
            if (FileActions::isSameOrInside(tab->filePath(), path))
                discardTab(tab);
        }
        RecentFiles::remove(path);
        Bookmarks::removed(path);
        m_history.remove(QDir::cleanPath(path));
    }
    updateHistoryActions();
    if (!failed.isEmpty())
        QMessageBox::warning(this, tr("Delete"), tr("Some items couldn't be deleted:\n%1").arg(failed.join(u'\n')));
    else
        statusBar()->showMessage(tr("Deleted %n item(s)", nullptr, int(paths.size())), 5000);
}

void MainWindow::deletePath(const QString &path)
{
    const QFileInfo info(path);
    QList<EditorTab *> affected;
    bool unsaved = false;
    for (EditorTab *tab : allTabs()) {
        if (FileActions::isSameOrInside(tab->filePath(), path)) {
            affected << tab;
            unsaved = unsaved || tab->isModified();
        }
    }

    const QString root = m_index->root();
    QString question = info.isDir() ? tr("Delete the folder “%1” and everything in it?").arg(info.fileName())
                                    : tr("Delete “%1”?").arg(info.fileName());
    question += u' ' + FileActions::removeExplanation(path, root);
    if (unsaved)
        question += QStringLiteral("\n\n") + tr("Unsaved changes in its open tabs will be lost.");
    // Files the note embeds that no other note links to: they can go with it.
    QStringList attachments;
    if (const auto note = m_index->notes().value(QDir::cleanPath(path)); note && !info.isDir()) {
        for (const md::NoteLink &link : note->scan.links) {
            if (!link.embed)
                continue;
            const QString target = m_index->resolveIndexed(QString::fromStdU16String(link.target), link.wiki, note->path);
            if (target.isEmpty() || MarkdownEditor::isMarkdownFile(target) || attachments.contains(target))
                continue;
            const QList<NoteIndex::Backlink> users = m_index->backlinks(target);
            if (std::all_of(users.begin(), users.end(), [&](const NoteIndex::Backlink &b) { return RecentFiles::samePath(b.source, note->path); }))
                attachments << target;
        }
    }
    bool withAttachments = false;
    if (AppSettings::instance().confirmDelete() || unsaved || !attachments.isEmpty()) {
        QMessageBox box(QMessageBox::Question, tr("Delete"), question, QMessageBox::Cancel, this);
        QPushButton *remove = box.addButton(tr("Delete"), QMessageBox::DestructiveRole);
        box.setDefaultButton(QMessageBox::Cancel);
        auto *also = attachments.isEmpty() ? nullptr
                                           : new QCheckBox(tr("Also delete %n attachment(s) only this note uses", nullptr,
                                                              int(attachments.size())), &box);
        if (also) {
            also->setObjectName(QStringLiteral("deleteAttachments"));
            box.setCheckBox(also);
            QStringList names;
            for (const QString &file : std::as_const(attachments))
                names << QDir::toNativeSeparators(file);
            box.setDetailedText(names.join(u'\n'));
        }
        box.exec();
        if (box.clickedButton() != remove)
            return;
        withAttachments = also && also->isChecked();
    }

    FileActions::Result result = FileActions::remove(path, root, this);
    if (!result.ok && AppSettings::instance().deleteTo() != u"permanent") {
        QMessageBox failed(QMessageBox::Warning, tr("Delete"),
                           tr("Cannot move %1 to the trash:\n%2\n\nDelete it permanently instead? This can't be undone.")
                               .arg(QDir::toNativeSeparators(path), result.error),
                           QMessageBox::Cancel, this);
        QPushButton *permanent = failed.addButton(tr("Delete Permanently"), QMessageBox::DestructiveRole);
        failed.setDefaultButton(QMessageBox::Cancel);
        failed.exec();
        if (failed.clickedButton() != permanent)
            return;
        result = FileActions::removePermanently(path, this);
    }
    if (!result.ok) {
        QMessageBox::warning(this, tr("Delete"), tr("Cannot delete %1:\n%2").arg(QDir::toNativeSeparators(path), result.error));
        return;
    }
    for (EditorTab *tab : std::as_const(affected))
        discardTab(tab);
    RecentFiles::remove(path);
    Bookmarks::removed(path);
    m_history.remove(QDir::cleanPath(path));
    if (withAttachments) {
        for (const QString &file : std::as_const(attachments)) {
            if (FileActions::remove(file, root, this).ok) {
                for (EditorTab *tab : allTabs()) {
                    if (RecentFiles::samePath(tab->filePath(), file))
                        discardTab(tab);
                }
                RecentFiles::remove(file);
                Bookmarks::removed(file);
            }
        }
    }
    updateHistoryActions();
    statusBar()->showMessage(tr("Deleted %1").arg(info.fileName()), 5000);
}

int MainWindow::renameTag(const QString &from, const QString &to)
{
    const QString wanted = from.toLower();
    QStringList notes;
    for (const auto &note : m_index->notes()) {
        for (const std::u16string &tag : note->scan.tags) {
            const QString low = QString::fromStdU16String(tag).toLower();
            if (low == wanted || low.startsWith(wanted + u'/')) {
                notes << note->path;
                break;
            }
        }
    }
    if (notes.isEmpty())
        return 0;
    QList<std::pair<QString, std::function<std::optional<QString>(const QString &)>>> changes;
    for (const QString &path : std::as_const(notes)) {
        changes.append({path, [from, to](const QString &text) -> std::optional<QString> {
            return QString::fromStdU16String(md::renameTag(text.toStdU16String(), from.toStdU16String(), to.toStdU16String()));
        }});
    }
    const QStringList failed = changeNotes(changes);
    if (!failed.isEmpty())
        QMessageBox::warning(this, tr("Rename Tag"), failed.join(u'\n'));
    statusBar()->showMessage(tr("Renamed #%1 to #%2 in %n note(s)", nullptr, int(notes.size() - failed.size())).arg(from, to), 6000);
    m_index->refresh();
    return int(notes.size() - failed.size());
}

bool MainWindow::renameHeading(EditorTab *tab, int block, const QString &text)
{
    if (!tab || tab->isUntitled())
        return false;
    MarkdownEditor *editor = tab->editor();
    const QString path = tab->filePath();
    const QString before = editor->document()->toPlainText();
    const md::NoteScan scan = md::scanNote(before.toStdU16String());
    QString old;
    for (const md::Heading &heading : scan.headings) {
        if (heading.line == block)
            old = QString::fromStdU16String(heading.text);
    }
    const QTextBlock line = editor->document()->findBlockByNumber(block);
    const auto *data = static_cast<const BlockData *>(line.userData());
    if (old.isEmpty() || !data || text.trimmed().isEmpty())
        return false;

    // The anchor a link writes for `old`, rewritten for `text` in the same style: the heading's text (encoded in
    // Markdown links) or its slug.
    const auto newAnchor = [old, text](const md::LinkToRewrite &link) -> std::optional<std::u16string> {
        const QString anchor = QString::fromStdU16String(link.anchor);
        const QString decoded = link.wiki ? anchor : QUrl::fromPercentEncoding(anchor.toUtf8());
        if (decoded.compare(old, Qt::CaseInsensitive) == 0) {
            QString written = text;
            if (!link.wiki)
                written.replace(u'%', QStringLiteral("%25")).replace(u' ', QStringLiteral("%20"));
            return written.toStdU16String();
        }
        if (!decoded.contains(u' ') && decoded == NoteIndex::slug(old))
            return NoteIndex::slug(text).toStdU16String();
        return std::nullopt;
    };

    // This note: the heading and its own [[#Heading]] links, one undo step.
    QStringList lines = before.split(u'\n');
    const int contentStart = std::min(data->info.contentStart, int(lines[block].size()));
    QString headingLine = lines[block];
    const int at = int(headingLine.indexOf(old, contentStart));
    headingLine = at >= 0 ? headingLine.left(at) + text + headingLine.mid(at + old.size()) : headingLine.left(contentStart) + text;
    lines[block] = headingLine;
    const std::u16string mine = md::rewriteAnchors(lines.join(u'\n').toStdU16String(), [&](const md::LinkToRewrite &link) -> std::optional<std::u16string> {
        if (!link.target.empty() && m_index->resolveIndexed(QString::fromStdU16String(link.target), link.wiki, path) != path)
            return std::nullopt;
        return newAnchor(link);
    });
    editor->applyText(QString::fromStdU16String(mine));

    // Other notes.
    const QString mode = AppSettings::instance().updateLinks();
    QSet<QString> sources;
    int count = 0;
    for (const NoteIndex::Backlink &link : m_index->backlinks(path)) {
        const QString decoded = QUrl::fromPercentEncoding(link.anchor.toUtf8());
        if (link.source != path && (decoded.compare(old, Qt::CaseInsensitive) == 0 || decoded == NoteIndex::slug(old))) {
            sources.insert(link.source);
            ++count;
        }
    }
    if (sources.isEmpty() || mode == u"never")
        return true;
    if (mode != u"always") {
        const auto answer = QMessageBox::question(this, tr("Update Links"),
                                                  tr("Update %n link(s) to this heading in other notes?", nullptr, count),
                                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
        if (answer != QMessageBox::Yes)
            return true;
    }
    QList<std::pair<QString, std::function<std::optional<QString>(const QString &)>>> changes;
    for (const QString &source : std::as_const(sources)) {
        // The links written to this note, worked out here: the change may run off the GUI thread, away from the index.
        QSet<std::pair<QString, bool>> toThisNote;
        if (const auto note = m_index->notes().value(source)) {
            for (const md::NoteLink &link : note->scan.links) {
                const QString written = QString::fromStdU16String(link.target);
                if (m_index->resolveIndexed(written, link.wiki, source) == path)
                    toThisNote.insert({written, link.wiki});
            }
        }
        changes.append({source, [toThisNote, newAnchor](const QString &note) -> std::optional<QString> {
            const std::u16string result = md::rewriteAnchors(note.toStdU16String(), [&](const md::LinkToRewrite &link) -> std::optional<std::u16string> {
                if (link.target.empty() || !toThisNote.contains({QString::fromStdU16String(link.target), link.wiki}))
                    return std::nullopt;
                return newAnchor(link);
            });
            return QString::fromStdU16String(result);
        }});
    }
    const QStringList failed = changeNotes(changes);
    if (!failed.isEmpty())
        QMessageBox::warning(this, tr("Update Links"), failed.join(u'\n'));
    else
        statusBar()->showMessage(tr("Updated %n link(s) to the heading", nullptr, count), 5000);
    return true;
}

void MainWindow::runQueryBlock(const QString &query)
{
    if (m_runningQueries.contains(query) || m_index->root().isEmpty() || m_index->scanning())
        return;
    m_runningQueries.insert(query);
    m_staleQueries.remove(query);
    const QStringList files = m_index->files();
    // Obsidian's syntax always (parentheses make it so even for plain words): whole notes match.
    const SearchPanel::Query search{QStringLiteral("(%1)").arg(query), false, false, m_index->root()};
    auto *watcher = new QFutureWatcher<QList<SearchPanel::FileMatches>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, query] {
        QList<QueryBlock::Result> results;
        for (const SearchPanel::FileMatches &file : watcher->result()) {
            QueryBlock::Result result;
            result.path = file.path;
            result.name = MarkdownEditor::isMarkdownFile(file.path) ? QFileInfo(file.path).completeBaseName()
                                                                    : QFileInfo(file.path).fileName();
            for (const SearchPanel::Match &match : file.matches) {
                if (match.length == 0)
                    continue; // matched by its name, path or tags: no line to show
                ++result.matches;
                result.lines << match.text;
            }
            results << result;
        }
        watcher->deleteLater();
        m_runningQueries.remove(query);
        m_queryResults.insert(query, results);
        if (m_staleQueries.contains(query))
            QMetaObject::invokeMethod(this, [this, query] { runQueryBlock(query); }, Qt::QueuedConnection);
        QueryBlock::clearCache();
        for (EditorTab *tab : allTabs())
            tab->editor()->refreshDrawnBlocks();
    });
    watcher->setFuture(runInBackground([files, search] { return SearchPanel::run(files, search, nullptr); }));
}

void MainWindow::refreshBases()
{
    QList<BaseView *> views;
    for (EditorTab *tab : allTabs()) {
        if (BaseView *base = tab->baseView())
            views << base;
    }
    if (views.isEmpty() && !m_basesWanted)
        return;
    if (m_index->root().isEmpty()) {
        m_baseContext.reset();
        for (BaseView *base : std::as_const(views))
            base->setContext(nullptr, {});
        return;
    }
    if (m_baseBuild->isRunning()) {
        m_basesAgain = true;
        return;
    }
    const BaseData::Input input = BaseData::snapshot(*m_index, {});
    m_baseBuild->setFuture(runInBackground([input] { return BaseData::build(input); }));
}

void MainWindow::newBase(const QString &folder)
{
    bool ok = false;
    QString name = QInputDialog::getText(this, tr("New Base"), tr("Name:"), QLineEdit::Normal, tr("Untitled"), &ok).trimmed();
    if (!ok)
        return;
    if (const QString problem = FileActions::checkName(name); !problem.isEmpty()) {
        QMessageBox::warning(this, tr("New Base"), problem);
        return;
    }
    if (!EditorTab::isBaseFile(name))
        name += QStringLiteral(".base");
    const FileActions::Result result = FileActions::createFile(QDir(folder).filePath(name), this);
    if (!result.ok) {
        QMessageBox::warning(this, tr("New Base"), tr("Cannot create %1:\n%2").arg(name, result.error));
        return;
    }
    if (!openFile(result.path))
        return;
    // What Obsidian writes into a new base: one table.
    if (EditorTab *tab = currentTab(); tab && tab->baseView() && tab->editor()->markdown().isEmpty()) {
        tab->editor()->applyText(QStringLiteral("views:\n  - type: table\n    name: Table\n"));
        save(tab);
    }
}

void MainWindow::newCanvas(const QString &folder)
{
    bool ok = false;
    QString name = QInputDialog::getText(this, tr("New Canvas"), tr("Name:"), QLineEdit::Normal, tr("Untitled"), &ok)
                       .trimmed();
    if (!ok)
        return;
    if (const QString problem = FileActions::checkName(name); !problem.isEmpty()) {
        QMessageBox::warning(this, tr("New Canvas"), problem);
        return;
    }
    if (!EditorTab::isCanvasFile(name))
        name += QStringLiteral(".canvas");
    const FileActions::Result result = FileActions::createFile(QDir(folder).filePath(name), this);
    if (!result.ok) {
        QMessageBox::warning(this, tr("New Canvas"), tr("Cannot create %1:\n%2").arg(name, result.error));
        return;
    }
    openFile(result.path);
}

void MainWindow::newNote(const QString &folder)
{
    bool ok = false;
    QString name = QInputDialog::getText(this, tr("New Note"), tr("Name:"), QLineEdit::Normal, tr("Untitled"), &ok)
                       .trimmed();
    if (!ok)
        return;
    if (const QString problem = FileActions::checkName(name); !problem.isEmpty()) {
        QMessageBox::warning(this, tr("New Note"), problem);
        return;
    }
    if (QFileInfo(name).suffix().isEmpty())
        name += QStringLiteral(".md"); // any other extension makes a text file of that type
    const FileActions::Result result = FileActions::createFile(QDir(folder).filePath(name), this);
    if (!result.ok) {
        QMessageBox::warning(this, tr("New Note"), tr("Cannot create %1:\n%2").arg(name, result.error));
        return;
    }
    openFile(result.path);
}

void MainWindow::newFolder(const QString &folder)
{
    bool ok = false;
    const QString name =
        QInputDialog::getText(this, tr("New Folder"), tr("Name:"), QLineEdit::Normal, tr("New folder"), &ok).trimmed();
    if (!ok)
        return;
    if (const QString problem = FileActions::checkName(name); !problem.isEmpty()) {
        QMessageBox::warning(this, tr("New Folder"), problem);
        return;
    }
    const FileActions::Result result = FileActions::createFolder(QDir(folder).filePath(name), this);
    if (!result.ok) {
        QMessageBox::warning(this, tr("New Folder"), tr("Cannot create %1:\n%2").arg(name, result.error));
        return;
    }
    m_fileSidebar->selectFile(result.path);
}

void MainWindow::duplicateFile(const QString &path)
{
    const FileActions::Result result = FileActions::duplicate(path, this);
    if (!result.ok) {
        QMessageBox::warning(this, tr("Make a Copy"),
                             tr("Cannot copy %1:\n%2").arg(QDir::toNativeSeparators(path), result.error));
        return;
    }
    openFile(result.path);
}
