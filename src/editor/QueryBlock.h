#pragma once

#include "editor/MermaidRenderer.h"

#include <QPixmap>
#include <QSizeF>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

// Obsidian's ```query blocks: a search (Obsidian's syntax) written in a note, drawn in place as the list of
// matching files with a few matching lines each. The main window runs the searches in the background.
namespace QueryBlock {

struct Result {
    QString path;   // absolute
    QString name;   // shown: the note's name
    int matches = 0;
    QStringList lines; // a few of the matching lines
};
// The results of `query`, or nothing while they are being worked out (the provider starts that).
using ResultsProvider = std::function<std::optional<QList<Result>>(const QString &query)>;
void setResultsProvider(ResultsProvider provider);

const QPixmap &render(const QString &query, const MermaidRenderer::Style &style, QSizeF available, qreal devicePixelRatio);
void clearCache(); // the results changed

} // namespace QueryBlock
