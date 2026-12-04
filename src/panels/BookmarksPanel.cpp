#include "panels/BookmarksPanel.h"

#include "app/AppSettings.h"
#include "app/Bookmarks.h"
#include "app/FileActions.h"
#include "editor/EditorTheme.h"

#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QScopedValueRollback>
#include <QVBoxLayout>

namespace {

// Notes are listed without ".md", as in the folder tree.
QString shownName(const QString &path)
{
    const QFileInfo info(path);
    QString name = info.fileName().isEmpty() ? path : info.fileName();
    for (const QString &suffix : {QStringLiteral(".md"), QStringLiteral(".markdown")}) {
        if (name.endsWith(suffix, Qt::CaseInsensitive) && name.size() > suffix.size())
            name.chop(suffix.size());
    }
    return name;
}

} // namespace

BookmarksPanel::BookmarksPanel(QWidget *parent)
    : QWidget(parent)
    , m_list(new QListWidget(this))
    , m_empty(new QLabel(tr("Right-click a file, folder, tab or heading → Bookmark, or ☆ a search."), this))
{
    m_list->setObjectName(QStringLiteral("bookmarks"));
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setDragDropMode(QAbstractItemView::InternalMove);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    m_empty->setWordWrap(true);
    m_empty->setContentsMargins(12, 4, 12, 4);
    m_empty->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_empty->setContextMenuPolicy(Qt::CustomContextMenu);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_list, 1);
    layout->addWidget(m_empty, 1);

    connect(m_list, &QWidget::customContextMenuRequested, this, &BookmarksPanel::showMenu);
    connect(m_empty, &QWidget::customContextMenuRequested, this, [this](const QPoint &) { showMenu(QPoint(-1, -1)); });
    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        const Bookmarks::Entry entry = Bookmarks::parse(item->data(Qt::UserRole).toString());
        if (entry.kind == Bookmarks::Kind::Group) { // a group's header folds it
            Bookmarks::setCollapsed(entry.group, !Bookmarks::isCollapsed(entry.group));
            refresh();
        } else if (entry.kind == Bookmarks::Kind::Search) {
            emit searchRequested(entry.query);
        } else if (entry.kind == Bookmarks::Kind::Heading) {
            emit headingRequested(entry.path, entry.heading);
        } else if (QFileInfo(entry.path).isDir()) {
            emit folderActivated(entry.path);
        } else {
            emit fileActivated(entry.path);
        }
    });
    connect(m_list->model(), &QAbstractItemModel::rowsMoved, this, [this] {
        QStringList order;
        for (int i = 0; i < m_list->count(); ++i)
            order << m_list->item(i)->data(Qt::UserRole).toString();
        Bookmarks::setOrder(order);
    });
    connect(&AppSettings::instance(), &AppSettings::changed, this, [this](const QString &key) {
        if (key == QLatin1String(AppSettings::bookmarksKey))
            refresh();
    });
    applyStyle();
    refresh();
}

void BookmarksPanel::refresh()
{
    m_list->clear();
    QString group;
    bool collapsed = false;
    for (const QString &bookmark : Bookmarks::list()) {
        const Bookmarks::Entry entry = Bookmarks::parse(bookmark);
        if (entry.kind == Bookmarks::Kind::Group) {
            group = entry.group;
            collapsed = Bookmarks::isCollapsed(group);
            auto *header = new QListWidgetItem((collapsed ? QStringLiteral("▸ ") : QStringLiteral("▾ ")) + group, m_list);
            QFont bold = header->font();
            bold.setBold(true);
            header->setFont(bold);
            header->setData(Qt::UserRole, bookmark);
            continue;
        }
        // No stat here: a bookmark on a disconnected network drive must not hang the window.
        const QString name = entry.kind == Bookmarks::Kind::Path ? shownName(entry.path) : Bookmarks::title(entry);
        auto *item = new QListWidgetItem(group.isEmpty() ? name : QStringLiteral("    ") + name, m_list);
        item->setData(Qt::UserRole, bookmark);
        item->setHidden(collapsed);
        item->setToolTip(entry.kind == Bookmarks::Kind::Search ? entry.query : QDir::toNativeSeparators(entry.path));
    }
    const bool any = m_list->count() > 0;
    m_list->setVisible(any);
    m_empty->setVisible(!any);
}

void BookmarksPanel::showMenu(const QPoint &pos)
{
    QListWidgetItem *item = pos.x() < 0 ? nullptr : m_list->itemAt(pos);
    const QPoint global = pos.x() < 0 ? QCursor::pos() : m_list->viewport()->mapToGlobal(pos);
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
        menu.exec(global);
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
        menu.exec(global);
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
    menu.exec(global);
}

void BookmarksPanel::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange)
        applyStyle();
}

void BookmarksPanel::applyStyle()
{
    if (m_applyingStyle)
        return;
    const QScopedValueRollback guard(m_applyingStyle, true);
    const QPalette p = palette();
    const QColor window = p.color(QPalette::Window);
    const QColor text = p.color(QPalette::Text);
    m_list->setStyleSheet(QStringLiteral(R"(
        QListWidget { background: %1; color: %2; border: none; padding: 2px 6px; outline: 0; }
        QListWidget::item { padding: 3px 4px; border-radius: 5px; }
        QListWidget::item:hover { background: %3; }
        QListWidget::item:selected { background: %4; color: %2; }
    )")
                              .arg(window.name(), EditorTheme::mix(window, text, 0.85).name(),
                                   EditorTheme::mix(window, text, 0.07).name(), EditorTheme::mix(window, text, 0.15).name()));
    m_empty->setStyleSheet(QStringLiteral("color: %1;").arg(EditorTheme::mix(window, text, 0.5).name()));
}
