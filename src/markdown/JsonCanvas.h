#pragma once

// JSON Canvas (https://jsoncanvas.org), Obsidian's .canvas files, Qt-free. Parsing keeps every key in its order,
// unknown ones included, and writing uses Obsidian's layout (one node or edge per line, tabs), so a canvas edited
// here changes only what was edited.

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace json {

struct Value;
using Object = std::vector<std::pair<std::u16string, Value>>; // in the file's order
using Array = std::vector<Value>;

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0;
    std::u16string string;
    Array array;
    Object object;

    static Value fromString(std::u16string text);
    static Value fromNumber(double number);
    const Value *find(std::u16string_view key) const; // objects
    Value *find(std::u16string_view key);
};

// `error`: what went wrong and where, if it fails.
std::optional<Value> parse(std::u16string_view text, std::u16string *error = nullptr);
std::u16string write(const Value &value); // compact

} // namespace json

namespace canvas {

// "1".."6" are Obsidian's preset colors (red, orange, yellow, green, cyan, purple); anything else is "#rrggbb".
struct Node {
    std::u16string id;
    std::u16string type = u"text"; // text, file, link, group
    double x = 0, y = 0, width = 250, height = 60;
    std::u16string color;
    std::u16string text;    // text cards (Markdown)
    std::u16string file;    // file cards: the path from the vault root (here: the canvas's folder or above)
    std::u16string subpath; // "#Heading"
    std::u16string url;     // link cards
    std::u16string label;   // groups
    std::u16string background, backgroundStyle; // groups
    json::Object fields;    // as read: the order of the keys, and the ones not listed above
};

struct Edge {
    std::u16string id;
    std::u16string fromNode, fromSide, fromEnd; // sides: top, right, bottom, left; ends: none, arrow
    std::u16string toNode, toSide, toEnd;       // toEnd defaults to an arrow, fromEnd to none
    std::u16string color;
    std::u16string label;
    json::Object fields;
};

struct Canvas {
    std::vector<Node> nodes; // drawing order: groups first in Obsidian's files
    std::vector<Edge> edges;
    json::Object fields;     // top-level keys besides nodes and edges

    Node *node(std::u16string_view id);
    const Node *node(std::u16string_view id) const;
    int nodeIndex(std::u16string_view id) const; // -1 if none
    // Removes a node and the edges touching it.
    void removeNode(std::u16string_view id);
};

// An empty text is an empty canvas (Obsidian creates files with "{}").
std::optional<Canvas> parse(std::u16string_view text, std::u16string *error = nullptr);
std::u16string write(const Canvas &canvas);

// A new 16-hex-digit id, like Obsidian's, not used in `canvas`.
std::u16string newId(const Canvas &canvas);

} // namespace canvas
