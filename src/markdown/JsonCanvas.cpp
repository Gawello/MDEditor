#include "markdown/JsonCanvas.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cmath>
#include <random>
#include <string>

namespace json {

Value Value::fromString(std::u16string text)
{
    Value v;
    v.type = Type::String;
    v.string = std::move(text);
    return v;
}

Value Value::fromNumber(double number)
{
    Value v;
    v.type = Type::Number;
    v.number = number;
    return v;
}

const Value *Value::find(std::u16string_view key) const
{
    for (const auto &[k, v] : object) {
        if (k == key)
            return &v;
    }
    return nullptr;
}

Value *Value::find(std::u16string_view key)
{
    for (auto &[k, v] : object) {
        if (k == key)
            return &v;
    }
    return nullptr;
}

namespace {

class Parser {
public:
    explicit Parser(std::u16string_view text)
        : m_text(text)
    {
    }

    std::optional<Value> document(std::u16string *error)
    {
        std::optional<Value> v = value();
        skipSpace();
        if (v && m_at != m_text.size())
            fail(u"text after the end");
        if (!m_error.empty()) {
            if (error)
                *error = m_error + u" at character " + number(m_at + 1);
            return std::nullopt;
        }
        return v;
    }

private:
    static std::u16string number(size_t n)
    {
        const std::string digits = std::to_string(n);
        return std::u16string(digits.begin(), digits.end());
    }

    void fail(std::u16string_view what)
    {
        if (m_error.empty())
            m_error = std::u16string(what);
    }

    void skipSpace()
    {
        while (m_at < m_text.size()
               && (m_text[m_at] == u' ' || m_text[m_at] == u'\t' || m_text[m_at] == u'\n' || m_text[m_at] == u'\r'))
            ++m_at;
    }

    bool literal(std::u16string_view word)
    {
        if (m_text.substr(m_at, word.size()) != word)
            return false;
        m_at += word.size();
        return true;
    }

    std::optional<Value> value()
    {
        if (++m_depth > 200) {
            fail(u"nested too deeply");
            return std::nullopt;
        }
        skipSpace();
        std::optional<Value> result;
        if (m_at >= m_text.size()) {
            fail(u"unexpected end");
        } else if (m_text[m_at] == u'{') {
            result = object();
        } else if (m_text[m_at] == u'[') {
            result = array();
        } else if (m_text[m_at] == u'"') {
            if (auto s = string())
                result = Value::fromString(std::move(*s));
        } else if (literal(u"true") || literal(u"false")) {
            Value v;
            v.type = Value::Type::Bool;
            v.boolean = m_text[m_at - 2] == u'u'; // tr*u*e
            result = v;
        } else if (literal(u"null")) {
            result = Value();
        } else {
            result = numberValue();
        }
        --m_depth;
        return m_error.empty() ? result : std::nullopt;
    }

    std::optional<Value> numberValue()
    {
        const size_t start = m_at;
        while (m_at < m_text.size()
               && ((m_text[m_at] >= u'0' && m_text[m_at] <= u'9') || m_text[m_at] == u'-' || m_text[m_at] == u'+'
                   || m_text[m_at] == u'.' || m_text[m_at] == u'e' || m_text[m_at] == u'E'))
            ++m_at;
        const std::string ascii(m_text.begin() + std::ptrdiff_t(start), m_text.begin() + std::ptrdiff_t(m_at));
        double number = 0;
        const auto [end, ec] = std::from_chars(ascii.data(), ascii.data() + ascii.size(), number);
        if (ascii.empty() || ec != std::errc() || end != ascii.data() + ascii.size()) {
            m_at = start;
            fail(u"unexpected character");
            return std::nullopt;
        }
        return Value::fromNumber(number);
    }

    int hex4()
    {
        if (m_at + 4 > m_text.size())
            return -1;
        int code = 0;
        for (int i = 0; i < 4; ++i) {
            const char16_t c = m_text[m_at++];
            code <<= 4;
            if (c >= u'0' && c <= u'9')
                code |= c - u'0';
            else if (c >= u'a' && c <= u'f')
                code |= c - u'a' + 10;
            else if (c >= u'A' && c <= u'F')
                code |= c - u'A' + 10;
            else
                return -1;
        }
        return code;
    }

    std::optional<std::u16string> string()
    {
        ++m_at; // the opening quote
        std::u16string result;
        while (m_at < m_text.size()) {
            const char16_t c = m_text[m_at++];
            if (c == u'"')
                return result;
            if (c != u'\\') {
                result += c;
                continue;
            }
            if (m_at >= m_text.size())
                break;
            const char16_t e = m_text[m_at++];
            switch (e) {
            case u'"': result += u'"'; break;
            case u'\\': result += u'\\'; break;
            case u'/': result += u'/'; break;
            case u'b': result += u'\b'; break;
            case u'f': result += u'\f'; break;
            case u'n': result += u'\n'; break;
            case u'r': result += u'\r'; break;
            case u't': result += u'\t'; break;
            case u'u': {
                const int code = hex4();
                if (code < 0) {
                    fail(u"bad \\u escape");
                    return std::nullopt;
                }
                result += char16_t(code); // surrogate pairs arrive as two escapes: UTF-16 already
                break;
            }
            default:
                fail(u"bad escape");
                return std::nullopt;
            }
        }
        fail(u"unterminated string");
        return std::nullopt;
    }

    std::optional<Value> array()
    {
        ++m_at;
        Value v;
        v.type = Value::Type::Array;
        skipSpace();
        if (m_at < m_text.size() && m_text[m_at] == u']') {
            ++m_at;
            return v;
        }
        for (;;) {
            std::optional<Value> item = value();
            if (!item)
                return std::nullopt;
            v.array.push_back(std::move(*item));
            skipSpace();
            if (m_at < m_text.size() && m_text[m_at] == u',') {
                ++m_at;
                continue;
            }
            if (m_at < m_text.size() && m_text[m_at] == u']') {
                ++m_at;
                return v;
            }
            fail(u"expected , or ]");
            return std::nullopt;
        }
    }

    std::optional<Value> object()
    {
        ++m_at;
        Value v;
        v.type = Value::Type::Object;
        skipSpace();
        if (m_at < m_text.size() && m_text[m_at] == u'}') {
            ++m_at;
            return v;
        }
        for (;;) {
            skipSpace();
            if (m_at >= m_text.size() || m_text[m_at] != u'"') {
                fail(u"expected a key");
                return std::nullopt;
            }
            std::optional<std::u16string> key = string();
            if (!key)
                return std::nullopt;
            skipSpace();
            if (m_at >= m_text.size() || m_text[m_at] != u':') {
                fail(u"expected :");
                return std::nullopt;
            }
            ++m_at;
            std::optional<Value> item = value();
            if (!item)
                return std::nullopt;
            v.object.emplace_back(std::move(*key), std::move(*item));
            skipSpace();
            if (m_at < m_text.size() && m_text[m_at] == u',') {
                ++m_at;
                continue;
            }
            if (m_at < m_text.size() && m_text[m_at] == u'}') {
                ++m_at;
                return v;
            }
            fail(u"expected , or }");
            return std::nullopt;
        }
    }

    std::u16string_view m_text;
    size_t m_at = 0;
    int m_depth = 0;
    std::u16string m_error;
};

void writeString(std::u16string &out, std::u16string_view text)
{
    out += u'"';
    for (const char16_t c : text) {
        switch (c) {
        case u'"': out += u"\\\""; break;
        case u'\\': out += u"\\\\"; break;
        case u'\n': out += u"\\n"; break;
        case u'\r': out += u"\\r"; break;
        case u'\t': out += u"\\t"; break;
        case u'\b': out += u"\\b"; break;
        case u'\f': out += u"\\f"; break;
        default:
            if (c < 0x20) {
                static const char16_t digits[] = u"0123456789abcdef";
                out += u"\\u00";
                out += digits[c >> 4];
                out += digits[c & 15];
            } else {
                out += c;
            }
        }
    }
    out += u'"';
}

void writeNumber(std::u16string &out, double number)
{
    if (!std::isfinite(number)) {
        out += u"0";
        return;
    }
    char buffer[64];
    std::to_chars_result result;
    if (number == std::floor(number) && std::abs(number) < 1e15)
        result = std::to_chars(buffer, buffer + sizeof buffer, static_cast<long long>(number));
    else
        result = std::to_chars(buffer, buffer + sizeof buffer, number);
    out.append(buffer, result.ptr);
}

void writeValue(std::u16string &out, const Value &value)
{
    switch (value.type) {
    case Value::Type::Null:
        out += u"null";
        break;
    case Value::Type::Bool:
        out += value.boolean ? u"true" : u"false";
        break;
    case Value::Type::Number:
        writeNumber(out, value.number);
        break;
    case Value::Type::String:
        writeString(out, value.string);
        break;
    case Value::Type::Array:
        out += u'[';
        for (size_t i = 0; i < value.array.size(); ++i) {
            if (i)
                out += u',';
            writeValue(out, value.array[i]);
        }
        out += u']';
        break;
    case Value::Type::Object:
        out += u'{';
        for (size_t i = 0; i < value.object.size(); ++i) {
            if (i)
                out += u',';
            writeString(out, value.object[i].first);
            out += u':';
            writeValue(out, value.object[i].second);
        }
        out += u'}';
        break;
    }
}

} // namespace

std::optional<Value> parse(std::u16string_view text, std::u16string *error)
{
    return Parser(text).document(error);
}

std::u16string write(const Value &value)
{
    std::u16string out;
    writeValue(out, value);
    return out;
}

} // namespace json

namespace canvas {

namespace {

using json::Value;

std::u16string stringField(const json::Object &fields, std::u16string_view key)
{
    for (const auto &[k, v] : fields) {
        if (k == key && v.type == Value::Type::String)
            return v.string;
    }
    return {};
}

double numberField(const json::Object &fields, std::u16string_view key, double fallback)
{
    for (const auto &[k, v] : fields) {
        if (k == key && v.type == Value::Type::Number)
            return v.number;
    }
    return fallback;
}

// The node's or edge's keys: the ones it was read with, in their order, with the current values; then the known
// ones it didn't have, in Obsidian's order. Empty optional strings are left out.
using Known = std::vector<std::pair<std::u16string_view, std::optional<Value>>>;

json::Object merge(const json::Object &read, const Known &known)
{
    json::Object out;
    const auto knownValue = [&](std::u16string_view key) -> const std::optional<Value> * {
        for (const auto &[k, v] : known) {
            if (k == key)
                return &v;
        }
        return nullptr;
    };
    for (const auto &[key, value] : read) {
        if (const std::optional<Value> *current = knownValue(key)) {
            if (*current)
                out.emplace_back(key, **current);
        } else {
            out.emplace_back(key, value);
        }
    }
    for (const auto &[key, value] : known) {
        const bool present = std::any_of(read.begin(), read.end(), [&](const auto &field) { return field.first == key; });
        if (!present && value)
            out.emplace_back(std::u16string(key), *value);
    }
    return out;
}

std::optional<Value> text(const std::u16string &value, bool always = false)
{
    if (value.empty() && !always)
        return std::nullopt;
    return Value::fromString(value);
}

json::Object nodeFields(const Node &n)
{
    const bool isText = n.type == u"text";
    const bool isFile = n.type == u"file";
    return merge(n.fields, {
                               {u"id", text(n.id, true)},
                               {u"type", text(n.type, true)},
                               {u"text", isText ? text(n.text, true) : text(n.text)},
                               {u"file", isFile ? text(n.file, true) : text(n.file)},
                               {u"subpath", text(n.subpath)},
                               {u"url", text(n.url)},
                               {u"label", text(n.label)},
                               {u"background", text(n.background)},
                               {u"backgroundStyle", text(n.backgroundStyle)},
                               {u"x", Value::fromNumber(n.x)},
                               {u"y", Value::fromNumber(n.y)},
                               {u"width", Value::fromNumber(n.width)},
                               {u"height", Value::fromNumber(n.height)},
                               {u"color", text(n.color)},
                           });
}

json::Object edgeFields(const Edge &e)
{
    return merge(e.fields, {
                               {u"id", text(e.id, true)},
                               {u"fromNode", text(e.fromNode, true)},
                               {u"fromSide", text(e.fromSide)},
                               {u"fromEnd", text(e.fromEnd)},
                               {u"toNode", text(e.toNode, true)},
                               {u"toSide", text(e.toSide)},
                               {u"toEnd", text(e.toEnd)},
                               {u"color", text(e.color)},
                               {u"label", text(e.label)},
                           });
}

void writeList(std::u16string &out, std::u16string_view key, const std::vector<json::Object> &items)
{
    out += u"\t\"";
    out += key;
    out += u"\":[";
    for (size_t i = 0; i < items.size(); ++i) {
        out += i ? u",\n\t\t" : u"\n\t\t";
        Value v;
        v.type = Value::Type::Object;
        v.object = items[i];
        out += json::write(v);
    }
    if (!items.empty())
        out += u"\n\t";
    out += u']';
}

} // namespace

Node *Canvas::node(std::u16string_view id)
{
    const int i = nodeIndex(id);
    return i < 0 ? nullptr : &nodes[size_t(i)];
}

const Node *Canvas::node(std::u16string_view id) const
{
    const int i = nodeIndex(id);
    return i < 0 ? nullptr : &nodes[size_t(i)];
}

int Canvas::nodeIndex(std::u16string_view id) const
{
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].id == id)
            return int(i);
    }
    return -1;
}

void Canvas::removeNode(std::u16string_view id)
{
    const std::u16string key(id);
    std::erase_if(nodes, [&](const Node &n) { return n.id == key; });
    std::erase_if(edges, [&](const Edge &e) { return e.fromNode == key || e.toNode == key; });
}

std::optional<Canvas> parse(std::u16string_view source, std::u16string *error)
{
    Canvas canvas;
    size_t first = source.find_first_not_of(u" \t\r\n");
    if (first == std::u16string_view::npos)
        return canvas;
    std::optional<Value> root = json::parse(source, error);
    if (!root)
        return std::nullopt;
    if (root->type != Value::Type::Object) {
        if (error)
            *error = u"not a JSON object";
        return std::nullopt;
    }
    canvas.fields = root->object;
    if (const Value *nodes = root->find(u"nodes"); nodes && nodes->type == Value::Type::Array) {
        for (const Value &item : nodes->array) {
            if (item.type != Value::Type::Object)
                continue;
            Node n;
            n.fields = item.object;
            n.id = stringField(item.object, u"id");
            n.type = stringField(item.object, u"type");
            n.x = numberField(item.object, u"x", 0);
            n.y = numberField(item.object, u"y", 0);
            n.width = numberField(item.object, u"width", 250);
            n.height = numberField(item.object, u"height", 60);
            n.color = stringField(item.object, u"color");
            n.text = stringField(item.object, u"text");
            n.file = stringField(item.object, u"file");
            n.subpath = stringField(item.object, u"subpath");
            n.url = stringField(item.object, u"url");
            n.label = stringField(item.object, u"label");
            n.background = stringField(item.object, u"background");
            n.backgroundStyle = stringField(item.object, u"backgroundStyle");
            if (n.id.empty())
                n.id = newId(canvas);
            canvas.nodes.push_back(std::move(n));
        }
    }
    if (const Value *edges = root->find(u"edges"); edges && edges->type == Value::Type::Array) {
        for (const Value &item : edges->array) {
            if (item.type != Value::Type::Object)
                continue;
            Edge e;
            e.fields = item.object;
            e.id = stringField(item.object, u"id");
            e.fromNode = stringField(item.object, u"fromNode");
            e.fromSide = stringField(item.object, u"fromSide");
            e.fromEnd = stringField(item.object, u"fromEnd");
            e.toNode = stringField(item.object, u"toNode");
            e.toSide = stringField(item.object, u"toSide");
            e.toEnd = stringField(item.object, u"toEnd");
            e.color = stringField(item.object, u"color");
            e.label = stringField(item.object, u"label");
            canvas.edges.push_back(std::move(e));
        }
    }
    return canvas;
}

std::u16string write(const Canvas &canvas)
{
    std::vector<json::Object> nodes, edges;
    for (const Node &n : canvas.nodes)
        nodes.push_back(nodeFields(n));
    for (const Edge &e : canvas.edges)
        edges.push_back(edgeFields(e));

    // Top-level keys in the file's order; nodes and edges first in a new file.
    json::Object top = canvas.fields;
    for (std::u16string_view key : {std::u16string_view(u"edges"), std::u16string_view(u"nodes")}) {
        if (std::none_of(top.begin(), top.end(), [&](const auto &f) { return f.first == key; }))
            top.insert(top.begin(), {std::u16string(key), Value()});
    }
    std::u16string out = u"{\n";
    for (size_t i = 0; i < top.size(); ++i) {
        if (top[i].first == u"nodes") {
            writeList(out, u"nodes", nodes);
        } else if (top[i].first == u"edges") {
            writeList(out, u"edges", edges);
        } else {
            out += u"\t";
            Value key = Value::fromString(top[i].first);
            out += json::write(key);
            out += u':';
            out += json::write(top[i].second);
        }
        out += i + 1 < top.size() ? u",\n" : u"\n";
    }
    out += u'}';
    return out;
}

std::u16string newId(const Canvas &canvas)
{
    static std::mt19937_64 random{std::random_device{}()};
    static const char16_t digits[] = u"0123456789abcdef";
    for (;;) {
        std::uint64_t bits = random();
        std::u16string id;
        for (int i = 0; i < 16; ++i, bits >>= 4)
            id += digits[bits & 15];
        const bool used = canvas.nodeIndex(id) >= 0
            || std::any_of(canvas.edges.begin(), canvas.edges.end(), [&](const Edge &e) { return e.id == id; });
        if (!used)
            return id;
    }
}

} // namespace canvas
