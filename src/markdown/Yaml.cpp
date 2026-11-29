#include "markdown/Yaml.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <string>
#include <vector>

namespace yaml {

using json::Value;

namespace {

struct Line {
    int indent = 0;
    std::u16string text; // without the indentation and a trailing comment
    std::u16string raw;  // the whole line, for block scalars
    int number = 0;
};

bool isSpace(char16_t c)
{
    return c == u' ' || c == u'\t';
}

std::u16string trimmed(std::u16string_view text)
{
    size_t start = 0;
    while (start < text.size() && isSpace(text[start]))
        ++start;
    size_t end = text.size();
    while (end > start && (isSpace(text[end - 1]) || text[end - 1] == u'\r'))
        --end;
    return std::u16string(text.substr(start, end - start));
}

// A comment starts at " #" outside quotes.
std::u16string withoutComment(std::u16string_view text)
{
    char16_t quote = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        const char16_t c = text[i];
        if (quote) {
            if (c == quote) {
                if (quote == u'\'' && i + 1 < text.size() && text[i + 1] == u'\'')
                    ++i;
                else
                    quote = 0;
            } else if (c == u'\\' && quote == u'"') {
                ++i;
            }
            continue;
        }
        if ((c == u'"' || c == u'\'') && (i == 0 || isSpace(text[i - 1]) || text[i - 1] == u'[' || text[i - 1] == u'{'
                                          || text[i - 1] == u',' || text[i - 1] == u':' || text[i - 1] == u'-'))
            quote = c;
        else if (c == u'#' && (i == 0 || isSpace(text[i - 1])))
            return trimmed(text.substr(0, i));
    }
    return trimmed(text);
}

bool looksNumeric(std::u16string_view text, double *number)
{
    if (text.empty())
        return false;
    std::string ascii;
    for (char16_t c : text) {
        if (c > 0x7f)
            return false;
        if (c != u'_')
            ascii += char(c);
    }
    if (ascii == ".inf" || ascii == "+.inf") {
        *number = HUGE_VAL;
        return true;
    }
    if (ascii == "-.inf") {
        *number = -HUGE_VAL;
        return true;
    }
    const char *begin = ascii.data();
    if (*begin == '+')
        ++begin;
    const auto [end, ec] = std::from_chars(begin, ascii.data() + ascii.size(), *number);
    return ec == std::errc() && end == ascii.data() + ascii.size()
        && std::any_of(ascii.begin(), ascii.end(), [](char c) { return c >= '0' && c <= '9'; });
}

Value plainScalar(std::u16string_view text)
{
    const std::u16string t = trimmed(text);
    if (t.empty() || t == u"~" || t == u"null" || t == u"Null" || t == u"NULL")
        return Value();
    if (t == u"true" || t == u"True" || t == u"TRUE" || t == u"false" || t == u"False" || t == u"FALSE") {
        Value v;
        v.type = Value::Type::Bool;
        v.boolean = t[0] == u't' || t[0] == u'T';
        return v;
    }
    double number = 0;
    if (looksNumeric(t, &number))
        return Value::fromNumber(number);
    return Value::fromString(t);
}

class Parser {
public:
    explicit Parser(std::u16string_view text)
    {
        int number = 0;
        size_t start = 0;
        while (start <= text.size()) {
            size_t end = text.find(u'\n', start);
            if (end == std::u16string_view::npos)
                end = text.size();
            std::u16string_view raw = text.substr(start, end - start);
            if (!raw.empty() && raw.back() == u'\r')
                raw.remove_suffix(1);
            ++number;
            Line line;
            line.raw = std::u16string(raw);
            line.number = number;
            while (size_t(line.indent) < raw.size() && raw[size_t(line.indent)] == u' ')
                ++line.indent;
            line.text = withoutComment(raw.substr(size_t(line.indent)));
            m_all.push_back(line);
            if (end == text.size())
                break;
            start = end + 1;
        }
    }

    std::optional<Value> document(std::u16string *error)
    {
        m_at = next(0);
        Value result;
        if (m_at < m_all.size()) {
            if (m_all[m_at].text == u"---")
                m_at = next(m_at + 1);
            if (m_at < m_all.size())
                result = node(m_all[m_at].indent);
        }
        if (m_error.empty() && m_at < m_all.size() && m_all[m_at].text != u"..." && m_all[m_at].text != u"---")
            fail(u"unexpected indentation");
        if (!m_error.empty()) {
            if (error)
                *error = m_error;
            return std::nullopt;
        }
        return result;
    }

private:
    void fail(const std::u16string &message)
    {
        if (!m_error.empty())
            return;
        const std::string line = std::to_string(m_at < m_all.size() ? m_all[m_at].number : int(m_all.size()));
        m_error = message + u" (line " + std::u16string(line.begin(), line.end()) + u")";
    }

    // The next line with content, from `i`.
    size_t next(size_t i) const
    {
        while (i < m_all.size() && m_all[i].text.empty())
            ++i;
        return i;
    }

    static bool isSequenceItem(std::u16string_view text)
    {
        return text == u"-" || (text.size() >= 2 && text[0] == u'-' && isSpace(text[1]));
    }

    // "key: value" or "key:"; the key and where the value starts.
    static bool mapEntry(std::u16string_view text, std::u16string *key, std::u16string *rest)
    {
        size_t colon = std::u16string_view::npos;
        if (!text.empty() && (text[0] == u'"' || text[0] == u'\'')) {
            const char16_t quote = text[0];
            size_t i = 1;
            for (; i < text.size(); ++i) {
                if (text[i] == u'\\' && quote == u'"') {
                    ++i;
                } else if (text[i] == quote) {
                    if (quote == u'\'' && i + 1 < text.size() && text[i + 1] == u'\'')
                        ++i;
                    else
                        break;
                }
            }
            size_t after = i + 1;
            while (after < text.size() && isSpace(text[after]))
                ++after;
            if (after >= text.size() || text[after] != u':')
                return false;
            colon = after;
            if (key)
                *key = quotedScalar(text.substr(0, i + 1)).string;
        } else {
            if (!text.empty() && (text[0] == u'[' || text[0] == u'{'))
                return false;
            char16_t quote = 0;
            int depth = 0;
            for (size_t i = 0; i < text.size(); ++i) {
                const char16_t c = text[i];
                if (quote) {
                    if (c == quote)
                        quote = 0;
                    continue;
                }
                if (c == u'"' || c == u'\'')
                    quote = c;
                else if (c == u'(' || c == u'[' || c == u'{')
                    ++depth;
                else if ((c == u')' || c == u']' || c == u'}') && depth > 0)
                    --depth;
                else if (c == u':' && depth == 0 && (i + 1 == text.size() || isSpace(text[i + 1]))) {
                    colon = i;
                    break;
                }
            }
            if (colon == std::u16string_view::npos || colon == 0)
                return false;
            if (key)
                *key = trimmed(text.substr(0, colon));
        }
        if (rest)
            *rest = trimmed(text.substr(colon + 1));
        return true;
    }

    static Value quotedScalar(std::u16string_view text)
    {
        std::u16string out;
        const char16_t quote = text[0];
        for (size_t i = 1; i < text.size(); ++i) {
            const char16_t c = text[i];
            if (quote == u'\'') {
                if (c == u'\'') {
                    if (i + 1 < text.size() && text[i + 1] == u'\'') {
                        out += u'\'';
                        ++i;
                        continue;
                    }
                    break;
                }
                out += c;
                continue;
            }
            if (c == u'"')
                break;
            if (c != u'\\' || i + 1 >= text.size()) {
                out += c;
                continue;
            }
            const char16_t e = text[++i];
            switch (e) {
            case u'n': out += u'\n'; break;
            case u't': out += u'\t'; break;
            case u'r': out += u'\r'; break;
            case u'0': out += u'\0'; break;
            case u'u':
                if (i + 4 < text.size()) {
                    int code = 0;
                    for (int k = 1; k <= 4; ++k) {
                        const char16_t h = text[i + size_t(k)];
                        code = code * 16
                            + (h >= u'0' && h <= u'9' ? h - u'0' : h >= u'a' && h <= u'f' ? h - u'a' + 10 : h - u'A' + 10);
                    }
                    out += char16_t(code);
                    i += 4;
                }
                break;
            default: out += e; break;
            }
        }
        return Value::fromString(out);
    }

    // Flow collections: [a, b], {k: v}, nested.
    Value flow(std::u16string_view text, size_t &at)
    {
        const auto skip = [&] {
            while (at < text.size() && isSpace(text[at]))
                ++at;
        };
        const auto scalarUntil = [&](std::u16string_view stops) {
            skip();
            if (at < text.size() && (text[at] == u'[' || text[at] == u'{'))
                return flow(text, at);
            if (at < text.size() && (text[at] == u'"' || text[at] == u'\'')) {
                const char16_t quote = text[at];
                size_t end = at + 1;
                while (end < text.size() && text[end] != quote) {
                    if (text[end] == u'\\' && quote == u'"')
                        ++end;
                    ++end;
                }
                const Value v = quotedScalar(text.substr(at, end + 1 - at));
                at = std::min(text.size(), end + 1);
                skip();
                return v;
            }
            const size_t start = at;
            int depth = 0;
            while (at < text.size() && !(depth == 0 && stops.find(text[at]) != std::u16string_view::npos)) {
                if (text[at] == u'(')
                    ++depth;
                else if (text[at] == u')' && depth > 0)
                    --depth;
                ++at;
            }
            return plainScalar(text.substr(start, at - start));
        };
        Value v;
        const bool isList = text[at] == u'[';
        v.type = isList ? Value::Type::Array : Value::Type::Object;
        ++at;
        skip();
        const char16_t close = isList ? u']' : u'}';
        while (at < text.size() && text[at] != close) {
            if (isList) {
                v.array.push_back(scalarUntil(u",]"));
            } else {
                const Value key = scalarUntil(u":,}");
                Value value;
                if (at < text.size() && text[at] == u':') {
                    ++at;
                    value = scalarUntil(u",}");
                }
                v.object.emplace_back(key.type == Value::Type::String ? key.string : json::write(key), value);
            }
            skip();
            if (at < text.size() && text[at] == u',')
                ++at;
            skip();
        }
        if (at >= text.size())
            fail(u"unclosed flow collection");
        else
            ++at;
        return v;
    }

    Value scalar(const std::u16string &text, int indent)
    {
        if (text.empty())
            return Value();
        if (text[0] == u'"' || text[0] == u'\'')
            return quotedScalar(text);
        if (text[0] == u'[' || text[0] == u'{') {
            size_t at = 0;
            return flow(text, at);
        }
        if (text[0] == u'|' || text[0] == u'>')
            return block(text[0] == u'>', text.find(u'-') != std::u16string::npos, indent);
        // A plain scalar may continue on more indented lines.
        std::u16string joined = text;
        while (true) {
            const size_t n = next(m_at);
            if (n >= m_all.size() || m_all[n].indent <= indent || isSequenceItem(m_all[n].text)
                || mapEntry(m_all[n].text, nullptr, nullptr))
                break;
            joined += u' ' + m_all[n].text;
            m_at = n + 1;
        }
        return plainScalar(joined);
    }

    // | and > blocks: the more indented lines after the current one.
    Value block(bool folded, bool strip, int parentIndent)
    {
        std::vector<std::u16string> lines;
        int blockIndent = -1;
        while (m_at < m_all.size()) {
            const Line &line = m_all[m_at];
            const bool blank = trimmed(line.raw).empty();
            if (!blank && line.indent <= parentIndent)
                break;
            if (!blank && blockIndent < 0)
                blockIndent = line.indent;
            lines.push_back(blank ? std::u16string() : line.raw.substr(size_t(std::min(line.indent, blockIndent))));
            ++m_at;
        }
        while (!lines.empty() && lines.back().empty())
            lines.pop_back();
        std::u16string out;
        for (size_t i = 0; i < lines.size(); ++i) {
            if (i > 0)
                out += folded && !lines[i].empty() && !lines[i - 1].empty() ? u" " : u"\n";
            out += lines[i];
        }
        if (!strip && !lines.empty())
            out += u'\n';
        return Value::fromString(out);
    }

    Value node(int indent)
    {
        m_at = next(m_at);
        if (m_at >= m_all.size())
            return Value();
        const Line &line = m_all[m_at];
        if (isSequenceItem(line.text))
            return sequence(line.indent);
        if (mapEntry(line.text, nullptr, nullptr))
            return mapping(line.indent);
        const std::u16string text = line.text;
        ++m_at;
        return scalar(text, indent - 1);
    }

    Value sequence(int indent)
    {
        Value v;
        v.type = Value::Type::Array;
        while (m_error.empty()) {
            m_at = next(m_at);
            if (m_at >= m_all.size() || m_all[m_at].indent != indent || !isSequenceItem(m_all[m_at].text))
                break;
            Line &line = m_all[m_at];
            const std::u16string rest = trimmed(std::u16string_view(line.text).substr(1));
            if (rest.empty()) {
                ++m_at;
                const size_t n = next(m_at);
                v.array.push_back(n < m_all.size() && m_all[n].indent > indent ? node(m_all[n].indent) : Value());
                continue;
            }
            if (isSequenceItem(rest) || mapEntry(rest, nullptr, nullptr)) {
                // "- key: value": a mapping whose first key shares the dash's line.
                const size_t offset = line.text.size() - rest.size();
                line.indent += int(offset);
                line.text = rest;
                v.array.push_back(node(line.indent));
                continue;
            }
            ++m_at;
            v.array.push_back(scalar(rest, indent));
        }
        return v;
    }

    Value mapping(int indent)
    {
        Value v;
        v.type = Value::Type::Object;
        while (m_error.empty()) {
            m_at = next(m_at);
            if (m_at >= m_all.size() || m_all[m_at].indent != indent)
                break;
            std::u16string key, rest;
            if (!mapEntry(m_all[m_at].text, &key, &rest)) {
                if (isSequenceItem(m_all[m_at].text))
                    break;
                fail(u"expected \"key: value\"");
                break;
            }
            ++m_at;
            Value value;
            if (rest.empty()) {
                const size_t n = next(m_at);
                if (n < m_all.size() && (m_all[n].indent > indent
                                         || (m_all[n].indent == indent && isSequenceItem(m_all[n].text))))
                    value = node(m_all[n].indent);
            } else {
                value = scalar(rest, indent);
            }
            if (std::any_of(v.object.begin(), v.object.end(), [&](const auto &e) { return e.first == key; })) {
                fail(u"duplicate key \"" + key + u"\"");
                break;
            }
            v.object.emplace_back(std::move(key), std::move(value));
        }
        return v;
    }

    std::vector<Line> m_all;
    size_t m_at = 0;
    std::u16string m_error;
};

// --- Writing ---

bool needsQuotes(std::u16string_view text)
{
    if (text.empty())
        return true;
    if (isSpace(text.front()) || isSpace(text.back()))
        return true;
    static const std::u16string_view indicators = u"?:,[]{}#&*!|>'\"%@`";
    if (indicators.find(text[0]) != std::u16string_view::npos)
        return true;
    if (text[0] == u'-' && (text.size() == 1 || isSpace(text[1])))
        return true;
    if (text.find(u": ") != std::u16string_view::npos || text.find(u" #") != std::u16string_view::npos
        || text.back() == u':' || text.find(u'\n') != std::u16string_view::npos || text.find(u'\t') != std::u16string_view::npos)
        return true;
    const Value read = plainScalar(text);
    return read.type != Value::Type::String;
}

std::u16string scalarText(const Value &value)
{
    switch (value.type) {
    case Value::Type::Null:
        return u"null";
    case Value::Type::Bool:
        return value.boolean ? u"true" : u"false";
    case Value::Type::Number:
        return json::write(value);
    case Value::Type::String: {
        const std::u16string &s = value.string;
        if (!needsQuotes(s))
            return s;
        if (s.find(u'\n') != std::u16string::npos || s.find(u'\t') != std::u16string::npos)
            return json::write(value); // double quotes with escapes
        std::u16string out = u"'";
        for (char16_t c : s) {
            out += c;
            if (c == u'\'')
                out += u'\'';
        }
        return out + u'\'';
    }
    default:
        return {};
    }
}

bool isScalar(const Value &v)
{
    return v.type != Value::Type::Array && v.type != Value::Type::Object;
}

void writeValue(std::u16string &out, const Value &value, int indent, bool afterDash);

void writeEntryValue(std::u16string &out, const Value &value, int indent)
{
    if (isScalar(value)) {
        out += u' ' + scalarText(value) + u'\n';
    } else if (value.type == Value::Type::Array && value.array.empty()) {
        out += u" []\n";
    } else if (value.type == Value::Type::Object && value.object.empty()) {
        out += u" {}\n";
    } else {
        out += u'\n';
        writeValue(out, value, value.type == Value::Type::Array ? indent + 2 : indent + 2, false);
    }
}

// `afterDash`: the first line continues "- " already written.
void writeValue(std::u16string &out, const Value &value, int indent, bool afterDash)
{
    const std::u16string pad(size_t(indent), u' ');
    if (value.type == Value::Type::Object) {
        bool first = true;
        for (const auto &[key, item] : value.object) {
            if (!(first && afterDash))
                out += pad;
            first = false;
            out += scalarText(Value::fromString(key)) + u':';
            writeEntryValue(out, item, indent);
        }
        if (value.object.empty())
            out += afterDash ? u"{}\n" : pad + u"{}\n";
    } else if (value.type == Value::Type::Array) {
        bool first = true;
        for (const Value &item : value.array) {
            if (!(first && afterDash))
                out += pad;
            first = false;
            out += u"- ";
            if (isScalar(item))
                out += scalarText(item) + u'\n';
            else if ((item.type == Value::Type::Array && item.array.empty()) || (item.type == Value::Type::Object && item.object.empty()))
                out += item.type == Value::Type::Array ? u"[]\n" : u"{}\n";
            else
                writeValue(out, item, indent + 2, true);
        }
        if (value.array.empty())
            out += afterDash ? u"[]\n" : pad + u"[]\n";
    } else {
        if (!afterDash)
            out += pad;
        out += scalarText(value) + u'\n';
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
    writeValue(out, value, 0, false);
    return out;
}

} // namespace yaml
