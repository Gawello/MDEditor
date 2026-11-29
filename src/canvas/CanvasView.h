#pragma once

#include "markdown/JsonCanvas.h"

#include <QGraphicsView>
#include <QImage>
#include <QHash>
#include <QPointer>

#include <functional>

class CanvasEdgeItem;
class CanvasNodeItem;
class QGraphicsProxyWidget;
class QPlainTextEdit;

// Obsidian's Canvas: a .canvas file (JSON Canvas) as a board of cards (Markdown text, notes and other files,
// web links), groups and arrows. The JSON is the source of truth: every edit rewrites it and emits `changed`,
// and setSource() shows whatever the text says (so undo, a reload or another view of the file just work).
//
// Mouse: drag cards to move them, their bottom-right corner to resize, a dot on a side to draw an arrow to
// another card; drag the background to select, with the middle button (or Space held) to pan; the wheel
// scrolls, Ctrl+wheel zooms. Double-click the background for a new card, a card to edit or open it.
class CanvasView : public QGraphicsView {
    Q_OBJECT

public:
    explicit CanvasView(QWidget *parent = nullptr);
    ~CanvasView() override;

    // False (and the error) if the text isn't a canvas; what is shown stays.
    bool setSource(const QString &json, QString *error = nullptr);
    QString source() const { return m_source; }
    const canvas::Canvas &model() const { return m_canvas; }

    // Where file cards' paths start (Obsidian: the vault's root): the open folder, or the canvas's own.
    void setRootFolder(const QString &folder) { m_root = folder; }
    QString resolveFile(const QString &file) const; // absolute path, empty if missing

    // Edits; each emits `changed` once. Positions are in canvas coordinates.
    QString addText(QPointF at, const QString &text = {}); // the new card's id
    QString addFile(QPointF at, const QString &absolutePath);
    QString addLink(QPointF at, const QString &url);
    QString addGroup(const QRectF &rect, const QString &label = {});
    QString connectNodes(const QString &from, const QString &to, const QString &fromSide = {},
                         const QString &toSide = {});
    void setText(const QString &id, const QString &text);
    void setNodeRect(const QString &id, const QRectF &rect);
    // Obsidian's Align menu, on the selected cards (or the cards in one selected group).
    enum class Arrange {
        Left, Center, Right, Top, Middle, Bottom,       // align to the box around them
        Row, Column, Grid,                              // put next to each other, a grid's spacing apart
        DistributeHorizontally, DistributeVertically,   // equal gaps between them
        JustifyHorizontally, JustifyVertically,         // as wide (tall) as the box
    };
    void arrange(const QStringList &ids, Arrange how);
    void setColor(const QStringList &ids, const QString &color); // nodes or edges; empty: none
    void setEdgeLabel(const QString &id, const QString &label);
    void remove(const QStringList &ids);
    QStringList selectedIds() const;
    void selectIds(const QStringList &ids);

    void editText(const QString &id); // the text field over the card
    bool isEditing() const;
    void finishEditing();

    void zoomIn();
    void zoomOut();
    void zoomToFit();
    qreal zoom() const;

    // Obsidian's canvas settings and commands.
    static bool snapToGrid(); // positions and sizes on a 20 px grid (AppSettings "canvas/snapToGrid", on by default)
    QImage exportImage() const; // everything, at twice its size, on the window color
    // A text card becomes a file card for the note at `absolutePath` (written by whoever asked).
    void convertToFile(const QString &id, const QString &absolutePath);

    // Used by the items.
    QColor colorFor(const QString &color) const;
    const canvas::Node *node(const QString &id) const;
    void nodeMoved(CanvasNodeItem *item);  // while dragging: edges follow
    void commitMoves();                    // after a drag: positions into the model
    void startConnection(CanvasNodeItem *from, const QString &side, QPointF scenePos);

signals:
    void changed(const QString &json);
    void openFileRequested(const QString &path, const QString &subpath);
    // "Convert to File…" on a text card: the note to create, named after the card's first line.
    void convertToFileRequested(const QString &id, const QString &name, const QString &text);
    void statusMessage(const QString &message);

protected:
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void drawBackground(QPainter *painter, const QRectF &rect) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void rebuild();
    void updateEdges(const QString &nodeId = {});
    void commit(); // the model into the source, `changed`
    void open(const QString &id);
    QString addNode(canvas::Node node);
    QString relativeFile(const QString &absolutePath) const;
    void showNodeMenu(CanvasNodeItem *item, const QPoint &globalPos);
    void showEdgeMenu(CanvasEdgeItem *item, const QPoint &globalPos);
    void showBackgroundMenu(QPointF scenePos, const QPoint &globalPos);
    QMenu *colorMenu(const QStringList &ids, QWidget *parent);

    canvas::Canvas m_canvas;
    QString m_source;
    QString m_root;
    QHash<QString, CanvasNodeItem *> m_nodes;
    QHash<QString, CanvasEdgeItem *> m_edges;
    // Panning with the middle button or Space + drag.
    bool m_spaceHeld = false;
    bool m_panning = false;
    QPoint m_panFrom;
    // Drawing a new arrow.
    QString m_connectFrom; // the card's id
    QString m_connectSide;
    QGraphicsPathItem *m_connectLine = nullptr;
    // Editing a text card.
    QGraphicsProxyWidget *m_editorProxy = nullptr;
    QPlainTextEdit *m_editor = nullptr;
    QString m_editing;
    bool m_fitPending = true; // the first source shown is zoomed to fit
};
