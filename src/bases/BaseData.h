#pragma once

#include "markdown/BaseQuery.h"
#include "notes/NoteIndex.h"

#include <QHash>
#include <QString>
#include <QStringList>

#include <memory>

// What a base evaluates: every file of the open folder with its typed properties, tags, links and dates.
// build() reads only file dates from the disk and is meant for a background thread: everything it needs from the
// GUI thread (the index's snapshot, the property types chosen in Settings) is passed in.
namespace BaseData {

struct Input {
    QString root;                 // the open folder
    QStringList files;            // absolute paths, from NoteIndex::files()
    NoteIndex::Notes notes;       // shared, read-only
    QHash<QString, md::PropertyType> types; // property name (lower case) -> type chosen by the user
    QString baseFile;             // the .base itself, for `this`
};

Input snapshot(const NoteIndex &index, const QString &baseFile); // GUI thread
std::shared_ptr<const bases::Context> build(const Input &input);

// "books/Dune.md" -> the absolute path, given the root.
QString absolutePath(const QString &root, const std::u16string &relative);

} // namespace BaseData
