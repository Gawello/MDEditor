#include "markdown/InlineParser.h"

#include "markdown/Entities.h"

#include <algorithm>
#include <iterator>

namespace md {

namespace {

bool isWs(char16_t c) { return c == u' ' || c == u'\t' || c == 0x00A0; }

bool isAsciiPunct(char16_t c)
{
    return (c >= u'!' && c <= u'/') || (c >= u':' && c <= u'@') || (c >= u'[' && c <= u'`')
        || (c >= u'{' && c <= u'~');
}

bool isAsciiAlnum(char16_t c)
{
    return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z');
}

bool startsWith(std::u16string_view s, int at, std::u16string_view prefix)
{
    return s.substr(at).substr(0, prefix.size()) == prefix;
}

class Parser {
public:
    explicit Parser(std::u16string_view text)
        : s(text)
        , n(int(text.size()))
        , locked(text.size(), false)
    {
        r.styles.assign(text.size(), 0);
    }

    InlineResult run()
    {
        codeSpansAndEscapes();
        mathAndComments(); // before links: what's inside is TeX or hidden text, not Markdown
        footnotes();       // before links: "[^1](x)" is still a footnote
        links();
        autolinks();
        entities(); // after what keeps text literal, before emphasis so "&ast;" can't open any
        htmlTags();
        tags();     // before emphasis: "#snake_case_tag" has no italics
        emphasis();
        return std::move(r);
    }

private:
    void mark(int from, int to, std::uint32_t style, bool lock)
    {
        for (int i = from; i < to; ++i) {
            r.styles[i] |= style;
            if (lock)
                locked[i] = true;
        }
    }

    int runLength(int from, char16_t c) const
    {
        int i = from;
        while (i < n && s[i] == c && !locked[i])
            ++i;
        return i - from;
    }

    // Code spans take precedence over everything else; backslash escapes make the
    // next punctuation character literal.
    void codeSpansAndEscapes()
    {
        int i = 0;
        while (i < n) {
            const char16_t c = s[i];
            if (c == u'\\' && i + 1 < n && isAsciiPunct(s[i + 1])) {
                mark(i, i + 1, Marker, true);
                locked[i + 1] = true;
                i += 2;
                continue;
            }
            if (c == u'`') {
                const int len = runLength(i, u'`');
                int j = i + len;
                int close = -1;
                while (j < n) {
                    if (s[j] == u'`') {
                        const int closeLen = runLength(j, u'`');
                        if (closeLen == len) {
                            close = j;
                            break;
                        }
                        j += closeLen;
                    } else {
                        ++j;
                    }
                }
                if (close >= 0) {
                    mark(i, i + len, Marker | Code, true);
                    mark(i + len, close, Code, true);
                    mark(close, close + len, Marker | Code, true);
                    i = close + len;
                } else {
                    mark(i, i + len, 0, true); // unmatched backticks are literal
                    i += len;
                }
                continue;
            }
            ++i;
        }
    }

    bool wikiLink(int i, int &end)
    {
        if (!(s[i] == u'[' && i + 1 < n && s[i + 1] == u'[' && !locked[i + 1]))
            return false;
        int close = -1;
        for (int j = i + 2; j + 1 < n; ++j) {
            if (locked[j])
                return false;
            if (s[j] == u']' && s[j + 1] == u']') {
                close = j;
                break;
            }
        }
        if (close < 0 || close == i + 2)
            return false;

        int pipe = -1;
        for (int j = i + 2; j < close; ++j) {
            if (s[j] == u'|') {
                pipe = j;
                break;
            }
        }
        mark(i, i + 2, Marker, true);
        mark(close, close + 2, Marker, true);
        if (pipe >= 0) {
            mark(i + 2, pipe + 1, Marker | LinkUrl, true);
            mark(pipe + 1, close, Link, true);
            r.links.push_back({i, close + 2, i + 2, pipe, pipe + 1, close, false, true});
        } else {
            mark(i + 2, close, Link, true);
            r.links.push_back({i, close + 2, i + 2, close, i + 2, close, false, true});
        }
        end = close + 2;
        return true;
    }

    // [text](url) and ![alt](src)
    bool inlineLink(int i, int &end)
    {
        const bool image = s[i] == u'!';
        const int open = image ? i + 1 : i;
        if (open >= n || s[open] != u'[' || locked[open])
            return false;

        int depth = 0;
        int close = -1;
        for (int j = open + 1; j < n; ++j) {
            if (locked[j])
                continue;
            if (s[j] == u'[') {
                ++depth;
            } else if (s[j] == u']') {
                if (depth == 0) {
                    close = j;
                    break;
                }
                --depth;
            }
        }
        if (close < 0 || close + 1 >= n || s[close + 1] != u'(' || locked[close + 1])
            return false;

        int parens = 0;
        int paren = -1;
        for (int j = close + 2; j < n; ++j) {
            if (locked[j])
                return false;
            if (s[j] == u'(') {
                ++parens;
            } else if (s[j] == u')') {
                if (parens == 0) {
                    paren = j;
                    break;
                }
                --parens;
            }
        }
        if (paren < 0)
            return false;

        int urlStart = close + 2;
        int urlEnd = paren;
        while (urlStart < urlEnd && isWs(s[urlStart]))
            ++urlStart;
        while (urlEnd > urlStart && isWs(s[urlEnd - 1]))
            --urlEnd;
        int closingBracket = -1;
        if (urlStart < urlEnd && s[urlStart] == u'<') { // <url with spaces>
            for (int j = urlStart + 1; j < urlEnd; ++j) {
                if (s[j] == u'>') {
                    closingBracket = j;
                    break;
                }
            }
        }
        if (closingBracket >= 0) {
            ++urlStart;
            urlEnd = closingBracket;
        } else {
            // Drop an optional title: [text](url "title")
            for (int j = urlStart; j < urlEnd; ++j) {
                if (isWs(s[j])) {
                    urlEnd = j;
                    break;
                }
            }
        }

        mark(i, open + 1, Marker, true);
        mark(open + 1, close, Link, false);
        mark(close, close + 2, Marker, true);
        mark(close + 2, paren, Marker | LinkUrl, true);
        mark(paren, paren + 1, Marker, true);
        r.links.push_back({i, paren + 1, urlStart, urlEnd, open + 1, close, image, false});
        end = paren + 1;
        return true;
    }

    void links()
    {
        int i = 0;
        while (i < n) {
            int end = 0;
            // ![[embed]]: an Obsidian-style embedded file.
            if (!locked[i] && s[i] == u'!' && i + 1 < n && wikiLink(i + 1, end)) {
                mark(i, i + 1, Marker, true);
                r.links.back().start = i;
                r.links.back().image = true;
                i = end;
                continue;
            }
            if (!locked[i] && (s[i] == u'[' || s[i] == u'!')
                && (wikiLink(i, end) || inlineLink(i, end))) {
                i = end;
                continue;
            }
            ++i;
        }
    }

    // [^label]: a footnote reference, or its definition when it starts the text and a ':' follows.
    void footnotes()
    {
        for (int i = 0; i + 3 < n; ++i) {
            if (locked[i] || s[i] != u'[' || s[i + 1] != u'^' || locked[i + 1])
                continue;
            int close = -1;
            for (int j = i + 2; j < n; ++j) {
                if (locked[j] || isWs(s[j]) || s[j] == u'[')
                    break;
                if (s[j] == u']') {
                    close = j;
                    break;
                }
            }
            if (close <= i + 2)
                continue;
            const bool definition = i == 0 && close + 1 < n && s[close + 1] == u':';
            mark(i, i + 2, Marker, true);
            mark(i + 2, close, Footnote, true);
            mark(close, close + 1, Marker, true);
            r.footnotes.push_back({i, close + 1, i + 2, close, definition});
            i = close;
        }
        // ^[text]: an inline footnote, its text in place (links and emphasis inside still work).
        for (int i = 0; i + 2 < n; ++i) {
            if (locked[i] || s[i] != u'^' || s[i + 1] != u'[' || locked[i + 1])
                continue;
            int depth = 0;
            int close = -1;
            for (int j = i + 1; j < n && close < 0; ++j) {
                if (locked[j] && j > i + 1)
                    continue;
                if (s[j] == u'[')
                    ++depth;
                else if (s[j] == u']' && --depth == 0)
                    close = j;
            }
            if (close <= i + 2)
                continue;
            mark(i, i + 2, Marker, true);
            for (int j = i + 2; j < close; ++j)
                r.styles[size_t(j)] |= InlineFootnote;
            mark(close, close + 1, Marker, true);
            FootnoteRange range{i, close + 1, i + 2, close, false};
            range.inlineNote = true;
            r.footnotes.push_back(range);
            i = close;
        }
        std::sort(r.footnotes.begin(), r.footnotes.end(),
                  [](const FootnoteRange &a, const FootnoteRange &b) { return a.start < b.start; });
    }

    // Obsidian's #tags: after a space (or at the start), letters, digits, '_', '-' and '/' for nesting,
    // not only digits ("#1" is an issue number).
    // A few inline HTML elements, as Obsidian shows them: "<u>text</u>". Only tags without attributes, closed on the
    // same line; what's inside stays Markdown.
    void htmlTags()
    {
        static const std::pair<std::u16string_view, std::uint32_t> known[] = {
            {u"u", Underline},  {u"ins", Underline}, {u"sub", Subscript}, {u"sup", Superscript}, {u"kbd", Kbd},
            {u"b", Bold},       {u"strong", Bold},   {u"i", Italic},      {u"em", Italic},       {u"s", Strike},
            {u"del", Strike},   {u"strike", Strike}, {u"mark", Highlight}};
        const auto lower = [](char16_t c) { return c >= u'A' && c <= u'Z' ? char16_t(c + 32) : c; };
        // The tag named at `at` ("<name>" or "</name>"), its length, or 0.
        const auto tagAt = [&](int at, std::u16string_view name, bool closing) {
            int i = at;
            if (i >= n || s[i] != u'<' || locked[i])
                return 0;
            ++i;
            if (closing) {
                if (i >= n || s[i] != u'/')
                    return 0;
                ++i;
            }
            for (const char16_t c : name) {
                if (i >= n || lower(s[i]) != c || locked[i])
                    return 0;
                ++i;
            }
            return i < n && s[i] == u'>' && !locked[i] ? i + 1 - at : 0;
        };
        // Per tag: no closing tag from here on (so many unclosed ones don't each scan the rest of the line).
        int noCloseFrom[std::size(known)];
        std::fill(std::begin(noCloseFrom), std::end(noCloseFrom), n + 1);
        for (int i = 0; i < n; ++i) {
            if (s[i] != u'<' || locked[i])
                continue;
            for (size_t t = 0; t < std::size(known); ++t) {
                const auto &[name, style] = known[t];
                const int open = tagAt(i, name, false);
                if (!open)
                    continue;
                int close = -1, closeLength = 0;
                for (int j = i + open; j < n && j < noCloseFrom[t] && close < 0; ++j) {
                    if ((closeLength = tagAt(j, name, true)))
                        close = j;
                }
                if (close < 0)
                    noCloseFrom[t] = i;
                if (close < 0 || close == i + open)
                    break; // not closed, or nothing inside
                mark(i, i + open, Marker, true);
                mark(i + open, close, style, false);
                mark(close, close + closeLength, Marker, true);
                break;
            }
        }
    }

    void tags()
    {
        const auto tagChar = [](char16_t c) {
            return isAsciiAlnum(c) || c == u'_' || c == u'-' || c == u'/' || (c >= 0x80 && c != 0x00A0 && !isWs(c)
                && !(c >= 0x2000 && c <= 0x206F) && !(c >= 0x3000 && c <= 0x303F));
        };
        for (int i = 0; i + 1 < n; ++i) {
            if (locked[i] || s[i] != u'#' || (i > 0 && !isWs(s[i - 1])))
                continue;
            int end = i + 1;
            bool word = false;
            while (end < n && !locked[end] && tagChar(s[end])) {
                if (!(s[end] >= u'0' && s[end] <= u'9') && s[end] != u'/')
                    word = true;
                ++end;
            }
            while (end > i + 1 && s[end - 1] == u'/') // "#a/" is the tag "a"
                --end;
            if (!word || end == i + 1)
                continue;
            mark(i, end, Tag, true);
            r.tags.push_back({i, end});
            i = end - 1;
        }
    }

    void autolinks()
    {
        int i = 0;
        while (i < n) {
            if (locked[i] || (i > 0 && isAsciiAlnum(s[i - 1]))
                || !(startsWith(s, i, u"http://") || startsWith(s, i, u"https://"))) {
                ++i;
                continue;
            }
            int end = i;
            while (end < n && !locked[end] && !isWs(s[end]) && s[end] != u'<')
                ++end;
            while (end > i && std::u16string_view(u".,;:!?\"')*_~").find(s[end - 1]) != std::u16string_view::npos)
                --end;
            const int prefix = startsWith(s, i, u"https://") ? 8 : 7;
            if (end - i > prefix) {
                mark(i, end, Link, true);
                r.links.push_back({i, end, i, end, i, end});
            }
            i = end > i ? end : i + 1;
        }
    }

    // The next unlocked occurrence of `delimiter` at or after `from`, or -1.
    int findUnlocked(std::u16string_view delimiter, int from) const
    {
        for (int j = from; j + int(delimiter.size()) <= n; ++j) {
            if (!locked[j] && startsWith(s, j, delimiter))
                return j;
        }
        return -1;
    }

    // Marks a span whose contents are taken out of Markdown: delimiters are markers, the content gets `style`.
    void claim(int open, int contentStart, int contentEnd, int close, std::uint32_t style)
    {
        for (int k = open; k < close; ++k) {
            r.styles[k] = std::uint32_t((k < contentStart || k >= contentEnd ? std::uint32_t(Marker) : 0u) | style);
            locked[k] = true;
        }
    }

    // %%comment%%, $$display math$$ and $inline math$ (pandoc's rule: no space inside the dollars, and the
    // closing one not followed by a digit, so "$5 and $6" stays text). Escaped dollars are locked already.
    void mathAndComments()
    {
        int i = 0;
        while (i < n) {
            if (locked[i]) {
                ++i;
                continue;
            }
            if (startsWith(s, i, u"%%")) {
                const int close = findUnlocked(u"%%", i + 2);
                if (close >= 0) {
                    claim(i, i + 2, close, close + 2, Comment);
                    i = close + 2;
                    continue;
                }
            }
            if (startsWith(s, i, u"$$")) {
                const int close = findUnlocked(u"$$", i + 2);
                if (close > i + 2) {
                    claim(i, i + 2, close, close + 2, Math);
                    r.math.push_back({i, close + 2, i + 2, close, true});
                    i = close + 2;
                    continue;
                }
                i += 2; // "$$" without a closing one is text
                continue;
            }
            if (s[i] == u'$' && i + 1 < n && !isWs(s[i + 1]) && s[i + 1] != u'$') {
                int close = -1;
                for (int j = i + 1; j < n; ++j) {
                    if (s[j] != u'$' || locked[j])
                        continue;
                    if (!isWs(s[j - 1]) && !(j + 1 < n && s[j + 1] >= u'0' && s[j + 1] <= u'9'))
                        close = j;
                    break;
                }
                if (close > i + 1) {
                    claim(i, i + 1, close, close + 1, Math);
                    r.math.push_back({i, close + 1, i + 1, close, false});
                    i = close + 1;
                    continue;
                }
            }
            ++i;
        }
    }

    void entities()
    {
        int i = 0;
        while (i < n) {
            if (locked[i] || s[i] != u'&') {
                ++i;
                continue;
            }
            const auto match = matchEntity(s, i);
            const int end = match ? i + match->length : i;
            if (!match || std::any_of(locked.begin() + i, locked.begin() + end, [](bool value) { return value; })) {
                ++i;
                continue;
            }
            mark(i, end, Entity, true);
            r.entities.push_back({i, end, match->text});
            i = end;
        }
    }

    struct Delimiter {
        int pos;
        int length;
        char16_t ch;
        bool canOpen;
        bool canClose;
        int remaining;  // characters not yet matched
        int unmatchedStart; // first character not yet matched (closers consume from the left)
    };

    // Simplified CommonMark delimiter-run algorithm for *, _, ~~ and ==.
    void emphasis()
    {
        std::vector<Delimiter> delims;
        int i = 0;
        while (i < n) {
            const char16_t c = s[i];
            if (locked[i] || (c != u'*' && c != u'_' && c != u'~' && c != u'=')) {
                ++i;
                continue;
            }
            const int len = runLength(i, c);
            const char16_t prev = i > 0 ? s[i - 1] : u' ';
            const char16_t next = i + len < n ? s[i + len] : u' ';
            const bool left = !isWs(next) && (!isAsciiPunct(next) || isWs(prev) || isAsciiPunct(prev));
            const bool right = !isWs(prev) && (!isAsciiPunct(prev) || isWs(next) || isAsciiPunct(next));

            bool canOpen = left;
            bool canClose = right;
            if (c == u'_') {
                canOpen = left && (!right || isAsciiPunct(prev));
                canClose = right && (!left || isAsciiPunct(next));
            }
            if ((c == u'~' || c == u'=') && len != 2)
                canOpen = canClose = false;

            if (canOpen || canClose)
                delims.push_back({i, len, c, canOpen, canClose, len, i});
            i += len;
        }

        std::vector<int> openers;
        for (int ci = 0; ci < int(delims.size()); ++ci) {
            Delimiter &closer = delims[ci];
            if (closer.canClose) {
                while (closer.remaining > 0) {
                    int found = -1;
                    for (int si = int(openers.size()) - 1; si >= 0; --si) {
                        const Delimiter &op = delims[openers[si]];
                        if (op.ch != closer.ch || op.remaining == 0)
                            continue;
                        const bool emphasisChar = op.ch == u'*' || op.ch == u'_';
                        if (emphasisChar && (op.canClose || closer.canOpen)
                            && (op.length + closer.length) % 3 == 0
                            && !(op.length % 3 == 0 && closer.length % 3 == 0))
                            continue;
                        found = si;
                        break;
                    }
                    if (found < 0)
                        break;

                    Delimiter &op = delims[openers[found]];
                    int use;
                    std::uint32_t style;
                    if (op.ch == u'~') {
                        use = 2;
                        style = Strike;
                    } else if (op.ch == u'=') {
                        use = 2;
                        style = Highlight;
                    } else {
                        use = (op.remaining >= 2 && closer.remaining >= 2) ? 2 : 1;
                        style = use == 2 ? Bold : Italic;
                    }

                    const int contentStart = op.unmatchedStart + op.remaining; // openers consume from the right
                    const int contentEnd = closer.unmatchedStart;
                    mark(contentStart - use, contentStart, Marker, false);
                    mark(contentEnd, contentEnd + use, Marker, false);
                    mark(contentStart, contentEnd, style, false);

                    op.remaining -= use;
                    closer.remaining -= use;
                    closer.unmatchedStart += use;

                    openers.resize(found + 1); // delimiters between opener and closer can't match anymore
                    if (op.remaining == 0)
                        openers.pop_back();
                }
            }
            if (closer.remaining > 0 && closer.canOpen)
                openers.push_back(ci);
        }
    }

    std::u16string_view s;
    int n;
    std::vector<bool> locked;
    InlineResult r;
};

} // namespace

InlineResult parseInline(std::u16string_view text)
{
    return Parser(text).run();
}

const LinkRange *linkAt(const InlineResult &result, int pos)
{
    for (const auto &link : result.links) {
        if (pos >= link.start && pos < link.end)
            return &link;
    }
    return nullptr;
}

} // namespace md
