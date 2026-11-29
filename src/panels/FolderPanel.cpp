#include "panels/FolderPanel.h"

#include "app/AppSettings.h"
#include "app/Background.h"
#include "app/Bookmarks.h"
#include "app/FileActions.h"
#include "editor/EditorTheme.h"

#include <QDir>
#include <QDirIterator>
#include <QEvent>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QScopedValueRollback>
#include <QSettings>
#include <QSortFilterProxyModel>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>

// Obsidian-style listing: no icons, notes shown without their .md extension. Renaming in place goes
// through `renamer` (the main window), never QFileSystemModel's own rename, which would block the GUI
// thread on a slow drive and leave open tabs pointing at the old name.
class NotesModel : public QFileSystemModel {
public:
    using QFileSystemModel::QFileSystemModel;

    std::function<void(const QString &path, const QString &newName)> renamer;
    std::function<void(const QString &path, const QString &folder)> mover;
    QString root;

    // Dragging items within the tree moves them, through `mover` like renames. Drops from elsewhere (a file
    // manager) are refused rather than moving the user's files around by surprise.
    Qt::DropActions supportedDropActions() const override { return Qt::MoveAction; }

    bool canDropMimeData(const QMimeData *data, Qt::DropAction, int, int, const QModelIndex &parent) const override
    {
        return mover && data->hasUrls() && insideRoot(data) && (!parent.isValid() || isDir(parent));
    }

    bool dropMimeData(const QMimeData *data, Qt::DropAction action, int row, int column,
                      const QModelIndex &parent) override
    {
        if (!canDropMimeData(data, action, row, column, parent))
            return false;
        const QString folder = parent.isValid() ? filePath(parent) : root;
        for (const QUrl &url : data->urls()) {
            const QString path = url.toLocalFile();
            if (QFileInfo(path).absolutePath() != folder && !FileActions::isSameOrInside(folder, path))
                mover(path, folder);
        }
        return false; // the model sees the move on disk by itself
    }

private:
    bool insideRoot(const QMimeData *data) const
    {
        const QList<QUrl> urls = data->urls();
        return !root.isEmpty() && std::all_of(urls.begin(), urls.end(), [this](const QUrl &url) {
            return url.isLocalFile() && FileActions::isSameOrInside(url.toLocalFile(), root);
        });
    }

public:

    static QString hiddenSuffix(const QString &name)
    {
        for (const QString &suffix : {QStringLiteral(".md"), QStringLiteral(".markdown")}) {
            if (name.endsWith(suffix, Qt::CaseInsensitive) && name.size() > suffix.size())
                return name.right(suffix.size());
        }
        return {};
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (index.column() == 0) {
            if (role == Qt::DecorationRole)
                return {};
            if ((role == Qt::DisplayRole || role == Qt::EditRole) && !isDir(index)) {
                const QString name = fileName(index);
                return name.chopped(hiddenSuffix(name).size());
            }
        }
        return QFileSystemModel::data(index, role);
    }

    bool setData(const QModelIndex &index, const QVariant &value, int role) override
    {
        if (role != Qt::EditRole || index.column() != 0 || !renamer)
            return false;
        const QString old = fileName(index);
        QString name = value.toString().trimmed();
        const QString suffix = isDir(index) ? QString() : hiddenSuffix(old);
        if (!suffix.isEmpty() && !name.endsWith(suffix, Qt::CaseInsensitive))
            name += suffix; // the extension wasn't shown, so it wasn't meant to go
        if (!name.isEmpty() && name != old)
            renamer(filePath(index), name);
        return false; // the model sees the rename on disk by itself
    }
};

// The tree's order: folders first whatever the direction (QFileSystemModel puts them last when descending),
// names in natural order ("2" before "10"), or the modification time.
class SortProxy : public QSortFilterProxyModel {
public:
    explicit SortProxy(QObject *parent)
        : QSortFilterProxyModel(parent)
    {
        setDynamicSortFilter(true);
    }

    // "note 2" before "note 10": runs of digits compare as numbers, the rest without case. (QCollator's numeric
    // mode needs ICU, which not every Qt build has.)
    static int naturalCompare(const QString &a, const QString &b)
    {
        qsizetype i = 0;
        qsizetype j = 0;
        while (i < a.size() && j < b.size()) {
            if (a[i].isDigit() && b[j].isDigit()) {
                qsizetype ei = i;
                qsizetype ej = j;
                while (ei < a.size() && a[ei].isDigit())
                    ++ei;
                while (ej < b.size() && b[ej].isDigit())
                    ++ej;
                QStringView x = QStringView(a).mid(i, ei - i);
                QStringView y = QStringView(b).mid(j, ej - j);
                while (x.size() > 1 && x.front() == u'0')
                    x = x.mid(1);
                while (y.size() > 1 && y.front() == u'0')
                    y = y.mid(1);
                if (x.size() != y.size())
                    return x.size() < y.size() ? -1 : 1;
                if (const int c = x.compare(y); c != 0)
                    return c;
                i = ei;
                j = ej;
                continue;
            }
            const QChar ca = a[i].toCaseFolded();
            const QChar cb = b[j].toCaseFolded();
            if (ca != cb)
                return QString::localeAwareCompare(QString(ca), QString(cb)) < 0 ? -1 : 1;
            ++i;
            ++j;
        }
        return int(a.size() - i) - int(b.size() - j);
    }
    enum class Key { Name, Modified, Created };
    Key key = Key::Name;
    void clearCache() { m_created.clear(); }
    // The explorer's filter: only these paths (matches and the folders above them) are shown under `root`.
    void setShown(const QString &root, std::optional<QSet<QString>> shown)
    {
        changeFilter([&] {
            m_root = root;
            m_shown = std::move(shown);
        });
    }
    bool filtering() const { return m_shown.has_value(); }

private:
    template<typename Change>
    void changeFilter(Change change)
    {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        beginFilterChange();
        change();
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
        change();
        invalidateFilter();
#endif
    }

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override
    {
        const auto *model = static_cast<const QFileSystemModel *>(sourceModel());
        const QString path = model->filePath(model->index(row, 0, parent));
        if (m_root.isEmpty() || !path.startsWith(m_root + u'/'))
            return true; // the root and the folders above it (which may be hidden ones, like ~/.local)
        // ".trash", ".obsidian", ".git": hidden like Obsidian hides them (Windows doesn't treat a dot as hidden).
        if (model->fileName(model->index(row, 0, parent)).startsWith(u'.'))
            return false;
        return !m_shown || m_shown->contains(path);
    }
    void setRoot(const QString &root)
    {
        changeFilter([&] { m_root = root; });
    }

    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override
    {
        const auto *model = static_cast<const QFileSystemModel *>(sourceModel());
        const bool leftDir = model->isDir(left);
        const bool rightDir = model->isDir(right);
        if (leftDir != rightDir) // the sort flips the result when descending: flip it back for this rule
            return (sortOrder() == Qt::AscendingOrder) ? leftDir : rightDir;
        if (key != Key::Name) {
            const QDateTime a = key == Key::Created ? created(model, left) : model->lastModified(left);
            const QDateTime b = key == Key::Created ? created(model, right) : model->lastModified(right);
            if (a != b)
                return a < b;
        }
        return naturalCompare(model->fileName(left), model->fileName(right)) < 0;
    }

private:
    // Creation times aren't in the model: read once per file (the modification time where there's none).
    QDateTime created(const QFileSystemModel *model, const QModelIndex &index) const
    {
        const QString path = model->filePath(index);
        auto it = m_created.find(path);
        if (it == m_created.end()) {
            const QFileInfo info(path);
            it = m_created.insert(path, info.birthTime().isValid() ? info.birthTime() : info.lastModified());
        }
        return *it;
    }

    mutable QHash<QString, QDateTime> m_created;
    QString m_root;
    std::optional<QSet<QString>> m_shown;
};

FolderPanel::FolderPanel(QWidget *parent)
    : QWidget(parent)
    , m_model(new NotesModel(this))
    , m_proxy(new SortProxy(this))
    , m_filter(new QLineEdit(this))
    , m_filterTimer(new QTimer(this))
    , m_tree(new QTreeView(this))
    , m_title(new QLabel(tr("No folder open"), this))
    , m_bookmarksTitle(new QLabel(tr("Bookmarks"), this))
    , m_bookmarks(new QListWidget(this))
{
    // Every file: any text file can be edited, and others open in their own application.
    m_model->setFilter(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot);
    m_model->setReadOnly(false); // names are editable; see NotesModel::setData
    // Queued: the rename waits for the disk in a nested event loop, which must not run inside the view's
    // commitData (the name editor is destroyed meanwhile, and the view then touches it).
    m_model->renamer = [this](const QString &path, const QString &name) {
        QMetaObject::invokeMethod(this, [this, path, name] { emit renameRequested(path, name); }, Qt::QueuedConnection);
    };
    m_model->mover = [this](const QString &path, const QString &folder) { // queued for the same reason
        QMetaObject::invokeMethod(this, [this, path, folder] { emit moveRequested(path, folder); }, Qt::QueuedConnection);
    };

    m_proxy->setSourceModel(m_model);
    m_tree->setModel(m_proxy);
    m_tree->setHeaderHidden(true);
    for (int column = 1; column < m_model->columnCount(); ++column)
        m_tree->hideColumn(column);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection); // Ctrl/Shift+click: several at once
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->setIndentation(14);
    m_tree->setUniformRowHeights(true);
    m_tree->setAnimated(true);
    m_tree->setVisible(false);
    m_tree->setEditTriggers(QAbstractItemView::EditKeyPressed); // F2; a click opens the file
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QWidget::customContextMenuRequested, this, &FolderPanel::showContextMenu);
    m_tree->installEventFilter(this);
    m_tree->setDragDropMode(QAbstractItemView::DragDrop);
    m_tree->setDefaultDropAction(Qt::MoveAction);
    m_tree->setDropIndicatorShown(true);

    // Bookmarks: above the tree, hidden while there are none. Clicking opens; dragging reorders.
    m_bookmarksTitle->setContentsMargins(12, 6, 6, 2);
    m_bookmarks->setFrameShape(QFrame::NoFrame);
    m_bookmarks->setDragDropMode(QAbstractItemView::InternalMove);
    m_bookmarks->setContextMenuPolicy(Qt::CustomContextMenu);
    m_bookmarks->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(m_bookmarks, &QWidget::customContextMenuRequested, this, &FolderPanel::showBookmarkMenu);
    connect(m_bookmarks, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        const Bookmarks::Entry entry = Bookmarks::parse(item->data(Qt::UserRole).toString());
        if (entry.kind == Bookmarks::Kind::Group) { // a group's header folds it
            Bookmarks::setCollapsed(entry.group, !Bookmarks::isCollapsed(entry.group));
            refreshBookmarks();
        } else if (entry.kind == Bookmarks::Kind::Search)
            emit searchRequested(entry.query);
        else if (entry.kind == Bookmarks::Kind::Heading)
            emit headingRequested(entry.path, entry.heading);
        else if (QFileInfo(entry.path).isDir())
            emit rootRequested(entry.path);
        else
            emit fileActivated(entry.path);
    });
    connect(m_bookmarks->model(), &QAbstractItemModel::rowsMoved, this, [this] {
        QStringList order;
        for (int i = 0; i < m_bookmarks->count(); ++i)
            order << m_bookmarks->item(i)->data(Qt::UserRole).toString();
        Bookmarks::setOrder(order);
    });
    connect(&AppSettings::instance(), &AppSettings::changed, this, [this](const QString &key) {
        if (key == QLatin1String(AppSettings::bookmarksKey))
            refreshBookmarks();
    });

    // Sorting and collapsing, as Obsidian's file explorer toolbar has them.
    auto *sortButton = new QToolButton(this);
    sortButton->setText(QStringLiteral("⇅"));
    sortButton->setToolTip(tr("Change sort order"));
    sortButton->setAutoRaise(true);
    sortButton->setPopupMode(QToolButton::InstantPopup);
    auto *sortMenu = new QMenu(sortButton);
    const std::pair<Sort, QString> sorts[] = {{Sort::NameAscending, tr("File Name (A to Z)")},
                                              {Sort::NameDescending, tr("File Name (Z to A)")},
                                              {Sort::ModifiedNewest, tr("Modified Time (New to Old)")},
                                              {Sort::ModifiedOldest, tr("Modified Time (Old to New)")},
                                              {Sort::CreatedNewest, tr("Created Time (New to Old)")},
                                              {Sort::CreatedOldest, tr("Created Time (Old to New)")}};
    for (const auto &[sort, label] : sorts) {
        QAction *action = sortMenu->addAction(label, this, [this, sort] { setSort(sort); });
        action->setCheckable(true);
        action->setData(int(sort));
    }
    connect(sortMenu, &QMenu::aboutToShow, sortMenu, [this, sortMenu] {
        for (QAction *action : sortMenu->actions())
            action->setChecked(action->data().toInt() == int(m_sort));
    });
    sortButton->setMenu(sortMenu);
    auto *collapseButton = new QToolButton(this);
    collapseButton->setText(QStringLiteral("⊟"));
    collapseButton->setToolTip(tr("Collapse all"));
    collapseButton->setAutoRaise(true);
    connect(collapseButton, &QToolButton::clicked, this, &FolderPanel::collapseAll);

    // Filter: names containing every typed word; the folder is searched in the background (the model only
    // knows folders that were opened).
    auto *filterButton = new QToolButton(this);
    filterButton->setText(QStringLiteral("⌕"));
    filterButton->setToolTip(tr("Filter files"));
    filterButton->setAutoRaise(true);
    filterButton->setCheckable(true);
    m_filter->setPlaceholderText(tr("Filter by name…"));
    m_filter->setClearButtonEnabled(true);
    m_filter->setVisible(false);
    m_filter->installEventFilter(this);
    m_filterTimer->setSingleShot(true);
    m_filterTimer->setInterval(200);
    connect(filterButton, &QToolButton::toggled, this, [this](bool on) {
        m_filter->setVisible(on);
        if (on) {
            m_filter->setFocus();
        } else {
            m_filter->clear();
            applyFilter();
        }
    });
    connect(m_filter, &QLineEdit::textChanged, m_filterTimer, qOverload<>(&QTimer::start));
    connect(m_filterTimer, &QTimer::timeout, this, &FolderPanel::applyFilter);
    m_filterButton = filterButton;

    auto *openButton = new QToolButton(this);
    openButton->setText(QStringLiteral("…"));
    openButton->setToolTip(tr("Open folder"));
    openButton->setAutoRaise(true);
    connect(openButton, &QToolButton::clicked, this, &FolderPanel::openFolderRequested);

    QFont titleFont = m_title->font();
    titleFont.setBold(true);
    m_title->setFont(titleFont);
    m_title->setTextInteractionFlags(Qt::NoTextInteraction);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(12, 8, 6, 4);
    header->addWidget(m_title, 1);
    header->addWidget(filterButton);
    header->addWidget(sortButton);
    header->addWidget(collapseButton);
    header->addWidget(openButton);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(header);
    auto *filterRow = new QHBoxLayout;
    filterRow->setContentsMargins(8, 0, 6, 4);
    filterRow->addWidget(m_filter);
    layout->addLayout(filterRow);
    layout->addWidget(m_bookmarksTitle);
    layout->addWidget(m_bookmarks);
    layout->addWidget(m_tree, 1);
    layout->addStretch(); // keeps the header at the top while no folder is open

    // Single click opens a file, like in Obsidian; folders toggle.
    connect(m_tree, &QTreeView::clicked, this, [this](const QModelIndex &index) {
        // Ctrl/Shift+click builds a selection (to move or delete several), as in Obsidian: nothing opens.
        if (QGuiApplication::keyboardModifiers() & (Qt::ControlModifier | Qt::ShiftModifier))
            return;
        if (m_model->isDir(source(index)))
            m_tree->setExpanded(index, !m_tree->isExpanded(index));
        else
            emit fileActivated(m_model->filePath(source(index)));
    });

    applyStyle();
    refreshBookmarks();
    setSort(Sort(QSettings().value(QStringLiteral("explorer/sort"), int(Sort::NameAscending)).toInt()));
}

void FolderPanel::setSort(Sort sort)
{
    m_sort = sort;
    QSettings().setValue(QStringLiteral("explorer/sort"), int(sort));
    // QFileSystemModel's column 3 is the modification date; folders stay above files either way.
    const bool ascending = sort == Sort::NameAscending || sort == Sort::ModifiedOldest || sort == Sort::CreatedOldest;
    auto *proxy = static_cast<SortProxy *>(m_proxy);
    proxy->key = sort == Sort::NameAscending || sort == Sort::NameDescending ? SortProxy::Key::Name
                 : sort == Sort::CreatedNewest || sort == Sort::CreatedOldest ? SortProxy::Key::Created
                                                                              : SortProxy::Key::Modified;
    proxy->clearCache();
    m_proxy->invalidate();
    m_proxy->sort(0, ascending ? Qt::AscendingOrder : Qt::DescendingOrder);
}

void FolderPanel::collapseAll()
{
    m_tree->collapseAll();
}

QModelIndex FolderPanel::source(const QModelIndex &index) const
{
    return m_proxy->mapToSource(index);
}

QModelIndex FolderPanel::view(const QModelIndex &index) const
{
    return m_proxy->mapFromSource(index);
}

QStringList FolderPanel::selectedPaths() const
{
    QStringList paths;
    for (const QModelIndex &index : m_tree->selectionModel()->selectedRows(0))
        paths << m_model->filePath(source(index));
    return paths;
}

void FolderPanel::refreshBookmarks()
{
    m_bookmarks->clear();
    QString group;
    bool collapsed = false;
    for (const QString &bookmark : Bookmarks::list()) {
        const Bookmarks::Entry entry = Bookmarks::parse(bookmark);
        if (entry.kind == Bookmarks::Kind::Group) {
            group = entry.group;
            collapsed = Bookmarks::isCollapsed(group);
            auto *header = new QListWidgetItem((collapsed ? QStringLiteral("▸ ") : QStringLiteral("▾ ")) + group, m_bookmarks);
            QFont bold = header->font();
            bold.setBold(true);
            header->setFont(bold);
            header->setData(Qt::UserRole, bookmark);
            continue;
        }
        QString name = Bookmarks::title(entry);
        if (entry.kind == Bookmarks::Kind::Path) {
            const QFileInfo info(entry.path);
            name = info.fileName().isEmpty() ? entry.path : info.fileName();
            name.chop(NotesModel::hiddenSuffix(name).size());
        }
        // No stat here: a bookmark on a disconnected network drive must not hang the window.
        auto *item = new QListWidgetItem(group.isEmpty() ? name : QStringLiteral("    ") + name, m_bookmarks);
        item->setData(Qt::UserRole, bookmark);
        item->setHidden(collapsed);
        item->setToolTip(entry.kind == Bookmarks::Kind::Search ? entry.query : QDir::toNativeSeparators(entry.path));
    }
    const bool any = m_bookmarks->count() > 0;
    m_bookmarksTitle->setVisible(any);
    m_bookmarks->setVisible(any);
    int visible = 0;
    for (int i = 0; i < m_bookmarks->count(); ++i)
        visible += !m_bookmarks->item(i)->isHidden();
    const int rows = std::clamp(visible, 1, 8);
    m_bookmarks->setFixedHeight(any ? rows * m_bookmarks->sizeHintForRow(0) + 6 : 0);
}

void FolderPanel::showBookmarkMenu(const QPoint &pos)
{
    QListWidgetItem *item = m_bookmarks->itemAt(pos);
    QMenu menu(this);
    const auto newGroup = [this] {
        QMetaObject::invokeMethod(this, [this] {
            bool ok = false;
            const QString name = QInputDialog::getText(this, tr("New Group"), tr("Name:"), QLineEdit::Normal, QString(), &ok);
            if (ok)
                Bookmarks::addGroup(name);
        }, Qt::QueuedConnection);
    };
    if (!item) {
        menu.addAction(tr("&New Group…"), this, newGroup);
        menu.exec(m_bookmarks->viewport()->mapToGlobal(pos));
        return;
    }
    const QString bookmark = item->data(Qt::UserRole).toString();
    const Bookmarks::Entry entry = Bookmarks::parse(bookmark);
    if (entry.kind == Bookmarks::Kind::Group) {
        const QString group = entry.group;
        menu.addAction(tr("Re&name Group…"), this, [this, group] {
            QMetaObject::invokeMethod(this, [this, group] {
                bool ok = false;
                const QString name = QInputDialog::getText(this, tr("Rename Group"), tr("Name:"), QLineEdit::Normal, group, &ok);
                if (ok)
                    Bookmarks::renameGroup(group, name);
            }, Qt::QueuedConnection);
        });
        menu.addAction(tr("&Delete Group"), this, [group] { Bookmarks::removeGroup(group); });
        menu.addSeparator();
        menu.addAction(tr("&New Group…"), this, newGroup);
        menu.exec(m_bookmarks->viewport()->mapToGlobal(pos));
        return;
    }
    const QString path = entry.path;
    menu.addAction(tr("&Remove Bookmark"), this, [bookmark] { Bookmarks::remove(bookmark); });
    QMenu *move = menu.addMenu(tr("Move to &Group"));
    const QString current = Bookmarks::groupOf(bookmark);
    QAction *none = move->addAction(tr("No Group"), this, [bookmark] { Bookmarks::moveToGroup(bookmark, {}); });
    none->setCheckable(true);
    none->setChecked(current.isEmpty());
    if (!Bookmarks::groups().isEmpty())
        move->addSeparator();
    for (const QString &group : Bookmarks::groups()) {
        QAction *to = move->addAction(QString(group).replace(u'&', QStringLiteral("&&")), this,
                                      [bookmark, group] { Bookmarks::moveToGroup(bookmark, group); });
        to->setCheckable(true);
        to->setChecked(group == current);
    }
    move->addSeparator();
    move->addAction(tr("New Group…"), this, newGroup);
    if (!path.isEmpty()) {
        menu.addSeparator();
        menu.addAction(FileActions::showInFileManagerLabel(), this, [path] { FileActions::showInFileManager(path); });
        FileActions::addCopyPathMenu(menu.addMenu(tr("Copy &Path")), path, m_root);
    }
    menu.exec(m_bookmarks->viewport()->mapToGlobal(pos));
}

QSet<QString> FolderPanel::filterMatches(const QString &root, const QString &query, int limit)
{
    const QStringList words = query.split(u' ', Qt::SkipEmptyParts);
    QSet<QString> shown;
    int found = 0;
    QDirIterator it(root, QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext() && found < limit) {
        const QString path = it.next();
        QString name = it.fileName();
        name.chop(NotesModel::hiddenSuffix(name).size());
        if (!std::all_of(words.cbegin(), words.cend(), [&](const QString &w) { return name.contains(w, Qt::CaseInsensitive); }))
            continue;
        ++found;
        // The match and the folders down to it.
        for (QString p = path; p.size() > root.size() && !shown.contains(p); p = QFileInfo(p).path())
            shown.insert(p);
    }
    return shown;
}

void FolderPanel::applyFilter()
{
    auto *proxy = static_cast<SortProxy *>(m_proxy);
    const QString query = m_filter->text().trimmed();
    const int generation = ++m_filterGeneration;
    if (query.isEmpty() || m_root.isEmpty()) {
        if (proxy->filtering()) {
            proxy->setShown(m_root, std::nullopt);
            m_tree->setRootIndex(view(m_model->index(m_root)));
        }
        return;
    }
    const QString root = m_root;
    auto *watcher = new QFutureWatcher<QSet<QString>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, generation, root, proxy] {
        watcher->deleteLater();
        if (generation != m_filterGeneration || root != m_root)
            return; // typed on, or another folder
        const QSet<QString> shown = watcher->result();
        proxy->setShown(root, shown);
        m_tree->setRootIndex(view(m_model->index(m_root)));
        // Folders with matches open (the model loads them as they're asked for).
        for (const QString &path : shown) {
            const QModelIndex index = m_model->index(path);
            if (m_model->isDir(index))
                m_tree->expand(view(index));
        }
    });
    watcher->setFuture(runInBackground([root, query] { return filterMatches(root, query, 2000); }));
}

void FolderPanel::setRootPath(const QString &path)
{
    m_root = QDir(path).absolutePath();
    static_cast<SortProxy *>(m_proxy)->setShown(m_root, std::nullopt);
    m_model->root = m_root;
    m_model->setRootPath(m_root);
    m_tree->setRootIndex(view(m_model->index(m_root)));
    m_tree->setVisible(true);
    m_title->setText(QDir(m_root).dirName().isEmpty() ? m_root : QDir(m_root).dirName());
    m_title->setToolTip(QDir::toNativeSeparators(m_root));
    emit rootChanged(m_root);
}

void FolderPanel::selectFile(const QString &path)
{
    if (m_root.isEmpty())
        return;
    const QModelIndex index = view(m_model->index(path));
    if (index.isValid()) {
        m_tree->setCurrentIndex(index);
        m_tree->scrollTo(index); // expands the folders above it
    }
}

bool FolderPanel::startRename(const QString &path)
{
    if (m_root.isEmpty() || !FileActions::isSameOrInside(path, m_root))
        return false;
    const QModelIndex index = view(m_model->index(path));
    if (!index.isValid())
        return false;
    m_tree->setCurrentIndex(index);
    m_tree->scrollTo(index);
    m_tree->setFocus(); // without it the name editor closes right away, and typing goes to the note
    m_tree->edit(index);
    return true;
}

bool FolderPanel::renameCurrent()
{
    const QModelIndex index = m_tree->currentIndex();
    if (!m_tree->hasFocus() || !index.isValid())
        return false;
    m_tree->edit(index);
    return true;
}

bool FolderPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_filter && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Escape) {
            m_filterButton->setChecked(false);
            return true;
        }
        if (key == Qt::Key_Down) { // into the results
            m_tree->setFocus();
            if (!m_tree->currentIndex().isValid())
                m_tree->setCurrentIndex(m_proxy->index(0, 0, m_tree->rootIndex()));
            return true;
        }
    }
    // While a name is edited, keys go to the editor, not the tree.
    if (watched == m_tree && event->type() == QEvent::KeyPress
        && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Delete) {
        const QStringList selected = selectedPaths();
        if (selected.size() > 1) {
            emit deleteManyRequested(selected);
            return true;
        }
        const QModelIndex index = m_tree->currentIndex();
        if (index.isValid()) {
            emit deleteRequested(m_model->filePath(source(index)));
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void FolderPanel::showContextMenu(const QPoint &pos)
{
    if (m_root.isEmpty())
        return;
    const QModelIndex index = m_tree->indexAt(pos);
    const bool item = index.isValid();
    const QString path = item ? m_model->filePath(source(index)) : m_root;
    const bool folder = !item || m_model->isDir(source(index));
    const QString parent = folder ? path : QFileInfo(path).absolutePath();

    QMenu menu(this);
    // Every action is queued: it runs once the menu is gone and back in the event loop, since several
    // open dialogs or start an editor in the tree.
    const auto add = [&](QMenu *to, const QString &text, std::function<void()> run) {
        return to->addAction(text, this, [this, run] { QMetaObject::invokeMethod(this, run, Qt::QueuedConnection); });
    };
    // Several items selected, the click on one of them: what can be done to all.
    const QStringList selected = selectedPaths();
    if (item && selected.size() > 1 && selected.contains(path)) {
        const qsizetype count = selected.size();
        add(&menu, tr("&Move %n Item(s) To…", nullptr, int(count)), [this, selected] { emit moveManyRequested(selected, QString()); });
        add(&menu, tr("&Bookmark %n Item(s)", nullptr, int(count)), [selected] {
            for (const QString &each : selected) {
                if (!Bookmarks::contains(each))
                    Bookmarks::toggle(each);
            }
        });
        menu.addSeparator();
        add(&menu, tr("De&lete %n Item(s)", nullptr, int(count)), [this, selected] { emit deleteManyRequested(selected); });
        menu.exec(m_tree->viewport()->mapToGlobal(pos));
        return;
    }
    add(&menu, tr("New &Note"), [this, parent] { emit newNoteRequested(parent); });
    add(&menu, tr("New Can&vas"), [this, parent] { emit newCanvasRequested(parent); });
    add(&menu, tr("New Bas&e"), [this, parent] { emit newBaseRequested(parent); });
    add(&menu, tr("New &Folder"), [this, parent] { emit newFolderRequested(parent); });
    if (item && !folder)
        add(&menu, tr("Make a &Copy"), [this, path] { emit duplicateRequested(path); });
    if (item)
        add(&menu, tr("&Move To…"), [this, path] { emit moveRequested(path, QString()); });
    add(&menu, Bookmarks::contains(path) ? tr("Remove &Bookmark") : tr("&Bookmark"), [path] { Bookmarks::toggle(path); });
    menu.addSeparator();

    if (folder)
        add(&menu, tr("&Search in Folder"), [this, path] { emit searchInFolderRequested(path); });
    if (item && folder) {
        add(&menu, tr("&Open as Root Folder"), [this, path] { emit rootRequested(path); });
    } else if (!item) {
        const QString up = QFileInfo(m_root).absolutePath();
        if (!up.isEmpty() && up != m_root)
            add(&menu, tr("Open Pa&rent Folder"), [this, up] { emit rootRequested(up); });
    }
    if (item && !folder)
        add(&menu, tr("Open &in Default App"), [path] { FileActions::openInDefaultApp(path); });
    add(&menu, FileActions::showInFileManagerLabel(), [path] { FileActions::showInFileManager(path); });
    FileActions::addCopyPathMenu(menu.addMenu(tr("Copy &Path")), path, m_root);

    if (item) {
        menu.addSeparator();
        add(&menu, tr("&Rename") + u'\t' + QKeySequence(Qt::Key_F2).toString(QKeySequence::NativeText),
            [this, index = QPersistentModelIndex(index)] {
                if (index.isValid())
                    m_tree->edit(index);
            });
        add(&menu, tr("De&lete") + u'\t' + QKeySequence(QKeySequence::Delete).toString(QKeySequence::NativeText),
            [this, path] { emit deleteRequested(path); });
    }
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

void FolderPanel::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange)
        applyStyle();
}

void FolderPanel::applyStyle()
{
    if (m_applyingStyle)
        return;
    const QScopedValueRollback guard(m_applyingStyle, true);

    const QPalette p = palette();
    const QColor window = p.color(QPalette::Window);
    const QColor text = p.color(QPalette::Text);

    m_tree->setStyleSheet(QStringLiteral(R"(
        QTreeView {
            background: %1;
            color: %2;
            border: none;
            padding: 2px 6px;
            show-decoration-selected: 0;
            outline: 0;
        }
        QTreeView::item { padding: 3px 4px; border-radius: 5px; }
        QTreeView::item:hover { background: %3; }
        QTreeView::item:selected { background: %4; color: %2; }
    )")
                              .arg(window.name(), EditorTheme::mix(window, text, 0.85).name(),
                                   EditorTheme::mix(window, text, 0.07).name(),
                                   EditorTheme::mix(window, text, 0.15).name()));
    m_title->setStyleSheet(QStringLiteral("color: %1;").arg(EditorTheme::mix(window, text, 0.6).name()));
    m_bookmarksTitle->setStyleSheet(QStringLiteral("color: %1; font-size: 85%;").arg(EditorTheme::mix(window, text, 0.5).name()));
    m_bookmarks->setStyleSheet(QString(m_tree->styleSheet()).replace(QStringLiteral("QTreeView"), QStringLiteral("QListWidget")));
}
