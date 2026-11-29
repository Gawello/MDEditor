#include "app/Bookmarks.h"

#include "app/AppSettings.h"
#include "app/FileActions.h"
#include "app/RecentFiles.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

namespace Bookmarks {

namespace {

const QString headingPrefix = QStringLiteral("heading:");
const QString searchPrefix = QStringLiteral("search:");
const QString groupPrefix = QStringLiteral("group:");

void store(const QStringList &paths)
{
    AppSettings::instance().setValue(QLatin1String(AppSettings::bookmarksKey), paths);
}

bool same(const QString &a, const QString &b)
{
    const Entry x = parse(a), y = parse(b);
    if (x.kind != y.kind)
        return false;
    switch (x.kind) {
    case Kind::Path:
        return RecentFiles::samePath(x.path, y.path);
    case Kind::Heading:
        return x.heading == y.heading && RecentFiles::samePath(x.path, y.path);
    case Kind::Search:
        return x.query == y.query;
    case Kind::Group:
        return x.group == y.group;
    }
    return false;
}

} // namespace

Entry parse(const QString &bookmark)
{
    Entry entry;
    if (bookmark.startsWith(headingPrefix)) {
        const qsizetype tab = bookmark.indexOf(u'\t', headingPrefix.size());
        entry.kind = Kind::Heading;
        entry.path = bookmark.mid(headingPrefix.size(), tab < 0 ? -1 : tab - headingPrefix.size());
        entry.heading = tab < 0 ? QString() : bookmark.mid(tab + 1);
    } else if (bookmark.startsWith(searchPrefix)) {
        entry.kind = Kind::Search;
        entry.query = bookmark.mid(searchPrefix.size());
    } else if (bookmark.startsWith(groupPrefix)) {
        entry.kind = Kind::Group;
        entry.group = bookmark.mid(groupPrefix.size());
    } else {
        entry.path = bookmark;
    }
    return entry;
}

QString headingKey(const QString &path, const QString &heading)
{
    return headingPrefix + QFileInfo(path).absoluteFilePath() + u'\t' + heading;
}

QString searchKey(const QString &query)
{
    return searchPrefix + query;
}

QString title(const Entry &entry)
{
    if (entry.kind == Kind::Search)
        return QCoreApplication::translate("Bookmarks", "Search: %1").arg(entry.query);
    if (entry.kind == Kind::Group)
        return entry.group;
    const QFileInfo info(entry.path);
    QString name = info.fileName().isEmpty() ? entry.path : info.fileName();
    if (name.endsWith(QLatin1String(".md"), Qt::CaseInsensitive))
        name.chop(3);
    return entry.kind == Kind::Heading ? name + QStringLiteral(" › ") + entry.heading : name;
}

QStringList list()
{
    return AppSettings::instance().value(QLatin1String(AppSettings::bookmarksKey)).toStringList();
}

bool contains(const QString &path)
{
    const QStringList paths = list();
    return std::any_of(paths.begin(), paths.end(), [&](const QString &p) { return same(p, path); });
}

void add(const QString &path)
{
    if (!contains(path))
        store(list() << (parse(path).kind == Kind::Path ? QFileInfo(path).absoluteFilePath() : path));
}

void remove(const QString &path)
{
    QStringList paths = list();
    paths.removeIf([&](const QString &p) { return same(p, path); });
    store(paths);
}

void toggle(const QString &path)
{
    if (contains(path))
        remove(path);
    else
        add(path);
}

void setOrder(const QStringList &paths)
{
    store(paths);
}

void moved(const QString &from, const QString &to)
{
    QStringList paths = list();
    bool changed = false;
    const int length = int(QDir::cleanPath(from).size());
    for (QString &path : paths) {
        const Entry entry = parse(path);
        if (entry.kind == Kind::Search || entry.kind == Kind::Group || !FileActions::isSameOrInside(entry.path, from))
            continue;
        const QString moved = to + entry.path.mid(length);
        path = entry.kind == Kind::Heading ? headingKey(moved, entry.heading) : moved;
        changed = true;
    }
    if (changed)
        store(paths);
}

void removed(const QString &path)
{
    QStringList paths = list();
    const auto inside = [&](const QString &p) {
        const Entry entry = parse(p);
        return entry.kind != Kind::Search && entry.kind != Kind::Group && FileActions::isSameOrInside(entry.path, path);
    };
    if (paths.removeIf(inside) > 0)
        store(paths);
}

QString groupKey(const QString &name)
{
    return groupPrefix + name;
}

QStringList groups()
{
    QStringList names;
    for (const QString &bookmark : list()) {
        if (bookmark.startsWith(groupPrefix))
            names << bookmark.mid(groupPrefix.size());
    }
    return names;
}

QString groupOf(const QString &bookmark)
{
    QString group;
    for (const QString &b : list()) {
        if (b.startsWith(groupPrefix))
            group = b.mid(groupPrefix.size());
        else if (same(b, bookmark))
            return group;
    }
    return {};
}

void addGroup(const QString &name)
{
    if (!name.trimmed().isEmpty() && !groups().contains(name.trimmed()))
        store(list() << groupKey(name.trimmed()));
}

void renameGroup(const QString &from, const QString &to)
{
    if (to.trimmed().isEmpty() || groups().contains(to.trimmed()))
        return;
    QStringList all = list();
    for (QString &b : all) {
        if (b == groupKey(from))
            b = groupKey(to.trimmed());
    }
    store(all);
    if (isCollapsed(from)) {
        setCollapsed(from, false);
        setCollapsed(to.trimmed(), true);
    }
}

void removeGroup(const QString &name)
{
    // Its bookmarks move to the top, in no group.
    QStringList all = list();
    const qsizetype at = all.indexOf(groupKey(name));
    if (at < 0)
        return;
    qsizetype end = at + 1;
    while (end < all.size() && !all[end].startsWith(groupPrefix))
        ++end;
    const QStringList members = all.mid(at + 1, end - at - 1);
    all.remove(at, end - at);
    qsizetype top = 0;
    while (top < all.size() && !all[top].startsWith(groupPrefix))
        ++top;
    for (qsizetype i = 0; i < members.size(); ++i)
        all.insert(top + i, members[i]);
    store(all);
    setCollapsed(name, false);
}

void moveToGroup(const QString &bookmark, const QString &group)
{
    QStringList all = list();
    QString key;
    for (qsizetype i = 0; i < all.size(); ++i) {
        if (!all[i].startsWith(groupPrefix) && same(all[i], bookmark)) {
            key = all.takeAt(i);
            break;
        }
    }
    if (key.isEmpty())
        key = parse(bookmark).kind == Kind::Path ? QFileInfo(bookmark).absoluteFilePath() : bookmark;
    qsizetype at = 0;
    if (group.isEmpty()) { // the end of the ungrouped ones, before the first group
        while (at < all.size() && !all[at].startsWith(groupPrefix))
            ++at;
    } else {
        at = all.indexOf(groupKey(group));
        if (at < 0) {
            all << groupKey(group);
            at = all.size() - 1;
        }
        ++at;
        while (at < all.size() && !all[at].startsWith(groupPrefix))
            ++at;
    }
    all.insert(at, key);
    store(all);
}

bool isCollapsed(const QString &group)
{
    return AppSettings::instance().value(QStringLiteral("bookmarks/collapsed")).toStringList().contains(group);
}

void setCollapsed(const QString &group, bool collapsed)
{
    QStringList list = AppSettings::instance().value(QStringLiteral("bookmarks/collapsed")).toStringList();
    list.removeAll(group);
    if (collapsed)
        list << group;
    AppSettings::instance().setValue(QStringLiteral("bookmarks/collapsed"), list);
}

} // namespace Bookmarks
