#pragma once

#include <QString>

// mdeditor:// links, Obsidian's obsidian:// counterpart:
//   mdeditor://open?path=/abs/note.md       (or file=folder/note from the open folder, which may end in #heading)
//   mdeditor://new?path=...&content=...      (file= / name= from the open folder; append=true adds to an existing note)
//   mdeditor://search?query=...
namespace AppUri {

struct Action {
    enum class Kind { Invalid, Open, New, Search };
    Kind kind = Kind::Invalid;
    QString path;    // absolute
    QString anchor;  // open: a heading or ^block after '#'
    QString content; // new
    bool append = false;
    QString query;   // search
};

// `root`: the open folder, for file= and name=; ".md" is added to names without an extension.
Action parse(const QString &uri, const QString &root);
bool isAppUri(const QString &text);
// The link that opens `path`.
QString openLink(const QString &path);

} // namespace AppUri
