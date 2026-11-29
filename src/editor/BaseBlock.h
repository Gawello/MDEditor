#pragma once

#include "editor/MermaidRenderer.h"

#include <QPixmap>
#include <QSizeF>
#include <QString>

#include <functional>
#include <memory>

namespace bases {
struct Context;
}

// Obsidian's ```base blocks: a base written inside a note, drawn in place as a table of its first view (`this` is
// the note). The files come from the main window, which builds them in the background.
namespace BaseBlock {

struct Files {
    std::shared_ptr<const bases::Context> context; // null: not built yet (asked for), or no folder open
    QString root;
};
using FilesProvider = std::function<Files()>;
void setFilesProvider(FilesProvider provider);

// The table for `yaml` embedded in the note at `notePath`, fitted into `available`; empty if there's nothing to
// show yet or the YAML isn't a base. Cached until the files change.
const QPixmap &render(const QString &yaml, const QString &notePath, const MermaidRenderer::Style &style,
                      QSizeF available, qreal devicePixelRatio);

} // namespace BaseBlock
