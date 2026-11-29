#include "markdown/Mermaid.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <string>
#include <unordered_map>

namespace mermaid {

namespace {

using View = std::u16string_view;
using String = std::u16string;

bool isSpace(char16_t c)
{
    return c == u' ' || c == u'\t' || c == u'\r';
}

View trim(View text)
{
    while (!text.empty() && isSpace(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && isSpace(text.back()))
        text.remove_suffix(1);
    return text;
}

bool isIdChar(char16_t c)
{
    return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'_' || c > 0x7f;
}

char16_t lowerChar(char16_t c)
{
    return (c >= u'A' && c <= u'Z') ? char16_t(c - u'A' + u'a') : c;
}

String lower(View text)
{
    String result(text);
    for (char16_t &c : result)
        c = lowerChar(c);
    return result;
}

bool startsWith(View text, View prefix)
{
    return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
}

bool startsWithNoCase(View text, View prefix)
{
    if (text.size() < prefix.size())
        return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (lowerChar(text[i]) != lowerChar(prefix[i]))
            return false;
    }
    return true;
}

// `keyword` as the first word of `line` (followed by a space or the end); the rest, trimmed, in `rest`.
bool keyword(View line, View word, View *rest = nullptr, bool ignoreCase = false)
{
    if (!(ignoreCase ? startsWithNoCase(line, word) : startsWith(line, word)))
        return false;
    if (line.size() > word.size() && !isSpace(line[word.size()]))
        return false;
    if (rest)
        *rest = trim(line.substr(word.size()));
    return true;
}

void replaceAll(String &text, View from, View to)
{
    for (size_t at = text.find(from); at != String::npos; at = text.find(from, at + to.size()))
        text.replace(at, from.size(), to);
}

// A label as shown: quotes and Markdown-string backticks removed, <br> as line breaks, Mermaid's
// entity codes (#quot;) and a few HTML ones decoded.
String cleanLabel(View text)
{
    text = trim(text);
    if (text.size() >= 2 && text.front() == u'"' && text.back() == u'"')
        text = text.substr(1, text.size() - 2);
    if (text.size() >= 2 && text.front() == u'`' && text.back() == u'`')
        text = text.substr(1, text.size() - 2);
    String result(text);
    for (View br : {View(u"<br/>"), View(u"<br />"), View(u"<br>"), View(u"<BR>"), View(u"<BR/>"), View(u"\\n")})
        replaceAll(result, br, u"\n");
    replaceAll(result, u"#quot;", u"\"");
    replaceAll(result, u"#amp;", u"&");
    replaceAll(result, u"#lt;", u"<");
    replaceAll(result, u"#gt;", u">");
    replaceAll(result, u"&quot;", u"\"");
    replaceAll(result, u"&lt;", u"<");
    replaceAll(result, u"&gt;", u">");
    replaceAll(result, u"&amp;", u"&");
    // Markdown strings: **bold** and *italic* markers aren't drawn.
    if (text.size() != trim(text).size() || result.find(u"**") != String::npos)
        replaceAll(result, u"**", u"");
    return result;
}

std::vector<View> splitLines(View source)
{
    std::vector<View> lines;
    size_t start = 0;
    while (start <= source.size()) {
        size_t end = source.find(u'\n', start);
        if (end == View::npos)
            end = source.size();
        lines.push_back(source.substr(start, end - start));
        start = end + 1;
    }
    return lines;
}

// Splits on `separator` outside quotes and brackets.
std::vector<View> splitOutside(View text, char16_t separator)
{
    std::vector<View> parts;
    int depth = 0;
    bool quoted = false;
    size_t start = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        const char16_t c = text[i];
        if (c == u'"')
            quoted = !quoted;
        else if (quoted)
            continue;
        else if (c == u'[' || c == u'(' || c == u'{')
            ++depth;
        else if ((c == u']' || c == u')' || c == u'}') && depth > 0)
            --depth;
        else if (c == separator && depth == 0) {
            parts.push_back(text.substr(start, i - start));
            start = i + 1;
        }
    }
    parts.push_back(text.substr(start));
    return parts;
}

std::vector<String> splitList(View text, char16_t separator = u',')
{
    std::vector<String> items;
    for (View item : splitOutside(text, separator)) {
        item = trim(item);
        if (!item.empty())
            items.emplace_back(item);
    }
    return items;
}

Direction directionFrom(View word)
{
    const String w = lower(trim(word));
    if (w == u"lr")
        return Direction::LeftRight;
    if (w == u"rl")
        return Direction::RightLeft;
    if (w == u"bt")
        return Direction::BottomUp;
    return Direction::TopDown;
}

bool isDirection(View word)
{
    const String w = lower(trim(word));
    return w == u"lr" || w == u"rl" || w == u"bt" || w == u"tb" || w == u"td";
}

struct NodeStyle {
    String fill, stroke, color;
};

NodeStyle parseStyle(View properties)
{
    NodeStyle style;
    for (const String &item : splitList(properties)) {
        const size_t colon = item.find(u':');
        if (colon == String::npos)
            continue;
        const String key = lower(trim(View(item).substr(0, colon)));
        String value(trim(View(item).substr(colon + 1)));
        if (!value.empty() && value.back() == u';')
            value.pop_back();
        if (key == u"fill")
            style.fill = value;
        else if (key == u"stroke")
            style.stroke = value;
        else if (key == u"color")
            style.color = value;
    }
    return style;
}

void applyStyle(Node &node, const NodeStyle &style)
{
    if (!style.fill.empty())
        node.fill = style.fill;
    if (!style.stroke.empty())
        node.stroke = style.stroke;
    if (!style.color.empty())
        node.color = style.color;
}

// Nodes, groups and styles shared by the graph-like diagrams (flowcharts, states, classes).
class GraphBuilder {
public:
    explicit GraphBuilder(Graph &graph)
        : m_graph(graph)
    {
    }

    int node(View id)
    {
        const String key(id);
        const auto found = m_ids.find(key);
        if (found != m_ids.end()) {
            Node &n = m_graph.nodes[size_t(found->second)];
            // Mentioned inside a subgraph: it belongs there (unless it's already in a nested one).
            if (currentGroup() >= 0 && !isInside(n.group, currentGroup()))
                n.group = currentGroup();
            return found->second;
        }
        Node n;
        n.id = key;
        n.label = key;
        n.group = currentGroup();
        m_graph.nodes.push_back(std::move(n));
        const int index = int(m_graph.nodes.size()) - 1;
        m_ids.emplace(key, index);
        return index;
    }

    bool hasNode(View id) const { return m_ids.count(String(id)) > 0; }

    void openGroup(String id, String label)
    {
        Group group;
        group.id = std::move(id);
        group.label = std::move(label);
        group.parent = currentGroup();
        m_graph.groups.push_back(std::move(group));
        m_groups.push_back(int(m_graph.groups.size()) - 1);
    }

    void closeGroup()
    {
        if (!m_groups.empty())
            m_groups.pop_back();
    }

    int currentGroup() const { return m_groups.empty() ? -1 : m_groups.back(); }

    void addEdge(Edge edge) { m_graph.edges.push_back(std::move(edge)); }

    void defineClass(View names, View properties)
    {
        const NodeStyle style = parseStyle(properties);
        for (const String &name : splitList(names))
            m_classes[name] = style;
    }

    void useClass(int node, View name) { m_uses.emplace_back(node, String(trim(name))); }

    void style(View id, View properties) { m_styles.emplace_back(node(id), parseStyle(properties)); }

    // Styles last: classDef may come after its use. Then links to a subgraph go to its first node.
    void finish()
    {
        if (const auto def = m_classes.find(u"default"); def != m_classes.end()) {
            for (Node &n : m_graph.nodes)
                applyStyle(n, def->second);
        }
        for (const auto &[index, name] : m_uses) {
            if (const auto found = m_classes.find(name); found != m_classes.end())
                applyStyle(m_graph.nodes[size_t(index)], found->second);
        }
        for (const auto &[index, style] : m_styles)
            applyStyle(m_graph.nodes[size_t(index)], style);
        redirectGroupLinks();
    }

private:
    bool isInside(int group, int ancestor) const
    {
        for (int g = group; g >= 0; g = m_graph.groups[size_t(g)].parent) {
            if (g == ancestor)
                return true;
        }
        return false;
    }

    // A node named like a subgraph stands for the subgraph. Links into it go to its start (a composite
    // state's [*]) or else its first node, links out of it leave from its end or else its first node.
    void redirectGroupLinks()
    {
        const size_t count = m_graph.nodes.size();
        std::vector<int> group(count, -1); // the subgraph a node stands for
        for (size_t i = 0; i < count; ++i) {
            for (size_t g = 0; g < m_graph.groups.size(); ++g) {
                if (m_graph.groups[g].id == m_graph.nodes[i].id)
                    group[i] = int(g);
            }
        }
        const auto member = [&](int g, Shape preferred) {
            int first = -1;
            for (size_t j = 0; j < count; ++j) {
                if (group[j] >= 0 || !isInside(m_graph.nodes[j].group, g))
                    continue;
                if (m_graph.nodes[j].group == g && m_graph.nodes[j].shape == preferred)
                    return int(j);
                if (first < 0)
                    first = int(j);
            }
            return first;
        };
        std::vector<bool> drop(count, false);
        for (size_t i = 0; i < count; ++i)
            drop[i] = group[i] >= 0 && member(group[i], Shape::Rect) >= 0;
        if (std::none_of(drop.begin(), drop.end(), [](bool d) { return d; }))
            return;
        for (Edge &e : m_graph.edges) {
            if (drop[size_t(e.to)])
                e.to = member(group[size_t(e.to)], Shape::Start);
            if (drop[size_t(e.from)])
                e.from = member(group[size_t(e.from)], Shape::End);
        }
        std::vector<int> renumbered(count, -1);
        std::vector<Node> kept;
        for (size_t i = 0; i < count; ++i) {
            if (!drop[i]) {
                renumbered[i] = int(kept.size());
                kept.push_back(std::move(m_graph.nodes[i]));
            }
        }
        for (Edge &e : m_graph.edges) {
            e.from = renumbered[size_t(e.from)];
            e.to = renumbered[size_t(e.to)];
        }
        m_graph.nodes = std::move(kept);
    }

    Graph &m_graph;
    std::unordered_map<String, int> m_ids;
    std::vector<int> m_groups; // open subgraphs, innermost last
    std::unordered_map<String, NodeStyle> m_classes;
    std::vector<std::pair<int, String>> m_uses;
    std::vector<std::pair<int, NodeStyle>> m_styles;
};

// --- Flowcharts ---

class FlowchartParser {
public:
    explicit FlowchartParser(Graph &graph)
        : m_graph(graph)
        , m_builder(graph)
    {
    }

    void statement(View line)
    {
        View rest;
        if (keyword(line, u"subgraph", &rest)) {
            openSubgraph(rest);
        } else if (line == u"end") {
            m_builder.closeGroup();
        } else if (keyword(line, u"direction") || keyword(line, u"click") || keyword(line, u"linkStyle")
                   || startsWith(line, u"accTitle") || startsWith(line, u"accDescr")) {
            // nothing to draw
        } else if (keyword(line, u"classDef", &rest)) {
            const size_t space = rest.find(u' ');
            if (space != View::npos)
                m_builder.defineClass(rest.substr(0, space), rest.substr(space + 1));
        } else if (keyword(line, u"class", &rest)) {
            const size_t space = rest.rfind(u' ');
            if (space != View::npos) {
                for (const String &id : splitList(rest.substr(0, space)))
                    m_builder.useClass(m_builder.node(id), rest.substr(space + 1));
            }
        } else if (keyword(line, u"style", &rest)) {
            const size_t space = rest.find(u' ');
            if (space != View::npos)
                m_builder.style(rest.substr(0, space), rest.substr(space + 1));
        } else {
            chain(line);
        }
    }

    void finish() { m_builder.finish(); }

private:
    void openSubgraph(View rest)
    {
        String id;
        String label;
        if (!rest.empty() && rest.front() == u'"') {
            label = cleanLabel(rest);
            id = label;
        } else {
            size_t end = 0;
            while (end < rest.size() && (isIdChar(rest[end]) || rest[end] == u'-' || rest[end] == u'.'))
                ++end;
            id = String(rest.substr(0, end));
            View after = trim(rest.substr(end));
            if (!after.empty() && after.front() == u'[') {
                const size_t close = after.rfind(u']');
                label = cleanLabel(after.substr(1, close == View::npos ? View::npos : close - 1));
            } else if (!after.empty()) { // a title with spaces
                label = cleanLabel(rest);
                id = label;
            } else {
                label = id;
            }
        }
        m_builder.openGroup(std::move(id), std::move(label));
    }

    void skipSpaces(View s, size_t &p) const
    {
        while (p < s.size() && isSpace(s[p]))
            ++p;
    }

    // An id with its shape and text: A, A[text], A((text)), A{text}, "A:::class", A@{ label: "text" }.
    int nodeAt(View s, size_t &p)
    {
        skipSpaces(s, p);
        const size_t start = p;
        while (p < s.size()) {
            if (isIdChar(s[p])) {
                ++p;
            } else if ((s[p] == u'-' || s[p] == u'.') && p > start && p + 1 < s.size() && isIdChar(s[p + 1])
                       && !(s[p] == u'-' && p + 1 < s.size() && (s[p + 1] == u'o' || s[p + 1] == u'x')
                            && p + 2 < s.size() && !isIdChar(s[p + 2]))) {
                ++p;
            } else {
                break;
            }
        }
        if (p == start)
            return -1;
        const int index = m_builder.node(s.substr(start, p - start));
        Node &node = m_graph.nodes[size_t(index)];
        shapeAt(s, p, node);
        if (s.substr(p, 3) == u":::") {
            p += 3;
            const size_t name = p;
            while (p < s.size() && (isIdChar(s[p]) || s[p] == u'-'))
                ++p;
            m_builder.useClass(index, s.substr(name, p - name));
        }
        return index;
    }

    void shapeAt(View s, size_t &p, Node &node)
    {
        struct Opener {
            View open;
            Shape shape;
            View close;
            View altClose; // the other side of trapezoids and parallelograms
            Shape altShape;
        };
        static const Opener openers[] = {
            {u"(((", Shape::DoubleCircle, u")))", {}, Shape::DoubleCircle},
            {u"((", Shape::Circle, u"))", {}, Shape::Circle},
            {u"([", Shape::Stadium, u"])", {}, Shape::Stadium},
            {u"[[", Shape::Subroutine, u"]]", {}, Shape::Subroutine},
            {u"[(", Shape::Cylinder, u")]", {}, Shape::Cylinder},
            {u"[/", Shape::Parallelogram, u"/]", u"\\]", Shape::Trapezoid},
            {u"[\\", Shape::ParallelogramAlt, u"\\]", u"/]", Shape::TrapezoidAlt},
            {u"{{", Shape::Hexagon, u"}}", {}, Shape::Hexagon},
            {u"(", Shape::Round, u")", {}, Shape::Round},
            {u"[", Shape::Rect, u"]", {}, Shape::Rect},
            {u"{", Shape::Diamond, u"}", {}, Shape::Diamond},
            {u">", Shape::Asymmetric, u"]", {}, Shape::Asymmetric},
        };
        if (s.substr(p, 2) == u"@{") { // the newer syntax: A@{ shape: rect, label: "Text" }
            const size_t close = s.find(u'}', p);
            const View body = s.substr(p + 2, close == View::npos ? View::npos : close - p - 2);
            p = close == View::npos ? s.size() : close + 1;
            for (const String &item : splitList(body)) {
                const size_t colon = item.find(u':');
                if (colon == String::npos)
                    continue;
                const String key = lower(trim(View(item).substr(0, colon)));
                const View value = trim(View(item).substr(colon + 1));
                if (key == u"label")
                    node.label = cleanLabel(value);
                else if (key == u"shape")
                    node.shape = shapeNamed(lower(value));
            }
            return;
        }
        for (const Opener &o : openers) {
            if (s.substr(p, o.open.size()) != o.open)
                continue;
            size_t textStart = p + o.open.size();
            size_t search = textStart;
            // Quoted text may hold anything, the closing brackets too.
            size_t q = textStart;
            skipSpaces(s, q);
            if (q < s.size() && s[q] == u'"') {
                const size_t endQuote = s.find(u'"', q + 1);
                if (endQuote != View::npos)
                    search = endQuote + 1;
            }
            size_t close = s.find(o.close, search);
            Shape shape = o.shape;
            if (!o.altClose.empty()) {
                const size_t alt = s.find(o.altClose, search);
                if (alt != View::npos && (close == View::npos || alt < close)) {
                    close = alt;
                    shape = o.altShape;
                }
            }
            if (close == View::npos)
                return; // not a shape after all
            node.shape = shape;
            node.label = cleanLabel(s.substr(textStart, close - textStart));
            p = close + o.close.size();
            return;
        }
    }

    static Shape shapeNamed(const String &name)
    {
        static const std::pair<View, Shape> names[] = {
            {u"rect", Shape::Rect}, {u"rounded", Shape::Round}, {u"stadium", Shape::Stadium},
            {u"subproc", Shape::Subroutine}, {u"cyl", Shape::Cylinder}, {u"circle", Shape::Circle},
            {u"dbl-circ", Shape::DoubleCircle}, {u"diam", Shape::Diamond}, {u"diamond", Shape::Diamond},
            {u"hex", Shape::Hexagon}, {u"lean-r", Shape::Parallelogram}, {u"lean-l", Shape::ParallelogramAlt},
            {u"trap-b", Shape::Trapezoid}, {u"trap-t", Shape::TrapezoidAlt}, {u"flag", Shape::Asymmetric},
        };
        for (const auto &[n, shape] : names) {
            if (n == name)
                return shape;
        }
        return Shape::Rect;
    }

    std::vector<int> nodeGroupAt(View s, size_t &p)
    {
        std::vector<int> nodes;
        const int first = nodeAt(s, p);
        if (first < 0)
            return nodes;
        nodes.push_back(first);
        for (;;) {
            size_t q = p;
            skipSpaces(s, q);
            if (q >= s.size() || s[q] != u'&')
                break;
            ++q;
            const int next = nodeAt(s, q);
            if (next < 0)
                break;
            nodes.push_back(next);
            p = q;
        }
        return nodes;
    }

    static bool isLinkChar(char16_t c) { return c == u'-' || c == u'=' || c == u'.'; }

    static Arrow endMarker(char16_t c)
    {
        return c == u'>' ? Arrow::Normal : c == u'o' ? Arrow::Circle : c == u'x' ? Arrow::Cross : Arrow::None;
    }

    // -->, --- , -.->, ==>, ~~~, <-->, o--o, x--x, -- text -->, -->|text|
    bool linkAt(View s, size_t &p, Edge &edge)
    {
        skipSpaces(s, p);
        size_t q = p;
        if (q >= s.size())
            return false;
        if (s.substr(q, 3) == u"~~~") {
            while (q < s.size() && s[q] == u'~')
                ++q;
            edge.line = LineStyle::Invisible;
            edge.endArrow = Arrow::None;
            p = q;
            return true;
        }
        Arrow start = Arrow::None;
        if ((s[q] == u'<' || s[q] == u'o' || s[q] == u'x') && q + 2 < s.size() && (s[q + 1] == u'-' || s[q + 1] == u'=')
            && isLinkChar(s[q + 2])) {
            start = s[q] == u'<' ? Arrow::Normal : endMarker(s[q]);
            ++q;
        }
        const size_t runStart = q;
        while (q < s.size() && isLinkChar(s[q]))
            ++q;
        View run = s.substr(runStart, q - runStart);
        if (run.size() < 2 || run.front() == u'.')
            return false;

        const auto markerAt = [&](size_t at) {
            if (at >= s.size())
                return Arrow::None;
            if (s[at] == u'>')
                return Arrow::Normal;
            if ((s[at] == u'o' || s[at] == u'x') && (at + 1 >= s.size() || !isIdChar(s[at + 1])))
                return endMarker(s[at]);
            return Arrow::None;
        };

        Arrow end = markerAt(q);
        View closing = run;
        if (end != Arrow::None) {
            ++q;
        } else if ((run == u"--" || run == u"-." || run == u"==") && q < s.size() && isSpace(s[q])) {
            // -- text -->: the text runs to the closing part of the link.
            size_t j = q;
            bool found = false;
            while (j < s.size()) {
                if (!isLinkChar(s[j])) {
                    ++j;
                    continue;
                }
                size_t k = j;
                while (k < s.size() && isLinkChar(s[k]))
                    ++k;
                const View second = s.substr(j, k - j);
                const Arrow marker = markerAt(k);
                if (second.size() >= 2 && (marker != Arrow::None || second.size() >= 3)) {
                    edge.label = cleanLabel(s.substr(q, j - q));
                    closing = second;
                    end = marker;
                    q = marker != Arrow::None ? k + 1 : k;
                    found = true;
                    break;
                }
                j = k;
            }
            if (!found)
                return false;
        }

        const String both = String(run) + String(closing);
        if (both.find(u'=') != String::npos)
            edge.line = LineStyle::Thick;
        else if (both.find(u'.') != String::npos)
            edge.line = LineStyle::Dotted;
        else
            edge.line = LineStyle::Solid;
        int length = 1;
        if (edge.line == LineStyle::Dotted) {
            length = int(std::count(closing.begin(), closing.end(), u'.'));
        } else {
            const int dashes = int(closing.size());
            length = dashes - (end != Arrow::None ? 1 : 2);
        }
        edge.length = std::max(1, length);
        edge.startArrow = start;
        edge.endArrow = end;

        size_t r = q;
        skipSpaces(s, r);
        if (r < s.size() && s[r] == u'|') {
            const size_t close = s.find(u'|', r + 1);
            if (close != View::npos) {
                edge.label = cleanLabel(s.substr(r + 1, close - r - 1));
                q = close + 1;
            }
        }
        p = q;
        return true;
    }

    void chain(View s)
    {
        size_t p = 0;
        std::vector<int> left = nodeGroupAt(s, p);
        while (!left.empty()) {
            Edge edge;
            if (!linkAt(s, p, edge))
                return;
            const std::vector<int> right = nodeGroupAt(s, p);
            if (right.empty())
                return;
            for (int a : left) {
                for (int b : right) {
                    Edge e = edge;
                    e.from = a;
                    e.to = b;
                    m_builder.addEdge(std::move(e));
                }
            }
            left = right;
        }
    }

    Graph &m_graph;
    GraphBuilder m_builder;
};

void parseFlowchart(const std::vector<View> &lines, size_t first, Diagram &diagram)
{
    View header;
    keyword(lines[first], diagram.typeName, &header);
    if (!header.empty()) {
        const View word = header.substr(0, header.find(u' '));
        if (isDirection(word))
            diagram.graph.direction = directionFrom(word);
        // `graph TD; A-->B` on one line
        const size_t semicolon = header.find(u';');
        if (semicolon != View::npos)
            header = header.substr(semicolon + 1);
        else
            header = {};
    }
    FlowchartParser parser(diagram.graph);
    std::vector<View> statements;
    for (View part : splitOutside(header, u';'))
        statements.push_back(part);
    for (size_t i = first + 1; i < lines.size(); ++i) {
        for (View part : splitOutside(lines[i], u';'))
            statements.push_back(part);
    }
    for (View statement : statements) {
        statement = trim(statement);
        if (!statement.empty() && !startsWith(statement, u"%%"))
            parser.statement(statement);
    }
    parser.finish();
}

// --- State diagrams ---

void parseState(const std::vector<View> &lines, size_t first, Diagram &diagram)
{
    Graph &graph = diagram.graph;
    GraphBuilder builder(graph);
    std::unordered_map<String, int> starts, ends; // [*] per composite state
    std::vector<String> descriptionsSeen;
    bool inNote = false;

    const auto stateNode = [&](View id, bool source) {
        id = trim(id);
        if (id == u"[*]") {
            // One start and one end circle per composite state.
            auto &map = source ? starts : ends;
            const std::string level = std::to_string(builder.currentGroup());
            const String scope = String(source ? u"start:" : u"end:") + String(level.begin(), level.end());
            if (const auto found = map.find(scope); found != map.end())
                return found->second;
            const int index = builder.node(String(u"\x01") + scope);
            graph.nodes[size_t(index)].shape = source ? Shape::Start : Shape::End;
            graph.nodes[size_t(index)].label.clear();
            map.emplace(scope, index);
            return index;
        }
        size_t end = id.find(u":::");
        const int index = builder.node(id.substr(0, end));
        if (end != View::npos)
            builder.useClass(index, id.substr(end + 3));
        if (graph.nodes[size_t(index)].shape == Shape::Rect)
            graph.nodes[size_t(index)].shape = Shape::Round;
        return index;
    };

    for (size_t i = first + 1; i < lines.size(); ++i) {
        const View line = trim(lines[i]);
        View rest;
        if (inNote) {
            if (startsWithNoCase(line, u"end note"))
                inNote = false;
            continue;
        }
        if (line.empty() || startsWith(line, u"%%") || line == u"--")
            continue;
        if (keyword(line, u"note", &rest, true)) {
            inNote = rest.find(u':') == View::npos;
            continue;
        }
        if (keyword(line, u"direction", &rest)) {
            if (builder.currentGroup() < 0)
                graph.direction = directionFrom(rest);
            continue;
        }
        if (line == u"}") {
            builder.closeGroup();
            continue;
        }
        if (keyword(line, u"classDef", &rest)) {
            const size_t space = rest.find(u' ');
            if (space != View::npos)
                builder.defineClass(rest.substr(0, space), rest.substr(space + 1));
            continue;
        }
        if (keyword(line, u"class", &rest)) {
            const size_t space = rest.rfind(u' ');
            if (space != View::npos) {
                for (const String &id : splitList(rest.substr(0, space)))
                    builder.useClass(stateNode(id, false), rest.substr(space + 1));
            }
            continue;
        }
        if (keyword(line, u"style", &rest)) {
            const size_t space = rest.find(u' ');
            if (space != View::npos)
                builder.style(rest.substr(0, space), rest.substr(space + 1));
            continue;
        }
        if (keyword(line, u"hide", &rest) || keyword(line, u"scale", &rest) || startsWith(line, u"accTitle")
            || startsWith(line, u"accDescr"))
            continue;
        if (keyword(line, u"state", &rest)) {
            bool composite = false;
            if (!rest.empty() && rest.back() == u'{') {
                composite = true;
                rest = trim(rest.substr(0, rest.size() - 1));
            }
            String id;
            String label;
            if (!rest.empty() && rest.front() == u'"') { // state "Description" as Id
                const size_t close = rest.find(u'"', 1);
                label = cleanLabel(rest.substr(0, close == View::npos ? View::npos : close + 1));
                View after = close == View::npos ? View() : trim(rest.substr(close + 1));
                if (keyword(after, u"as", &after))
                    id = String(after);
                else
                    id = label;
            } else {
                View idView = rest;
                View as;
                const size_t space = rest.find(u' ');
                if (space != View::npos) {
                    idView = rest.substr(0, space);
                    as = trim(rest.substr(space + 1));
                }
                id = String(idView);
                if (startsWith(as, u"<<")) {
                    const int index = stateNode(id, false);
                    const String kind = lower(as);
                    graph.nodes[size_t(index)].shape =
                        kind.find(u"choice") != String::npos ? Shape::Choice : Shape::Fork;
                    graph.nodes[size_t(index)].label.clear();
                    continue;
                }
                if (keyword(as, u"as", &as)) { // state Id as "Description"? keep the id
                    label = cleanLabel(as);
                }
            }
            if (composite) {
                builder.openGroup(id, label.empty() ? id : label);
            } else {
                const int index = stateNode(id, false);
                if (!label.empty())
                    graph.nodes[size_t(index)].label = label;
            }
            continue;
        }
        // Transitions: A --> B : label
        const size_t arrow = line.find(u"-->");
        if (arrow != View::npos) {
            View target = line.substr(arrow + 3);
            String label;
            const size_t colon = target.find(u':');
            if (colon != View::npos) {
                label = cleanLabel(target.substr(colon + 1));
                target = target.substr(0, colon);
            }
            Edge edge;
            edge.from = stateNode(line.substr(0, arrow), true);
            edge.to = stateNode(target, false);
            edge.label = std::move(label);
            builder.addEdge(std::move(edge));
            continue;
        }
        // Descriptions: Id : text
        const size_t colon = line.find(u':');
        if (colon != View::npos && colon > 0) {
            const int index = stateNode(line.substr(0, colon), false);
            Node &node = graph.nodes[size_t(index)];
            const String text = cleanLabel(line.substr(colon + 1));
            const String key = node.id;
            if (std::find(descriptionsSeen.begin(), descriptionsSeen.end(), key) == descriptionsSeen.end()) {
                descriptionsSeen.push_back(key);
                node.label = text;
            } else {
                node.label += u'\n' + text;
            }
            continue;
        }
        stateNode(line, false); // a state on its own
    }
    builder.finish();
}

// --- Class diagrams ---

String classLabel(View name)
{
    String result(trim(name));
    // Generics: List~int~ -> List<int>
    const size_t open = result.find(u'~');
    if (open != String::npos) {
        const size_t close = result.rfind(u'~');
        if (close > open) {
            result[open] = u'<';
            result[close] = u'>';
        }
    }
    return result;
}

String classId(View name)
{
    name = trim(name);
    const size_t tilde = name.find(u'~');
    const size_t bracket = name.find(u'[');
    return String(trim(name.substr(0, std::min(tilde, bracket))));
}

void addMember(Node &node, View member)
{
    String text(trim(member));
    if (text.empty())
        return;
    if (startsWith(text, u"<<")) {
        node.annotation = text;
        return;
    }
    // Classifiers: $ (static) and * (abstract) at the end aren't drawn.
    while (!text.empty() && (text.back() == u'$' || text.back() == u'*'))
        text.pop_back();
    const size_t tilde = text.find(u'~');
    if (tilde != String::npos) {
        const size_t close = text.find(u'~', tilde + 1);
        if (close != String::npos) {
            text[tilde] = u'<';
            text[close] = u'>';
        }
    }
    if (text.find(u'(') != String::npos)
        node.methods.push_back(std::move(text));
    else
        node.attributes.push_back(std::move(text));
}

void parseClass(const std::vector<View> &lines, size_t first, Diagram &diagram)
{
    Graph &graph = diagram.graph;
    GraphBuilder builder(graph);
    int openClass = -1; // inside class X { ... }

    const auto classNode = [&](View name) {
        const String id = classId(name);
        const int index = builder.node(id);
        Node &node = graph.nodes[size_t(index)];
        node.shape = Shape::Class;
        if (node.label == node.id)
            node.label = classLabel(name.substr(0, std::min(name.find(u'['), name.size())));
        const size_t bracket = name.find(u'[');
        if (bracket != View::npos) { // class Id["Label"]
            const size_t close = name.rfind(u']');
            node.label = cleanLabel(name.substr(bracket + 1, close == View::npos ? View::npos : close - bracket - 1));
        }
        return index;
    };

    for (size_t i = first + 1; i < lines.size(); ++i) {
        View line = trim(lines[i]);
        View rest;
        if (line.empty() || startsWith(line, u"%%"))
            continue;
        if (openClass >= 0) {
            if (line == u"}") {
                openClass = -1;
                continue;
            }
            const bool closes = line.back() == u'}';
            addMember(graph.nodes[size_t(openClass)], closes ? line.substr(0, line.size() - 1) : line);
            if (closes)
                openClass = -1;
            continue;
        }
        if (keyword(line, u"direction", &rest)) {
            graph.direction = directionFrom(rest);
            continue;
        }
        if (keyword(line, u"note", &rest) || keyword(line, u"link", &rest) || keyword(line, u"click", &rest)
            || keyword(line, u"callback", &rest) || keyword(line, u"cssClass", &rest) || startsWith(line, u"accTitle")
            || startsWith(line, u"accDescr"))
            continue;
        if (keyword(line, u"classDef", &rest)) {
            const size_t space = rest.find(u' ');
            if (space != View::npos)
                builder.defineClass(rest.substr(0, space), rest.substr(space + 1));
            continue;
        }
        if (keyword(line, u"style", &rest)) {
            const size_t space = rest.find(u' ');
            if (space != View::npos)
                builder.style(rest.substr(0, space), rest.substr(space + 1));
            continue;
        }
        if (keyword(line, u"class", &rest)) {
            bool block = false;
            if (!rest.empty() && rest.back() == u'{') {
                block = true;
                rest = trim(rest.substr(0, rest.size() - 1));
            }
            const size_t style = rest.find(u":::");
            const int index = classNode(rest.substr(0, style));
            if (style != View::npos)
                builder.useClass(index, rest.substr(style + 3));
            if (block)
                openClass = index;
            continue;
        }
        if (startsWith(line, u"<<")) { // <<interface>> Shape
            const size_t close = line.find(u">>");
            if (close != View::npos) {
                const int index = classNode(line.substr(close + 2));
                graph.nodes[size_t(index)].annotation = String(line.substr(0, close + 2));
            }
            continue;
        }

        // Relations: A "1" <|-- "many" B : label
        size_t link = View::npos;
        bool dotted = false;
        bool quoted = false;
        for (size_t j = 0; j + 1 < line.size(); ++j) {
            if (line[j] == u'"')
                quoted = !quoted;
            if (quoted)
                continue;
            if ((line[j] == u'-' && line[j + 1] == u'-') || (line[j] == u'.' && line[j + 1] == u'.')) {
                link = j;
                dotted = line[j] == u'.';
                break;
            }
        }
        const size_t colon = line.find(u':');
        if (link != View::npos && (colon == View::npos || colon > link)) {
            size_t leftEnd = link;
            Arrow startArrow = Arrow::None;
            if (leftEnd >= 2 && line.substr(leftEnd - 2, 2) == u"<|") {
                startArrow = Arrow::Triangle;
                leftEnd -= 2;
            } else if (leftEnd >= 1 && line[leftEnd - 1] == u'*') {
                startArrow = Arrow::DiamondFilled;
                --leftEnd;
            } else if (leftEnd >= 1 && line[leftEnd - 1] == u'o' && (leftEnd < 2 || isSpace(line[leftEnd - 2]))) {
                startArrow = Arrow::Diamond;
                --leftEnd;
            } else if (leftEnd >= 1 && line[leftEnd - 1] == u'<') {
                startArrow = Arrow::Open;
                --leftEnd;
            }
            size_t rightStart = link + 2;
            Arrow endArrow = Arrow::None;
            if (line.substr(rightStart, 2) == u"|>") {
                endArrow = Arrow::Triangle;
                rightStart += 2;
            } else if (rightStart < line.size() && line[rightStart] == u'*') {
                endArrow = Arrow::DiamondFilled;
                ++rightStart;
            } else if (rightStart < line.size() && line[rightStart] == u'o'
                       && (rightStart + 1 >= line.size() || isSpace(line[rightStart + 1]))) {
                endArrow = Arrow::Diamond;
                ++rightStart;
            } else if (rightStart < line.size() && line[rightStart] == u'>') {
                endArrow = Arrow::Open;
                ++rightStart;
            }

            View left = trim(line.substr(0, leftEnd));
            View right = trim(line.substr(rightStart));
            Edge edge;
            if (const size_t c = right.find(u':'); c != View::npos) {
                edge.label = cleanLabel(right.substr(c + 1));
                right = trim(right.substr(0, c));
            }
            if (!left.empty() && left.back() == u'"') { // cardinality next to the link
                const size_t open = left.rfind(u'"', left.size() - 2);
                if (open != View::npos) {
                    edge.fromLabel = String(left.substr(open + 1, left.size() - open - 2));
                    left = trim(left.substr(0, open));
                }
            }
            if (!right.empty() && right.front() == u'"') {
                const size_t close = right.find(u'"', 1);
                if (close != View::npos) {
                    edge.toLabel = String(right.substr(1, close - 1));
                    right = trim(right.substr(close + 1));
                }
            }
            if (left.empty() || right.empty())
                continue;
            edge.from = classNode(left);
            edge.to = classNode(right);
            edge.line = dotted ? LineStyle::Dotted : LineStyle::Solid;
            edge.startArrow = startArrow;
            edge.endArrow = endArrow;
            builder.addEdge(std::move(edge));
            continue;
        }
        if (colon != View::npos && colon > 0) { // Name : +member
            addMember(graph.nodes[size_t(classNode(line.substr(0, colon)))], line.substr(colon + 1));
            continue;
        }
        classNode(line); // a class on its own
    }
    builder.finish();
}

// --- Sequence diagrams ---

void parseSequence(const std::vector<View> &lines, size_t first, Diagram &diagram)
{
    Sequence &seq = diagram.sequence;
    std::unordered_map<String, int> ids;
    std::vector<bool> blockIsBox; // open `box` / block statements, to match their `end`

    const auto participant = [&](View id) {
        const String key(trim(id));
        if (const auto found = ids.find(key); found != ids.end())
            return found->second;
        seq.participants.push_back({key, key, false});
        const int index = int(seq.participants.size()) - 1;
        ids.emplace(key, index);
        return index;
    };

    for (size_t i = first + 1; i < lines.size(); ++i) {
        View line = trim(lines[i]);
        View rest;
        if (line.empty() || startsWith(line, u"%%"))
            continue;
        if (keyword(line, u"create", &rest))
            line = rest;
        if (keyword(line, u"participant", &rest) || keyword(line, u"actor", &rest)) {
            const bool actor = startsWith(line, u"actor");
            View id = rest;
            String label;
            const size_t as = rest.find(u" as ");
            if (as != View::npos) {
                id = trim(rest.substr(0, as));
                label = cleanLabel(rest.substr(as + 4));
            }
            if (const size_t at = id.find(u"@{"); at != View::npos)
                id = trim(id.substr(0, at));
            const int index = participant(id);
            seq.participants[size_t(index)].actor = actor;
            if (!label.empty())
                seq.participants[size_t(index)].label = label;
            continue;
        }
        if (keyword(line, u"autonumber")) {
            seq.autonumber = true;
            continue;
        }
        if (keyword(line, u"title", &rest)) {
            diagram.title = cleanLabel(rest);
            continue;
        }
        if (keyword(line, u"destroy") || keyword(line, u"link") || keyword(line, u"links")
            || startsWith(line, u"accTitle") || startsWith(line, u"accDescr"))
            continue;
        if (keyword(line, u"box", &rest)) {
            blockIsBox.push_back(true);
            continue;
        }
        if (keyword(line, u"activate", &rest) || keyword(line, u"deactivate", &rest)) {
            SequenceItem item;
            item.kind = startsWith(line, u"activate") ? SequenceItem::Kind::Activate : SequenceItem::Kind::Deactivate;
            item.from = participant(rest);
            seq.items.push_back(std::move(item));
            continue;
        }
        if (line == u"end") {
            const bool box = !blockIsBox.empty() && blockIsBox.back();
            if (!blockIsBox.empty())
                blockIsBox.pop_back();
            if (!box) {
                SequenceItem item;
                item.kind = SequenceItem::Kind::BlockEnd;
                seq.items.push_back(std::move(item));
            }
            continue;
        }
        bool isBlock = false;
        for (View word : {View(u"loop"), View(u"alt"), View(u"opt"), View(u"par"), View(u"critical"),
                          View(u"break"), View(u"rect")}) {
            if (keyword(line, word, &rest)) {
                SequenceItem item;
                item.kind = SequenceItem::Kind::BlockStart;
                item.block = String(word);
                if (word != u"rect")
                    item.text = cleanLabel(rest);
                seq.items.push_back(std::move(item));
                blockIsBox.push_back(false);
                isBlock = true;
                break;
            }
        }
        if (isBlock)
            continue;
        for (View word : {View(u"else"), View(u"and"), View(u"option")}) {
            if (keyword(line, word, &rest)) {
                SequenceItem item;
                item.kind = SequenceItem::Kind::BlockElse;
                item.text = cleanLabel(rest);
                seq.items.push_back(std::move(item));
                isBlock = true;
                break;
            }
        }
        if (isBlock)
            continue;
        if (keyword(line, u"note", &rest, true)) {
            SequenceItem item;
            item.kind = SequenceItem::Kind::Note;
            View where = rest;
            const size_t colon = rest.find(u':');
            if (colon != View::npos) {
                item.text = cleanLabel(rest.substr(colon + 1));
                where = trim(rest.substr(0, colon));
            }
            if (keyword(where, u"left of", &where, true))
                item.placement = SequenceItem::Placement::LeftOf;
            else if (keyword(where, u"right of", &where, true))
                item.placement = SequenceItem::Placement::RightOf;
            else if (keyword(where, u"over", &where, true))
                item.placement = SequenceItem::Placement::Over;
            const std::vector<String> who = splitList(where);
            if (who.empty())
                continue;
            item.from = participant(who.front());
            item.to = who.size() > 1 ? participant(who[1]) : item.from;
            seq.items.push_back(std::move(item));
            continue;
        }

        // Messages: A->>B: text
        struct Token {
            View text;
            bool dotted;
            Arrow arrow;
            bool both;
        };
        static const Token tokens[] = {
            {u"<<-->>", true, Arrow::Normal, true}, {u"<<->>", false, Arrow::Normal, true},
            {u"-->>", true, Arrow::Normal, false},  {u"->>", false, Arrow::Normal, false},
            {u"--x", true, Arrow::Cross, false},    {u"-x", false, Arrow::Cross, false},
            {u"--)", true, Arrow::Open, false},     {u"-)", false, Arrow::Open, false},
            {u"-->", true, Arrow::None, false},     {u"->", false, Arrow::None, false},
        };
        size_t at = View::npos;
        const Token *token = nullptr;
        for (size_t j = 0; j < line.size() && !token; ++j) {
            for (const Token &t : tokens) {
                if (line.substr(j, t.text.size()) == t.text) {
                    at = j;
                    token = &t;
                    break;
                }
            }
        }
        if (!token || at == 0)
            continue;
        SequenceItem item;
        item.kind = SequenceItem::Kind::Message;
        item.dotted = token->dotted;
        item.arrow = token->arrow;
        item.bidirectional = token->both;
        View target = line.substr(at + token->text.size());
        const size_t colon = target.find(u':');
        if (colon != View::npos) {
            item.text = cleanLabel(target.substr(colon + 1));
            target = target.substr(0, colon);
        }
        target = trim(target);
        if (!target.empty() && target.front() == u'+') {
            item.activate = true;
            target = trim(target.substr(1));
        } else if (!target.empty() && target.front() == u'-') {
            item.deactivate = true;
            target = trim(target.substr(1));
        }
        if (target.empty())
            continue;
        item.from = participant(line.substr(0, at));
        item.to = participant(target);
        seq.items.push_back(std::move(item));
    }
}

// --- Pie charts ---

void parsePie(const std::vector<View> &lines, size_t first, Diagram &diagram)
{
    View header;
    keyword(lines[first], u"pie", &header);
    const auto options = [&](View text) {
        View rest;
        if (keyword(text, u"showData", &rest)) {
            diagram.pie.showData = true;
            text = rest;
        }
        if (keyword(text, u"title", &rest))
            diagram.title = cleanLabel(rest);
    };
    options(header);
    for (size_t i = first + 1; i < lines.size(); ++i) {
        const View line = trim(lines[i]);
        if (line.empty() || startsWith(line, u"%%") || startsWith(line, u"accTitle") || startsWith(line, u"accDescr"))
            continue;
        if (line.front() != u'"') {
            options(line);
            continue;
        }
        const size_t close = line.find(u'"', 1);
        if (close == View::npos)
            continue;
        const size_t colon = line.find(u':', close);
        if (colon == View::npos)
            continue;
        const std::string number(line.begin() + std::ptrdiff_t(colon) + 1, line.end());
        char *end = nullptr;
        const double value = std::strtod(number.c_str(), &end);
        if (end == number.c_str() || value < 0)
            continue;
        diagram.pie.slices.push_back({cleanLabel(line.substr(1, close - 1)), value});
    }
}

// --- Gantt charts ---

long long civilDays(long long y, unsigned m, unsigned d)
{
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = unsigned(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

// "2024-01-10", "2024-01-10 10:30" (dateFormat YYYY-MM-DD, the default and by far the most common).
bool ganttDate(View text, double *days)
{
    text = trim(text);
    const auto digits = [&](size_t at, size_t n, int *out) {
        if (at + n > text.size())
            return false;
        int v = 0;
        for (size_t i = at; i < at + n; ++i) {
            if (text[i] < u'0' || text[i] > u'9')
                return false;
            v = v * 10 + (text[i] - u'0');
        }
        *out = v;
        return true;
    };
    int y = 0, m = 0, d = 0, h = 0, mi = 0;
    if (!digits(0, 4, &y) || text.size() < 10 || text[4] != u'-' || !digits(5, 2, &m) || text[7] != u'-' || !digits(8, 2, &d)
        || m < 1 || m > 12 || d < 1 || d > 31)
        return false;
    if (text.size() >= 16 && (text[10] == u' ' || text[10] == u'T'))
        if (!digits(11, 2, &h) || text[13] != u':' || !digits(14, 2, &mi))
            return false;
    *days = double(civilDays(y, unsigned(m), unsigned(d))) + h / 24.0 + mi / 1440.0;
    return true;
}

// "3d", "2w", "12h", "30m", "1.5d": in days.
bool ganttDuration(View text, double *days)
{
    text = trim(text);
    if (text.size() < 2)
        return false;
    const char16_t unit = text.back();
    const std::string number(text.begin(), text.end() - 1);
    char *end = nullptr;
    const double n = std::strtod(number.c_str(), &end);
    if (end == number.c_str() || *end)
        return false;
    switch (unit) {
    case u'd': *days = n; return true;
    case u'w': *days = n * 7; return true;
    case u'h': *days = n / 24; return true;
    case u'm': *days = n / 1440; return true;
    case u's': *days = n / 86400; return true;
    default: return false;
    }
}

void parseGantt(const std::vector<View> &lines, size_t first, Diagram &diagram)
{
    Gantt &gantt = diagram.gantt;
    double previousEnd = 0;
    bool havePrevious = false;
    for (size_t i = first + 1; i < lines.size(); ++i) {
        const View line = trim(lines[i]);
        View rest;
        if (line.empty() || startsWith(line, u"%%") || keyword(line, u"dateFormat") || keyword(line, u"excludes")
            || keyword(line, u"includes") || keyword(line, u"todayMarker") || keyword(line, u"tickInterval")
            || keyword(line, u"weekday") || startsWith(line, u"accTitle") || startsWith(line, u"accDescr"))
            continue;
        if (keyword(line, u"title", &rest)) {
            diagram.title = cleanLabel(rest);
            continue;
        }
        if (keyword(line, u"axisFormat", &rest)) {
            gantt.axisFormat = String(rest);
            continue;
        }
        if (keyword(line, u"section", &rest)) {
            gantt.sections.push_back(cleanLabel(rest));
            continue;
        }
        const size_t colon = line.find(u':');
        if (colon == View::npos)
            continue;
        GanttTask task;
        task.name = cleanLabel(line.substr(0, colon));
        task.section = int(gantt.sections.size()) - 1;
        std::vector<String> parts = splitList(line.substr(colon + 1));
        // Leading tags, then [id,] start, end (or just end / duration).
        while (!parts.empty()) {
            const String tag = lower(parts.front());
            if (tag == u"done")
                task.done = true;
            else if (tag == u"active")
                task.active = true;
            else if (tag == u"crit")
                task.critical = true;
            else if (tag == u"milestone")
                task.milestone = true;
            else
                break;
            parts.erase(parts.begin());
        }
        if (parts.size() >= 3) {
            task.id = parts.front();
            parts.erase(parts.begin());
        }
        double start = havePrevious ? previousEnd : 0;
        bool startKnown = havePrevious;
        String endText;
        if (parts.size() >= 2) {
            const View startText = parts[0];
            if (startsWith(startText, u"after ")) {
                double latest = 0;
                bool found = false;
                for (const String &id : splitList(startText.substr(6), u' ')) {
                    for (const GanttTask &other : gantt.tasks) {
                        if (other.id == id) {
                            latest = found ? std::max(latest, other.end) : other.end;
                            found = true;
                        }
                    }
                }
                if (found) {
                    start = latest;
                    startKnown = true;
                }
            } else if (ganttDate(startText, &start)) {
                startKnown = true;
            }
            endText = parts[1];
        } else if (parts.size() == 1) {
            if (ganttDate(parts[0], &start)) { // a date alone: a milestone-like point
                startKnown = true;
                endText = u"0d";
            } else {
                endText = parts[0];
            }
        }
        if (!startKnown)
            continue; // nothing to place it after
        double end = start;
        double length = 0;
        if (ganttDuration(endText, &length))
            end = start + length;
        else if (!ganttDate(endText, &end))
            end = start + 1;
        task.start = start;
        task.end = std::max(end, start);
        if (task.milestone)
            task.end = task.start;
        previousEnd = task.end;
        havePrevious = true;
        gantt.tasks.push_back(std::move(task));
    }
}

// --- Entity relationship diagrams ---

// "|o" / "o|": zero or one; "||": one; "}o" / "o{": zero or more; "}|" / "|{": one or more.
String cardinality(View marker)
{
    const String m(marker);
    if (m == u"|o" || m == u"o|")
        return u"0..1";
    if (m == u"||")
        return u"1";
    if (m == u"}o" || m == u"o{")
        return u"0..*";
    if (m == u"}|" || m == u"|{")
        return u"1..*";
    return {};
}

void parseEr(const std::vector<View> &lines, size_t first, Diagram &diagram)
{
    Graph &graph = diagram.graph;
    GraphBuilder builder(graph);
    int open = -1;
    const auto entity = [&](View name) {
        name = trim(name);
        String label;
        const size_t bracket = name.find(u'[');
        if (bracket != View::npos) {
            const size_t close = name.rfind(u']');
            label = cleanLabel(name.substr(bracket + 1, close == View::npos ? View::npos : close - bracket - 1));
            name = trim(name.substr(0, bracket));
        }
        const int index = builder.node(name);
        Node &node = graph.nodes[size_t(index)];
        node.shape = Shape::Entity;
        if (!label.empty())
            node.label = label;
        return index;
    };
    for (size_t i = first + 1; i < lines.size(); ++i) {
        const View line = trim(lines[i]);
        if (line.empty() || startsWith(line, u"%%") || startsWith(line, u"accTitle") || startsWith(line, u"accDescr"))
            continue;
        View rest;
        if (keyword(line, u"direction", &rest)) {
            graph.direction = directionFrom(rest);
            continue;
        }
        if (open >= 0) {
            if (line == u"}") {
                open = -1;
                continue;
            }
            // type name [PK|FK|UK] ["comment"]
            String attribute;
            for (const String &word : splitList(line, u' ')) {
                if (!attribute.empty())
                    attribute += u' ';
                attribute += word.front() == u'"' ? cleanLabel(word) : word;
            }
            graph.nodes[size_t(open)].attributes.push_back(attribute);
            continue;
        }
        if (line.back() == u'{') {
            open = entity(line.substr(0, line.size() - 1));
            continue;
        }
        // A relationship: A ||--o{ B : label
        size_t link = View::npos;
        bool dotted = false;
        for (size_t j = 2; j + 3 < line.size(); ++j) {
            if ((line.substr(j, 2) == u"--" || line.substr(j, 2) == u"..") && line[j - 1] != u' ' && line[j + 2] != u' ') {
                link = j;
                dotted = line[j] == u'.';
                break;
            }
        }
        if (link == View::npos || link < 2 || link + 4 > line.size()) {
            if (!line.empty())
                entity(line);
            continue;
        }
        const View left = trim(line.substr(0, link - 2));
        const View leftMark = line.substr(link - 2, 2);
        const View rightMark = line.substr(link + 2, 2);
        View right = trim(line.substr(link + 4));
        String label;
        if (const size_t c = right.find(u':'); c != View::npos) {
            label = cleanLabel(right.substr(c + 1));
            right = trim(right.substr(0, c));
        }
        Edge edge;
        edge.from = entity(left);
        edge.to = entity(right);
        edge.fromLabel = cardinality(leftMark);
        edge.toLabel = cardinality(rightMark);
        edge.label = label;
        edge.line = dotted ? LineStyle::Dotted : LineStyle::Solid;
        edge.endArrow = Arrow::None;
        builder.addEdge(std::move(edge));
    }
    builder.finish();
}

// --- Mind maps ---

void parseMindmap(const std::vector<View> &rawLines, size_t first, Diagram &diagram)
{
    Graph &graph = diagram.graph;
    graph.direction = Direction::LeftRight;
    std::vector<std::pair<int, int>> stack; // indentation, node
    int counter = 0;
    for (size_t i = first + 1; i < rawLines.size(); ++i) {
        const View raw = rawLines[i];
        size_t indent = 0;
        while (indent < raw.size() && (raw[indent] == u' ' || raw[indent] == u'	'))
            indent += 1;
        const View line = trim(raw);
        if (line.empty() || startsWith(line, u"%%") || startsWith(line, u"::icon") || startsWith(line, u":::"))
            continue;
        Node node;
        node.shape = Shape::Round;
        // id((text)), id[text], ((text)), )text(, {{text}} or just text.
        struct Shaped {
            View open, close;
            Shape shape;
        };
        static const Shaped shapes[] = {{u"((", u"))", Shape::Circle}, {u"))", u"((", Shape::Hexagon},
                                        {u"{{", u"}}", Shape::Hexagon}, {u"[", u"]", Shape::Rect},
                                        {u"(", u")", Shape::Round},    {u")", u"(", Shape::Stadium}};
        String text(line);
        for (const Shaped &shape : shapes) {
            const size_t open = line.find(shape.open);
            if (open == View::npos || line.size() < open + shape.open.size() + shape.close.size()
                || line.substr(line.size() - shape.close.size()) != shape.close)
                continue;
            text = cleanLabel(line.substr(open + shape.open.size(), line.size() - shape.close.size() - open - shape.open.size()));
            node.shape = shape.shape;
            break;
        }
        node.label = cleanLabel(text);
        node.id = u"\x02" + String(1, char16_t(u'a' + counter % 26)) + String(1, char16_t(u'0' + counter / 26 % 10));
        ++counter;
        graph.nodes.push_back(std::move(node));
        const int index = int(graph.nodes.size()) - 1;
        while (!stack.empty() && stack.back().first >= int(indent))
            stack.pop_back();
        if (!stack.empty()) {
            Edge edge;
            edge.from = stack.back().second;
            edge.to = index;
            edge.endArrow = Arrow::None;
            graph.edges.push_back(edge);
        }
        stack.emplace_back(int(indent), index);
    }
}

// --- Timelines ---

void parseTimeline(const std::vector<View> &lines, size_t first, Diagram &diagram)
{
    Timeline &timeline = diagram.timeline;
    for (size_t i = first + 1; i < lines.size(); ++i) {
        const View line = trim(lines[i]);
        View rest;
        if (line.empty() || startsWith(line, u"%%") || startsWith(line, u"accTitle") || startsWith(line, u"accDescr"))
            continue;
        if (keyword(line, u"title", &rest)) {
            diagram.title = cleanLabel(rest);
            continue;
        }
        if (keyword(line, u"section", &rest)) {
            timeline.sections.push_back(cleanLabel(rest));
            continue;
        }
        // "period : event : event", or ": event" continuing the last period.
        std::vector<String> parts;
        size_t start = 0;
        for (size_t j = 0; j <= line.size(); ++j) {
            if (j == line.size() || line[j] == u':') {
                parts.push_back(String(trim(line.substr(start, j - start))));
                start = j + 1;
            }
        }
        if (!parts.empty() && parts.front().empty() && !timeline.periods.empty()) {
            for (size_t j = 1; j < parts.size(); ++j) {
                if (!parts[j].empty())
                    timeline.periods.back().events.push_back(cleanLabel(parts[j]));
            }
            continue;
        }
        TimelinePeriod period;
        period.label = cleanLabel(parts.front());
        period.section = int(timeline.sections.size()) - 1;
        for (size_t j = 1; j < parts.size(); ++j) {
            if (!parts[j].empty())
                period.events.push_back(cleanLabel(parts[j]));
        }
        timeline.periods.push_back(std::move(period));
    }
}

// --- User journeys ---

// A number written in the C locale (whatever the process's locale is).
bool toNumber(View text, double *value)
{
    text = trim(text);
    std::string ascii;
    for (const char16_t c : text) {
        if (c > 0x7f)
            return false;
        ascii += char(c);
    }
    if (ascii.empty())
        return false;
    const char *begin = ascii.data() + (ascii.front() == '+' ? 1 : 0);
    const auto [end, error] = std::from_chars(begin, ascii.data() + ascii.size(), *value);
    return error == std::errc() && end == ascii.data() + ascii.size();
}

void parseJourney(const std::vector<View> &lines, size_t first, Diagram &diagram)
{
    Journey &journey = diagram.journey;
    for (size_t i = first + 1; i < lines.size(); ++i) {
        const View line = trim(lines[i]);
        View rest;
        if (line.empty() || startsWith(line, u"%%") || startsWith(line, u"accTitle") || startsWith(line, u"accDescr"))
            continue;
        if (keyword(line, u"title", &rest)) {
            diagram.title = cleanLabel(rest);
            continue;
        }
        if (keyword(line, u"section", &rest)) {
            journey.sections.push_back(cleanLabel(rest));
            continue;
        }
        // "Task: score: actor, actor"
        const size_t colon = line.find(u':');
        if (colon == View::npos)
            continue;
        JourneyTask task;
        task.name = cleanLabel(line.substr(0, colon));
        const View after = line.substr(colon + 1);
        const size_t second = after.find(u':');
        double score = 0;
        if (!toNumber(after.substr(0, second), &score))
            continue;
        task.score = std::clamp(int(std::lround(score)), 1, 5);
        if (second != View::npos) {
            View actors = after.substr(second + 1);
            while (!actors.empty()) {
                const size_t comma = actors.find(u',');
                const String actor = cleanLabel(actors.substr(0, comma));
                if (!actor.empty()) {
                    task.actors.push_back(actor);
                    if (std::find(journey.actors.begin(), journey.actors.end(), actor) == journey.actors.end())
                        journey.actors.push_back(actor);
                }
                if (comma == View::npos)
                    break;
                actors = actors.substr(comma + 1);
            }
        }
        task.section = int(journey.sections.size()) - 1;
        journey.tasks.push_back(std::move(task));
    }
}

// --- Quadrant charts ---

void parseQuadrant(const std::vector<View> &lines, size_t first, Diagram &diagram)
{
    Quadrant &chart = diagram.quadrant;
    // "Low --> High", or just "Low".
    const auto axis = [](View text, String *low, String *high) {
        const size_t arrow = text.find(u"-->");
        *low = cleanLabel(text.substr(0, arrow));
        *high = arrow == View::npos ? String() : cleanLabel(text.substr(arrow + 3));
    };
    for (size_t i = first + 1; i < lines.size(); ++i) {
        const View line = trim(lines[i]);
        View rest;
        if (line.empty() || startsWith(line, u"%%") || startsWith(line, u"accTitle") || startsWith(line, u"accDescr")
            || startsWith(line, u"classDef"))
            continue;
        if (keyword(line, u"title", &rest)) {
            diagram.title = cleanLabel(rest);
            continue;
        }
        if (keyword(line, u"x-axis", &rest)) {
            axis(rest, &chart.xLow, &chart.xHigh);
            continue;
        }
        if (keyword(line, u"y-axis", &rest)) {
            axis(rest, &chart.yLow, &chart.yHigh);
            continue;
        }
        bool quadrant = false;
        for (int q = 1; q <= 4; ++q) {
            const String word = u"quadrant-" + String(1, char16_t(u'0' + q));
            if (keyword(line, word, &rest)) {
                chart.quadrants[q - 1] = cleanLabel(rest);
                quadrant = true;
            }
        }
        if (quadrant)
            continue;
        // "Point A: [0.3, 0.6]" (styles after the bracket are ignored)
        const size_t colon = line.rfind(u':', line.find(u'['));
        const size_t open = line.find(u'[', colon == View::npos ? 0 : colon);
        const size_t close = open == View::npos ? View::npos : line.find(u']', open);
        const size_t comma = close == View::npos ? View::npos : line.find(u',', open);
        if (colon == View::npos || close == View::npos || comma == View::npos || comma > close)
            continue;
        QuadrantPoint point;
        point.label = cleanLabel(line.substr(0, colon));
        if (!toNumber(line.substr(open + 1, comma - open - 1), &point.x)
            || !toNumber(line.substr(comma + 1, close - comma - 1), &point.y))
            continue;
        point.x = std::clamp(point.x, 0.0, 1.0);
        point.y = std::clamp(point.y, 0.0, 1.0);
        chart.points.push_back(std::move(point));
    }
}

// --- XY charts ---

// A leading "title" (quoted, or words), and what follows it.
View takeTitle(View text, String *title)
{
    text = trim(text);
    if (!text.empty() && text.front() == u'"') {
        const size_t close = text.find(u'"', 1);
        *title = String(text.substr(1, close == View::npos ? View::npos : close - 1));
        return close == View::npos ? View() : trim(text.substr(close + 1));
    }
    // Unquoted: words up to a '[' or a number.
    size_t end = 0;
    while (end < text.size() && text[end] != u'[') {
        double ignored = 0;
        const size_t space = text.find(u' ', end);
        const View word = text.substr(end, space == View::npos ? View::npos : space - end);
        if (toNumber(word, &ignored) || startsWith(word, u"-->"))
            break;
        end = space == View::npos ? text.size() : space + 1;
    }
    *title = cleanLabel(text.substr(0, end));
    return trim(text.substr(end));
}

// "[a, b, c]": its items as written.
bool bracketList(View text, std::vector<String> *items)
{
    text = trim(text);
    if (text.size() < 2 || text.front() != u'[' || text.back() != u']')
        return false;
    text = text.substr(1, text.size() - 2);
    while (true) {
        const size_t comma = text.find(u',');
        const String item = cleanLabel(text.substr(0, comma));
        if (!item.empty())
            items->push_back(item);
        if (comma == View::npos)
            break;
        text = text.substr(comma + 1);
    }
    return true;
}

// "min --> max"
bool numberRange(View text, double *min, double *max)
{
    const size_t arrow = text.find(u"-->");
    return arrow != View::npos && toNumber(text.substr(0, arrow), min) && toNumber(text.substr(arrow + 3), max);
}

void parseXyChart(const std::vector<View> &lines, size_t first, Diagram &diagram)
{
    XyChart &chart = diagram.xy;
    for (size_t i = first + 1; i < lines.size(); ++i) {
        const View line = trim(lines[i]);
        View rest;
        if (line.empty() || startsWith(line, u"%%") || startsWith(line, u"accTitle") || startsWith(line, u"accDescr"))
            continue;
        if (keyword(line, u"title", &rest)) {
            diagram.title = cleanLabel(rest);
        } else if (keyword(line, u"x-axis", &rest)) {
            const View after = takeTitle(rest, &chart.xTitle);
            if (!bracketList(after, &chart.categories))
                numberRange(after, &chart.xMin, &chart.xMax);
        } else if (keyword(line, u"y-axis", &rest)) {
            const View after = takeTitle(rest, &chart.yTitle);
            chart.yRange = numberRange(after, &chart.yMin, &chart.yMax);
        } else if (keyword(line, u"bar", &rest) || keyword(line, u"line", &rest)) {
            XySeries series;
            series.line = startsWith(line, u"line");
            std::vector<String> items;
            if (!bracketList(takeTitle(rest, &series.title), &items))
                continue;
            for (const String &item : items) {
                double value = 0;
                series.values.push_back(toNumber(item, &value) ? value : 0);
            }
            chart.series.push_back(std::move(series));
        }
    }
}

// --- Git graphs ---

// `name: "value"` or `name: value` among a command's attributes.
String attribute(View text, View name)
{
    for (size_t at = text.find(name); at != View::npos; at = text.find(name, at + 1)) {
        if (at > 0 && !isSpace(text[at - 1]))
            continue;
        View rest = trim(text.substr(at + name.size()));
        if (rest.empty() || rest.front() != u':')
            continue;
        rest = trim(rest.substr(1));
        if (!rest.empty() && rest.front() == u'"') {
            const size_t close = rest.find(u'"', 1);
            return String(rest.substr(1, close == View::npos ? View::npos : close - 1));
        }
        size_t end = 0;
        while (end < rest.size() && !isSpace(rest[end]))
            ++end;
        return String(rest.substr(0, end));
    }
    return {};
}

void parseGitGraph(const std::vector<View> &lines, size_t first, Diagram &diagram)
{
    GitGraph &git = diagram.git;
    git.branches.push_back(u"main");
    std::vector<int> head{-1}; // the last commit on each branch
    int current = 0;
    const auto branchIndex = [&](const String &name) {
        const auto at = std::find(git.branches.begin(), git.branches.end(), name);
        return at == git.branches.end() ? -1 : int(at - git.branches.begin());
    };
    const auto add = [&](GitCommit commit, View attributes) {
        commit.branch = current;
        commit.parent = head[size_t(current)];
        if (commit.kind != GitCommit::Kind::CherryPick) // its id names the picked commit
            commit.id = attribute(attributes, u"id");
        commit.tag = attribute(attributes, u"tag");
        const String type = attribute(attributes, u"type");
        if (type == u"REVERSE")
            commit.kind = GitCommit::Kind::Reverse;
        else if (type == u"HIGHLIGHT")
            commit.kind = GitCommit::Kind::Highlight;
        head[size_t(current)] = int(git.commits.size());
        git.commits.push_back(std::move(commit));
    };
    for (size_t i = first + 1; i < lines.size(); ++i) {
        const View line = trim(lines[i]);
        View rest;
        if (line.empty() || startsWith(line, u"%%") || startsWith(line, u"accTitle") || startsWith(line, u"accDescr"))
            continue;
        if (keyword(line, u"title", &rest)) {
            diagram.title = cleanLabel(rest);
        } else if (keyword(line, u"commit", &rest)) {
            add({}, rest);
        } else if (keyword(line, u"branch", &rest)) {
            size_t end = 0;
            while (end < rest.size() && !isSpace(rest[end]))
                ++end;
            String name = cleanLabel(rest.substr(0, end));
            if (name.empty() || branchIndex(name) >= 0)
                continue;
            git.branches.push_back(name);
            head.push_back(head[size_t(current)]); // starts where the current branch is
            current = int(git.branches.size()) - 1;
        } else if (keyword(line, u"checkout", &rest) || keyword(line, u"switch", &rest)) {
            const int b = branchIndex(cleanLabel(rest));
            if (b >= 0)
                current = b;
        } else if (keyword(line, u"merge", &rest)) {
            size_t end = 0;
            while (end < rest.size() && !isSpace(rest[end]))
                ++end;
            const int from = branchIndex(cleanLabel(rest.substr(0, end)));
            if (from < 0 || from == current)
                continue;
            GitCommit merge;
            merge.kind = GitCommit::Kind::Merge;
            merge.mergeParent = head[size_t(from)];
            add(std::move(merge), rest.substr(end));
        } else if (keyword(line, u"cherry-pick", &rest)) {
            GitCommit pick;
            pick.kind = GitCommit::Kind::CherryPick;
            const String id = attribute(rest, u"id");
            for (size_t c = 0; c < git.commits.size(); ++c) {
                if (git.commits[c].id == id)
                    pick.mergeParent = int(c);
            }
            add(std::move(pick), rest);
        }
    }
}

// --- Sankey diagrams ---

// One CSV line's fields: commas separate, double quotes enclose (a doubled quote is one).
std::vector<String> csvFields(View line)
{
    std::vector<String> fields;
    String field;
    bool quoted = false;
    for (size_t i = 0; i < line.size(); ++i) {
        const char16_t c = line[i];
        if (quoted) {
            if (c == u'"' && i + 1 < line.size() && line[i + 1] == u'"') {
                field += u'"';
                ++i;
            } else if (c == u'"') {
                quoted = false;
            } else {
                field += c;
            }
        } else if (c == u'"') {
            quoted = true;
        } else if (c == u',') {
            fields.push_back(String(trim(field)));
            field.clear();
        } else {
            field += c;
        }
    }
    fields.push_back(String(trim(field)));
    return fields;
}

void parseSankey(const std::vector<View> &lines, size_t first, Diagram &diagram)
{
    Sankey &sankey = diagram.sankey;
    const auto node = [&](const String &name) {
        const auto at = std::find(sankey.nodes.begin(), sankey.nodes.end(), name);
        if (at != sankey.nodes.end())
            return int(at - sankey.nodes.begin());
        sankey.nodes.push_back(name);
        return int(sankey.nodes.size()) - 1;
    };
    for (size_t i = first + 1; i < lines.size(); ++i) {
        const View line = trim(lines[i]);
        if (line.empty() || startsWith(line, u"%%"))
            continue;
        const std::vector<String> fields = csvFields(line);
        double value = 0;
        if (fields.size() != 3 || fields[0].empty() || fields[1].empty() || !toNumber(fields[2], &value) || value <= 0)
            continue;
        const int source = node(fields[0]);
        const int target = node(fields[1]);
        if (source != target)
            sankey.links.push_back({source, target, value});
    }
}

} // namespace

double daysFromDate(int year, int month, int day)
{
    return double(civilDays(year, unsigned(month), unsigned(day)));
}

void dateFromDays(double days, int *year, int *month, int *day)
{
    const long long z = (long long)std::floor(days) + 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = unsigned(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;
    *year = int((long long)yoe + era * 400 + (m <= 2));
    *month = int(m);
    *day = int(d);
}

bool Diagram::isEmpty() const
{
    switch (type) {
    case DiagramType::Flowchart:
    case DiagramType::State:
    case DiagramType::Class:
        return graph.nodes.empty();
    case DiagramType::Sequence:
        return sequence.participants.empty();
    case DiagramType::Er:
    case DiagramType::Mindmap:
        return graph.nodes.empty();
    case DiagramType::Gantt:
        return gantt.tasks.empty();
    case DiagramType::Timeline:
        return timeline.periods.empty();
    case DiagramType::Journey:
        return journey.tasks.empty();
    case DiagramType::GitGraph:
        return git.commits.empty();
    case DiagramType::Sankey:
        return sankey.links.empty();
    case DiagramType::XyChart:
        return std::all_of(xy.series.begin(), xy.series.end(), [](const XySeries &s) { return s.values.empty(); });
    case DiagramType::Quadrant:
        return quadrant.points.empty() && quadrant.xLow.empty() && quadrant.yLow.empty()
               && std::all_of(std::begin(quadrant.quadrants), std::end(quadrant.quadrants),
                              [](const std::u16string &q) { return q.empty(); });
    case DiagramType::Pie:
        return pie.slices.empty() || std::none_of(pie.slices.begin(), pie.slices.end(),
                                                  [](const PieSlice &s) { return s.value > 0; });
    case DiagramType::Unsupported:
        break;
    }
    return true;
}

Diagram parse(std::u16string_view source)
{
    Diagram diagram;
    const std::vector<View> lines = splitLines(source);
    size_t i = 0;
    // Front matter: ---\ntitle: ...\n---
    while (i < lines.size() && trim(lines[i]).empty())
        ++i;
    if (i < lines.size() && trim(lines[i]) == u"---") {
        for (++i; i < lines.size() && trim(lines[i]) != u"---"; ++i) {
            View rest;
            if (keyword(trim(lines[i]), u"title:", &rest))
                diagram.title = cleanLabel(rest);
        }
        ++i;
    }
    // Comments and %%{init}%% directives before the type.
    while (i < lines.size() && (trim(lines[i]).empty() || startsWith(trim(lines[i]), u"%%")))
        ++i;
    if (i >= lines.size())
        return diagram;

    std::vector<View> trimmed;
    trimmed.reserve(lines.size());
    for (View line : lines)
        trimmed.push_back(trim(line));
    const View header = trimmed[i];
    size_t wordEnd = 0;
    while (wordEnd < header.size() && !isSpace(header[wordEnd]) && header[wordEnd] != u';')
        ++wordEnd;
    diagram.typeName = String(header.substr(0, wordEnd));
    const String type = lower(diagram.typeName);
    if (type == u"graph" || type == u"flowchart" || type == u"flowchart-elk") {
        diagram.type = DiagramType::Flowchart;
        parseFlowchart(trimmed, i, diagram);
    } else if (type == u"sequencediagram") {
        diagram.type = DiagramType::Sequence;
        parseSequence(trimmed, i, diagram);
    } else if (type == u"pie") {
        diagram.type = DiagramType::Pie;
        parsePie(trimmed, i, diagram);
    } else if (type == u"statediagram" || type == u"statediagram-v2") {
        diagram.type = DiagramType::State;
        parseState(trimmed, i, diagram);
    } else if (type == u"classdiagram" || type == u"classdiagram-v2") {
        diagram.type = DiagramType::Class;
        parseClass(trimmed, i, diagram);
    } else if (type == u"gantt") {
        diagram.type = DiagramType::Gantt;
        parseGantt(trimmed, i, diagram);
    } else if (type == u"erdiagram") {
        diagram.type = DiagramType::Er;
        parseEr(trimmed, i, diagram);
    } else if (type == u"mindmap") {
        diagram.type = DiagramType::Mindmap;
        parseMindmap(lines, i, diagram); // indentation matters
    } else if (type == u"timeline") {
        diagram.type = DiagramType::Timeline;
        parseTimeline(trimmed, i, diagram);
    } else if (type == u"journey") {
        diagram.type = DiagramType::Journey;
        parseJourney(trimmed, i, diagram);
    } else if (type == u"sankey-beta" || type == u"sankey") {
        diagram.type = DiagramType::Sankey;
        parseSankey(trimmed, i, diagram);
    } else if (type == u"gitgraph" || startsWith(type, u"gitgraph:")) {
        diagram.type = DiagramType::GitGraph;
        parseGitGraph(trimmed, i, diagram);
    } else if (type == u"xychart-beta" || type == u"xychart") {
        diagram.type = DiagramType::XyChart;
        parseXyChart(trimmed, i, diagram);
    } else if (type == u"quadrantchart") {
        diagram.type = DiagramType::Quadrant;
        parseQuadrant(trimmed, i, diagram);
    }
    return diagram;
}

} // namespace mermaid
