#include "markdown/Frontmatter.h"

#include <algorithm>
#include <optional>

namespace md {

namespace {

bool isSpace(char16_t c)
{
    return c == u' ' || c == u'\t';
}

bool isDigit(char16_t c)
{
    return c >= u'0' && c <= u'9';
}

std::u16string_view trim(std::u16string_view s)
{
    while (!s.empty() && isSpace(s.front()))
        s.remove_prefix(1);
    while (!s.empty() && isSpace(s.back()))
        s.remove_suffix(1);
    return s;
}

std::u16string lower(std::u16string_view s)
{
    std::u16string result(s);
    for (char16_t &c : result) {
        if (c >= u'A' && c <= u'Z')
            c = char16_t(c - u'A' + u'a');
    }
    return result;
}

struct Line {
    size_t start = 0;
    size_t end = 0;  // the end of its text, before "\r\n" / "\n"
    size_t next = 0; // the start of the next line (the text's size for the last one)
};

std::vector<Line> splitAll(std::u16string_view text)
{
    std::vector<Line> lines;
    size_t start = 0;
    while (true) {
        const size_t newline = text.find(u'\n', start);
        if (newline == std::u16string_view::npos) {
            lines.push_back({start, text.size(), text.size()});
            break;
        }
        size_t end = newline;
        if (end > start && text[end - 1] == u'\r')
            --end;
        lines.push_back({start, end, newline + 1});
        start = newline + 1;
    }
    return lines;
}

std::u16string eolOf(std::u16string_view text)
{
    const size_t newline = text.find(u'\n');
    return newline != std::u16string_view::npos && newline > 0 && text[newline - 1] == u'\r' ? u"\r\n" : u"\n";
}

bool isFenceLine(std::u16string_view line, bool closing)
{
    size_t end = line.size();
    while (end > 0 && isSpace(line[end - 1]))
        --end;
    line = line.substr(0, end);
    return line == u"---" || (closing && line == u"...");
}

// "key: value" at the start of a line: the key (unquoted) and where the colon is. Lines starting with spaces,
// '-' or '#' are not keys.
std::optional<std::pair<std::u16string, size_t>> keyOf(std::u16string_view line)
{
    if (line.empty() || isSpace(line[0]) || line[0] == u'#' || line[0] == u'-')
        return std::nullopt;
    if (line[0] == u'"' || line[0] == u'\'') {
        const size_t close = line.find(line[0], 1);
        if (close == std::u16string_view::npos)
            return std::nullopt;
        size_t colon = close + 1;
        while (colon < line.size() && isSpace(line[colon]))
            ++colon;
        if (colon >= line.size() || line[colon] != u':')
            return std::nullopt;
        return std::pair(std::u16string(line.substr(1, close - 1)), colon);
    }
    size_t colon = line.find(u": ");
    const size_t tab = line.find(u":\t");
    colon = std::min(colon, tab);
    const std::u16string_view trimmed = trim(line);
    if (colon == std::u16string_view::npos) {
        if (trimmed.empty() || trimmed.back() != u':')
            return std::nullopt;
        colon = trimmed.size() - 1;
    }
    const std::u16string_view key = trim(line.substr(0, colon));
    if (key.empty())
        return std::nullopt;
    return std::pair(std::u16string(key), colon);
}

// A quoted scalar starting at value[0]: its text and the position after the closing quote.
std::optional<std::pair<std::u16string, size_t>> unquoted(std::u16string_view value)
{
    const char16_t quote = value[0];
    std::u16string result;
    for (size_t i = 1; i < value.size(); ++i) {
        const char16_t c = value[i];
        if (quote == u'"' && c == u'\\' && i + 1 < value.size()) {
            const char16_t escaped = value[++i];
            result += escaped == u'n' ? u'\n' : escaped == u't' ? u'\t' : escaped;
            continue;
        }
        if (c == quote) {
            if (quote == u'\'' && i + 1 < value.size() && value[i + 1] == u'\'') {
                result += u'\'';
                ++i;
                continue;
            }
            return std::pair(result, i + 1);
        }
        result += c;
    }
    return std::nullopt;
}

// A plain or quoted value (no flow collections): its text, or nothing when more follows it than a comment.
std::optional<std::u16string> scalar(std::u16string_view value, bool &quoted)
{
    value = trim(value);
    quoted = false;
    if (value.empty())
        return std::u16string();
    if (value[0] == u'"' || value[0] == u'\'') {
        const auto result = unquoted(value);
        if (!result)
            return std::nullopt;
        const std::u16string_view rest = trim(value.substr(result->second));
        if (!rest.empty() && rest[0] != u'#')
            return std::nullopt;
        quoted = true;
        return result->first;
    }
    if (const size_t comment = value.find(u" #"); comment != std::u16string_view::npos)
        value = trim(value.substr(0, comment));
    return std::u16string(value);
}

// "[a, "b, c"]": the items, or nothing when the list isn't closed on this line.
std::optional<std::vector<std::u16string>> flowList(std::u16string_view value)
{
    value = trim(value);
    std::vector<std::u16string> items;
    size_t i = 1;
    std::u16string current;
    bool any = false;
    const auto finish = [&] {
        bool quoted = false;
        const auto item = scalar(current, quoted);
        if (item && (any || !item->empty() || quoted))
            items.push_back(*item);
        current.clear();
    };
    while (i < value.size()) {
        const char16_t c = value[i];
        if (c == u'"' || c == u'\'') {
            const auto quoted = unquoted(value.substr(i));
            if (!quoted)
                return std::nullopt;
            current += value.substr(i, quoted->second);
            i += quoted->second;
            continue;
        }
        if (c == u'[' || c == u'{')
            return std::nullopt; // nested
        if (c == u',') {
            any = true;
            finish();
            ++i;
            continue;
        }
        if (c == u']') {
            finish();
            const std::u16string_view rest = trim(value.substr(i + 1));
            if (!rest.empty() && rest[0] != u'#')
                return std::nullopt;
            return items;
        }
        current += c;
        ++i;
    }
    return std::nullopt;
}

bool needsQuotes(std::u16string_view key)
{
    return yamlValue(key, true) != key;
}

std::u16string keyText(std::u16string_view key)
{
    return needsQuotes(key) ? yamlValue(key, true) : std::u16string(key);
}

bool sameKey(std::u16string_view a, std::u16string_view b)
{
    return a == b;
}

std::u16string join(const std::vector<std::u16string> &lines, const std::u16string &eol)
{
    std::u16string result;
    for (const std::u16string &line : lines)
        result += line + eol;
    return result;
}

} // namespace

const FrontmatterProperty *Frontmatter::find(std::u16string_view key) const
{
    for (const FrontmatterProperty &property : properties) {
        if (sameKey(property.key, key))
            return &property;
    }
    return nullptr;
}

Frontmatter parseFrontmatter(std::u16string_view text)
{
    Frontmatter result;
    const std::vector<Line> lines = splitAll(text);
    const auto content = [&](size_t i) { return text.substr(lines[i].start, lines[i].end - lines[i].start); };
    if (!isFenceLine(content(0), false))
        return result;
    for (size_t i = 1; i < lines.size(); ++i) {
        if (isFenceLine(content(i), true)) {
            result.closeLine = int(i);
            break;
        }
    }
    if (result.closeLine < 0) {
        result.broken = true;
        return result;
    }
    result.present = true;

    std::vector<int> keyLines;
    for (int i = 1; i < result.closeLine; ++i) {
        if (keyOf(content(size_t(i))))
            keyLines.push_back(i);
    }
    for (size_t k = 0; k < keyLines.size(); ++k) {
        const int line = keyLines[k];
        const int bodyEnd = k + 1 < keyLines.size() ? keyLines[k + 1] : result.closeLine; // exclusive
        const std::u16string_view keyLine = content(size_t(line));
        const auto [key, colon] = *keyOf(keyLine);
        FrontmatterProperty property;
        property.key = key;
        property.line = line;
        property.lastLine = line;
        // The lines below that belong to it: indented or list items (blank lines and comments in between don't).
        std::vector<std::u16string_view> body;
        for (int i = line + 1; i < bodyEnd; ++i) {
            const std::u16string_view text = content(size_t(i));
            const std::u16string_view trimmed = trim(text);
            if (trimmed.empty() || (trimmed[0] == u'#' && !isSpace(text[0])))
                continue;
            if (isSpace(text[0]) || text[0] == u'-') {
                body.push_back(trimmed);
                property.lastLine = i;
            }
        }
        const std::u16string_view rest = trim(keyLine.substr(colon + 1));
        const auto makeComplex = [&] {
            property.complex = true;
            std::u16string raw(rest);
            for (const std::u16string_view line : body)
                raw += (raw.empty() ? u"" : u"\n") + std::u16string(line);
            property.values = {raw};
        };
        if (rest.empty() || rest[0] == u'#') {
            if (body.empty()) {
                property.values = {u""};
            } else if (std::all_of(body.begin(), body.end(), [](std::u16string_view l) {
                           return l[0] == u'-' && (l.size() == 1 || isSpace(l[1]));
                       })) {
                property.list = true;
                for (const std::u16string_view line : body) {
                    const std::u16string_view item = trim(line.substr(1));
                    bool quoted = false;
                    const auto value = scalar(item, quoted);
                    const bool nested = !quoted && !item.empty()
                                        && (item[0] == u'{' || item[0] == u'|' || item[0] == u'>'
                                            || item.find(u": ") != std::u16string_view::npos
                                            || (item[0] == u'-' && (item.size() == 1 || isSpace(item[1]))));
                    if (!value || nested) {
                        property.list = false;
                        property.values.clear();
                        makeComplex();
                        break;
                    }
                    property.values.push_back(*value);
                }
            } else {
                makeComplex();
            }
        } else if (!body.empty()) {
            makeComplex();
        } else if (rest[0] == u'[') {
            if (const auto items = flowList(rest)) {
                property.list = true;
                property.inlineList = true;
                property.values = *items;
            } else {
                makeComplex();
            }
        } else if (rest[0] == u'{' || rest[0] == u'|' || rest[0] == u'>' || rest[0] == u'&' || rest[0] == u'*'
                   || rest[0] == u'!') {
            makeComplex();
        } else if (const auto value = scalar(rest, property.quoted)) {
            property.values = {*value};
        } else {
            makeComplex();
        }
        result.properties.push_back(std::move(property));
    }
    return result;
}

bool isListType(PropertyType type)
{
    return type == PropertyType::List || type == PropertyType::Tags;
}

bool isNumber(std::u16string_view value)
{
    size_t i = 0;
    if (i < value.size() && (value[i] == u'-' || value[i] == u'+'))
        ++i;
    bool digits = false;
    bool dot = false;
    for (; i < value.size(); ++i) {
        if (isDigit(value[i])) {
            digits = true;
        } else if (value[i] == u'.' && !dot) {
            dot = true;
        } else {
            break;
        }
    }
    if (!digits)
        return false;
    if (i < value.size() && (value[i] == u'e' || value[i] == u'E')) {
        ++i;
        if (i < value.size() && (value[i] == u'-' || value[i] == u'+'))
            ++i;
        const size_t start = i;
        while (i < value.size() && isDigit(value[i]))
            ++i;
        if (i == start)
            return false;
    }
    return i == value.size();
}

bool isDate(std::u16string_view value)
{
    if (value.size() != 10 || value[4] != u'-' || value[7] != u'-')
        return false;
    for (const size_t i : {0, 1, 2, 3, 5, 6, 8, 9}) {
        if (!isDigit(value[i]))
            return false;
    }
    const int month = (value[5] - u'0') * 10 + (value[6] - u'0');
    const int day = (value[8] - u'0') * 10 + (value[9] - u'0');
    return month >= 1 && month <= 12 && day >= 1 && day <= 31;
}

bool isDateTime(std::u16string_view value)
{
    if (value.size() < 16 || !isDate(value.substr(0, 10)) || (value[10] != u'T' && value[10] != u' '))
        return false;
    const auto twoDigits = [&](size_t at) { return isDigit(value[at]) && isDigit(value[at + 1]); };
    if (!twoDigits(11) || value[13] != u':' || !twoDigits(14))
        return false;
    if (value.size() == 16)
        return true;
    if (value.size() < 19 || value[16] != u':' || !twoDigits(17))
        return false;
    size_t i = 19;
    if (i < value.size() && value[i] == u'.') {
        ++i;
        while (i < value.size() && isDigit(value[i]))
            ++i;
    }
    if (i < value.size() && value[i] == u'Z')
        ++i;
    return i == value.size();
}

namespace {

bool isBool(std::u16string_view value)
{
    const std::u16string l = lower(value);
    return l == u"true" || l == u"false";
}

// What YAML would read as something else than text.
bool looksTyped(std::u16string_view value)
{
    static constexpr std::u16string_view words[] = {u"true", u"false", u"yes", u"no", u"on", u"off", u"null", u"~", u"y", u"n"};
    const std::u16string l = lower(value);
    return std::find(std::begin(words), std::end(words), l) != std::end(words) || isNumber(value)
           || (value.size() >= 10 && isDate(value.substr(0, 10)));
}

} // namespace

PropertyType inferType(const FrontmatterProperty &property)
{
    const std::u16string key = lower(property.key);
    if (key == u"tags" || key == u"tag")
        return PropertyType::Tags;
    if (key == u"aliases" || key == u"alias" || key == u"cssclasses" || key == u"cssclass")
        return PropertyType::List;
    if (property.list)
        return PropertyType::List;
    if (property.complex || property.quoted || property.values.empty())
        return PropertyType::Text;
    const std::u16string &value = property.values[0];
    if (isBool(value))
        return PropertyType::Checkbox;
    if (isNumber(value))
        return PropertyType::Number;
    if (isDateTime(value))
        return PropertyType::DateTime;
    if (isDate(value))
        return PropertyType::Date;
    return PropertyType::Text;
}

bool fits(PropertyType type, const FrontmatterProperty &property)
{
    if (property.complex)
        return false;
    if (isListType(type))
        return true;
    if (property.list)
        return false;
    const std::u16string value = property.values.empty() ? std::u16string() : property.values[0];
    if (value.empty() || type == PropertyType::Text)
        return true;
    switch (type) {
    case PropertyType::Number:
        return isNumber(value);
    case PropertyType::Checkbox:
        return isBool(value);
    case PropertyType::Date:
        return isDate(value);
    case PropertyType::DateTime:
        return isDateTime(value);
    default:
        return true;
    }
}

std::vector<std::u16string> convertValues(PropertyType type, const FrontmatterProperty &property)
{
    if (property.complex)
        return property.values;
    if (isListType(type)) {
        if (property.list)
            return property.values;
        if (property.values.empty() || property.values[0].empty())
            return {};
        return {property.values[0]};
    }
    if (type == PropertyType::Text) {
        std::u16string text;
        for (const std::u16string &value : property.values)
            text += (text.empty() ? u"" : u", ") + value;
        return {text};
    }
    for (const std::u16string &value : property.values) {
        switch (type) {
        case PropertyType::Checkbox:
            if (isBool(value))
                return {lower(value)};
            break;
        case PropertyType::Number:
            if (isNumber(value))
                return {value};
            break;
        case PropertyType::Date:
            if (isDate(value))
                return {value};
            if (isDateTime(value))
                return {value.substr(0, 10)};
            break;
        case PropertyType::DateTime:
            if (isDateTime(value))
                return {value};
            if (isDate(value))
                return {value + u"T00:00"};
            break;
        default:
            break;
        }
    }
    return {u""};
}

std::u16string yamlValue(std::u16string_view value, bool typed, bool inFlow)
{
    bool quote = value.empty();
    if (!quote) {
        static constexpr std::u16string_view special = u"[]{}#&*!|>'\"%@`,?:";
        const char16_t first = value.front();
        quote = special.find(first) != std::u16string_view::npos
                || (first == u'-' && (value.size() == 1 || isSpace(value[1])))
                || isSpace(first) || isSpace(value.back()) || value.back() == u':'
                || value.find(u": ") != std::u16string_view::npos || value.find(u" #") != std::u16string_view::npos
                || value.find_first_of(u"\n\r\t") != std::u16string_view::npos
                || (inFlow && value.find_first_of(u",[]{}") != std::u16string_view::npos) || (!typed && looksTyped(value));
    }
    if (!quote)
        return std::u16string(value);
    std::u16string result = u"\"";
    for (const char16_t c : value) {
        if (c == u'"' || c == u'\\')
            result += u'\\';
        if (c == u'\n')
            result += u"\\n";
        else if (c == u'\t')
            result += u"\\t";
        else if (c != u'\r')
            result += c;
    }
    return result + u'"';
}

std::u16string setProperty(std::u16string_view text, std::u16string_view key, const std::vector<std::u16string> &values,
                           bool list, bool typed)
{
    const Frontmatter frontmatter = parseFrontmatter(text);
    if (frontmatter.broken)
        return std::u16string(text);
    const std::vector<Line> lines = splitAll(text);
    const auto content = [&](size_t i) { return text.substr(lines[i].start, lines[i].end - lines[i].start); };
    const std::u16string eol = eolOf(text);
    const FrontmatterProperty *existing = frontmatter.find(key);

    // The key as written before, or quoted if needed.
    std::u16string head = existing ? std::u16string(content(size_t(existing->line)).substr(0, keyOf(content(size_t(existing->line)))->second))
                                   : keyText(key);
    while (!head.empty() && isSpace(head.back()))
        head.pop_back();
    head += u':';

    std::vector<std::u16string> written;
    if (list && !values.empty()) {
        if (existing && existing->inlineList) {
            std::u16string line = head + u" [";
            for (size_t i = 0; i < values.size(); ++i)
                line += (i ? u", " : u"") + yamlValue(values[i], typed, true);
            written.push_back(line + u']');
        } else {
            std::u16string indent = u"  ";
            if (existing && existing->list && existing->lastLine > existing->line) {
                for (int i = existing->line + 1; i <= existing->lastLine; ++i) {
                    const std::u16string_view line = content(size_t(i));
                    const size_t dash = line.find(u'-');
                    if (dash != std::u16string_view::npos && trim(line.substr(0, dash)).empty()) {
                        indent = std::u16string(line.substr(0, dash));
                        break;
                    }
                }
            }
            written.push_back(head);
            for (const std::u16string &value : values)
                written.push_back(indent + u"- " + yamlValue(value, typed));
        }
    } else {
        const std::u16string value = values.empty() ? std::u16string() : values[0];
        written.push_back(value.empty() ? head : head + u' ' + yamlValue(value, typed));
    }

    std::u16string result(text);
    if (existing) {
        const size_t from = lines[size_t(existing->line)].start;
        const size_t to = lines[size_t(existing->lastLine)].next;
        result.replace(from, to - from, join(written, eol));
    } else if (frontmatter.present) {
        result.insert(lines[size_t(frontmatter.closeLine)].start, join(written, eol));
    } else {
        result.insert(0, u"---" + eol + join(written, eol) + u"---" + eol);
    }
    return result;
}

std::u16string removeProperty(std::u16string_view text, std::u16string_view key)
{
    const Frontmatter frontmatter = parseFrontmatter(text);
    const FrontmatterProperty *property = frontmatter.find(key);
    if (!property)
        return std::u16string(text);
    const std::vector<Line> lines = splitAll(text);
    std::u16string result(text);
    const size_t from = lines[size_t(property->line)].start;
    result.erase(from, lines[size_t(property->lastLine)].next - from);
    return result;
}

std::u16string renameProperty(std::u16string_view text, std::u16string_view from, std::u16string_view to)
{
    const Frontmatter frontmatter = parseFrontmatter(text);
    const FrontmatterProperty *property = frontmatter.find(from);
    if (!property || trim(to).empty() || (from != to && frontmatter.find(to)))
        return std::u16string(text);
    const std::vector<Line> lines = splitAll(text);
    const Line &line = lines[size_t(property->line)];
    const size_t colon = keyOf(text.substr(line.start, line.end - line.start))->second;
    std::u16string result(text);
    result.replace(line.start, colon, keyText(trim(to)));
    return result;
}

std::u16string sortProperties(std::u16string_view text, bool descending)
{
    const Frontmatter frontmatter = parseFrontmatter(text);
    if (frontmatter.properties.size() < 2)
        return std::u16string(text);
    const std::vector<Line> lines = splitAll(text);
    struct Chunk {
        std::u16string key;
        std::u16string text;
    };
    std::vector<Chunk> chunks;
    const auto &properties = frontmatter.properties;
    for (size_t i = 0; i < properties.size(); ++i) {
        const int last = (i + 1 < properties.size() ? properties[i + 1].line : frontmatter.closeLine) - 1;
        const size_t from = lines[size_t(properties[i].line)].start;
        chunks.push_back({lower(properties[i].key), std::u16string(text.substr(from, lines[size_t(last)].next - from))});
    }
    std::stable_sort(chunks.begin(), chunks.end(), [descending](const Chunk &a, const Chunk &b) {
        return descending ? b.key < a.key : a.key < b.key;
    });
    // The last chunk may lack nothing: every line before the closing one ends with a line break.
    const size_t start = lines[size_t(properties.front().line)].start;
    const size_t end = lines[size_t(frontmatter.closeLine)].start;
    std::u16string middle;
    for (const Chunk &chunk : chunks)
        middle += chunk.text;
    std::u16string result(text);
    result.replace(start, end - start, middle);
    return result;
}

std::u16string clearProperties(std::u16string_view text)
{
    const Frontmatter frontmatter = parseFrontmatter(text);
    if (!frontmatter.present)
        return std::u16string(text);
    const std::vector<Line> lines = splitAll(text);
    return std::u16string(text.substr(lines[size_t(frontmatter.closeLine)].next));
}

std::u16string propertySource(std::u16string_view text, std::u16string_view key)
{
    const Frontmatter frontmatter = parseFrontmatter(text);
    const FrontmatterProperty *property = frontmatter.find(key);
    if (!property)
        return {};
    const std::vector<Line> lines = splitAll(text);
    const size_t from = lines[size_t(property->line)].start;
    return std::u16string(text.substr(from, lines[size_t(property->lastLine)].next - from));
}

std::u16string pasteProperties(std::u16string_view text, std::u16string_view yaml)
{
    std::u16string wrapped = u"---\n" + std::u16string(yaml);
    if (wrapped.back() != u'\n')
        wrapped += u'\n';
    wrapped += u"---\n";
    std::u16string result(text);
    for (const FrontmatterProperty &property : parseFrontmatter(wrapped).properties) {
        if (!property.complex)
            result = setProperty(result, property.key, property.values, property.list, !property.quoted);
    }
    return result;
}

} // namespace md
