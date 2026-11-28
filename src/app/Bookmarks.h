#pragma once

#include <QStringList>

// Files, folders, headings and searches the user bookmarked, in the user's order, persisted in AppSettings
// (`bookmarks`), whose changed() signal tells the folder panel to refresh. Each is one string: an absolute path,
// "heading:<path>\t<heading text>" or "search:<query>" (no absolute path starts like these).
namespace Bookmarks {

enum class Kind { Path, Heading, Search };
struct Entry {
    Kind kind = Kind::Path;
    QString path;    // Path and Heading
    QString heading; // Heading: as shown, without the '#' markers
    QString query;   // Search
};
Entry parse(const QString &bookmark);
QString headingKey(const QString &path, const QString &heading);
QString searchKey(const QString &query);
// What the bookmarks list shows.
QString title(const Entry &entry);

// These take any bookmark string; paths compare as paths.

QStringList list();
bool contains(const QString &path);
void add(const QString &path);
void remove(const QString &path);
void toggle(const QString &path);
void setOrder(const QStringList &paths);
// `from` (a file, or a folder with everything in it) is now at `to`.
void moved(const QString &from, const QString &to);
// `path` and everything in it is gone.
void removed(const QString &path);

} // namespace Bookmarks
