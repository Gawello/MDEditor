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
        if (entry.kind == Kind::Search || !FileActions::isSameOrInside(entry.path, from))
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
        return entry.kind != Kind::Search && FileActions::isSameOrInside(entry.path, path);
    };
    if (paths.removeIf(inside) > 0)
        store(paths);
}

} // namespace Bookmarks
