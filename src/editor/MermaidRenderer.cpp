#include "editor/MermaidRenderer.h"

#include "editor/EditorTheme.h"
#include "markdown/Mermaid.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <numeric>

namespace {

using namespace mermaid;

QString toQString(const std::u16string &text)
{
    return QString::fromStdU16String(text);
}

QPointF toPoint(const Point &p)
{
    return {p.x, p.y};
}

QRectF toRect(const Rect &r)
{
    return {r.x, r.y, r.width, r.height};
}

QSizeF textSize(const QString &text, const QFont &font)
{
    const QFontMetricsF metrics(font);
    const QStringList lines = text.split(u'\n');
    qreal width = 0;
    for (const QString &line : lines)
        width = std::max(width, metrics.horizontalAdvance(line));
    return {std::ceil(width), std::ceil(metrics.height() * qreal(lines.size()))};
}

void drawText(QPainter &painter, const QRectF &rect, const QString &text, Qt::Alignment alignment = Qt::AlignCenter)
{
    painter.drawText(rect, int(alignment), text);
}

QColor colorOr(const std::u16string &css, const QColor &fallback)
{
    if (css.empty())
        return fallback;
    const QColor color(toQString(css).trimmed());
    return color.isValid() ? color : fallback;
}

// A drawing at its natural size: what to paint and how big it is.
struct Drawing {
    QSizeF size;
    std::function<void(QPainter &)> paint;
    bool isValid() const { return size.width() > 0 && size.height() > 0 && paint; }
};

// --- Arrowheads ---

void drawArrow(QPainter &painter, QPointF tip, QPointF from, Arrow arrow, const MermaidRenderer::Style &style,
               qreal penWidth)
{
    if (arrow == Arrow::None)
        return;
    const QLineF line(tip, from);
    if (line.length() < 0.01)
        return;
    const QPointF unit = (from - tip) / line.length();
    const QPointF normal(-unit.y(), unit.x());
    const qreal size = 8 + penWidth;
    painter.save();
    painter.setPen(QPen(style.line, std::min<qreal>(penWidth, 1.5), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    switch (arrow) {
    case Arrow::Normal: {
        painter.setBrush(style.line);
        painter.drawPolygon(QPolygonF{tip, tip + unit * size + normal * size * 0.45, tip + unit * size - normal * size * 0.45});
        break;
    }
    case Arrow::Open:
        painter.drawPolyline(QPolygonF{tip + unit * size + normal * size * 0.5, tip, tip + unit * size - normal * size * 0.5});
        break;
    case Arrow::Triangle:
        painter.setBrush(style.background);
        painter.drawPolygon(QPolygonF{tip, tip + unit * (size + 4) + normal * (size * 0.55),
                                      tip + unit * (size + 4) - normal * (size * 0.55)});
        break;
    case Arrow::Diamond:
    case Arrow::DiamondFilled: {
        painter.setBrush(arrow == Arrow::DiamondFilled ? style.line : style.background);
        const qreal length = size + 6;
        painter.drawPolygon(QPolygonF{tip, tip + unit * length / 2 + normal * size * 0.45, tip + unit * length,
                                      tip + unit * length / 2 - normal * size * 0.45});
        break;
    }
    case Arrow::Circle:
        painter.setBrush(style.background);
        painter.drawEllipse(tip + unit * 4, 4, 4);
        break;
    case Arrow::Cross: {
        const QPointF c = tip + unit * 5;
        painter.drawLine(c + (unit + normal) * 4, c - (unit + normal) * 4);
        painter.drawLine(c + (unit - normal) * 4, c - (unit - normal) * 4);
        break;
    }
    case Arrow::None:
        break;
    }
    painter.restore();
}

// How far the line stops short of the tip, so it doesn't poke through the head.
qreal arrowInset(Arrow arrow, qreal penWidth)
{
    switch (arrow) {
    case Arrow::Normal:
    case Arrow::Triangle:
        return 6 + penWidth;
    case Arrow::Diamond:
    case Arrow::DiamondFilled:
        return 14 + penWidth;
    case Arrow::Circle:
        return 8;
    default:
        return 0;
    }
}

QPainterPath smoothPath(std::vector<QPointF> points)
{
    QPainterPath path(points.front());
    if (points.size() == 2) {
        path.lineTo(points[1]);
        return path;
    }
    for (size_t i = 1; i + 1 < points.size(); ++i) {
        const QPointF mid = (points[i] + points[i + 1]) / 2;
        path.quadTo(points[i], i + 2 == points.size() ? points[i + 1] : mid);
    }
    return path;
}

QPen linePen(const MermaidRenderer::Style &style, LineStyle line)
{
    QPen pen(style.line, line == LineStyle::Thick ? 3 : 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    if (line == LineStyle::Dotted)
        pen.setDashPattern({3, 3});
    return pen;
}

void drawEdgeLine(QPainter &painter, std::vector<QPointF> points, const Edge &edge, const MermaidRenderer::Style &style)
{
    if (edge.line == LineStyle::Invisible || points.size() < 2)
        return;
    const QPen pen = linePen(style, edge.line);
    const QPointF tipEnd = points.back();
    const QPointF tipStart = points.front();
    const QPointF beforeEnd = points[points.size() - 2];
    const QPointF afterStart = points[1];
    const auto inset = [](QPointF tip, QPointF toward, qreal by) {
        const QLineF l(tip, toward);
        return l.length() > by + 1 ? l.pointAt(by / l.length()) : tip;
    };
    points.back() = inset(tipEnd, beforeEnd, arrowInset(edge.endArrow, pen.widthF()));
    points.front() = inset(tipStart, afterStart, arrowInset(edge.startArrow, pen.widthF()));
    painter.save();
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(smoothPath(points));
    painter.restore();
    drawArrow(painter, tipEnd, beforeEnd, edge.endArrow, style, pen.widthF());
    drawArrow(painter, tipStart, afterStart, edge.startArrow, style, pen.widthF());
}

// --- Nodes ---

QFont boldFont(QFont font)
{
    font.setBold(true);
    return font;
}

constexpr qreal padX = 14;
constexpr qreal padY = 9;
constexpr qreal classPad = 6;

QSizeF nodeSize(const Node &node, const MermaidRenderer::Style &style, bool horizontal)
{
    const QSizeF t = textSize(toQString(node.label), style.font);
    const qreal tw = t.width();
    const qreal th = t.height();
    switch (node.shape) {
    case Shape::Rect:
    case Shape::Round:
        return {tw + 2 * padX, th + 2 * padY};
    case Shape::Subroutine:
        return {tw + 2 * padX + 16, th + 2 * padY};
    case Shape::Stadium:
    case Shape::Hexagon:
    case Shape::Parallelogram:
    case Shape::ParallelogramAlt:
    case Shape::Trapezoid:
    case Shape::TrapezoidAlt:
        return {tw + 2 * padX + th, th + 2 * padY};
    case Shape::Asymmetric:
        return {tw + 2 * padX + th / 2, th + 2 * padY};
    case Shape::Cylinder:
        return {tw + 2 * padX, th + 2 * padY + 14};
    case Shape::Circle: {
        const qreal d = std::max(tw, th) + 2 * padY + 4;
        return {d, d};
    }
    case Shape::DoubleCircle: {
        const qreal d = std::max(tw, th) + 2 * padY + 12;
        return {d, d};
    }
    case Shape::Diamond:
        return {tw + th * 1.2 + 16, th + tw * 0.4 + 16};
    case Shape::Choice:
        return {26, 26};
    case Shape::Start:
        return {16, 16};
    case Shape::End:
        return {18, 18};
    case Shape::Fork:
        return horizontal ? QSizeF(8, 64) : QSizeF(64, 8);
    case Shape::Class:
    case Shape::Entity: {
        const QFont bold = boldFont(style.font);
        qreal width = textSize(toQString(node.label), bold).width();
        qreal height = textSize(toQString(node.label), bold).height() + 2 * classPad;
        if (!node.annotation.empty()) {
            width = std::max(width, textSize(toQString(node.annotation), style.font).width());
            height += QFontMetricsF(style.font).height();
        }
        const qreal line = QFontMetricsF(style.font).height();
        for (const auto *list : {&node.attributes, &node.methods}) {
            if (node.shape == Shape::Entity && list == &node.methods)
                continue;
            if (node.shape == Shape::Entity && list->empty())
                continue;
            for (const std::u16string &member : *list)
                width = std::max(width, textSize(toQString(member), style.font).width());
            height += qreal(list->size()) * line + 2 * classPad;
        }
        return {width + 2 * padX, height};
    }
    }
    return {tw + 2 * padX, th + 2 * padY};
}

void drawNode(QPainter &painter, const Node &node, const QRectF &r, const MermaidRenderer::Style &style)
{
    const QColor fill = colorOr(node.fill, style.nodeFill);
    const QColor border = colorOr(node.stroke, style.nodeBorder);
    const QColor textColor = colorOr(node.color, style.text);
    painter.save();
    painter.setPen(QPen(border, 1.3));
    painter.setBrush(fill);
    const qreal x = r.x(), y = r.y(), w = r.width(), h = r.height();
    QRectF textRect = r;
    switch (node.shape) {
    case Shape::Rect:
        painter.drawRect(r);
        break;
    case Shape::Round:
        painter.drawRoundedRect(r, 6, 6);
        break;
    case Shape::Stadium:
        painter.drawRoundedRect(r, h / 2, h / 2);
        break;
    case Shape::Subroutine:
        painter.drawRect(r);
        painter.drawLine(QPointF(x + 8, y), QPointF(x + 8, y + h));
        painter.drawLine(QPointF(x + w - 8, y), QPointF(x + w - 8, y + h));
        break;
    case Shape::Cylinder: {
        const qreal ry = 6;
        QPainterPath body;
        body.moveTo(x, y + ry);
        body.arcTo(QRectF(x, y, w, 2 * ry), 180, 180);
        body.lineTo(x + w, y + h - ry);
        body.arcTo(QRectF(x, y + h - 2 * ry, w, 2 * ry), 0, -180);
        body.closeSubpath();
        painter.drawPath(body);
        painter.setBrush(Qt::NoBrush);
        painter.drawArc(QRectF(x, y, w, 2 * ry), 180 * 16, 180 * 16);
        textRect.adjust(0, 2 * ry, 0, 0);
        break;
    }
    case Shape::Circle:
        painter.drawEllipse(r);
        break;
    case Shape::DoubleCircle:
        painter.drawEllipse(r);
        painter.drawEllipse(r.adjusted(4, 4, -4, -4));
        break;
    case Shape::Asymmetric:
        painter.drawPolygon(QPolygonF{{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}, {x + h / 2, y + h / 2}});
        textRect.adjust(h / 4, 0, 0, 0);
        break;
    case Shape::Diamond:
    case Shape::Choice:
        painter.drawPolygon(QPolygonF{{x + w / 2, y}, {x + w, y + h / 2}, {x + w / 2, y + h}, {x, y + h / 2}});
        break;
    case Shape::Hexagon: {
        const qreal o = h / 2;
        painter.drawPolygon(QPolygonF{{x + o, y}, {x + w - o, y}, {x + w, y + h / 2}, {x + w - o, y + h}, {x + o, y + h},
                                      {x, y + h / 2}});
        break;
    }
    case Shape::Parallelogram:
    case Shape::ParallelogramAlt: {
        const qreal o = h / 2;
        if (node.shape == Shape::Parallelogram)
            painter.drawPolygon(QPolygonF{{x + o, y}, {x + w, y}, {x + w - o, y + h}, {x, y + h}});
        else
            painter.drawPolygon(QPolygonF{{x, y}, {x + w - o, y}, {x + w, y + h}, {x + o, y + h}});
        break;
    }
    case Shape::Trapezoid:
        painter.drawPolygon(QPolygonF{{x + h / 2, y}, {x + w - h / 2, y}, {x + w, y + h}, {x, y + h}});
        break;
    case Shape::TrapezoidAlt:
        painter.drawPolygon(QPolygonF{{x, y}, {x + w, y}, {x + w - h / 2, y + h}, {x + h / 2, y + h}});
        break;
    case Shape::Start:
        painter.setPen(Qt::NoPen);
        painter.setBrush(style.text);
        painter.drawEllipse(r);
        break;
    case Shape::End:
        painter.setPen(QPen(style.text, 1.3));
        painter.setBrush(style.background);
        painter.drawEllipse(r);
        painter.setPen(Qt::NoPen);
        painter.setBrush(style.text);
        painter.drawEllipse(r.adjusted(4, 4, -4, -4));
        break;
    case Shape::Fork:
        painter.setPen(Qt::NoPen);
        painter.setBrush(style.text);
        painter.drawRoundedRect(r, 2, 2);
        break;
    case Shape::Class:
    case Shape::Entity: {
        painter.drawRect(r);
        const QFont bold = boldFont(style.font);
        const qreal line = QFontMetricsF(style.font).height();
        qreal top = y + classPad;
        painter.setPen(textColor);
        if (!node.annotation.empty()) {
            painter.setFont(style.font);
            drawText(painter, QRectF(x, top, w, line), toQString(node.annotation));
            top += line;
        }
        painter.setFont(bold);
        const QSizeF name = textSize(toQString(node.label), bold);
        drawText(painter, QRectF(x, top, w, name.height()), toQString(node.label));
        top += name.height() + classPad;
        painter.setFont(style.font);
        for (const auto *list : {&node.attributes, &node.methods}) {
            if (node.shape == Shape::Entity && (list == &node.methods || list->empty()))
                continue;
            painter.setPen(QPen(border, 1.3));
            painter.drawLine(QPointF(x, top), QPointF(x + w, top));
            top += classPad;
            painter.setPen(textColor);
            for (const std::u16string &member : *list) {
                drawText(painter, QRectF(x + padX, top, w - 2 * padX, line), toQString(member),
                         Qt::AlignLeft | Qt::AlignVCenter);
                top += line;
            }
            top += classPad;
        }
        painter.restore();
        return;
    }
    }
    if (!node.label.empty()) {
        painter.setPen(textColor);
        painter.setFont(style.font);
        drawText(painter, textRect, toQString(node.label));
    }
    painter.restore();
}

void drawLabel(QPainter &painter, QPointF center, const QString &text, const MermaidRenderer::Style &style)
{
    if (text.isEmpty())
        return;
    const QSizeF size = textSize(text, style.font);
    const QRectF box(center.x() - size.width() / 2 - 4, center.y() - size.height() / 2 - 1, size.width() + 8,
                     size.height() + 2);
    painter.save();
    painter.setPen(Qt::NoPen);
    painter.setBrush(style.background);
    painter.drawRoundedRect(box, 3, 3);
    painter.setPen(style.text);
    painter.setFont(style.font);
    drawText(painter, box, text);
    painter.restore();
}

// --- Graphs: flowcharts, states, classes ---

Drawing drawGraph(const Graph &graph, const MermaidRenderer::Style &style)
{
    const bool horizontal = graph.direction == Direction::LeftRight || graph.direction == Direction::RightLeft;
    LayoutSizes sizes;
    for (const Node &node : graph.nodes) {
        const QSizeF s = nodeSize(node, style, horizontal);
        sizes.nodes.push_back({s.width(), s.height()});
    }
    for (const Edge &edge : graph.edges) {
        if (edge.label.empty()) {
            sizes.edgeLabels.push_back({});
        } else {
            const QSizeF s = textSize(toQString(edge.label), style.font);
            sizes.edgeLabels.push_back({s.width() + 10, s.height() + 4});
        }
    }
    const QFont groupFont = boldFont(style.font);
    for (const Group &group : graph.groups) {
        const QSizeF s = textSize(toQString(group.label), groupFont);
        sizes.groupLabels.push_back({s.width(), s.height()});
    }
    const auto layout = std::make_shared<GraphLayout>(layoutGraph(graph, sizes));
    const auto copy = std::make_shared<Graph>(graph);

    Drawing drawing;
    drawing.size = {layout->size.width, layout->size.height};
    drawing.paint = [layout, copy, style, groupFont](QPainter &painter) {
        const Graph &g = *copy;
        // Groups, outermost first.
        std::vector<size_t> order(g.groups.size());
        for (size_t i = 0; i < order.size(); ++i)
            order[i] = i;
        const auto depth = [&](size_t group) {
            int d = 0;
            for (int p = g.groups[group].parent; p >= 0; p = g.groups[size_t(p)].parent)
                ++d;
            return d;
        };
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return depth(a) < depth(b); });
        for (size_t i : order) {
            const QRectF r = toRect(layout->groups[i]);
            if (r.isEmpty())
                continue;
            painter.setPen(QPen(style.groupBorder, 1));
            painter.setBrush(style.groupFill);
            painter.drawRoundedRect(r, 4, 4);
            painter.setPen(style.text);
            painter.setFont(groupFont);
            drawText(painter, QRectF(r.x(), r.y() + 4, r.width(), QFontMetricsF(groupFont).height()),
                     toQString(g.groups[i].label));
        }
        painter.setFont(style.font);
        for (size_t e = 0; e < g.edges.size(); ++e) {
            std::vector<QPointF> points;
            for (const Point &p : layout->edges[e])
                points.push_back(toPoint(p));
            drawEdgeLine(painter, points, g.edges[e], style);
        }
        for (size_t v = 0; v < g.nodes.size(); ++v)
            drawNode(painter, g.nodes[v], toRect(layout->nodes[v]), style);
        for (size_t e = 0; e < g.edges.size(); ++e) {
            const Edge &edge = g.edges[e];
            if (edge.line == LineStyle::Invisible)
                continue;
            drawLabel(painter, toPoint(layout->edgeLabels[e]), toQString(edge.label), style);
            const auto &points = layout->edges[e];
            if (points.size() < 2)
                continue;
            // Cardinalities next to the ends.
            const auto endLabel = [&](const std::u16string &text, Point tip, Point toward) {
                if (text.empty())
                    return;
                const QLineF l(toPoint(tip), toPoint(toward));
                const QPointF unit = l.length() > 0 ? (l.p2() - l.p1()) / l.length() : QPointF(0, 1);
                const QPointF normal(-unit.y(), unit.x());
                drawLabel(painter, l.p1() + unit * 16 + normal * 12, toQString(text), style);
            };
            endLabel(edge.fromLabel, points.front(), points[1]);
            endLabel(edge.toLabel, points.back(), points[points.size() - 2]);
        }
    };
    return drawing;
}

// --- Sequence diagrams ---

Drawing drawSequence(const Sequence &seq, const MermaidRenderer::Style &style)
{
    const QFontMetricsF metrics(style.font);
    const qreal lineHeight = metrics.height();
    const size_t n = seq.participants.size();
    std::vector<qreal> widths(n), centers(n);
    qreal boxHeight = lineHeight + 2 * padY;
    bool anyActor = false;
    for (size_t i = 0; i < n; ++i) {
        const QSizeF s = textSize(toQString(seq.participants[i].label), style.font);
        widths[i] = std::max<qreal>(90, s.width() + 2 * padX);
        boxHeight = std::max(boxHeight, s.height() + 2 * padY);
        anyActor = anyActor || seq.participants[i].actor;
    }
    const qreal actorFigure = 34;
    const qreal headHeight = anyActor ? std::max(boxHeight, actorFigure + lineHeight + 4) : boxHeight;

    // Horizontal positions: the boxes, then room for what is written between lifelines.
    for (size_t i = 0; i < n; ++i)
        centers[i] = i == 0 ? widths[0] / 2 : centers[i - 1] + widths[i - 1] / 2 + 30 + widths[i] / 2;
    struct Need {
        size_t a, b;
        qreal distance;
    };
    std::vector<Need> needs;
    qreal leftRoom = 0;
    qreal rightRoom = 0;
    for (const SequenceItem &item : seq.items) {
        const qreal text = textSize(toQString(item.text), style.font).width();
        if (item.kind == SequenceItem::Kind::Message && item.from >= 0 && item.to >= 0) {
            const size_t a = size_t(std::min(item.from, item.to));
            const size_t b = size_t(std::max(item.from, item.to));
            if (a != b)
                needs.push_back({a, b, text + 40});
            else if (a + 1 < n)
                needs.push_back({a, a + 1, text + 50});
            else
                rightRoom = std::max(rightRoom, text + 50 - widths[a] / 2);
        } else if (item.kind == SequenceItem::Kind::Note && item.from >= 0) {
            const size_t a = size_t(item.from);
            const qreal w = text + 20;
            if (item.placement == SequenceItem::Placement::RightOf) {
                if (a + 1 < n)
                    needs.push_back({a, a + 1, w + 20});
                else
                    rightRoom = std::max(rightRoom, w + 10 - widths[a] / 2);
            } else if (item.placement == SequenceItem::Placement::LeftOf) {
                if (a > 0)
                    needs.push_back({a - 1, a, w + 20});
                else
                    leftRoom = std::max(leftRoom, w + 10 - widths[a] / 2);
            }
        }
    }
    for (int pass = 0; pass < 3; ++pass) {
        for (const Need &need : needs) {
            const qreal missing = need.distance - (centers[need.b] - centers[need.a]);
            if (missing > 0) {
                for (size_t i = need.b; i < n; ++i)
                    centers[i] += missing;
            }
        }
    }
    const qreal left = std::max<qreal>(0, leftRoom) + 8;
    for (qreal &c : centers)
        c += left;

    // Vertical positions of everything, in order.
    struct Message {
        size_t item;
        qreal y; // the line
        int number;
    };
    struct NoteBox {
        size_t item;
        QRectF rect;
    };
    struct Frame {
        size_t item;
        qreal top = 0, bottom = 0;
        int first = std::numeric_limits<int>::max(), last = -1;
        int depth = 0;
        std::vector<std::pair<qreal, QString>> separators;
    };
    struct Activation {
        size_t participant;
        qreal top, bottom;
        int level;
    };
    std::vector<Message> messages;
    std::vector<NoteBox> notes;
    std::vector<Frame> frames;
    std::vector<size_t> open; // indexes into frames
    std::vector<Activation> activations;
    std::vector<std::vector<qreal>> active(n); // open activations' tops per participant
    qreal y = headHeight + 16;
    int number = 0;

    const auto involve = [&](int a, int b) {
        for (size_t f : open) {
            frames[f].first = std::min({frames[f].first, a, b});
            frames[f].last = std::max({frames[f].last, a, b});
        }
    };
    const auto activate = [&](int p, qreal at) {
        if (p >= 0 && size_t(p) < n)
            active[size_t(p)].push_back(at);
    };
    const auto deactivate = [&](int p, qreal at) {
        if (p < 0 || size_t(p) >= n || active[size_t(p)].empty())
            return;
        activations.push_back({size_t(p), active[size_t(p)].back(), at, int(active[size_t(p)].size()) - 1});
        active[size_t(p)].pop_back();
    };

    for (size_t i = 0; i < seq.items.size(); ++i) {
        const SequenceItem &item = seq.items[i];
        const QSizeF text = textSize(toQString(item.text), style.font);
        switch (item.kind) {
        case SequenceItem::Kind::Message: {
            if (item.from < 0 || item.to < 0)
                break;
            y += (item.text.empty() ? 0 : text.height()) + 4;
            messages.push_back({i, y, ++number});
            involve(item.from, item.to);
            if (item.activate)
                activate(item.to, y);
            if (item.deactivate)
                deactivate(item.from, y);
            y += item.from == item.to ? 34 : 16;
            break;
        }
        case SequenceItem::Kind::Note: {
            if (item.from < 0)
                break;
            const qreal w = text.width() + 20;
            const qreal h = text.height() + 12;
            const qreal a = centers[size_t(item.from)];
            const qreal b = centers[size_t(std::max(item.from, item.to))];
            QRectF rect;
            switch (item.placement) {
            case SequenceItem::Placement::LeftOf:
                rect = QRectF(a - 10 - w, y, w, h);
                break;
            case SequenceItem::Placement::RightOf:
                rect = QRectF(a + 10, y, w, h);
                break;
            case SequenceItem::Placement::Over: {
                const qreal lo = std::min(a, b), hi = std::max(a, b);
                const qreal width = std::max(w, hi - lo + 40);
                rect = QRectF((lo + hi) / 2 - width / 2, y, width, h);
                break;
            }
            }
            notes.push_back({i, rect});
            involve(item.from, std::max(item.from, item.to));
            y += h + 10;
            break;
        }
        case SequenceItem::Kind::BlockStart: {
            Frame frame;
            frame.item = i;
            frame.top = y;
            frame.depth = int(open.size());
            frames.push_back(frame);
            open.push_back(frames.size() - 1);
            y += (item.block == u"rect" ? 4 : lineHeight + 10);
            break;
        }
        case SequenceItem::Kind::BlockElse:
            if (!open.empty()) {
                y += 6;
                frames[open.back()].separators.emplace_back(y, toQString(item.text));
                y += lineHeight + 6;
            }
            break;
        case SequenceItem::Kind::BlockEnd:
            if (!open.empty()) {
                y += 6;
                frames[open.back()].bottom = y;
                open.pop_back();
                y += 8;
            }
            break;
        case SequenceItem::Kind::Activate:
            activate(item.from, y);
            break;
        case SequenceItem::Kind::Deactivate:
            deactivate(item.from, y);
            break;
        }
    }
    for (size_t f : open) // unclosed blocks end with the diagram
        frames[f].bottom = y;
    y += 10;
    for (size_t p = 0; p < n; ++p) {
        while (!active[p].empty())
            deactivate(int(p), y - 6);
    }
    const qreal bottomTop = y;
    qreal width = centers.empty() ? 0 : centers.back() + widths.back() / 2 + std::max<qreal>(0, rightRoom) + 8;
    for (const NoteBox &note : notes)
        width = std::max(width, note.rect.right() + 8);
    for (const Frame &frame : frames) {
        if (frame.last < 0)
            continue;
        width = std::max(width, centers[size_t(frame.last)] + 60);
    }

    Drawing drawing;
    drawing.size = {width, bottomTop + headHeight + 4};
    const auto copy = std::make_shared<Sequence>(seq);
    drawing.paint = [=](QPainter &painter) {
        const Sequence &s = *copy;
        const QFont bold = boldFont(style.font);
        painter.setFont(style.font);
        // Frames under everything (rect blocks are a shaded background).
        for (const Frame &frame : frames) {
            const SequenceItem &item = s.items[frame.item];
            const int first = frame.last < 0 ? 0 : frame.first;
            const int last = frame.last < 0 ? int(n) - 1 : frame.last;
            if (n == 0)
                continue;
            const qreal inset = 4.0 * frame.depth;
            const qreal x0 = centers[size_t(first)] - std::min<qreal>(widths[size_t(first)] / 2, 60) + inset;
            const qreal x1 = centers[size_t(last)] + std::min<qreal>(widths[size_t(last)] / 2, 60) - inset;
            const QRectF rect(x0, frame.top, x1 - x0, frame.bottom - frame.top);
            if (item.block == u"rect") {
                painter.setPen(Qt::NoPen);
                QColor shade = style.accent;
                shade.setAlphaF(0.08f);
                painter.setBrush(shade);
                painter.drawRect(rect);
                continue;
            }
            painter.setPen(QPen(style.line, 1));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(rect);
            const QString kind = toQString(item.block);
            const qreal tab = QFontMetricsF(bold).horizontalAdvance(kind) + 16;
            QPolygonF label{{x0, frame.top}, {x0 + tab, frame.top}, {x0 + tab, frame.top + lineHeight - 2},
                            {x0 + tab - 6, frame.top + lineHeight + 4}, {x0, frame.top + lineHeight + 4}};
            painter.setBrush(style.groupFill);
            painter.drawPolygon(label);
            painter.setPen(style.text);
            painter.setFont(bold);
            drawText(painter, QRectF(x0, frame.top, tab - 4, lineHeight + 4), kind);
            painter.setFont(style.font);
            if (!item.text.empty())
                drawText(painter, QRectF(x0 + tab + 6, frame.top + 2, x1 - x0 - tab - 12, lineHeight),
                         u'[' + toQString(item.text) + u']', Qt::AlignLeft | Qt::AlignVCenter);
            for (const auto &[at, text] : frame.separators) {
                QPen dashed(style.line, 1);
                dashed.setDashPattern({4, 3});
                painter.setPen(dashed);
                painter.drawLine(QPointF(x0, at), QPointF(x1, at));
                painter.setPen(style.text);
                if (!text.isEmpty())
                    drawText(painter, QRectF(x0, at + 2, x1 - x0, lineHeight), u'[' + text + u']');
            }
        }

        // Participants at the top and the bottom, and their lifelines.
        const auto head = [&](size_t i, qreal top) {
            const Participant &p = s.participants[i];
            const QString label = toQString(p.label);
            if (p.actor) {
                const qreal cx = centers[i];
                const qreal figureTop = top + 2;
                painter.setPen(QPen(style.nodeBorder, 1.5));
                painter.setBrush(style.nodeFill);
                painter.drawEllipse(QPointF(cx, figureTop + 6), 6, 6);
                painter.drawLine(QPointF(cx, figureTop + 12), QPointF(cx, figureTop + 24));
                painter.drawLine(QPointF(cx - 10, figureTop + 16), QPointF(cx + 10, figureTop + 16));
                painter.drawLine(QPointF(cx, figureTop + 24), QPointF(cx - 8, figureTop + 33));
                painter.drawLine(QPointF(cx, figureTop + 24), QPointF(cx + 8, figureTop + 33));
                painter.setPen(style.text);
                drawText(painter, QRectF(cx - widths[i] / 2, figureTop + actorFigure, widths[i], lineHeight * 2), label,
                         Qt::AlignHCenter | Qt::AlignTop);
                return;
            }
            const QRectF box(centers[i] - widths[i] / 2, top + (headHeight - boxHeight) / 2, widths[i], boxHeight);
            painter.setPen(QPen(style.nodeBorder, 1.3));
            painter.setBrush(style.nodeFill);
            painter.drawRoundedRect(box, 3, 3);
            painter.setPen(style.text);
            drawText(painter, box, label);
        };
        for (size_t i = 0; i < n; ++i) {
            QPen lifeline(style.line, 1);
            lifeline.setDashPattern({4, 3});
            painter.setPen(lifeline);
            painter.drawLine(QPointF(centers[i], headHeight), QPointF(centers[i], bottomTop));
        }
        for (size_t i = 0; i < n; ++i) {
            head(i, 0);
            head(i, bottomTop);
        }
        for (const Activation &a : activations) {
            painter.setPen(QPen(style.nodeBorder, 1));
            painter.setBrush(style.nodeFill);
            const qreal x = centers[a.participant] - 5 + 4 * a.level;
            painter.drawRect(QRectF(x, a.top, 10, std::max<qreal>(a.bottom - a.top, 6)));
        }

        for (const Message &m : messages) {
            const SequenceItem &item = s.items[m.item];
            const qreal x0 = centers[size_t(item.from)];
            const qreal x1 = centers[size_t(item.to)];
            QPen pen(style.line, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            if (item.dotted)
                pen.setDashPattern({3, 3});
            const QString text = toQString(item.text);
            const QSizeF size = textSize(text, style.font);
            if (item.from == item.to) {
                QPainterPath loop(QPointF(x0, m.y));
                loop.lineTo(x0 + 34, m.y);
                loop.lineTo(x0 + 34, m.y + 20);
                loop.lineTo(x0 + (item.arrow == Arrow::None ? 0 : 8), m.y + 20);
                painter.setPen(pen);
                painter.setBrush(Qt::NoBrush);
                painter.drawPath(loop);
                drawArrow(painter, QPointF(x0, m.y + 20), QPointF(x0 + 34, m.y + 20), item.arrow, style, 1.4);
                painter.setPen(style.text);
                drawText(painter, QRectF(x0 + 40, m.y - 2, size.width() + 4, size.height()), text,
                         Qt::AlignLeft | Qt::AlignTop);
            } else {
                const qreal direction = x1 > x0 ? 1 : -1;
                const qreal end = x1 - direction * (item.arrow == Arrow::Normal ? arrowInset(Arrow::Normal, 1.4) : 0);
                const qreal start = item.bidirectional ? x0 + direction * arrowInset(Arrow::Normal, 1.4) : x0;
                painter.setPen(pen);
                painter.drawLine(QPointF(start, m.y), QPointF(end, m.y));
                drawArrow(painter, QPointF(x1, m.y), QPointF(x0, m.y), item.arrow, style, 1.4);
                if (item.bidirectional)
                    drawArrow(painter, QPointF(x0, m.y), QPointF(x1, m.y), item.arrow, style, 1.4);
                painter.setPen(style.text);
                drawText(painter, QRectF(std::min(x0, x1), m.y - size.height() - 3, std::abs(x1 - x0), size.height()), text,
                         Qt::AlignHCenter | Qt::AlignBottom);
            }
            if (s.autonumber) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(style.line);
                painter.drawEllipse(QPointF(x0, m.y), 8, 8);
                painter.setPen(style.background);
                QFont small = style.font;
                small.setPointSizeF(std::max<qreal>(6, style.font.pointSizeF() * 0.75));
                painter.setFont(small);
                drawText(painter, QRectF(x0 - 8, m.y - 8, 16, 16), QString::number(m.number));
                painter.setFont(style.font);
            }
        }
        for (const NoteBox &note : notes) {
            painter.setPen(QPen(style.noteBorder, 1));
            painter.setBrush(style.noteFill);
            painter.drawRect(note.rect);
            painter.setPen(style.text);
            drawText(painter, note.rect, toQString(s.items[note.item].text));
        }
    };
    return drawing;
}

// --- Pie charts ---

QColor sliceColor(const QColor &accent, size_t index, bool dark)
{
    const int hue = (std::max(0, accent.hsvHue()) + int(index) * 137) % 360; // the golden angle apart
    return QColor::fromHsv(hue, dark ? 120 : 140, dark ? 190 : 225);
}

Drawing drawPie(const Pie &pie, const MermaidRenderer::Style &style)
{
    std::vector<PieSlice> slices;
    double total = 0;
    for (const PieSlice &s : pie.slices) {
        if (s.value > 0) {
            slices.push_back(s);
            total += s.value;
        }
    }
    std::stable_sort(slices.begin(), slices.end(), [](const PieSlice &a, const PieSlice &b) { return a.value > b.value; });
    const QFontMetricsF metrics(style.font);
    const qreal radius = std::max<qreal>(90, metrics.height() * 6);
    qreal legendWidth = 0;
    std::vector<QString> legend;
    for (const PieSlice &s : slices) {
        QString text = toQString(s.label);
        if (pie.showData)
            text += QStringLiteral(" [%1]").arg(QString::number(s.value, 'g', 10));
        legend.push_back(text);
        legendWidth = std::max(legendWidth, metrics.horizontalAdvance(text));
    }
    const qreal row = metrics.height() + 6;
    const qreal legendHeight = row * qreal(slices.size());
    const qreal height = std::max(2 * radius, legendHeight) + 16;
    Drawing drawing;
    drawing.size = {8 + 2 * radius + 30 + 18 + legendWidth + 8, height};
    const bool dark = style.background.lightnessF() < 0.5;
    drawing.paint = [=](QPainter &painter) {
        const QPointF center(8 + radius, height / 2);
        const QRectF box(center.x() - radius, center.y() - radius, 2 * radius, 2 * radius);
        qreal angle = 90; // twelve o'clock, then clockwise
        painter.setFont(style.font);
        std::vector<std::pair<QPointF, QString>> percents;
        for (size_t i = 0; i < slices.size(); ++i) {
            const qreal span = -360.0 * slices[i].value / total;
            painter.setPen(QPen(style.background, 1.5));
            painter.setBrush(sliceColor(style.accent, i, dark));
            if (slices.size() == 1)
                painter.drawEllipse(box);
            else
                painter.drawPie(box, int(angle * 16), int(span * 16));
            const double share = slices[i].value / total;
            if (share >= 0.03) {
                const qreal middle = qDegreesToRadians(angle + span / 2);
                const QPointF at = center + QPointF(std::cos(middle), -std::sin(middle)) * radius * 0.68;
                percents.emplace_back(at, QString::number(std::round(share * 1000) / 10, 'f', share >= 0.1 ? 0 : 1) + u'%');
            }
            angle += span;
        }
        painter.setPen(QColor(dark ? Qt::white : Qt::black));
        for (const auto &[at, text] : percents)
            drawText(painter, QRectF(at.x() - 30, at.y() - 10, 60, 20), text);
        const qreal legendX = center.x() + radius + 30;
        qreal top = (height - legendHeight) / 2;
        for (size_t i = 0; i < slices.size(); ++i) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(sliceColor(style.accent, i, dark));
            painter.drawRect(QRectF(legendX, top + (row - 12) / 2, 12, 12));
            painter.setPen(style.text);
            drawText(painter, QRectF(legendX + 18, top, legendWidth + 4, row), legend[i], Qt::AlignLeft | Qt::AlignVCenter);
            top += row;
        }
    };
    return drawing;
}

// --- Gantt charts ---

// strftime-like: %Y %y %m %d %e %b %B %a %A %H %M.
QString formatDay(double days, const QString &format)
{
    int y = 0, m = 0, d = 0;
    dateFromDays(days, &y, &m, &d);
    static const char *const months[] = {"January", "February", "March",     "April",   "May",      "June",
                                         "July",    "August",   "September", "October", "November", "December"};
    static const char *const weekdays[] = {"Thursday", "Friday", "Saturday", "Sunday", "Monday", "Tuesday", "Wednesday"};
    const int weekday = int(((long long)std::floor(days) % 7 + 7) % 7);
    const double fraction = days - std::floor(days);
    const int hours = int(fraction * 24 + 1e-6), minutes = int(std::round((fraction * 24 - hours) * 60)) % 60;
    QString out;
    for (qsizetype i = 0; i < format.size(); ++i) {
        if (format[i] != u'%' || i + 1 >= format.size()) {
            out += format[i];
            continue;
        }
        const QChar f = format[++i];
        switch (f.unicode()) {
        case 'Y': out += QString::number(y); break;
        case 'y': out += QStringLiteral("%1").arg(y % 100, 2, 10, QLatin1Char('0')); break;
        case 'm': out += QStringLiteral("%1").arg(m, 2, 10, QLatin1Char('0')); break;
        case 'd': out += QStringLiteral("%1").arg(d, 2, 10, QLatin1Char('0')); break;
        case 'e': out += QString::number(d); break;
        case 'b': out += QString::fromLatin1(months[m - 1]).left(3); break;
        case 'B': out += QString::fromLatin1(months[m - 1]); break;
        case 'a': out += QString::fromLatin1(weekdays[weekday]).left(3); break;
        case 'A': out += QString::fromLatin1(weekdays[weekday]); break;
        case 'H': out += QStringLiteral("%1").arg(hours, 2, 10, QLatin1Char('0')); break;
        case 'M': out += QStringLiteral("%1").arg(minutes, 2, 10, QLatin1Char('0')); break;
        default: out += u'%' + QString(f);
        }
    }
    return out;
}

Drawing drawGantt(const Gantt &gantt, const MermaidRenderer::Style &style)
{
    const QFontMetricsF metrics(style.font);
    const qreal row = metrics.height() + 12;
    double first = gantt.tasks.front().start, last = gantt.tasks.front().end;
    for (const GanttTask &t : gantt.tasks) {
        first = std::min(first, t.start);
        last = std::max(last, t.end);
    }
    if (last - first < 1)
        last = first + 1;
    const double span = last - first;
    qreal labels = 0;
    for (const std::u16string &section : gantt.sections)
        labels = std::max(labels, metrics.horizontalAdvance(toQString(section)));
    labels = gantt.sections.empty() ? 0 : labels + 24;
    const qreal chart = std::clamp(span * 24.0, 420.0, 900.0);
    const qreal scale = chart / span;
    // Ticks: about eight, on whole days, weeks or months.
    double step = 1;
    for (double candidate : {1.0, 2.0, 7.0, 14.0, 30.0, 61.0, 91.0, 182.0, 365.0}) {
        step = candidate;
        if (span / candidate <= 10)
            break;
    }
    const QString format = gantt.axisFormat.empty() ? (step >= 30 ? QStringLiteral("%b %Y") : QStringLiteral("%Y-%m-%d"))
                                                    : toQString(gantt.axisFormat);
    const qreal axis = metrics.height() + 10;
    const qreal height = qreal(gantt.tasks.size()) * row + axis + 8;
    Drawing drawing;
    // Room on the right for the last tick's label and the names written after their bars.
    qreal overflow = 70;
    for (const GanttTask &t : gantt.tasks)
        overflow = std::max(overflow, (t.end - first) * scale + metrics.horizontalAdvance(toQString(t.name)) + 12 - chart);
    drawing.size = {labels + chart + overflow, height};
    const auto copy = std::make_shared<Gantt>(gantt);
    const qreal drawingWidth = drawing.size.width();
    drawing.paint = [=](QPainter &painter) {
        const Gantt &g = *copy;
        const auto x = [&](double day) { return labels + (day - first) * scale; };
        painter.setFont(style.font);
        // Section bands.
        for (int section = -1; section < int(g.sections.size()); ++section) {
            int firstRow = -1, lastRow = -1;
            for (size_t i = 0; i < g.tasks.size(); ++i) {
                if (g.tasks[i].section == section) {
                    if (firstRow < 0)
                        firstRow = int(i);
                    lastRow = int(i);
                }
            }
            if (firstRow < 0)
                continue;
            QColor band = section % 2 == 0 ? style.groupFill : style.background;
            if (section >= 0) {
                QColor tint = sliceColor(style.accent, size_t(section), style.background.lightnessF() < 0.5);
                tint.setAlphaF(0.12f);
                band = tint;
            }
            const QRectF r(0, firstRow * row, drawingWidth, (lastRow - firstRow + 1) * row);
            painter.fillRect(r, band);
            if (section >= 0) {
                painter.setPen(style.text);
                drawText(painter, QRectF(8, r.top(), labels - 12, r.height()), toQString(g.sections[size_t(section)]),
                         Qt::AlignLeft | Qt::AlignVCenter);
            }
        }
        // Grid and axis.
        QColor grid = style.line;
        grid.setAlphaF(0.25f);
        const qreal bottom = qreal(g.tasks.size()) * row;
        for (double day = std::ceil(first / step) * step; day <= last + 1e-9; day += step) {
            painter.setPen(QPen(grid, 1));
            painter.drawLine(QPointF(x(day), 0), QPointF(x(day), bottom));
            painter.setPen(style.text);
            drawText(painter, QRectF(x(day) - 60, bottom + 4, 120, axis), formatDay(day, format), Qt::AlignHCenter | Qt::AlignTop);
        }
        // Tasks.
        for (size_t i = 0; i < g.tasks.size(); ++i) {
            const GanttTask &t = g.tasks[i];
            const qreal top = qreal(i) * row + 4;
            const QString name = toQString(t.name);
            if (t.milestone) {
                const QPointF c(x(t.start), top + (row - 8) / 2);
                const qreal r = (row - 8) / 2;
                painter.setPen(QPen(style.nodeBorder, 1.3));
                painter.setBrush(t.critical ? QColor(0xe0, 0x50, 0x50) : style.accent);
                painter.drawPolygon(QPolygonF{c + QPointF(0, -r), c + QPointF(r, 0), c + QPointF(0, r), c + QPointF(-r, 0)});
                painter.setPen(style.text);
                drawText(painter, QRectF(c.x() + r + 6, top, 400, row - 8), name, Qt::AlignLeft | Qt::AlignVCenter);
                continue;
            }
            const QRectF bar(x(t.start), top, std::max<qreal>(2, (t.end - t.start) * scale), row - 8);
            QColor fill = style.nodeFill, border = style.nodeBorder;
            if (t.done) {
                fill = EditorTheme::mix(style.background, style.text, 0.15);
                border = EditorTheme::mix(style.background, style.text, 0.4);
            } else if (t.active) {
                fill = EditorTheme::mix(style.background, style.accent, 0.35);
            }
            if (t.critical)
                border = QColor(0xe0, 0x50, 0x50);
            painter.setPen(QPen(border, t.critical ? 2 : 1.2));
            painter.setBrush(fill);
            painter.drawRoundedRect(bar, 3, 3);
            painter.setPen(style.text);
            const qreal textWidth = metrics.horizontalAdvance(name);
            if (textWidth + 8 <= bar.width())
                drawText(painter, bar, name);
            else
                drawText(painter, QRectF(bar.right() + 6, top, 400, bar.height()), name, Qt::AlignLeft | Qt::AlignVCenter);
        }
    };
    return drawing;
}

// --- Timelines ---

Drawing drawTimeline(const Timeline &timeline, const MermaidRenderer::Style &style)
{
    const QFontMetricsF metrics(style.font);
    const qreal boxWidth = 150;
    const qreal gap = 16;
    const qreal lineHeight = metrics.height();
    // By value: the painting runs after this function returned.
    const auto boxHeight = [metrics, boxWidth](const QString &text) {
        return std::ceil(metrics.boundingRect(QRectF(0, 0, boxWidth - 16, 1000), Qt::TextWordWrap, text).height()) + 12;
    };
    qreal periodHeight = lineHeight + 12;
    qreal eventsHeight = 0;
    for (const TimelinePeriod &p : timeline.periods) {
        periodHeight = std::max(periodHeight, boxHeight(toQString(p.label)));
        qreal h = 0;
        for (const std::u16string &e : p.events)
            h += boxHeight(toQString(e)) + 8;
        eventsHeight = std::max(eventsHeight, h);
    }
    const bool sections = !timeline.sections.empty();
    const qreal sectionHeight = sections ? lineHeight + 14 : 0;
    const qreal width = qreal(timeline.periods.size()) * (boxWidth + gap) + gap;
    const qreal axisY = sectionHeight + periodHeight + 24;
    Drawing drawing;
    drawing.size = {width, axisY + 24 + eventsHeight + 8};
    const auto copy = std::make_shared<Timeline>(timeline);
    drawing.paint = [=](QPainter &painter) {
        const Timeline &t = *copy;
        const bool dark = style.background.lightnessF() < 0.5;
        painter.setFont(style.font);
        // Sections above their periods.
        if (sections) {
            for (int s = 0; s < int(t.sections.size()); ++s) {
                int first = -1, last = -1;
                for (size_t i = 0; i < t.periods.size(); ++i) {
                    if (t.periods[i].section == s) {
                        if (first < 0)
                            first = int(i);
                        last = int(i);
                    }
                }
                if (first < 0)
                    continue;
                const QRectF r(gap + first * (boxWidth + gap), 0, (last - first + 1) * (boxWidth + gap) - gap, lineHeight + 8);
                painter.setPen(Qt::NoPen);
                painter.setBrush(sliceColor(style.accent, size_t(s), dark));
                painter.drawRoundedRect(r, 4, 4);
                painter.setPen(dark ? Qt::black : Qt::white);
                drawText(painter, r, toQString(t.sections[size_t(s)]));
            }
        }
        painter.setPen(QPen(style.line, 2));
        painter.drawLine(QPointF(gap / 2, axisY), QPointF(width - gap / 2, axisY));
        for (size_t i = 0; i < t.periods.size(); ++i) {
            const TimelinePeriod &p = t.periods[i];
            const qreal left = gap + qreal(i) * (boxWidth + gap);
            const QColor color = sliceColor(style.accent, size_t(p.section >= 0 ? p.section : int(i)), dark);
            const QRectF period(left, sectionHeight, boxWidth, periodHeight);
            painter.setPen(QPen(color.darker(120), 1.2));
            painter.setBrush(color);
            painter.drawRoundedRect(period, 5, 5);
            painter.setPen(dark ? Qt::black : Qt::white);
            painter.drawText(period.adjusted(8, 6, -8, -6), Qt::AlignCenter | Qt::TextWordWrap, toQString(p.label));
            painter.setPen(QPen(style.line, 1.5));
            painter.drawLine(QPointF(period.center().x(), period.bottom()), QPointF(period.center().x(), axisY));
            painter.setBrush(style.line);
            painter.drawEllipse(QPointF(period.center().x(), axisY), 4, 4);
            qreal top = axisY + 24;
            for (const std::u16string &event : p.events) {
                const QString text = toQString(event);
                const QRectF box(left, top, boxWidth, boxHeight(text));
                QPen dashed(style.line, 1);
                dashed.setDashPattern({2, 3});
                painter.setPen(dashed);
                painter.drawLine(QPointF(box.center().x(), top - 8 < axisY ? axisY : top - 8), QPointF(box.center().x(), top));
                QColor tint = color;
                tint.setAlphaF(0.25f);
                painter.setPen(QPen(color, 1));
                painter.setBrush(tint);
                painter.drawRoundedRect(box, 4, 4);
                painter.setPen(style.text);
                painter.drawText(box.adjusted(8, 6, -8, -6), Qt::AlignCenter | Qt::TextWordWrap, text);
                top += box.height() + 8;
            }
        }
    };
    return drawing;
}

// --- User journeys ---

Drawing drawJourney(const Journey &journey, const MermaidRenderer::Style &style)
{
    const QFontMetricsF metrics(style.font);
    const qreal lineHeight = metrics.height();
    const qreal taskWidth = 130;
    const qreal gap = 12;
    // Who takes part, as a legend on the left.
    qreal legendWidth = 0;
    for (const std::u16string &actor : journey.actors)
        legendWidth = std::max(legendWidth, metrics.horizontalAdvance(toQString(actor)) + 28);
    const auto boxHeight = [metrics, taskWidth](const QString &text) {
        return std::ceil(metrics.boundingRect(QRectF(0, 0, taskWidth - 16, 1000), Qt::TextWordWrap, text).height()) + 12;
    };
    qreal taskHeight = lineHeight + 12;
    for (const JourneyTask &task : journey.tasks)
        taskHeight = std::max(taskHeight, boxHeight(toQString(task.name)));
    const bool sections = !journey.sections.empty();
    const qreal sectionHeight = sections ? lineHeight + 8 : 0;
    const qreal taskTop = sectionHeight + (sections ? 8 : 0);
    const qreal dotsTop = taskTop + taskHeight + 6;
    const qreal scoreTop = dotsTop + (journey.actors.empty() ? 0 : 14) + 10;
    const qreal step = 28; // between scores
    const qreal left = legendWidth + gap;
    const qreal width = left + qreal(journey.tasks.size()) * (taskWidth + gap);
    const qreal axisY = scoreTop + 5 * step;
    Drawing drawing;
    drawing.size = {width + 8, axisY + 12};
    const auto copy = std::make_shared<Journey>(journey);
    drawing.paint = [=](QPainter &painter) {
        const Journey &j = *copy;
        const bool dark = style.background.lightnessF() < 0.5;
        painter.setFont(style.font);
        const auto actorColor = [&](const std::u16string &actor) {
            const auto at = std::find(j.actors.begin(), j.actors.end(), actor);
            return sliceColor(style.accent, size_t(at - j.actors.begin()) + 3, dark);
        };
        for (size_t a = 0; a < j.actors.size(); ++a) {
            const qreal y = taskTop + qreal(a) * (lineHeight + 4);
            painter.setPen(Qt::NoPen);
            painter.setBrush(actorColor(j.actors[a]));
            painter.drawEllipse(QPointF(8, y + lineHeight / 2), 6, 6);
            painter.setPen(style.text);
            drawText(painter, QRectF(20, y, legendWidth, lineHeight), toQString(j.actors[a]), Qt::AlignLeft | Qt::AlignVCenter);
        }
        for (int sec = 0; sec < int(j.sections.size()); ++sec) {
            int first = -1, last = -1;
            for (size_t i = 0; i < j.tasks.size(); ++i) {
                if (j.tasks[i].section == sec) {
                    first = first < 0 ? int(i) : first;
                    last = int(i);
                }
            }
            if (first < 0)
                continue;
            const QRectF r(left + first * (taskWidth + gap), 0, (last - first + 1) * (taskWidth + gap) - gap, sectionHeight);
            painter.setPen(Qt::NoPen);
            painter.setBrush(sliceColor(style.accent, size_t(sec), dark));
            painter.drawRoundedRect(r, 4, 4);
            painter.setPen(dark ? Qt::black : Qt::white);
            drawText(painter, r, toQString(j.sections[size_t(sec)]));
        }
        // The axis: how the journey goes on.
        painter.setPen(QPen(style.line, 1.5));
        painter.drawLine(QPointF(left - gap / 2, axisY), QPointF(width, axisY));
        drawArrow(painter, QPointF(width + 6, axisY), QPointF(width - 10, axisY), Arrow::Normal, style, 1.5);
        for (size_t i = 0; i < j.tasks.size(); ++i) {
            const JourneyTask &task = j.tasks[i];
            const qreal x = left + qreal(i) * (taskWidth + gap);
            const QColor color = sliceColor(style.accent, size_t(task.section >= 0 ? task.section : 0), dark);
            const QRectF box(x, taskTop, taskWidth, taskHeight);
            QColor tint = color;
            tint.setAlphaF(0.25f);
            painter.setPen(QPen(color, 1.2));
            painter.setBrush(tint);
            painter.drawRoundedRect(box, 5, 5);
            painter.setPen(style.text);
            painter.drawText(box.adjusted(8, 6, -8, -6), Qt::AlignCenter | Qt::TextWordWrap, toQString(task.name));
            for (size_t a = 0; a < task.actors.size(); ++a) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(actorColor(task.actors[a]));
                painter.drawEllipse(QPointF(x + 8 + qreal(a) * 14, dotsTop + 5), 5, 5);
            }
            // The score as a face: higher is happier.
            const QPointF face(box.center().x(), scoreTop + (5 - task.score) * step + step / 2);
            QPen dashed(style.line, 1);
            dashed.setDashPattern({2, 3});
            painter.setPen(dashed);
            painter.drawLine(QPointF(face.x(), box.bottom()), QPointF(face.x(), axisY));
            const qreal r = 11;
            const QColor mood = task.score >= 4 ? QColor(0x4c, 0xb0, 0x5a) : task.score <= 2 ? QColor(0xe0, 0x5a, 0x5a)
                                                                                            : QColor(0xe0, 0xb0, 0x30);
            painter.setPen(QPen(mood.darker(140), 1.2));
            painter.setBrush(mood);
            painter.drawEllipse(face, r, r);
            painter.setBrush(mood.darker(220));
            painter.setPen(Qt::NoPen);
            painter.drawEllipse(face + QPointF(-4, -3), 1.6, 1.6);
            painter.drawEllipse(face + QPointF(4, -3), 1.6, 1.6);
            painter.setPen(QPen(mood.darker(220), 1.4));
            painter.setBrush(Qt::NoBrush);
            const QRectF mouth(face.x() - 5, face.y() - 1, 10, 7);
            if (task.score >= 4)
                painter.drawArc(mouth, 200 * 16, 140 * 16); // a smile
            else if (task.score <= 2)
                painter.drawArc(mouth.translated(0, 5), 20 * 16, 140 * 16); // a frown
            else
                painter.drawLine(QPointF(face.x() - 4, face.y() + 4), QPointF(face.x() + 4, face.y() + 4));
        }
    };
    return drawing;
}

// --- Quadrant charts ---

Drawing drawQuadrant(const Quadrant &chart, const MermaidRenderer::Style &style)
{
    const QFontMetricsF metrics(style.font);
    const qreal lineHeight = metrics.height();
    const qreal side = 420;
    const qreal leftMargin = lineHeight + 10; // the y axis' labels, turned
    const qreal bottomMargin = lineHeight + 10;
    Drawing drawing;
    drawing.size = {leftMargin + side + 4, side + bottomMargin + 4};
    const auto copy = std::make_shared<Quadrant>(chart);
    drawing.paint = [=](QPainter &painter) {
        const Quadrant &q = *copy;
        const bool dark = style.background.lightnessF() < 0.5;
        painter.setFont(style.font);
        const QRectF plot(leftMargin, 0, side, side);
        const qreal half = side / 2;
        // quadrant-1 top right, -2 top left, -3 bottom left, -4 bottom right
        const QRectF areas[4] = {QRectF(plot.left() + half, plot.top(), half, half), QRectF(plot.topLeft(), QSizeF(half, half)),
                                 QRectF(plot.left(), plot.top() + half, half, half),
                                 QRectF(plot.left() + half, plot.top() + half, half, half)};
        for (int i = 0; i < 4; ++i) {
            QColor fill = style.accent;
            fill.setAlphaF(float(dark ? 0.18 + 0.08 * i : 0.10 + 0.06 * i));
            painter.setPen(Qt::NoPen);
            painter.setBrush(fill);
            painter.drawRect(areas[i]);
            painter.setPen(style.text);
            painter.setFont(boldFont(style.font));
            painter.drawText(areas[i].adjusted(8, 8, -8, -8), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                             toQString(q.quadrants[i]));
            painter.setFont(style.font);
        }
        painter.setPen(QPen(style.background, 2));
        painter.drawLine(QPointF(plot.left() + half, plot.top()), QPointF(plot.left() + half, plot.bottom()));
        painter.drawLine(QPointF(plot.left(), plot.top() + half), QPointF(plot.right(), plot.top() + half));
        // Axis labels: low at the start of each half, high at the other.
        painter.setPen(style.text);
        const QRectF xAxis(plot.left(), plot.bottom() + 4, side, lineHeight);
        if (q.xHigh.empty()) {
            drawText(painter, xAxis, toQString(q.xLow));
        } else {
            drawText(painter, QRectF(xAxis.left(), xAxis.top(), half, lineHeight), toQString(q.xLow));
            drawText(painter, QRectF(xAxis.left() + half, xAxis.top(), half, lineHeight), toQString(q.xHigh));
        }
        painter.save();
        painter.translate(0, plot.bottom());
        painter.rotate(-90);
        if (q.yHigh.empty()) {
            drawText(painter, QRectF(0, 2, side, lineHeight), toQString(q.yLow));
        } else {
            drawText(painter, QRectF(0, 2, half, lineHeight), toQString(q.yLow));
            drawText(painter, QRectF(half, 2, half, lineHeight), toQString(q.yHigh));
        }
        painter.restore();
        // The points, labelled below.
        for (const QuadrantPoint &point : q.points) {
            const QPointF at(plot.left() + point.x * side, plot.bottom() - point.y * side);
            painter.setPen(QPen(style.background, 1.5));
            painter.setBrush(style.accent.darker(dark ? 80 : 120));
            painter.drawEllipse(at, 6, 6);
            painter.setPen(style.text);
            const QString label = toQString(point.label);
            const qreal w = metrics.horizontalAdvance(label) + 4;
            QRectF text(at.x() - w / 2, at.y() + 8, w, lineHeight);
            text.moveLeft(std::clamp(text.left(), plot.left(), plot.right() - w));
            if (text.bottom() > plot.bottom())
                text.moveBottom(at.y() - 8);
            drawText(painter, text, label);
        }
    };
    return drawing;
}

// --- XY charts ---

// About `count` round steps covering [low, high]: 1, 2 or 5 times a power of ten.
double niceStep(double low, double high, int count)
{
    const double raw = (high - low) / std::max(1, count);
    if (raw <= 0)
        return 1;
    const double power = std::pow(10.0, std::floor(std::log10(raw)));
    for (const double m : {1.0, 2.0, 5.0, 10.0}) {
        if (m * power >= raw)
            return m * power;
    }
    return 10 * power;
}

QString numberText(double value)
{
    return QString::number(value, 'g', 10);
}

Drawing drawXyChart(const XyChart &chart, const MermaidRenderer::Style &style)
{
    const QFontMetricsF metrics(style.font);
    const qreal lineHeight = metrics.height();
    size_t count = chart.categories.size();
    double low = 0, high = 0;
    bool first = true;
    for (const XySeries &series : chart.series) {
        count = std::max(count, series.values.size());
        for (const double v : series.values) {
            low = first ? v : std::min(low, v);
            high = first ? v : std::max(high, v);
            first = false;
        }
    }
    if (chart.yRange) {
        low = chart.yMin;
        high = chart.yMax;
    } else {
        low = std::min(0.0, low); // bars start at zero
        if (high <= low)
            high = low + 1;
    }
    if (high <= low)
        high = low + 1;
    const double step = niceStep(low, high, 5);
    if (!chart.yRange) {
        low = std::floor(low / step) * step;
        high = std::ceil(high / step) * step;
    }
    QStringList ticks;
    for (double v = std::ceil(low / step) * step; v <= high + step * 1e-9; v += step)
        ticks << numberText(std::abs(v) < step * 1e-9 ? 0 : v);
    qreal tickWidth = 0;
    for (const QString &t : ticks)
        tickWidth = std::max(tickWidth, metrics.horizontalAdvance(t));
    QStringList labels;
    for (size_t i = 0; i < count; ++i) {
        if (i < chart.categories.size())
            labels << toQString(chart.categories[i]);
        else if (chart.xMax != chart.xMin)
            labels << numberText(chart.xMin + (chart.xMax - chart.xMin) * double(i) / double(std::max<size_t>(1, count - 1)));
        else
            labels << QString::number(i + 1);
    }
    const bool legend = std::any_of(chart.series.begin(), chart.series.end(), [](const XySeries &s) { return !s.title.empty(); });
    const qreal yTitle = chart.yTitle.empty() ? 0 : lineHeight + 6;
    const qreal left = yTitle + tickWidth + 10;
    const qreal slot = std::clamp(480.0 / qreal(std::max<size_t>(1, count)), 28.0, 90.0);
    const qreal plotWidth = slot * qreal(std::max<size_t>(1, count));
    const qreal plotHeight = 280;
    const qreal top = legend ? lineHeight + 10 : 6;
    const qreal bottom = top + plotHeight;
    const qreal height = bottom + lineHeight + 8 + (chart.xTitle.empty() ? 0 : lineHeight + 4);
    Drawing drawing;
    drawing.size = {left + plotWidth + 10, height};
    const auto copy = std::make_shared<XyChart>(chart);
    drawing.paint = [=](QPainter &painter) {
        const XyChart &c = *copy;
        const bool dark = style.background.lightnessF() < 0.5;
        painter.setFont(style.font);
        const auto yAt = [&](double v) { return bottom - (std::clamp(v, low, high) - low) / (high - low) * plotHeight; };
        // Grid and the y axis' numbers.
        QColor grid = style.line;
        grid.setAlphaF(0.25f);
        int t = 0;
        for (double v = std::ceil(low / step) * step; v <= high + step * 1e-9; v += step, ++t) {
            const qreal y = yAt(v);
            painter.setPen(QPen(grid, 1));
            painter.drawLine(QPointF(left, y), QPointF(left + plotWidth, y));
            painter.setPen(style.text);
            drawText(painter, QRectF(yTitle, y - lineHeight / 2, tickWidth + 4, lineHeight), ticks.value(t),
                     Qt::AlignRight | Qt::AlignVCenter);
        }
        painter.setPen(QPen(style.line, 1.2));
        painter.drawLine(QPointF(left, top), QPointF(left, bottom));
        painter.drawLine(QPointF(left, bottom), QPointF(left + plotWidth, bottom));
        painter.setPen(style.text);
        for (int i = 0; i < labels.size(); ++i)
            drawText(painter, QRectF(left + i * slot, bottom + 4, slot, lineHeight), labels[i]);
        if (!c.xTitle.empty())
            drawText(painter, QRectF(left, bottom + lineHeight + 8, plotWidth, lineHeight), toQString(c.xTitle));
        if (!c.yTitle.empty()) {
            painter.save();
            painter.translate(0, bottom);
            painter.rotate(-90);
            drawText(painter, QRectF(0, 0, plotHeight, lineHeight), toQString(c.yTitle));
            painter.restore();
        }
        // Bars side by side in each slot, then lines over them.
        int bars = 0;
        for (const XySeries &series : c.series)
            bars += series.line ? 0 : 1;
        const qreal barWidth = bars ? slot * 0.7 / bars : 0;
        int bar = 0;
        const qreal zero = yAt(std::clamp(0.0, low, high));
        for (size_t k = 0; k < c.series.size(); ++k) {
            const XySeries &series = c.series[k];
            const QColor color = sliceColor(style.accent, k, dark);
            if (!series.line) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(color);
                for (size_t i = 0; i < series.values.size(); ++i) {
                    const qreal x = left + qreal(i) * slot + slot * 0.15 + bar * barWidth;
                    const qreal y = yAt(series.values[i]);
                    painter.drawRect(QRectF(QPointF(x, std::min(y, zero)), QPointF(x + barWidth - 1, std::max(y, zero))));
                }
                ++bar;
            }
        }
        for (size_t k = 0; k < c.series.size(); ++k) {
            const XySeries &series = c.series[k];
            if (!series.line)
                continue;
            const QColor color = sliceColor(style.accent, k, dark).darker(dark ? 90 : 115);
            QPolygonF points;
            for (size_t i = 0; i < series.values.size(); ++i)
                points << QPointF(left + (qreal(i) + 0.5) * slot, yAt(series.values[i]));
            painter.setPen(QPen(color, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(Qt::NoBrush);
            painter.drawPolyline(points);
            painter.setBrush(color);
            for (const QPointF &p : points)
                painter.drawEllipse(p, 3, 3);
        }
        // The legend: series with a title.
        if (legend) {
            qreal x = left;
            for (size_t k = 0; k < c.series.size(); ++k) {
                if (c.series[k].title.empty())
                    continue;
                painter.setPen(Qt::NoPen);
                painter.setBrush(sliceColor(style.accent, k, dark));
                painter.drawRect(QRectF(x, lineHeight / 2 - 5, 10, 10));
                painter.setPen(style.text);
                const QString name = toQString(c.series[k].title);
                drawText(painter, QRectF(x + 14, 0, metrics.horizontalAdvance(name) + 4, lineHeight), name,
                         Qt::AlignLeft | Qt::AlignVCenter);
                x += metrics.horizontalAdvance(name) + 30;
            }
        }
    };
    return drawing;
}

// --- Git graphs ---

Drawing drawGitGraph(const GitGraph &git, const MermaidRenderer::Style &style)
{
    const QFontMetricsF metrics(style.font);
    QFont small = style.font;
    small.setPointSizeF(style.font.pointSizeF() * 0.85);
    const QFontMetricsF smallMetrics(small);
    const qreal lineHeight = metrics.height();
    qreal labelWidth = 0;
    for (const std::u16string &branch : git.branches)
        labelWidth = std::max(labelWidth, metrics.horizontalAdvance(toQString(branch)) + 16);
    const qreal laneGap = 56;
    const qreal column = 60;
    const qreal top = lineHeight + 14; // room for tags above the first lane
    const qreal left = labelWidth + 24;
    const qreal width = left + qreal(git.commits.size()) * column;
    Drawing drawing;
    drawing.size = {width, top + qreal(git.branches.size() - 1) * laneGap + 12 + smallMetrics.height() + 6};
    const auto copy = std::make_shared<GitGraph>(git);
    drawing.paint = [=](QPainter &painter) {
        const GitGraph &g = *copy;
        const bool dark = style.background.lightnessF() < 0.5;
        const auto color = [&](int branch) { return sliceColor(style.accent, size_t(branch), dark); };
        const auto at = [&](int commit) {
            const GitCommit &c = g.commits[size_t(commit)];
            return QPointF(left + (qreal(commit) + 0.5) * column, top + qreal(c.branch) * laneGap);
        };
        // Lanes, from where each branch starts to its last commit.
        for (int b = 0; b < int(g.branches.size()); ++b) {
            int firstCommit = -1, lastCommit = -1;
            for (int i = 0; i < int(g.commits.size()); ++i) {
                if (g.commits[size_t(i)].branch == b) {
                    firstCommit = firstCommit < 0 ? i : firstCommit;
                    lastCommit = i;
                }
            }
            const qreal y = top + qreal(b) * laneGap;
            QColor lane = color(b);
            lane.setAlphaF(0.35f);
            painter.setPen(QPen(lane, 2, Qt::DashLine));
            if (firstCommit >= 0)
                painter.drawLine(QPointF(left, y), QPointF(at(lastCommit).x(), y));
            const QString name = toQString(g.branches[size_t(b)]);
            const QRectF pill(4, y - lineHeight / 2 - 3, labelWidth, lineHeight + 6);
            painter.setPen(Qt::NoPen);
            painter.setBrush(color(b));
            painter.drawRoundedRect(pill, 5, 5);
            painter.setPen(dark ? Qt::black : Qt::white);
            painter.setFont(style.font);
            drawText(painter, pill, name);
        }
        // Links: a commit to its parent, merges and cherry-picks to the other one too.
        const auto link = [&](int from, int to, const QColor &c, bool dashed) {
            const QPointF a = at(from), b = at(to);
            QPainterPath path(a);
            if (qFuzzyCompare(a.y(), b.y())) {
                path.lineTo(b);
            } else {
                // Down (or up) near the start for a branch, near the end for a merge.
                const qreal turn = a.y() < b.y() ? a.x() + column * 0.5 : b.x() - column * 0.5;
                path.lineTo(QPointF(std::max(a.x(), turn - column * 0.5), a.y()));
                path.cubicTo(QPointF(turn, a.y()), QPointF(turn, b.y()), QPointF(std::min(b.x(), turn + column * 0.5), b.y()));
                path.lineTo(b);
            }
            painter.setPen(QPen(c, 2.4, dashed ? Qt::DashLine : Qt::SolidLine, Qt::RoundCap));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(path);
        };
        for (int i = 0; i < int(g.commits.size()); ++i) {
            const GitCommit &c = g.commits[size_t(i)];
            if (c.parent >= 0)
                link(c.parent, i, color(c.branch), false); // a branch's first commit: in the new branch's color
            if (c.mergeParent >= 0)
                link(c.mergeParent, i, color(g.commits[size_t(c.mergeParent)].branch), c.kind == GitCommit::Kind::CherryPick);
        }
        // Commits, their ids below and tags above.
        painter.setFont(small);
        for (int i = 0; i < int(g.commits.size()); ++i) {
            const GitCommit &c = g.commits[size_t(i)];
            const QPointF p = at(i);
            const QColor fill = color(c.branch);
            painter.setPen(QPen(fill.darker(140), 1.5));
            painter.setBrush(fill);
            const qreal r = 9;
            switch (c.kind) {
            case GitCommit::Kind::Highlight:
                painter.drawRect(QRectF(p.x() - r, p.y() - r, 2 * r, 2 * r));
                break;
            case GitCommit::Kind::Merge:
                painter.drawEllipse(p, r, r);
                painter.setBrush(style.background);
                painter.drawEllipse(p, r * 0.45, r * 0.45);
                break;
            case GitCommit::Kind::Reverse:
                painter.drawEllipse(p, r, r);
                painter.setPen(QPen(style.background, 2));
                painter.drawLine(p + QPointF(-4, -4), p + QPointF(4, 4));
                painter.drawLine(p + QPointF(4, -4), p + QPointF(-4, 4));
                break;
            case GitCommit::Kind::CherryPick:
                painter.drawEllipse(p, r, r);
                painter.setPen(QPen(style.background, 1.5));
                painter.drawLine(p + QPointF(0, -5), p + QPointF(0, 2));
                painter.setBrush(style.background);
                painter.drawEllipse(p + QPointF(-2.5, 3.5), 2, 2);
                painter.drawEllipse(p + QPointF(2.5, 3.5), 2, 2);
                break;
            case GitCommit::Kind::Normal:
                painter.drawEllipse(p, r, r);
                break;
            }
            painter.setPen(style.text);
            if (!c.id.empty())
                drawText(painter, QRectF(p.x() - column / 2, p.y() + r + 2, column, smallMetrics.height()),
                         smallMetrics.elidedText(toQString(c.id), Qt::ElideRight, column - 2));
            if (!c.tag.empty()) {
                const QString tag = toQString(c.tag);
                const qreal w = smallMetrics.horizontalAdvance(tag) + 10;
                const QRectF box(p.x() - w / 2, p.y() - r - smallMetrics.height() - 8, w, smallMetrics.height() + 4);
                painter.setPen(QPen(style.noteBorder, 1));
                painter.setBrush(style.noteFill);
                painter.drawRoundedRect(box, 3, 3);
                painter.setPen(style.text);
                drawText(painter, box, tag);
            }
        }
    };
    return drawing;
}

// --- Sankey diagrams ---

Drawing drawSankey(const Sankey &sankey, const MermaidRenderer::Style &style)
{
    const int n = int(sankey.nodes.size());
    // Columns: the longest path from a source; nodes without outflow at the right edge (d3-sankey's "justify").
    std::vector<int> column(static_cast<size_t>(n), 0);
    for (int round = 0; round < n; ++round) {
        bool changed = false;
        for (const SankeyLink &link : sankey.links) {
            if (column[size_t(link.target)] < column[size_t(link.source)] + 1 && column[size_t(link.source)] + 1 < n) {
                column[size_t(link.target)] = column[size_t(link.source)] + 1;
                changed = true;
            }
        }
        if (!changed)
            break;
    }
    const int columns = 1 + *std::max_element(column.begin(), column.end());
    std::vector<double> in(static_cast<size_t>(n), 0), out(static_cast<size_t>(n), 0);
    for (const SankeyLink &link : sankey.links) {
        out[size_t(link.source)] += link.value;
        in[size_t(link.target)] += link.value;
    }
    for (int i = 0; i < n; ++i) {
        if (out[size_t(i)] == 0)
            column[size_t(i)] = columns - 1;
    }
    std::vector<double> value(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i)
        value[size_t(i)] = std::max(in[size_t(i)], out[size_t(i)]);
    // Vertical scale: the fullest column fills the height.
    const qreal height = 360, padding = 14, nodeWidth = 14;
    std::vector<std::vector<int>> byColumn(static_cast<size_t>(columns));
    for (int i = 0; i < n; ++i)
        byColumn[size_t(column[size_t(i)])].push_back(i);
    qreal scale = 1e9;
    for (const auto &nodes : byColumn) {
        double total = 0;
        for (const int i : nodes)
            total += value[size_t(i)];
        if (total > 0)
            scale = std::min(scale, (height - padding * qreal(std::max<size_t>(1, nodes.size()) - 1)) / total);
    }
    const QFontMetricsF metrics(style.font);
    qreal labelWidth = 0;
    for (int i = 0; i < n; ++i)
        labelWidth = std::max(labelWidth, metrics.horizontalAdvance(toQString(sankey.nodes[size_t(i)]) + QStringLiteral("  ") +
                                                                     QString::number(value[size_t(i)], 'g', 6)));
    const qreal width = std::max(480.0, 180.0 * columns);
    const qreal step = columns > 1 ? (width - nodeWidth) / qreal(columns - 1) : 0;
    std::vector<QRectF> rects(static_cast<size_t>(n));
    for (int c = 0; c < columns; ++c) {
        const auto &nodes = byColumn[size_t(c)];
        double total = 0;
        for (const int i : nodes)
            total += value[size_t(i)];
        qreal y = (height - (total * scale + padding * qreal(std::max<size_t>(1, nodes.size()) - 1))) / 2;
        for (const int i : nodes) {
            const qreal h = std::max(1.0, value[size_t(i)] * scale);
            rects[size_t(i)] = QRectF(labelWidth + 8 + c * step, y, nodeWidth, h);
            y += h + padding;
        }
    }
    Drawing drawing;
    drawing.size = {2 * labelWidth + 16 + width, height + 4};
    const auto copy = std::make_shared<Sankey>(sankey);
    drawing.paint = [=](QPainter &painter) {
        const Sankey &k = *copy;
        const bool dark = style.background.lightnessF() < 0.5;
        const auto color = [&](int node) { return sliceColor(style.accent, size_t(node), dark); };
        // Bands, stacked at both ends in the order of the other end's height.
        std::vector<qreal> outY(static_cast<size_t>(n)), inY(static_cast<size_t>(n));
        for (int i = 0; i < n; ++i)
            outY[size_t(i)] = inY[size_t(i)] = rects[size_t(i)].top();
        std::vector<int> order(k.links.size());
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            const SankeyLink &x = k.links[size_t(a)], &y = k.links[size_t(b)];
            return x.source != y.source ? x.source < y.source : rects[size_t(x.target)].top() < rects[size_t(y.target)].top();
        });
        std::vector<std::pair<qreal, qreal>> starts(k.links.size());
        for (const int l : order) {
            const SankeyLink &link = k.links[size_t(l)];
            starts[size_t(l)].first = outY[size_t(link.source)];
            outY[size_t(link.source)] += link.value * scale;
        }
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            const SankeyLink &x = k.links[size_t(a)], &y = k.links[size_t(b)];
            return x.target != y.target ? x.target < y.target : rects[size_t(x.source)].top() < rects[size_t(y.source)].top();
        });
        for (const int l : order) {
            const SankeyLink &link = k.links[size_t(l)];
            starts[size_t(l)].second = inY[size_t(link.target)];
            inY[size_t(link.target)] += link.value * scale;
        }
        painter.setPen(Qt::NoPen);
        for (size_t l = 0; l < k.links.size(); ++l) {
            const SankeyLink &link = k.links[l];
            const qreal h = link.value * scale;
            const qreal x0 = rects[size_t(link.source)].right(), x1 = rects[size_t(link.target)].left();
            const qreal y0 = starts[l].first, y1 = starts[l].second;
            const qreal mid = (x0 + x1) / 2;
            QPainterPath band(QPointF(x0, y0));
            band.cubicTo(QPointF(mid, y0), QPointF(mid, y1), QPointF(x1, y1));
            band.lineTo(QPointF(x1, y1 + h));
            band.cubicTo(QPointF(mid, y1 + h), QPointF(mid, y0 + h), QPointF(x0, y0 + h));
            band.closeSubpath();
            QColor fill = color(link.source);
            fill.setAlphaF(0.4f);
            painter.setBrush(fill);
            painter.drawPath(band);
        }
        painter.setFont(style.font);
        for (int i = 0; i < n; ++i) {
            const QRectF r = rects[size_t(i)];
            painter.setPen(Qt::NoPen);
            painter.setBrush(color(i));
            painter.drawRect(r);
            painter.setPen(style.text);
            const QString label = toQString(k.nodes[size_t(i)]) + QStringLiteral("  ") + QString::number(value[size_t(i)], 'g', 6);
            const bool last = column[size_t(i)] == columns - 1 && columns > 1;
            const QRectF text = last ? QRectF(r.right() + 6, r.center().y() - 20, labelWidth + 4, 40)
                                     : QRectF(r.left() - labelWidth - 10, r.center().y() - 20, labelWidth + 4, 40);
            drawText(painter, text, label, (last ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter);
        }
    };
    return drawing;
}

Drawing drawingFor(const QString &source, const MermaidRenderer::Style &style)
{
    const Diagram diagram = parse(source.toStdU16String());
    if (diagram.type == DiagramType::Unsupported || diagram.isEmpty())
        return {};
    Drawing body;
    switch (diagram.type) {
    case DiagramType::Flowchart:
    case DiagramType::State:
    case DiagramType::Class:
    case DiagramType::Er:
    case DiagramType::Mindmap:
        body = drawGraph(diagram.graph, style);
        break;
    case DiagramType::Gantt:
        body = drawGantt(diagram.gantt, style);
        break;
    case DiagramType::Timeline:
        body = drawTimeline(diagram.timeline, style);
        break;
    case DiagramType::Journey:
        body = drawJourney(diagram.journey, style);
        break;
    case DiagramType::Quadrant:
        body = drawQuadrant(diagram.quadrant, style);
        break;
    case DiagramType::XyChart:
        body = drawXyChart(diagram.xy, style);
        break;
    case DiagramType::GitGraph:
        body = drawGitGraph(diagram.git, style);
        break;
    case DiagramType::Sankey:
        body = drawSankey(diagram.sankey, style);
        break;
    case DiagramType::Sequence:
        body = drawSequence(diagram.sequence, style);
        break;
    case DiagramType::Pie:
        body = drawPie(diagram.pie, style);
        break;
    case DiagramType::Unsupported:
        return {};
    }
    if (!body.isValid() || diagram.title.empty())
        return body;
    // The title above.
    QFont titleFont = boldFont(style.font);
    titleFont.setPointSizeF(style.font.pointSizeF() * 1.15);
    const QString title = toQString(diagram.title);
    const QSizeF titleSize = textSize(title, titleFont);
    Drawing titled;
    const qreal titleHeight = titleSize.height() + 10;
    titled.size = {std::max(body.size.width(), titleSize.width() + 16), body.size.height() + titleHeight};
    const qreal shift = (titled.size.width() - body.size.width()) / 2;
    titled.paint = [=](QPainter &painter) {
        painter.save();
        painter.setPen(style.text);
        painter.setFont(titleFont);
        drawText(painter, QRectF(0, 4, titled.size.width(), titleSize.height()), title);
        painter.translate(shift, titleHeight);
        body.paint(painter);
        painter.restore();
    };
    return titled;
}

// `background` invalid: transparent (the editor paints on its own background).
QImage paintImage(const Drawing &drawing, qreal scale, qreal devicePixelRatio, const QColor &background = {})
{
    const QSize pixels = (drawing.size * scale * devicePixelRatio).toSize().expandedTo(QSize(1, 1));
    QImage image(pixels, background.isValid() ? QImage::Format_RGB32 : QImage::Format_ARGB32_Premultiplied);
    image.fill(background.isValid() ? background : QColor(Qt::transparent));
    image.setDevicePixelRatio(devicePixelRatio);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.scale(scale, scale);
    drawing.paint(painter);
    return image;
}

} // namespace

QString MermaidRenderer::Style::key() const
{
    return font.toString() + u'|' + text.name(QColor::HexArgb) + background.name(QColor::HexArgb)
        + line.name(QColor::HexArgb) + nodeFill.name(QColor::HexArgb) + nodeBorder.name(QColor::HexArgb)
        + groupFill.name(QColor::HexArgb) + accent.name(QColor::HexArgb);
}

MermaidRenderer::Style MermaidRenderer::styleFor(const EditorTheme &theme, const QFont &font, const QColor &background)
{
    Style style;
    style.font = font;
    style.text = theme.text;
    style.background = background;
    style.line = EditorTheme::mix(background, theme.text, 0.6);
    style.accent = theme.accent;
    style.nodeFill = EditorTheme::mix(background, theme.accent, 0.12);
    style.nodeBorder = EditorTheme::mix(background, theme.accent, 0.65);
    style.groupFill = EditorTheme::mix(background, theme.text, 0.04);
    style.groupBorder = EditorTheme::mix(background, theme.text, 0.3);
    const bool dark = background.lightnessF() < 0.5;
    style.noteFill = EditorTheme::mix(background, QColor(0xff, 0xe0, 0x6b), dark ? 0.25 : 0.45);
    style.noteBorder = EditorTheme::mix(background, QColor(0xc9, 0xa2, 0x27), 0.8);
    return style;
}

MermaidRenderer &MermaidRenderer::instance()
{
    static MermaidRenderer renderer;
    return renderer;
}

bool MermaidRenderer::canDraw(const QString &source)
{
    const Diagram diagram = parse(source.toStdU16String());
    return diagram.type != DiagramType::Unsupported && !diagram.isEmpty();
}

const QPixmap &MermaidRenderer::render(const QString &source, const Style &style, QSizeF available, qreal devicePixelRatio)
{
    const QString key = QString::number(available.width()) + u'x' + QString::number(available.height()) + u'|'
        + QString::number(devicePixelRatio) + u'|' + style.key() + u'|' + source;
    if (const auto found = m_cache.constFind(key); found != m_cache.constEnd())
        return *found;
    if (m_cache.size() > 200)
        m_cache.clear();
    QPixmap pixmap;
    const Drawing drawing = drawingFor(source, style);
    if (drawing.isValid()) {
        qreal scale = 1;
        if (available.width() > 0)
            scale = std::min(scale, available.width() / drawing.size.width());
        if (available.height() > 0)
            scale = std::min(scale, available.height() / drawing.size.height());
        pixmap = QPixmap::fromImage(paintImage(drawing, scale, devicePixelRatio));
    }
    return *m_cache.insert(key, pixmap);
}

QImage MermaidRenderer::image(const QString &source, const Style &style, qreal scale)
{
    const Drawing drawing = drawingFor(source, style);
    // Opaque: PDF viewers draw the soft edges of transparent images darker (gray outlines).
    return drawing.isValid() ? paintImage(drawing, scale, 1, style.background) : QImage();
}
