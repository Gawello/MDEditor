#pragma once

#include <QImage>
#include <QString>

// PDF support that doesn't need a viewer: what the build has, page anchors, pages as images (embeds).
// Without Qt Pdf (an optional module) isAvailable() is false and PDFs open in the system's viewer.
namespace PdfPages {

bool isAvailable();
bool isPdf(const QString &path); // by the suffix

// "page=3" (Obsidian's [[doc.pdf#page=3]]) -> 2; -1 if the anchor isn't a page.
int pageFromAnchor(const QString &anchor);
// "doc.pdf#page=3" -> "doc.pdf" and 2 (0 without an anchor).
QString splitTarget(const QString &target, int *page);

// One page drawn `width` pixels wide on white; a null image if it can't be (no Qt Pdf, unreadable, no such
// page). Reads the file: GUI thread callers accept that, like images.
QImage render(const QString &path, int page, int width);

} // namespace PdfPages
