#include "markdown/LinkRewrite.h"

#include "markdown/BlockParser.h"
#include "markdown/InlineParser.h"
#include "markdown/NoteScan.h"

#include <optional>
#include <vector>

namespace md {

namespace {

bool hasScheme(std::u16string_view target)
{
    // "https:", "mailto:" (not "C:" drive letters)
    const size_t colon = target.find(u':');
    if (colon == std::u16string_view::npos || colon < 2)
        return false;
    for (size_t i = 0; i < colon; ++i) {
        const char16_t c = target[i];
        if (!((c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') || (c >= u'0' && c <= u'9') || c == u'+'
              || c == u'-' || c == u'.'))
            return false;
    }
    return true;
}

bool skipped(BlockType type)
{
    return type == BlockType::CodeLine || type == BlockType::FenceOpen || type == BlockType::FenceClose
           || isMathType(type) || type == BlockType::CommentLine || type == BlockType::FrontmatterOpen
           || type == BlockType::FrontmatterClose || type == BlockType::Blank;
}

} // namespace

namespace {

std::u16string rewrite(std::u16string_view text, const LinkRewriter &rewrite, bool anchors)
{
    // Line by line with their exact offsets, so everything outside the links is copied as it is.
    std::vector<std::u16string_view> lines;
    std::vector<size_t> starts;
    size_t start = 0;
    while (true) {
        const size_t end = text.find(u'\n', start);
        std::u16string_view line = text.substr(start, end == std::u16string_view::npos ? std::u16string_view::npos : end - start);
        if (!line.empty() && line.back() == u'\r')
            line.remove_suffix(1);
        lines.push_back(line);
        starts.push_back(start);
        if (end == std::u16string_view::npos)
            break;
        start = end + 1;
    }
    const std::vector<BlockInfo> blocks = parseBlocks(lines);

    struct Edit {
        size_t from;
        size_t length;
        std::u16string text;
    };
    std::vector<Edit> edits;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (skipped(blocks[i].type))
            continue;
        const size_t contentStart = std::min<size_t>(blocks[i].contentStart, lines[i].size());
        const std::u16string_view content = lines[i].substr(contentStart);
        const InlineResult parsed = parseInline(content);
        for (const LinkRange &range : parsed.links) {
            const std::u16string_view url = content.substr(size_t(range.urlStart), size_t(range.urlEnd - range.urlStart));
            if (url.empty() || hasScheme(url) || (!range.wiki && range.urlStart == range.start))
                continue; // URLs and bare autolinks
            const size_t hash = url.find(u'#');
            const std::u16string_view target = url.substr(0, hash);
            if (target.empty() && !anchors)
                continue; // [[#Heading]]: this note
            if (anchors && hash == std::u16string_view::npos)
                continue;
            LinkToRewrite link{std::u16string(target), range.wiki, range.image,
                               !range.wiki && range.urlStart > 0 && content[size_t(range.urlStart) - 1] == u'<',
                               hash == std::u16string_view::npos ? std::u16string() : std::u16string(url.substr(hash + 1))};
            const std::optional<std::u16string> replacement = rewrite(link);
            if (anchors) {
                if (!replacement || *replacement == link.anchor)
                    continue;
                edits.push_back({starts[i] + contentStart + size_t(range.urlStart) + hash + 1, link.anchor.size(), *replacement});
                continue;
            }
            if (!replacement || *replacement == link.target)
                continue;
            edits.push_back({starts[i] + contentStart + size_t(range.urlStart), target.size(), *replacement});
        }
    }

    std::u16string result;
    result.reserve(text.size() + 64);
    size_t done = 0;
    for (const Edit &edit : edits) {
        result.append(text.substr(done, edit.from - done));
        result.append(edit.text);
        done = edit.from + edit.length;
    }
    result.append(text.substr(done));
    return result;
}

} // namespace

namespace {

std::u16string lowerAscii(std::u16string_view text)
{
    std::u16string out(text);
    for (char16_t &c : out) {
        if (c >= u'A' && c <= u'Z')
            c = char16_t(c - u'A' + u'a');
    }
    return out;
}

// `tag` (without '#') renamed, or nothing if it isn't `from` or below it.
std::optional<std::u16string> renamed(std::u16string_view tag, std::u16string_view from, std::u16string_view to)
{
    const std::u16string low = lowerAscii(tag), wanted = lowerAscii(from);
    if (low == wanted)
        return std::u16string(to);
    if (low.size() > wanted.size() && low.compare(0, wanted.size(), wanted) == 0 && low[wanted.size()] == u'/')
        return std::u16string(to) + std::u16string(tag.substr(wanted.size()));
    return std::nullopt;
}

} // namespace

std::u16string renameTag(std::u16string_view text, std::u16string_view fromTag, std::u16string_view toTag)
{
    std::u16string_view from = fromTag, to = toTag;
    if (!from.empty() && from[0] == u'#')
        from.remove_prefix(1);
    if (!to.empty() && to[0] == u'#')
        to.remove_prefix(1);
    if (from.empty() || to.empty())
        return std::u16string(text);

    std::vector<std::u16string_view> lines;
    std::vector<size_t> starts;
    for (size_t start = 0;;) {
        const size_t end = text.find(u'\n', start);
        std::u16string_view line = text.substr(start, end == std::u16string_view::npos ? std::u16string_view::npos : end - start);
        if (!line.empty() && line.back() == u'\r')
            line.remove_suffix(1);
        lines.push_back(line);
        starts.push_back(start);
        if (end == std::u16string_view::npos)
            break;
        start = end + 1;
    }
    const std::vector<BlockInfo> blocks = parseBlocks(lines);
    struct Edit {
        size_t from, length;
        std::u16string text;
    };
    std::vector<Edit> edits;
    bool inTags = false; // the front matter's "tags:" with its "- item" lines below
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::u16string_view line = lines[i];
        const BlockType type = blocks[i].type;
        if (type == BlockType::FrontmatterLine) {
            // Values to look at: after "tags:" on its line, or an item below it.
            size_t valueStart = std::u16string_view::npos;
            const size_t indent = line.find_first_not_of(u" \t");
            if (indent != std::u16string_view::npos && indent == 0) {
                const size_t colon = line.find(u':');
                const std::u16string key = colon == std::u16string_view::npos ? std::u16string() : lowerAscii(line.substr(0, colon));
                inTags = key == u"tags" || key == u"tag";
                if (inTags)
                    valueStart = colon + 1;
            } else if (inTags && indent != std::u16string_view::npos && line[indent] == u'-') {
                valueStart = indent + 1;
            }
            if (valueStart == std::u16string_view::npos)
                continue;
            // Tokens: runs of anything but separators; quotes and a leading '#' stay around the name.
            size_t j = valueStart;
            while (j < line.size()) {
                while (j < line.size() && (line[j] == u' ' || line[j] == u'\t' || line[j] == u',' || line[j] == u'['
                                           || line[j] == u']'))
                    ++j;
                size_t end = j;
                while (end < line.size() && line[end] != u' ' && line[end] != u'\t' && line[end] != u',' && line[end] != u']')
                    ++end;
                size_t a = j, b = end;
                while (a < b && (line[a] == u'"' || line[a] == u'\'' || line[a] == u'#'))
                    ++a;
                while (b > a && (line[b - 1] == u'"' || line[b - 1] == u'\''))
                    --b;
                if (b > a) {
                    if (const auto name = renamed(line.substr(a, b - a), from, to))
                        edits.push_back({starts[i] + a, b - a, *name});
                }
                j = end;
            }
            continue;
        }
        if (type == BlockType::FrontmatterOpen || type == BlockType::FrontmatterClose) {
            inTags = false;
            continue;
        }
        if (skipped(type))
            continue;
        const size_t contentStart = std::min<size_t>(blocks[i].contentStart, line.size());
        const std::u16string_view content = line.substr(contentStart);
        for (const TagRange &tag : parseInline(content).tags) {
            const std::u16string_view name = content.substr(size_t(tag.start) + 1, size_t(tag.end - tag.start) - 1);
            if (const auto replacement = renamed(name, from, to))
                edits.push_back({starts[i] + contentStart + size_t(tag.start) + 1, name.size(), *replacement});
        }
    }
    std::u16string result;
    size_t done = 0;
    for (const Edit &edit : edits) {
        result.append(text.substr(done, edit.from - done));
        result.append(edit.text);
        done = edit.from + edit.length;
    }
    result.append(text.substr(done));
    return result;
}

std::u16string rewriteLinks(std::u16string_view text, const LinkRewriter &rewriter)
{
    return rewrite(text, rewriter, false);
}

std::u16string rewriteAnchors(std::u16string_view text, const LinkRewriter &rewriter)
{
    return rewrite(text, rewriter, true);
}

} // namespace md
