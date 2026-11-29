#include "canvas/CanvasView.h"

#include "app/AppSettings.h"
#include "editor/MarkdownEditor.h"
#include "pdf/PdfPages.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGraphicsItem>
#include <QGraphicsPathItem>
#include <QGraphicsProxyWidget>
#include <QGraphicsScene>
#include <QGraphicsSceneHoverEvent>
#include <QGraphicsSceneMouseEvent>
#include <QImageReader>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QStyleOptionGraphicsItem>
#include <QTextDocument>
#include <QUrl>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace {

QString qs(const std::u16string &text)
{
    return QString::fromStdU16String(text);
}

std::u16string us(const QString &text)
{
    return text.toStdU16String();
}

constexpr qreal cornerSize = 14;  // the resize handle
constexpr qreal dotRadius = 5;    // the connection handles on the sides
constexpr qreal cardPadding = 12;
constexpr qreal minimumCardSize = 40;

constexpr qreal gridSize = 20;

qreal snapped(qreal value)
{
    return CanvasView::snapToGrid() ? std::round(value / gridSize) * gridSize : std::round(value);
}

QRectF rectOf(const canvas::Node &n)
{
    return {n.x, n.y, n.width, n.height};
}

QPointF sidePoint(const QRectF &r, const QString &side)
{
    if (side == u"top")
        return {r.center().x(), r.top()};
    if (side == u"bottom")
        return {r.center().x(), r.bottom()};
    if (side == u"left")
        return {r.left(), r.center().y()};
    return {r.right(), r.center().y()};
}

QPointF sideNormal(const QString &side)
{
    if (side == u"top")
        return {0, -1};
    if (side == u"bottom")
        return {0, 1};
    if (side == u"left")
        return {-1, 0};
    return {1, 0};
}

// The side of `r` facing `toward`, for arrows that don't say.
QString facingSide(const QRectF &r, QPointF toward)
{
    const QPointF d = toward - r.center();
    if (std::abs(d.x()) * r.height() > std::abs(d.y()) * r.width())
        return d.x() > 0 ? QStringLiteral("right") : QStringLiteral("left");
    return d.y() > 0 ? QStringLiteral("bottom") : QStringLiteral("top");
}

QString nearestSide(const QRectF &r, QPointF p)
{
    const qreal distances[] = {std::abs(p.y() - r.top()), std::abs(p.x() - r.right()), std::abs(p.y() - r.bottom()),
                               std::abs(p.x() - r.left())};
    static const QString sides[] = {QStringLiteral("top"), QStringLiteral("right"), QStringLiteral("bottom"),
                                    QStringLiteral("left")};
    return sides[std::min_element(std::begin(distances), std::end(distances)) - std::begin(distances)];
}

QColor mixed(const QColor &a, const QColor &b, qreal t)
{
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
                            float(a.blueF() + (b.blueF() - a.blueF()) * t));
}

void drawArrowHead(QPainter *painter, QPointF tip, QPointF direction, const QColor &color)
{
    const qreal length = std::hypot(direction.x(), direction.y());
    if (length < 0.01)
        return;
    const QPointF unit = direction / length;
    const QPointF normal(-unit.y(), unit.x());
    painter->save();
    painter->setPen(Qt::NoPen);
    painter->setBrush(color);
    painter->drawPolygon(QPolygonF{tip, tip - unit * 12 + normal * 6, tip - unit * 12 - normal * 6});
    painter->restore();
}

} // namespace

// --- Cards and groups ---

class CanvasNodeItem : public QGraphicsItem {
public:
    CanvasNodeItem(CanvasView *view, const QString &id)
        : m_view(view)
        , m_id(id)
    {
        setFlags(ItemIsSelectable | ItemIsMovable | ItemSendsGeometryChanges);
        setAcceptHoverEvents(true);
        refresh();
    }

    QString id() const { return m_id; }
    bool isGroup() const { return m_type == u"group"; }
    QRectF cardRect() const { return {0, 0, m_size.width(), m_size.height()}; }
    QRectF sceneCardRect() const { return {pos(), m_size}; }

    // From the model: position, size, and what the card shows.
    void refresh()
    {
        const canvas::Node *n = m_view->node(m_id);
        if (!n)
            return;
        prepareGeometryChange();
        m_type = qs(n->type);
        m_size = QSizeF(std::max(minimumCardSize, n->width), std::max(minimumCardSize, n->height));
        m_moving = true;
        setPos(n->x, n->y);
        m_moving = false;
        setZValue(isGroup() ? -10 : 0);
        // What the card shows is made again only when it changed: not on every move.
        const QString path = n->type == u"file" ? m_view->resolveFile(qs(n->file)) : QString();
        const QString key = m_type + u'\n' + qs(n->text) + u'\n' + qs(n->file) + qs(n->subpath) + u'\n' + qs(n->url)
            + u'\n' + (path.isEmpty() ? QString() : QFileInfo(path).lastModified().toString(Qt::ISODateWithMs));
        if (key == m_contentKey) {
            update();
            return;
        }
        m_contentKey = key;
        m_document.reset();
        m_image = QImage();
        m_title.clear();
        if (m_type == u"text") {
            setMarkdown(qs(n->text));
        } else if (m_type == u"file") {
            m_title = QFileInfo(qs(n->file)).fileName();
            if (path.isEmpty()) {
                setMarkdown(QCoreApplication::translate("CanvasView", "*%1 not found*").arg(qs(n->file)));
            } else if (MarkdownEditor::isMarkdownFile(path)) {
                m_title = QFileInfo(path).completeBaseName();
                QFile file(path);
                if (file.size() < 1024 * 1024 && file.open(QIODevice::ReadOnly)) {
                    QString text = QString::fromUtf8(file.readAll());
                    text.remove(u'\r');
                    setMarkdown(MarkdownEditor::excerpt(text, qs(n->subpath).remove(0, 1)));
                }
            } else if (PdfPages::isPdf(path)) {
                m_image = PdfPages::render(path, 0, 800);
            } else if (!QImageReader::imageFormat(path).isEmpty()) {
                QImageReader reader(path);
                reader.setAutoTransform(true);
                if (reader.size().width() > 1600)
                    reader.setScaledSize(reader.size().scaled(1600, 1600, Qt::KeepAspectRatio));
                m_image = reader.read();
            }
        } else if (m_type == u"link") {
            m_title = QUrl(qs(n->url)).host();
            setMarkdown(QStringLiteral("[%1](%1)").arg(qs(n->url)));
        }
        update();
    }

    QRectF boundingRect() const override
    {
        // Room for the side dots, and a group's label above it.
        const qreal above = isGroup() || !m_title.isEmpty() ? 26 : 0;
        return cardRect().adjusted(-dotRadius - 2, -dotRadius - 2 - above, dotRadius + 2, dotRadius + 2);
    }

    QPainterPath shape() const override
    {
        QPainterPath path;
        if (isGroup()) {
            // Only the frame and the label take clicks: the cards inside stay reachable, the inside selects.
            path.addRect(cardRect().adjusted(-6, -32, 6, 6));
            QPainterPath inner;
            inner.addRect(cardRect().adjusted(8, 8, -8, -8));
            return path.subtracted(inner);
        }
        path.addRect(cardRect().adjusted(-dotRadius, -dotRadius, dotRadius, dotRadius));
        return path;
    }

    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        const canvas::Node *n = m_view->node(m_id);
        if (!n)
            return;
        const QPalette palette = m_view->palette();
        const QColor accent = m_view->colorFor(qs(n->color));
        const QColor border = accent.isValid() ? accent : mixed(palette.color(QPalette::Base), palette.color(QPalette::Text), 0.25);
        const QRectF r = cardRect();
        painter->setRenderHint(QPainter::Antialiasing);

        if (isGroup()) {
            QColor fill = accent.isValid() ? accent : palette.color(QPalette::Text);
            fill.setAlphaF(0.05f);
            painter->setPen(QPen(border, isSelected() ? 2.5 : 1.5));
            painter->setBrush(fill);
            painter->drawRoundedRect(r, 10, 10);
            if (!n->label.empty()) {
                QFont font = m_view->font();
                font.setPointSizeF(font.pointSizeF() * 1.2);
                painter->setFont(font);
                const QString label = qs(n->label);
                const qreal width = QFontMetricsF(font).horizontalAdvance(label) + 16;
                const QRectF box(0, -28, width, 24);
                QColor tag = accent.isValid() ? accent : mixed(palette.color(QPalette::Base), palette.color(QPalette::Text), 0.3);
                tag.setAlphaF(0.25f);
                painter->setPen(Qt::NoPen);
                painter->setBrush(tag);
                painter->drawRoundedRect(box, 6, 6);
                painter->setPen(palette.color(QPalette::Text));
                painter->drawText(box, Qt::AlignCenter, label);
            }
        } else {
            QColor fill = palette.color(QPalette::Base);
            if (accent.isValid()) {
                QColor tint = accent;
                tint.setAlphaF(0.12f);
                painter->setBrush(fill);
                painter->setPen(Qt::NoPen);
                painter->drawRoundedRect(r, 8, 8);
                fill = tint;
            }
            painter->setPen(QPen(isSelected() ? palette.color(QPalette::Highlight) : border, isSelected() ? 2.5 : 1.5));
            painter->setBrush(fill);
            painter->drawRoundedRect(r, 8, 8);
            if (!m_title.isEmpty()) { // file cards: the name above, like Obsidian
                painter->setPen(palette.color(QPalette::PlaceholderText));
                painter->setFont(m_view->font());
                painter->drawText(QRectF(2, -24, r.width(), 22), Qt::AlignLeft | Qt::AlignVCenter,
                                  QFontMetrics(m_view->font()).elidedText(m_title, Qt::ElideMiddle, int(r.width())));
            }
            painter->save();
            painter->setClipRect(r.adjusted(2, 2, -2, -2));
            if (!m_image.isNull()) {
                const QSizeF fitted = m_image.size().scaled(r.size().toSize() - QSize(8, 8), Qt::KeepAspectRatio);
                const QRectF target(r.center() - QPointF(fitted.width() / 2, fitted.height() / 2), fitted);
                painter->drawImage(target, m_image);
            } else if (m_document) {
                m_document->setTextWidth(r.width() - 2 * cardPadding);
                painter->translate(cardPadding, cardPadding);
                QAbstractTextDocumentLayout::PaintContext context;
                context.palette = palette;
                context.palette.setColor(QPalette::Text, palette.color(QPalette::Text));
                m_document->documentLayout()->draw(painter, context);
            }
            painter->restore();
        }

        if (m_hovered || isSelected()) {
            painter->setPen(QPen(palette.color(QPalette::Highlight), 1.5));
            painter->setBrush(palette.color(QPalette::Base));
            if (!isGroup()) {
                for (const QString &side : {QStringLiteral("top"), QStringLiteral("right"), QStringLiteral("bottom"),
                                            QStringLiteral("left")})
                    painter->drawEllipse(sidePoint(r, side), dotRadius, dotRadius);
            }
            // The resize corner.
            painter->setPen(QPen(palette.color(QPalette::Highlight), 2));
            const QPointF c = r.bottomRight();
            painter->drawLine(c + QPointF(-cornerSize + 4, -2), c + QPointF(-2, -cornerSize + 4));
            painter->drawLine(c + QPointF(-cornerSize / 2, -2), c + QPointF(-2, -cornerSize / 2));
        }
    }

    QString sideAt(QPointF local) const
    {
        if (isGroup())
            return {};
        for (const QString &side :
             {QStringLiteral("top"), QStringLiteral("right"), QStringLiteral("bottom"), QStringLiteral("left")}) {
            const QPointF p = sidePoint(cardRect(), side);
            if (std::hypot(local.x() - p.x(), local.y() - p.y()) <= dotRadius + 3)
                return side;
        }
        return {};
    }

    void moveBy(QPointF delta)
    {
        m_moving = true;
        setPos(pos() + delta);
        m_moving = false;
        m_view->nodeMoved(this);
    }

protected:
    void hoverEnterEvent(QGraphicsSceneHoverEvent *) override
    {
        m_hovered = true;
        update();
    }

    void hoverLeaveEvent(QGraphicsSceneHoverEvent *) override
    {
        m_hovered = false;
        update();
    }

    void hoverMoveEvent(QGraphicsSceneHoverEvent *event) override
    {
        const QRectF corner(cardRect().bottomRight() - QPointF(cornerSize, cornerSize), QSizeF(cornerSize, cornerSize));
        if (corner.contains(event->pos()))
            setCursor(Qt::SizeFDiagCursor);
        else if (!sideAt(event->pos()).isEmpty())
            setCursor(Qt::CrossCursor);
        else
            unsetCursor();
    }

    void mousePressEvent(QGraphicsSceneMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            const QRectF corner(cardRect().bottomRight() - QPointF(cornerSize, cornerSize), QSizeF(cornerSize, cornerSize));
            if (corner.contains(event->pos())) {
                m_resizing = true;
                event->accept();
                return;
            }
            if (const QString side = sideAt(event->pos()); !side.isEmpty()) {
                m_view->startConnection(this, side, event->scenePos());
                event->accept();
                return;
            }
            // A group carries the cards inside it.
            m_carried.clear();
            if (isGroup()) {
                const QRectF area = sceneCardRect();
                for (QGraphicsItem *item : scene()->items(area, Qt::ContainsItemShape)) {
                    auto *card = static_cast<CanvasNodeItem *>(item);
                    if (item != this && item->type() == UserType + 1 && area.contains(card->sceneCardRect()))
                        m_carried << card;
                }
            }
            m_pressPos = pos();
        }
        QGraphicsItem::mousePressEvent(event);
    }

    void mouseMoveEvent(QGraphicsSceneMouseEvent *event) override
    {
        if (m_resizing) {
            prepareGeometryChange();
            m_size = QSizeF(std::max(minimumCardSize, event->pos().x()), std::max(minimumCardSize, event->pos().y()));
            m_view->nodeMoved(this);
            update();
            return;
        }
        QGraphicsItem::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QGraphicsSceneMouseEvent *event) override
    {
        if (m_resizing) {
            m_resizing = false;
            m_view->setNodeRect(m_id, sceneCardRect());
            return;
        }
        QGraphicsItem::mouseReleaseEvent(event);
        m_carried.clear();
        if (pos() != m_pressPos)
            m_view->commitMoves();
    }

    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override
    {
        if (change == ItemPositionChange && !m_moving) {
            const QPointF delta = value.toPointF() - pos();
            for (CanvasNodeItem *card : std::as_const(m_carried)) {
                if (!card->isSelected())
                    card->moveBy(delta);
            }
        }
        if (change == ItemPositionHasChanged)
            m_view->nodeMoved(this);
        return QGraphicsItem::itemChange(change, value);
    }

public:
    int type() const override { return UserType + 1; }

private:
    void setMarkdown(const QString &markdown)
    {
        m_document = std::make_unique<QTextDocument>();
        m_document->setDefaultFont(m_view->font());
        m_document->setDocumentMargin(0);
        m_document->setMarkdown(markdown, QTextDocument::MarkdownDialectGitHub);
    }

    CanvasView *m_view;
    QString m_id;
    QString m_type;
    QSizeF m_size;
    QString m_title;
    std::unique_ptr<QTextDocument> m_document;
    QImage m_image;
    bool m_hovered = false;
    bool m_resizing = false;
    bool m_moving = false;
    QPointF m_pressPos;
    QList<CanvasNodeItem *> m_carried;
    QString m_contentKey;
};

// --- Arrows ---

class CanvasEdgeItem : public QGraphicsPathItem {
public:
    CanvasEdgeItem(CanvasView *view, const QString &id)
        : m_view(view)
        , m_id(id)
    {
        setFlags(ItemIsSelectable);
        setZValue(-5); // above groups, under cards
    }

    QString id() const { return m_id; }
    int type() const override { return UserType + 2; }

    void layout(const canvas::Edge &edge, const QRectF &from, const QRectF &to)
    {
        m_edge = edge;
        QString fromSide = qs(edge.fromSide);
        QString toSide = qs(edge.toSide);
        if (fromSide.isEmpty())
            fromSide = facingSide(from, to.center());
        if (toSide.isEmpty())
            toSide = facingSide(to, from.center());
        m_start = sidePoint(from, fromSide);
        m_end = sidePoint(to, toSide);
        const qreal distance = std::hypot(m_end.x() - m_start.x(), m_end.y() - m_start.y());
        const qreal pull = std::clamp(distance / 2, 30.0, 150.0);
        m_c1 = m_start + sideNormal(fromSide) * pull;
        m_c2 = m_end + sideNormal(toSide) * pull;
        QPainterPath path(m_start);
        path.cubicTo(m_c1, m_c2, m_end);
        setPath(path);
        m_middle = path.pointAtPercent(0.5);
    }

    QRectF boundingRect() const override { return QGraphicsPathItem::boundingRect().adjusted(-80, -20, 80, 20); }

    QPainterPath shape() const override
    {
        QPainterPathStroker stroker;
        stroker.setWidth(12);
        QPainterPath area = stroker.createStroke(path());
        if (!m_edge.label.empty())
            area.addRect(labelRect());
        return area;
    }

    void paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *) override
    {
        const QPalette palette = m_view->palette();
        QColor color = m_view->colorFor(qs(m_edge.color));
        if (!color.isValid())
            color = palette.color(QPalette::PlaceholderText);
        if (isSelected())
            color = palette.color(QPalette::Highlight);
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(QPen(color, isSelected() ? 3 : 2, Qt::SolidLine, Qt::RoundCap));
        painter->setBrush(Qt::NoBrush);
        painter->drawPath(path());
        if (m_edge.toEnd != u"none")
            drawArrowHead(painter, m_end, m_end - m_c2, color);
        if (m_edge.fromEnd == u"arrow")
            drawArrowHead(painter, m_start, m_start - m_c1, color);
        if (!m_edge.label.empty()) {
            const QRectF box = labelRect();
            painter->setPen(Qt::NoPen);
            painter->setBrush(palette.color(QPalette::Base));
            painter->drawRoundedRect(box, 4, 4);
            painter->setPen(palette.color(QPalette::Text));
            painter->setFont(m_view->font());
            painter->drawText(box, Qt::AlignCenter, qs(m_edge.label));
        }
    }

private:
    QRectF labelRect() const
    {
        const QFontMetricsF metrics(m_view->font());
        const QSizeF size(metrics.horizontalAdvance(qs(m_edge.label)) + 12, metrics.height() + 6);
        return {m_middle - QPointF(size.width() / 2, size.height() / 2), size};
    }

    CanvasView *m_view;
    QString m_id;
    canvas::Edge m_edge;
    QPointF m_start, m_end, m_c1, m_c2, m_middle;
};

// --- The view ---

CanvasView::CanvasView(QWidget *parent)
    : QGraphicsView(parent)
{
    setScene(new QGraphicsScene(this));
    scene()->setSceneRect(-100000, -100000, 200000, 200000);
    setRenderHint(QPainter::Antialiasing);
    setRenderHint(QPainter::TextAntialiasing);
    setRenderHint(QPainter::SmoothPixmapTransform);
    setDragMode(QGraphicsView::RubberBandDrag);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFrameShape(QFrame::NoFrame);
    setAcceptDrops(true);
    setBackgroundRole(QPalette::Window);
}

CanvasView::~CanvasView()
{
    // The items look the model up through this view while they go.
    m_nodes.clear();
    m_edges.clear();
    delete scene();
}

bool CanvasView::setSource(const QString &json, QString *error)
{
    if (json == m_source && !m_nodes.isEmpty())
        return true;
    std::u16string message;
    std::optional<canvas::Canvas> parsed = canvas::parse(us(json), &message);
    if (!parsed) {
        if (error)
            *error = qs(message);
        return false;
    }
    const QStringList selected = selectedIds();
    if (isEditing() && !parsed->node(us(m_editing)))
        finishEditing();
    m_canvas = std::move(*parsed);
    m_source = json;
    rebuild();
    selectIds(selected);
    if (m_fitPending && isVisible())
        zoomToFit();
    return true;
}

const canvas::Node *CanvasView::node(const QString &id) const
{
    return m_canvas.node(us(id));
}

QString CanvasView::resolveFile(const QString &file) const
{
    if (file.isEmpty())
        return {};
    if (QFileInfo(file).isAbsolute())
        return QFileInfo::exists(file) ? QDir::cleanPath(file) : QString();
    // From the root (Obsidian's vault), then the folders above it.
    for (QDir dir(m_root.isEmpty() ? QDir::currentPath() : m_root);;) {
        const QString path = dir.filePath(file);
        if (QFileInfo::exists(path))
            return QDir::cleanPath(path);
        if (!dir.cdUp())
            break;
    }
    return {};
}

QString CanvasView::relativeFile(const QString &absolutePath) const
{
    if (m_root.isEmpty())
        return absolutePath;
    const QString relative = QDir(m_root).relativeFilePath(absolutePath);
    return relative.startsWith(QStringLiteral("..")) ? QDir::cleanPath(absolutePath) : relative;
}

QColor CanvasView::colorFor(const QString &color) const
{
    // Obsidian's presets.
    static const QColor presets[] = {QColor(0xfb, 0x46, 0x4c), QColor(0xe9, 0x97, 0x3f), QColor(0xe0, 0xde, 0x71),
                                     QColor(0x44, 0xcf, 0x6e), QColor(0x53, 0xdf, 0xdd), QColor(0xa8, 0x82, 0xff)};
    if (color.size() == 1 && color[0] >= u'1' && color[0] <= u'6')
        return presets[color[0].unicode() - u'1'];
    return color.isEmpty() ? QColor() : QColor(color);
}

void CanvasView::rebuild()
{
    for (auto it = m_nodes.begin(); it != m_nodes.end(); ++it)
        delete it.value();
    for (auto it = m_edges.begin(); it != m_edges.end(); ++it)
        delete it.value();
    m_nodes.clear();
    m_edges.clear();
    for (const canvas::Node &n : m_canvas.nodes) {
        auto *item = new CanvasNodeItem(this, qs(n.id));
        scene()->addItem(item);
        m_nodes.insert(qs(n.id), item);
    }
    for (const canvas::Edge &e : m_canvas.edges) {
        auto *item = new CanvasEdgeItem(this, qs(e.id));
        scene()->addItem(item);
        m_edges.insert(qs(e.id), item);
    }
    updateEdges();
}

void CanvasView::updateEdges(const QString &nodeId)
{
    for (const canvas::Edge &e : m_canvas.edges) {
        if (!nodeId.isEmpty() && qs(e.fromNode) != nodeId && qs(e.toNode) != nodeId)
            continue;
        CanvasEdgeItem *item = m_edges.value(qs(e.id));
        CanvasNodeItem *from = m_nodes.value(qs(e.fromNode));
        CanvasNodeItem *to = m_nodes.value(qs(e.toNode));
        if (!item)
            continue;
        item->setVisible(from && to);
        if (from && to)
            item->layout(e, from->sceneCardRect(), to->sceneCardRect());
    }
}

void CanvasView::nodeMoved(CanvasNodeItem *item)
{
    updateEdges(item->id());
}

bool CanvasView::snapToGrid()
{
    return AppSettings::instance().value(QStringLiteral("canvas/snapToGrid"), true).toBool();
}

void CanvasView::commitMoves()
{
    bool moved = false;
    for (auto it = m_nodes.constBegin(); it != m_nodes.constEnd(); ++it) {
        canvas::Node *n = m_canvas.node(us(it.key()));
        const QRectF r = it.value()->sceneCardRect();
        // Only what moved snaps: cards that stayed keep their place, even off the grid.
        if (n && (std::round(r.x()) != std::round(n->x) || std::round(r.y()) != std::round(n->y))) {
            n->x = snapped(r.x());
            n->y = snapped(r.y());
            moved = true;
        }
    }
    if (moved)
        commit();
}

void CanvasView::commit()
{
    m_source = qs(canvas::write(m_canvas));
    // Items follow the model (a resize rounded, a card added or gone).
    QSet<QString> ids;
    for (const canvas::Node &n : m_canvas.nodes)
        ids.insert(qs(n.id));
    bool structure = ids.size() != m_nodes.size() || m_edges.size() != qsizetype(m_canvas.edges.size());
    for (const QString &id : std::as_const(ids))
        structure = structure || !m_nodes.contains(id);
    for (const canvas::Edge &e : m_canvas.edges)
        structure = structure || !m_edges.contains(qs(e.id));
    if (structure) {
        const QStringList selected = selectedIds();
        rebuild();
        selectIds(selected);
    } else {
        for (CanvasNodeItem *item : std::as_const(m_nodes))
            item->refresh();
        updateEdges();
        scene()->update();
    }
    emit changed(m_source);
}

QString CanvasView::addNode(canvas::Node node)
{
    node.id = canvas::newId(m_canvas);
    node.x = snapped(node.x);
    node.y = snapped(node.y);
    const QString id = qs(node.id);
    if (node.type == u"group")
        m_canvas.nodes.insert(m_canvas.nodes.begin(), std::move(node)); // under the cards
    else
        m_canvas.nodes.push_back(std::move(node));
    commit();
    selectIds({id});
    return id;
}

QString CanvasView::addText(QPointF at, const QString &text)
{
    canvas::Node n;
    n.type = u"text";
    n.text = us(text);
    n.width = 250;
    n.height = 60;
    n.x = at.x() - n.width / 2;
    n.y = at.y() - n.height / 2;
    return addNode(std::move(n));
}

QString CanvasView::addFile(QPointF at, const QString &absolutePath)
{
    canvas::Node n;
    n.type = u"file";
    n.file = us(relativeFile(absolutePath));
    const bool picture = !QImageReader::imageFormat(absolutePath).isEmpty() || PdfPages::isPdf(absolutePath);
    n.width = 400;
    n.height = picture ? 300 : 400;
    n.x = at.x() - n.width / 2;
    n.y = at.y() - n.height / 2;
    return addNode(std::move(n));
}

QString CanvasView::addLink(QPointF at, const QString &url)
{
    canvas::Node n;
    n.type = u"link";
    n.url = us(url);
    n.width = 400;
    n.height = 100;
    n.x = at.x() - n.width / 2;
    n.y = at.y() - n.height / 2;
    return addNode(std::move(n));
}

QString CanvasView::addGroup(const QRectF &rect, const QString &label)
{
    canvas::Node n;
    n.type = u"group";
    n.label = us(label);
    n.x = rect.x();
    n.y = rect.y();
    n.width = std::round(rect.width());
    n.height = std::round(rect.height());
    return addNode(std::move(n));
}

QString CanvasView::connectNodes(const QString &from, const QString &to, const QString &fromSide, const QString &toSide)
{
    if (from == to || !node(from) || !node(to))
        return {};
    canvas::Edge e;
    e.id = canvas::newId(m_canvas);
    e.fromNode = us(from);
    e.toNode = us(to);
    e.fromSide = us(fromSide);
    e.toSide = us(toSide);
    const QString id = qs(e.id);
    m_canvas.edges.push_back(std::move(e));
    commit();
    return id;
}

void CanvasView::setText(const QString &id, const QString &text)
{
    canvas::Node *n = m_canvas.node(us(id));
    if (!n || qs(n->text) == text)
        return;
    n->text = us(text);
    commit();
}

void CanvasView::setNodeRect(const QString &id, const QRectF &rect)
{
    canvas::Node *n = m_canvas.node(us(id));
    if (!n)
        return;
    n->x = snapped(rect.x());
    n->y = snapped(rect.y());
    n->width = std::max(minimumCardSize, snapped(rect.width()));
    n->height = std::max(minimumCardSize, snapped(rect.height()));
    commit();
}

void CanvasView::arrange(const QStringList &ids, Arrange how)
{
    // The cards and the box they're arranged in: a single group arranges what's inside it (20 px in).
    std::vector<canvas::Node *> nodes;
    QRectF box;
    const canvas::Node *only = ids.size() == 1 ? node(ids.first()) : nullptr;
    if (only && only->type == u"group") {
        const QRectF group = rectOf(*only);
        for (canvas::Node &n : m_canvas.nodes) {
            if (n.id != only->id && group.contains(rectOf(n)))
                nodes.push_back(&n);
        }
        box = group.adjusted(20, 20, -20, -20);
    } else {
        for (const QString &id : ids) {
            if (canvas::Node *n = m_canvas.node(us(id))) {
                nodes.push_back(n);
                box |= rectOf(*n);
            }
        }
    }
    if (nodes.size() < 2 && !(only && only->type == u"group" && !nodes.empty()))
        return;
    const double spacing = 20; // Obsidian's grid spacing
    switch (how) {
    case Arrange::Left:
    case Arrange::Center:
    case Arrange::Right:
    case Arrange::Top:
    case Arrange::Middle:
    case Arrange::Bottom:
        for (canvas::Node *n : nodes) {
            if (how == Arrange::Left)
                n->x = box.left();
            else if (how == Arrange::Right)
                n->x = box.right() - n->width;
            else if (how == Arrange::Center)
                n->x = std::round((box.left() + box.right() - n->width) / 2);
            else if (how == Arrange::Top)
                n->y = box.top();
            else if (how == Arrange::Bottom)
                n->y = box.bottom() - n->height;
            else
                n->y = std::round((box.top() + box.bottom() - n->height) / 2);
        }
        break;
    case Arrange::Row:
    case Arrange::Column:
    case Arrange::Grid: {
        // Rows: cards starting above the bottom of the row so far belong to it; each row left to right.
        std::sort(nodes.begin(), nodes.end(), [](const canvas::Node *a, const canvas::Node *b) { return a->y < b->y; });
        std::vector<std::vector<canvas::Node *>> rows;
        double bottom = -std::numeric_limits<double>::infinity();
        for (canvas::Node *n : nodes) {
            if (n->y < bottom) {
                rows.back().push_back(n);
                bottom = std::min(bottom, n->y + n->height);
            } else {
                rows.push_back({n});
                bottom = n->y + n->height;
            }
        }
        for (auto &row : rows)
            std::sort(row.begin(), row.end(), [](const canvas::Node *a, const canvas::Node *b) { return a->x < b->x; });
        if (how == Arrange::Grid) {
            double y = box.top();
            for (auto &row : rows) {
                row[0]->x = box.left();
                row[0]->y = y;
                double tallest = row[0]->height;
                for (size_t i = 1; i < row.size(); ++i) {
                    row[i]->x = row[i - 1]->x + row[i - 1]->width + spacing;
                    row[i]->y = y;
                    tallest = std::max(tallest, row[i]->height);
                }
                y += tallest + spacing;
            }
        } else {
            std::vector<canvas::Node *> order;
            for (auto &row : rows)
                order.insert(order.end(), row.begin(), row.end());
            for (size_t i = 1; i < order.size(); ++i) {
                const canvas::Node *previous = order[i - 1];
                order[i]->x = how == Arrange::Row ? previous->x + previous->width + spacing : previous->x;
                order[i]->y = how == Arrange::Row ? previous->y : previous->y + previous->height + spacing;
            }
        }
        break;
    }
    case Arrange::DistributeHorizontally:
    case Arrange::DistributeVertically: {
        const bool horizontal = how == Arrange::DistributeHorizontally;
        double total = 0;
        for (const canvas::Node *n : nodes)
            total += horizontal ? n->width : n->height;
        std::sort(nodes.begin(), nodes.end(), [horizontal](const canvas::Node *a, const canvas::Node *b) {
            return horizontal ? (a->x != b->x ? a->x < b->x : a->y < b->y) : (a->y != b->y ? a->y < b->y : a->x < b->x);
        });
        const double gap = ((horizontal ? box.width() : box.height()) - total) / double(nodes.size() - 1);
        for (size_t i = 1; i + 1 < nodes.size(); ++i) {
            if (horizontal)
                nodes[i]->x = std::round(nodes[i - 1]->x + nodes[i - 1]->width + gap);
            else
                nodes[i]->y = std::round(nodes[i - 1]->y + nodes[i - 1]->height + gap);
        }
        break;
    }
    case Arrange::JustifyHorizontally:
    case Arrange::JustifyVertically:
        for (canvas::Node *n : nodes) {
            if (how == Arrange::JustifyHorizontally) {
                n->x = box.left();
                n->width = box.width();
            } else {
                n->y = box.top();
                n->height = box.height();
            }
        }
        break;
    }
    commit();
}

void CanvasView::setColor(const QStringList &ids, const QString &color)
{
    for (const QString &id : ids) {
        if (canvas::Node *n = m_canvas.node(us(id)))
            n->color = us(color);
        for (canvas::Edge &e : m_canvas.edges) {
            if (qs(e.id) == id)
                e.color = us(color);
        }
    }
    commit();
}

void CanvasView::setEdgeLabel(const QString &id, const QString &label)
{
    for (canvas::Edge &e : m_canvas.edges) {
        if (qs(e.id) == id)
            e.label = us(label);
    }
    commit();
}

void CanvasView::remove(const QStringList &ids)
{
    if (ids.isEmpty())
        return;
    if (ids.contains(m_editing))
        finishEditing();
    for (const QString &id : ids) {
        m_canvas.removeNode(us(id));
        std::erase_if(m_canvas.edges, [&](const canvas::Edge &e) { return qs(e.id) == id; });
    }
    commit();
}

QStringList CanvasView::selectedIds() const
{
    QStringList ids;
    for (QGraphicsItem *item : scene()->selectedItems()) {
        if (item->type() == QGraphicsItem::UserType + 1)
            ids << static_cast<CanvasNodeItem *>(item)->id();
        else if (item->type() == QGraphicsItem::UserType + 2)
            ids << static_cast<CanvasEdgeItem *>(item)->id();
    }
    return ids;
}

void CanvasView::selectIds(const QStringList &ids)
{
    scene()->clearSelection();
    for (const QString &id : ids) {
        if (CanvasNodeItem *item = m_nodes.value(id))
            item->setSelected(true);
        if (CanvasEdgeItem *item = m_edges.value(id))
            item->setSelected(true);
    }
}

// --- Editing text cards ---

void CanvasView::editText(const QString &id)
{
    const canvas::Node *n = node(id);
    CanvasNodeItem *item = m_nodes.value(id);
    if (!n || !item || n->type != u"text")
        return;
    finishEditing();
    m_editing = id;
    m_editor = new QPlainTextEdit;
    m_editor->setPlainText(qs(n->text));
    m_editor->setFrameShape(QFrame::NoFrame);
    m_editor->setFont(font());
    m_editor->installEventFilter(this);
    m_editorProxy = scene()->addWidget(m_editor);
    m_editorProxy->setZValue(100);
    const QRectF r = item->sceneCardRect().adjusted(2, 2, -2, -2);
    m_editorProxy->setPos(r.topLeft());
    m_editor->resize(r.size().toSize());
    m_editor->moveCursor(QTextCursor::End);
    m_editor->setFocus();
    setFocus();
    scene()->setFocusItem(m_editorProxy);
}

bool CanvasView::isEditing() const
{
    return m_editorProxy != nullptr;
}

void CanvasView::finishEditing()
{
    if (!m_editorProxy)
        return;
    const QString id = std::exchange(m_editing, QString());
    const QString text = m_editor->toPlainText();
    QGraphicsProxyWidget *proxy = std::exchange(m_editorProxy, nullptr);
    m_editor->removeEventFilter(this);
    m_editor = nullptr;
    proxy->deleteLater(); // may be in its own event handler now
    setFocus();
    setText(id, text);
}

bool CanvasView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_editor) {
        if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            finishEditing();
            return true;
        }
        if (event->type() == QEvent::FocusOut)
            QMetaObject::invokeMethod(this, [this] { finishEditing(); }, Qt::QueuedConnection);
    }
    return QGraphicsView::eventFilter(watched, event);
}

void CanvasView::open(const QString &id)
{
    const canvas::Node *n = node(id);
    if (!n)
        return;
    if (n->type == u"text") {
        editText(id);
    } else if (n->type == u"file") {
        const QString path = resolveFile(qs(n->file));
        if (path.isEmpty())
            emit statusMessage(tr("%1 doesn't exist").arg(qs(n->file)));
        else
            emit openFileRequested(path, qs(n->subpath));
    } else if (n->type == u"link") {
        QDesktopServices::openUrl(QUrl(qs(n->url)));
    }
}

// --- Zoom ---

qreal CanvasView::zoom() const
{
    return transform().m11();
}

void CanvasView::zoomIn()
{
    if (zoom() < 4)
        scale(1.25, 1.25);
}

void CanvasView::zoomOut()
{
    if (zoom() > 0.1)
        scale(0.8, 0.8);
}

void CanvasView::zoomToFit()
{
    m_fitPending = false;
    QRectF bounds;
    for (CanvasNodeItem *item : std::as_const(m_nodes))
        bounds |= item->sceneCardRect();
    if (bounds.isEmpty()) {
        resetTransform();
        centerOn(0, 0);
        return;
    }
    fitInView(bounds.adjusted(-60, -60, 60, 60), Qt::KeepAspectRatio);
    if (zoom() > 1) { // small canvases at their own size
        resetTransform();
        centerOn(bounds.center());
    }
}

// --- Mouse and keys ---

void CanvasView::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        const qreal factor = std::pow(1.0015, event->angleDelta().y());
        const qreal target = std::clamp(zoom() * factor, 0.1, 4.0);
        scale(target / zoom(), target / zoom());
        return;
    }
    // The wheel pans (both ways with a touchpad; Shift turns it sideways).
    QPoint delta = event->pixelDelta().isNull() ? event->angleDelta() / 2 : event->pixelDelta();
    if (event->modifiers() & Qt::ShiftModifier)
        delta = QPoint(delta.y(), delta.x());
    horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
    verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
}

void CanvasView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && m_spaceHeld)) {
        m_panning = true;
        m_panFrom = event->position().toPoint();
        viewport()->setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (isEditing() && event->button() == Qt::LeftButton) {
        QGraphicsItem *item = itemAt(event->position().toPoint());
        if (item != m_editorProxy)
            finishEditing();
    }
    QGraphicsView::mousePressEvent(event);
}

void CanvasView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_panning) {
        const QPoint delta = event->position().toPoint() - m_panFrom;
        m_panFrom = event->position().toPoint();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        return;
    }
    if (m_connectLine && m_nodes.contains(m_connectFrom)) {
        const QPointF start = sidePoint(m_nodes.value(m_connectFrom)->sceneCardRect(), m_connectSide);
        const QPointF end = mapToScene(event->position().toPoint());
        QPainterPath path(start);
        path.cubicTo(start + sideNormal(m_connectSide) * 60, end, end);
        m_connectLine->setPath(path);
        return;
    }
    QGraphicsView::mouseMoveEvent(event);
}

void CanvasView::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_panning) {
        m_panning = false;
        viewport()->unsetCursor();
        return;
    }
    if (m_connectLine) {
        delete std::exchange(m_connectLine, nullptr);
        const QPointF at = mapToScene(event->position().toPoint());
        QString target;
        QString side;
        for (QGraphicsItem *item : scene()->items(at)) {
            if (item->type() == QGraphicsItem::UserType + 1) {
                auto *card = static_cast<CanvasNodeItem *>(item);
                if (card->id() != m_connectFrom && card->sceneCardRect().adjusted(-10, -10, 10, 10).contains(at)) {
                    target = card->id();
                    side = nearestSide(card->sceneCardRect(), at);
                    break;
                }
            }
        }
        if (!target.isEmpty())
            connectNodes(std::exchange(m_connectFrom, QString()), target, m_connectSide, side);
        m_connectFrom.clear();
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
}

void CanvasView::startConnection(CanvasNodeItem *from, const QString &side, QPointF)
{
    m_connectFrom = from->id();
    m_connectSide = side;
    m_connectLine = scene()->addPath(QPainterPath(), QPen(palette().color(QPalette::Highlight), 2, Qt::DashLine));
    m_connectLine->setZValue(50);
}

void CanvasView::mouseDoubleClickEvent(QMouseEvent *event)
{
    QGraphicsItem *item = itemAt(event->position().toPoint());
    while (item && item->type() != QGraphicsItem::UserType + 1 && item->type() != QGraphicsItem::UserType + 2)
        item = item->parentItem();
    if (item && item->type() == QGraphicsItem::UserType + 1) {
        open(static_cast<CanvasNodeItem *>(item)->id());
        return;
    }
    if (item && item->type() == QGraphicsItem::UserType + 2) {
        auto *edge = static_cast<CanvasEdgeItem *>(item);
        QString label;
        for (const canvas::Edge &e : m_canvas.edges) {
            if (qs(e.id) == edge->id())
                label = qs(e.label);
        }
        bool ok = false;
        const QString text = QInputDialog::getText(this, tr("Edit Label"), tr("Label:"), QLineEdit::Normal, label, &ok);
        if (ok)
            setEdgeLabel(edge->id(), text);
        return;
    }
    if (!item && event->button() == Qt::LeftButton) {
        editText(addText(mapToScene(event->position().toPoint())));
        return;
    }
    QGraphicsView::mouseDoubleClickEvent(event);
}

void CanvasView::keyPressEvent(QKeyEvent *event)
{
    if (isEditing()) {
        QGraphicsView::keyPressEvent(event);
        return;
    }
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        m_spaceHeld = true;
        viewport()->setCursor(Qt::OpenHandCursor);
        return;
    }
    if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
        remove(selectedIds());
        return;
    }
    if (event->matches(QKeySequence::SelectAll)) {
        for (QGraphicsItem *item : scene()->items())
            item->setSelected(item->flags() & QGraphicsItem::ItemIsSelectable);
        return;
    }
    if (event->key() == Qt::Key_Exclam && (event->modifiers() & Qt::ShiftModifier)) { // Shift+1
        zoomToFit();
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        scene()->clearSelection();
        return;
    }
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_F2)
        && selectedIds().size() == 1) {
        open(selectedIds().front());
        return;
    }
    QGraphicsView::keyPressEvent(event);
}

void CanvasView::keyReleaseEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        m_spaceHeld = false;
        viewport()->unsetCursor();
        return;
    }
    QGraphicsView::keyReleaseEvent(event);
}

// --- Menus ---

QMenu *CanvasView::colorMenu(const QStringList &ids, QWidget *parent)
{
    auto *menu = new QMenu(tr("&Color"), parent);
    menu->addAction(tr("&None"), this, [this, ids] { setColor(ids, {}); });
    const QString names[] = {tr("&Red"), tr("&Orange"), tr("&Yellow"), tr("&Green"), tr("&Cyan"), tr("&Purple")};
    for (int i = 0; i < 6; ++i) {
        const QString code = QString::number(i + 1);
        QPixmap swatch(12, 12);
        swatch.fill(colorFor(code));
        menu->addAction(QIcon(swatch), names[i], this, [this, ids, code] { setColor(ids, code); });
    }
    return menu;
}

void CanvasView::contextMenuEvent(QContextMenuEvent *event)
{
    QGraphicsItem *item = itemAt(event->pos());
    if (item && item->type() == QGraphicsItem::UserType + 1) {
        auto *card = static_cast<CanvasNodeItem *>(item);
        if (!card->isSelected()) {
            scene()->clearSelection();
            card->setSelected(true);
        }
        showNodeMenu(card, event->globalPos());
    } else if (item && item->type() == QGraphicsItem::UserType + 2) {
        auto *edge = static_cast<CanvasEdgeItem *>(item);
        if (!edge->isSelected()) {
            scene()->clearSelection();
            edge->setSelected(true);
        }
        showEdgeMenu(edge, event->globalPos());
    } else {
        showBackgroundMenu(mapToScene(event->pos()), event->globalPos());
    }
}

void CanvasView::showNodeMenu(CanvasNodeItem *item, const QPoint &globalPos)
{
    const QString id = item->id();
    const QStringList ids = selectedIds();
    const canvas::Node *n = node(id);
    if (!n)
        return;
    QMenu menu(this);
    if (n->type == u"text") {
        menu.addAction(tr("&Edit"), this, [this, id] { editText(id); });
        menu.addAction(tr("Con&vert to File…"), this, [this, id] {
            const canvas::Node *card = node(id);
            if (!card)
                return;
            const QString text = qs(card->text);
            // Named after the first line, as Obsidian suggests it.
            QString name = text.section(u'\n', 0, 0).trimmed();
            while (name.startsWith(u'#'))
                name.remove(0, 1);
            name = name.trimmed();
            static const QString forbidden = QStringLiteral("\\/:*?\"<>|#^[]");
            for (const QChar c : forbidden)
                name.remove(c);
            name = name.left(60).trimmed();
            emit convertToFileRequested(id, name.isEmpty() ? tr("Untitled") : name, text);
        });
    }
    else if (n->type == u"file" || n->type == u"link")
        menu.addAction(tr("&Open"), this, [this, id] { open(id); });
    else if (n->type == u"group")
        menu.addAction(tr("Re&name Group…"), this, [this, id] {
            canvas::Node *group = m_canvas.node(us(id));
            bool ok = false;
            const QString label = QInputDialog::getText(this, tr("Rename Group"), tr("Label:"), QLineEdit::Normal,
                                                        group ? qs(group->label) : QString(), &ok);
            if (ok && (group = m_canvas.node(us(id)))) {
                group->label = us(label);
                commit();
            }
        });
    menu.addMenu(colorMenu(ids, &menu));
    if (ids.size() > 1)
        menu.addAction(tr("Create &Group"), this, [this, ids] {
            QRectF bounds;
            for (const QString &selected : ids) {
                if (const canvas::Node *member = node(selected))
                    bounds |= rectOf(*member);
            }
            addGroup(bounds.adjusted(-40, -40, 40, 40));
        });
    // Align: several cards, or what's in one group.
    QStringList cards;
    for (const QString &selected : ids) {
        if (node(selected))
            cards << selected;
    }
    if (cards.size() > 1 || n->type == u"group") {
        QMenu *align = menu.addMenu(tr("&Align"));
        const std::pair<Arrange, QString> entries[] = {
            {Arrange::Left, tr("Align Left")},           {Arrange::Center, tr("Align Center")},
            {Arrange::Right, tr("Align Right")},         {Arrange::Top, tr("Align Top")},
            {Arrange::Middle, tr("Align Middle")},       {Arrange::Bottom, tr("Align Bottom")},
            {Arrange::Row, tr("Arrange in a Row")},      {Arrange::Column, tr("Arrange in a Column")},
            {Arrange::Grid, tr("Arrange in a Grid")},    {Arrange::DistributeHorizontally, tr("Distribute Horizontal Spacing")},
            {Arrange::DistributeVertically, tr("Distribute Vertical Spacing")},
            {Arrange::JustifyHorizontally, tr("Justify Horizontally")}, {Arrange::JustifyVertically, tr("Justify Vertically")}};
        for (const auto &[how, text] : entries) {
            if (how == Arrange::Top || how == Arrange::Row || how == Arrange::DistributeHorizontally || how == Arrange::JustifyHorizontally)
                align->addSeparator();
            align->addAction(text, this, [this, cards, how] { arrange(cards, how); });
        }
    }
    menu.addAction(tr("&Zoom to Selection"), this, [this, ids] {
        QRectF bounds;
        for (const QString &selected : ids) {
            if (const canvas::Node *member = node(selected))
                bounds |= rectOf(*member);
        }
        fitInView(bounds.adjusted(-60, -60, 60, 60), Qt::KeepAspectRatio);
    });
    menu.addSeparator();
    menu.addAction(tr("&Remove"), this, [this, ids] { remove(ids); });
    menu.exec(globalPos);
}

void CanvasView::showEdgeMenu(CanvasEdgeItem *item, const QPoint &globalPos)
{
    const QString id = item->id();
    canvas::Edge *edge = nullptr;
    for (canvas::Edge &e : m_canvas.edges) {
        if (qs(e.id) == id)
            edge = &e;
    }
    if (!edge)
        return;
    QMenu menu(this);
    menu.addAction(tr("Edit &Label…"), this, [this, id, label = qs(edge->label)] {
        bool ok = false;
        const QString text = QInputDialog::getText(this, tr("Edit Label"), tr("Label:"), QLineEdit::Normal, label, &ok);
        if (ok)
            setEdgeLabel(id, text);
    });
    menu.addMenu(colorMenu(selectedIds(), &menu));
    QAction *startArrow = menu.addAction(tr("Arrow at the &Start"), this, [this, id](bool on) {
        for (canvas::Edge &e : m_canvas.edges) {
            if (qs(e.id) == id)
                e.fromEnd = on ? u"arrow" : u"";
        }
        commit();
    });
    startArrow->setCheckable(true);
    startArrow->setChecked(edge->fromEnd == u"arrow");
    QAction *endArrow = menu.addAction(tr("Arrow at the &End"), this, [this, id](bool on) {
        for (canvas::Edge &e : m_canvas.edges) {
            if (qs(e.id) == id)
                e.toEnd = on ? u"" : u"none";
        }
        commit();
    });
    endArrow->setCheckable(true);
    endArrow->setChecked(edge->toEnd != u"none");
    menu.addSeparator();
    menu.addAction(tr("&Remove"), this, [this, ids = selectedIds()] { remove(ids); });
    menu.exec(globalPos);
}

void CanvasView::showBackgroundMenu(QPointF scenePos, const QPoint &globalPos)
{
    QMenu menu(this);
    menu.addAction(tr("Add &Card"), this, [this, scenePos] { editText(addText(scenePos)); });
    menu.addAction(tr("Add &Note or File…"), this, [this, scenePos] {
        const QStringList files = QFileDialog::getOpenFileNames(this, tr("Add Note or File"), m_root);
        QPointF at = scenePos;
        QStringList ids;
        for (const QString &file : files) {
            ids << addFile(at, file);
            at += QPointF(40, 40);
        }
        selectIds(ids);
    });
    menu.addAction(tr("Add &Web Page…"), this, [this, scenePos] {
        bool ok = false;
        const QString url = QInputDialog::getText(this, tr("Add Web Page"), tr("Address:"), QLineEdit::Normal,
                                                  QStringLiteral("https://"), &ok);
        if (ok && !url.trimmed().isEmpty())
            addLink(scenePos, url.trimmed());
    });
    menu.addAction(tr("Create &Group"), this, [this, scenePos] {
        addGroup(QRectF(scenePos - QPointF(200, 150), QSizeF(400, 300)));
    });
    menu.addSeparator();
    QAction *snap = menu.addAction(tr("&Snap to Grid"), this, [](bool on) {
        AppSettings::instance().setValue(QStringLiteral("canvas/snapToGrid"), on);
    });
    snap->setCheckable(true);
    snap->setChecked(snapToGrid());
    menu.addAction(tr("E&xport as Image…"), this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, tr("Export as Image"), m_root, tr("PNG image (*.png)"));
        if (path.isEmpty())
            return;
        const QImage image = exportImage();
        emit statusMessage(!image.isNull() && image.save(path, "PNG") ? tr("Exported to %1").arg(QDir::toNativeSeparators(path))
                                                                      : tr("Cannot write %1").arg(QDir::toNativeSeparators(path)));
    });
    menu.addSeparator();
    menu.addAction(tr("Zoom to &Fit") + u'\t' + QStringLiteral("Shift+1"), this, &CanvasView::zoomToFit);
    menu.addAction(tr("Zoom &In"), this, &CanvasView::zoomIn);
    menu.addAction(tr("Zoom &Out"), this, &CanvasView::zoomOut);
    menu.exec(globalPos);
}

QImage CanvasView::exportImage() const
{
    QRectF bounds;
    for (QGraphicsItem *item : scene()->items()) {
        if (item->isVisible() && item != m_editorProxy && item != m_connectLine)
            bounds |= item->sceneBoundingRect();
    }
    if (bounds.isEmpty())
        return {};
    bounds.adjust(-40, -40, 40, 40);
    const qreal scale = std::min(2.0, 16000.0 / std::max(bounds.width(), bounds.height()));
    QImage image((bounds.size() * scale).toSize(), QImage::Format_ARGB32_Premultiplied);
    image.fill(palette().color(QPalette::Window));
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    const QList<QGraphicsItem *> selected = scene()->selectedItems();
    for (QGraphicsItem *item : selected)
        item->setSelected(false); // no selection marks in the picture
    scene()->render(&painter, QRectF(QPointF(0, 0), bounds.size() * scale), bounds);
    for (QGraphicsItem *item : selected)
        item->setSelected(true);
    return image;
}

void CanvasView::convertToFile(const QString &id, const QString &absolutePath)
{
    canvas::Node *n = m_canvas.node(us(id));
    if (!n)
        return;
    n->type = u"file";
    n->file = us(relativeFile(absolutePath));
    n->text.clear();
    commit();
}

// The first canvas shown is zoomed to fit once the view has its size.
void CanvasView::showEvent(QShowEvent *event)
{
    QGraphicsView::showEvent(event);
    if (m_fitPending)
        QMetaObject::invokeMethod(this, [this] {
            if (m_fitPending && isVisible())
                zoomToFit();
        }, Qt::QueuedConnection);
}

void CanvasView::resizeEvent(QResizeEvent *event)
{
    QGraphicsView::resizeEvent(event);
    if (m_fitPending && isVisible())
        zoomToFit();
}

// --- Background, drops ---

void CanvasView::drawBackground(QPainter *painter, const QRectF &rect)
{
    painter->fillRect(rect, palette().color(QPalette::Window));
    // A dot grid, thinned out when zoomed far out.
    qreal step = 20;
    while (step * zoom() < 12)
        step *= 2;
    QColor dot = palette().color(QPalette::Text);
    dot.setAlphaF(0.18f);
    painter->setPen(QPen(dot, 1.5 / zoom()));
    const qreal left = std::floor(rect.left() / step) * step;
    const qreal top = std::floor(rect.top() / step) * step;
    QList<QPointF> points;
    for (qreal x = left; x < rect.right(); x += step) {
        for (qreal y = top; y < rect.bottom(); y += step)
            points << QPointF(x, y);
    }
    painter->drawPoints(points.constData(), int(points.size()));
}

void CanvasView::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
    else
        QGraphicsView::dragEnterEvent(event);
}

void CanvasView::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
    else
        QGraphicsView::dragMoveEvent(event);
}

void CanvasView::dropEvent(QDropEvent *event)
{
    if (!event->mimeData()->hasUrls()) {
        QGraphicsView::dropEvent(event);
        return;
    }
    QPointF at = mapToScene(event->position().toPoint());
    QStringList ids;
    for (const QUrl &url : event->mimeData()->urls()) {
        ids << (url.isLocalFile() ? addFile(at, url.toLocalFile()) : addLink(at, url.toString()));
        at += QPointF(40, 40);
    }
    selectIds(ids);
    event->acceptProposedAction();
}
