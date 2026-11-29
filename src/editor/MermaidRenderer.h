#pragma once

#include <QColor>
#include <QFont>
#include <QHash>
#include <QImage>
#include <QPixmap>
#include <QSizeF>
#include <QString>

struct EditorTheme;

// Mermaid diagrams (```mermaid fences) drawn natively from markdown/Mermaid's parser and layout: flowcharts,
// sequence, state and class diagrams, pie charts. Other diagram types (and sources with nothing to draw)
// give an empty pixmap, and the editor keeps showing the code. GUI thread only (cache, fonts).
class MermaidRenderer {
public:
    struct Style {
        QFont font;
        QColor text;
        QColor background;
        QColor line;       // edges, lifelines, borders of frames
        QColor nodeFill;
        QColor nodeBorder;
        QColor groupFill;
        QColor groupBorder;
        QColor noteFill;
        QColor noteBorder;
        QColor accent;
        QString key() const; // for caches
    };

    static Style styleFor(const EditorTheme &theme, const QFont &font, const QColor &background);

    static MermaidRenderer &instance();

    // The diagram fitted into `available` (scaled down, never up); empty if it can't be drawn. Cached.
    const QPixmap &render(const QString &source, const Style &style, QSizeF available, qreal devicePixelRatio);

    // Uncached, at `scale` times the natural size, on the style's background (export). A null image if it
    // can't be drawn.
    static QImage image(const QString &source, const Style &style, qreal scale = 1);

    // True if `source` is a diagram type that is drawn (and has something in it).
    static bool canDraw(const QString &source);

private:
    MermaidRenderer() = default;
    QHash<QString, QPixmap> m_cache;
};
