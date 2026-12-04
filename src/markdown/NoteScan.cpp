#include "markdown/NoteScan.h"

#include "markdown/InlineParser.h"
#include "markdown/LineStyle.h"

#include <algorithm>

namespace md {

namespace {

bool isSpace(char16_t c) { return c == u' ' || c == u'\t'; }

std::u16string_view trim(std::u16string_view s)
{
    while (!s.empty() && isSpace(s.front()))
        s.remove_prefix(1);
    while (!s.empty() && (isSpace(s.back()) || s.back() == u'\r'))
        s.remove_suffix(1);
    return s;
}

std::u16string_view unquote(std::u16string_view s)
{
    s = trim(s);
    if (s.size() >= 2 && (s.front() == u'"' || s.front() == u'\'') && s.back() == s.front())
        s = s.substr(1, s.size() - 2);
    return s;
}

void addTag(std::vector<std::u16string> &tags, std::u16string_view tag)
{
    while (!tag.empty() && tag.front() == u'#')
        tag.remove_prefix(1);
    if (tag.empty())
        return;
    const std::u16string value(tag);
    if (std::find(tags.begin(), tags.end(), value) == tags.end())
        tags.push_back(value);
}

bool hasScheme(std::u16string_view url)
{
    // "https:", "mailto:"; a one-letter scheme is a Windows drive letter.
    const size_t colon = url.find(u':');
    if (colon == std::u16string_view::npos || colon < 2)
        return false;
    for (size_t i = 0; i < colon; ++i) {
        const char16_t c = url[i];
        if (!((c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'+'
              || c == u'-' || c == u'.'))
            return false;
    }
    return true;
}

} // namespace

std::vector<std::u16string_view> splitLines(std::u16string_view text)
{
    std::vector<std::u16string_view> lines;
    size_t start = 0;
    while (true) {
        const size_t end = text.find(u'\n', start);
        std::u16string_view line = text.substr(start, end == std::u16string_view::npos ? std::u16string_view::npos
                                                                                       : end - start);
        if (!line.empty() && line.back() == u'\r')
            line.remove_suffix(1);
        lines.push_back(line);
        if (end == std::u16string_view::npos)
            break;
        start = end + 1;
    }
    return lines;
}

std::vector<std::u16string> propertyList(std::u16string_view value)
{
    std::vector<std::u16string> items;
    value = trim(value);
    if (value.size() >= 2 && value.front() == u'[' && value.back() == u']')
        value = value.substr(1, value.size() - 2);
    size_t start = 0;
    while (start <= value.size()) {
        size_t end = value.find(u',', start);
        if (end == std::u16string_view::npos)
            end = value.size();
        const std::u16string_view item = unquote(value.substr(start, end - start));
        if (!item.empty())
            items.emplace_back(item);
        start = end + 1;
    }
    return items;
}

std::vector<BlockInfo> parseBlocks(const std::vector<std::u16string_view> &lines)
{
    std::vector<BlockInfo> blocks;
    blocks.reserve(lines.size());
    BlockState state;
    for (size_t i = 0; i < lines.size(); ++i) {
        const auto next = i + 1 < lines.size() ? std::optional(lines[i + 1]) : std::nullopt;
        const LineResult result = parseLine(lines[i], state, next, i == 0);
        blocks.push_back(result.info);
        state = result.next;
    }
    return blocks;
}

namespace {

// "text ^id" / "^id": the id is letters, digits and '-' after " ^" at the very end.
bool blockId(std::u16string_view content, BlockId &block)
{
    content = trim(content);
    size_t caret = content.rfind(u'^');
    if (caret == std::u16string_view::npos || caret + 1 == content.size() || (caret > 0 && !isSpace(content[caret - 1])))
        return false;
    for (size_t i = caret + 1; i < content.size(); ++i) {
        const char16_t c = content[i];
        if (!((c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'-'))
            return false;
    }
    block.id = std::u16string(content.substr(caret + 1));
    block.text = std::u16string(trim(content.substr(0, caret)));
    return true;
}

} // namespace

std::vector<NoteFootnote> scanFootnotes(std::u16string_view text)
{
    std::vector<NoteFootnote> notes;
    const std::vector<std::u16string_view> lines = splitLines(text);
    const std::vector<BlockInfo> blocks = parseBlocks(lines);
    const auto find = [&](std::u16string_view label) -> NoteFootnote & {
        for (NoteFootnote &f : notes) {
            if (f.label == label)
                return f;
        }
        notes.push_back({std::u16string(label), {}, -1, {}});
        return notes.back();
    };
    for (size_t i = 0; i < lines.size(); ++i) {
        const BlockType type = blocks[i].type;
        if (type == BlockType::CodeLine || type == BlockType::FenceOpen || type == BlockType::FenceClose || isMathType(type)
            || isFrontmatterType(type))
            continue;
        const size_t start = std::min<size_t>(size_t(blocks[i].contentStart), lines[i].size());
        const std::u16string_view content = lines[i].substr(start);
        const InlineResult inline_ = parseInline(content);
        for (const FootnoteRange &range : inline_.footnotes) {
            if (range.inlineNote) { // ^[text]: defined where it's used, numbered in order
                const std::u16string_view body = content.substr(size_t(range.labelStart), size_t(range.labelEnd - range.labelStart));
                int count = 0;
                for (const NoteFootnote &f : notes)
                    count += f.label.rfind(u"^", 0) == 0;
                const std::string number = std::to_string(count + 1);
                notes.push_back({u"^" + std::u16string(number.begin(), number.end()), std::u16string(body), int(i), {int(i)}});
                continue;
            }
            const std::u16string_view label = content.substr(size_t(range.labelStart), size_t(range.labelEnd - range.labelStart));
            NoteFootnote &note = find(label);
            if (!range.definition) {
                if (note.references.empty() || note.references.back() != int(i))
                    note.references.push_back(int(i));
                continue;
            }
            note.definitionLine = int(i);
            size_t after = size_t(range.end);
            if (after < content.size() && content[after] == u':')
                ++after;
            std::u16string body(trim(content.substr(after)));
            // Indented lines below continue the definition.
            for (size_t j = i + 1; j < lines.size(); ++j) {
                const std::u16string_view next = lines[j];
                if (next.empty() || !(next[0] == u' ' || next[0] == u'\t'))
                    break;
                body += u' ';
                body += trim(next);
            }
            note.text = body;
        }
    }
    return notes;
}

std::u16string deleteFootnote(std::u16string_view text, std::u16string_view label)
{
    const std::vector<std::u16string_view> lines = splitLines(text);
    const std::vector<BlockInfo> blocks = parseBlocks(lines);
    const bool inlineNote = !label.empty() && label[0] == u'^';
    int inlineCount = 0;
    std::u16string result;
    size_t start = 0;
    bool skipping = false; // the definition's indented continuation lines
    for (size_t i = 0; i < lines.size(); ++i) {
        const size_t newline = text.find(u'\n', start);
        const size_t end = newline == std::u16string_view::npos ? text.size() : newline + 1;
        std::u16string line(text.substr(start, end - start));
        start = end;
        if (skipping && !lines[i].empty() && (lines[i][0] == u' ' || lines[i][0] == u'\t'))
            continue;
        skipping = false;
        const BlockType type = blocks[i].type;
        if (type == BlockType::CodeLine || type == BlockType::FenceOpen || type == BlockType::FenceClose || isMathType(type)
            || isFrontmatterType(type)) {
            result += line;
            continue;
        }
        const size_t offset = std::min<size_t>(size_t(blocks[i].contentStart), lines[i].size());
        const InlineResult parsed = parseInline(lines[i].substr(offset));
        bool definition = false;
        std::vector<std::pair<size_t, size_t>> cuts; // removed from the end, so earlier ones keep their positions
        for (const FootnoteRange &range : parsed.footnotes) {
            if (range.inlineNote) {
                const std::string number = std::to_string(++inlineCount);
                if (inlineNote && label.substr(1) == std::u16string(number.begin(), number.end()))
                    cuts.emplace_back(offset + size_t(range.start), size_t(range.end - range.start));
                continue;
            }
            if (inlineNote)
                continue;
            const std::u16string_view name = lines[i].substr(offset + size_t(range.labelStart), size_t(range.labelEnd - range.labelStart));
            if (name != label)
                continue;
            if (range.definition)
                definition = true;
            else
                cuts.emplace_back(offset + size_t(range.start), size_t(range.end - range.start));
        }
        if (definition) {
            skipping = true;
            continue;
        }
        for (auto it = cuts.rbegin(); it != cuts.rend(); ++it)
            line.erase(it->first, it->second);
        result += line;
    }
    return result;
}

NoteScan scanNote(std::u16string_view text)
{
    NoteScan scan;
    const std::vector<std::u16string_view> lines = splitLines(text);
    const std::vector<BlockInfo> blocks = parseBlocks(lines);

    std::u16string listKey; // a frontmatter key whose value is the "- item" lines below it
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::u16string_view line = lines[i];
        const BlockInfo &info = blocks[i];
        const int number = int(i);

        if (info.type == BlockType::FrontmatterClose) {
            scan.frontmatterEnd = number;
            continue;
        }
        if (info.type == BlockType::FrontmatterLine) {
            const std::u16string_view trimmed = trim(line);
            if (!listKey.empty() && trimmed.size() >= 1 && trimmed.front() == u'-'
                && (trimmed.size() == 1 || isSpace(trimmed[1]))) {
                const std::u16string item(unquote(trimmed.substr(1)));
                Property &property = scan.properties.back();
                property.value += (property.value.empty() ? u"" : u", ") + item;
                if (listKey == u"tags" || listKey == u"tag")
                    addTag(scan.tags, item);
                continue;
            }
            listKey.clear();
            const size_t colon = line.find(u':');
            if (colon == std::u16string_view::npos || isSpace(line[0]))
                continue;
            Property property{std::u16string(trim(line.substr(0, colon))), std::u16string(unquote(line.substr(colon + 1))),
                              number};
            if (property.value.empty())
                listKey = property.key;
            if (property.key == u"tags" || property.key == u"tag") {
                for (const std::u16string &tag : propertyList(line.substr(colon + 1))) {
                    // "tags: a b" is a list too
                    size_t start = 0;
                    while (start < tag.size()) {
                        size_t end = tag.find(u' ', start);
                        if (end == std::u16string::npos)
                            end = tag.size();
                        addTag(scan.tags, std::u16string_view(tag).substr(start, end - start));
                        start = end + 1;
                    }
                }
            }
            scan.properties.push_back(std::move(property));
            continue;
        }
        if (info.type == BlockType::FrontmatterOpen || info.type == BlockType::CodeLine
            || info.type == BlockType::FenceOpen || info.type == BlockType::FenceClose || isMathType(info.type)
            || info.type == BlockType::CommentLine || info.type == BlockType::Blank
            || info.type == BlockType::HorizontalRule || info.type == BlockType::TableDelimiter)
            continue;

        const std::u16string_view content = line.substr(std::min<size_t>(info.contentStart, line.size()));
        if (BlockId block; !blockId(content, block)
                           && (info.type == BlockType::Paragraph || info.isList() || info.type == BlockType::Quote)
                           && !trim(content).empty()) {
            const std::u16string_view text = trim(content);
            scan.paragraphs.push_back({{}, std::u16string(text.substr(0, 120)), number});
        }
        if (BlockId block; blockId(content, block)) {
            block.line = number;
            if (block.text.empty()) { // "^id" alone names the block above it
                int above = number - 1;
                while (above > 0 && trim(lines[above]).empty())
                    --above;
                if (above >= 0) {
                    block.line = above;
                    block.text = std::u16string(trim(lines[above]));
                }
            }
            scan.blocks.push_back(std::move(block));
        }
        const InlineResult parsed = parseInline(content);
        if (info.type == BlockType::Heading)
            scan.headings.push_back({number, info.headingLevel, std::u16string(trim(stripInlineFormatting(trim(content))))});

        for (const TagRange &tag : parsed.tags)
            addTag(scan.tags, content.substr(tag.start + 1, tag.end - tag.start - 1));
        for (const LinkRange &link : parsed.links) {
            std::u16string_view target = trim(content.substr(link.urlStart, link.urlEnd - link.urlStart));
            if (target.empty() || hasScheme(target) || (!link.wiki && link.urlStart == link.start))
                continue; // URLs and bare autolinks
            NoteLink item;
            const size_t hash = target.find(u'#');
            if (hash != std::u16string_view::npos) {
                item.anchor = std::u16string(target.substr(hash + 1));
                target = target.substr(0, hash);
            }
            if (target.empty())
                continue; // [[#Heading]]: a link inside this note
            item.target = std::u16string(target);
            item.line = number;
            item.wiki = link.wiki;
            item.embed = link.image;
            scan.links.push_back(std::move(item));
        }
    }
    return scan;
}

int foldEnd(const std::vector<BlockInfo> &blocks, int line)
{
    const int count = int(blocks.size());
    if (line < 0 || line >= count)
        return line;
    const BlockInfo &start = blocks[line];
    int last = line;

    if (start.type == BlockType::Heading) {
        for (int i = line + 1; i < count; ++i) {
            if (blocks[i].type == BlockType::Heading && blocks[i].headingLevel <= start.headingLevel)
                break;
            last = i;
        }
    } else if (start.isList()) {
        for (int i = line + 1; i < count; ++i) {
            const BlockInfo &b = blocks[i];
            if (b.type != BlockType::Blank && (b.indent <= start.indent || isTableType(b.type) || b.type == BlockType::Heading))
                break;
            last = i;
        }
    } else if (start.type == BlockType::Quote && start.calloutStart >= 0) {
        for (int i = line + 1; i < count && blocks[i].type == BlockType::Quote && blocks[i].calloutStart < 0; ++i)
            last = i;
    } else {
        return line;
    }
    while (last > line && blocks[last].type == BlockType::Blank)
        --last;
    return last;
}

namespace {

// The lines with their line breaks ("\n" or "\r\n"), the last one without if the text has none.
std::vector<std::u16string_view> linesWithBreaks(std::u16string_view text)
{
    std::vector<std::u16string_view> lines;
    size_t start = 0;
    while (start < text.size()) {
        const size_t newline = text.find(u'\n', start);
        const size_t end = newline == std::u16string_view::npos ? text.size() : newline + 1;
        lines.push_back(text.substr(start, end - start));
        start = end;
    }
    return lines;
}

} // namespace

int sectionEnd(std::u16string_view text, int headingLine)
{
    const NoteScan scan = scanNote(text);
    const int count = int(linesWithBreaks(text).size());
    int level = 0;
    for (const Heading &heading : scan.headings) {
        if (heading.line == headingLine)
            level = heading.level;
        else if (level > 0 && heading.line > headingLine && heading.level <= level)
            return heading.line;
    }
    return level > 0 ? count : headingLine + 1;
}

std::u16string moveSection(std::u16string_view text, int headingLine, int beforeLine)
{
    const NoteScan scan = scanNote(text);
    const bool isHeading = std::any_of(scan.headings.begin(), scan.headings.end(),
                                       [&](const Heading &h) { return h.line == headingLine; });
    std::vector<std::u16string_view> lines = linesWithBreaks(text);
    const int count = int(lines.size());
    const int end = sectionEnd(text, headingLine);
    if (beforeLine < 0 || beforeLine > count)
        beforeLine = count;
    if (!isHeading || (beforeLine >= headingLine && beforeLine <= end))
        return std::u16string(text);
    // The text's own line break, for a last line that gets moved up.
    const std::u16string_view newline = text.find(u"\r\n") != std::u16string_view::npos ? u"\r\n" : u"\n";
    std::vector<std::u16string> section;
    for (int i = headingLine; i < end; ++i)
        section.emplace_back(lines[size_t(i)]);
    std::vector<std::u16string> rest;
    for (int i = 0; i < count; ++i) {
        if (i < headingLine || i >= end)
            rest.emplace_back(lines[size_t(i)]);
    }
    const int at = beforeLine > headingLine ? beforeLine - int(section.size()) : beforeLine;
    const auto blank = [](std::u16string_view line) {
        return line.find_first_not_of(u" \t\r\n") == std::u16string_view::npos;
    };
    // Sections separated by blank lines stay so: the last section of a note usually has none after it.
    if (at > 0 && size_t(at) < rest.size() && blank(rest[size_t(at) - 1]) && !blank(section.back())) {
        if (section.back().empty() || section.back().back() != u'\n')
            section.back() += newline;
        section.emplace_back(newline);
    }
    // At the end: a blank line before it, if there was one before it where it was.
    const bool atEnd = size_t(at) == rest.size();
    if (atEnd && !rest.empty() && !blank(rest.back()) && headingLine > 0 && blank(lines[size_t(headingLine) - 1])) {
        if (rest.back().back() != u'\n')
            rest.back() += newline;
        rest.emplace_back(newline);
    }
    rest.insert(atEnd ? rest.end() : rest.begin() + at, section.begin(), section.end());
    // ... and the note doesn't end in more blank lines than before.
    int trailing = 0;
    for (int i = count - 1; i >= 0 && blank(lines[size_t(i)]); --i)
        ++trailing;
    int now = 0;
    for (int i = int(rest.size()) - 1; i >= 0 && blank(rest[size_t(i)]); --i)
        ++now;
    for (; now > trailing && !rest.empty(); --now)
        rest.pop_back();
    std::u16string result;
    for (size_t i = 0; i < rest.size(); ++i) {
        result += rest[i];
        if (i + 1 < rest.size() && (rest[i].empty() || rest[i].back() != u'\n'))
            result += newline;
    }
    return result;
}

std::u16string hardLineBreaks(std::u16string_view text, std::u16string_view marker)
{
    const std::vector<std::u16string_view> lines = splitLines(text);
    const std::vector<BlockInfo> blocks = parseBlocks(lines);
    const auto prose = [](BlockType type) { return type == BlockType::Paragraph || type == BlockType::Quote; };
    std::u16string result;
    result.reserve(text.size() + text.size() / 20);
    size_t start = 0;
    for (size_t i = 0; i < lines.size(); ++i) {
        const size_t newline = text.find(u'\n', start);
        const size_t end = newline == std::u16string_view::npos ? text.size() : newline;
        std::u16string_view line = text.substr(start, end - start);
        const bool cr = !line.empty() && line.back() == u'\r';
        if (cr)
            line.remove_suffix(1);
        result += line;
        // The next line goes on in the same paragraph (or quote): break here, unless the line already does.
        const bool breaks = i + 1 < lines.size() && prose(blocks[i].type) && blocks[i + 1].type == blocks[i].type
                            && !lines[i + 1].empty() && !line.ends_with(u"  ") && !line.ends_with(u'\\')
                            && blocks[i + 1].calloutStart < 0;
        if (breaks)
            result += marker;
        if (cr)
            result += u'\r';
        if (newline == std::u16string_view::npos)
            break;
        result += u'\n';
        start = newline + 1;
    }
    return result;
}

} // namespace md
