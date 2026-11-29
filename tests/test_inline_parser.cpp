#include "TestHarness.h"
#include "markdown/InlineParser.h"

#include <string>

using namespace md;

// True when every character in [from, to) has all bits of `style` set.
static bool all(const InlineResult &r, int from, int to, std::uint32_t style)
{
    for (int i = from; i < to; ++i) {
        if ((r.styles[i] & style) != style)
            return false;
    }
    return true;
}

// True when no character in [from, to) has any bit of `style` set.
static bool none(const InlineResult &r, int from, int to, std::uint32_t style)
{
    for (int i = from; i < to; ++i) {
        if (r.styles[i] & style)
            return false;
    }
    return true;
}

static std::u16string url(std::u16string_view text, const LinkRange &link)
{
    return std::u16string(text.substr(link.urlStart, link.urlEnd - link.urlStart));
}

TEST_CASE(bold)
{
    const auto r = parseInline(u"a **b** c");
    CHECK(none(r, 0, 2, 0xFFFF));
    CHECK(all(r, 2, 4, Marker));
    CHECK(all(r, 4, 5, Bold));
    CHECK(none(r, 4, 5, Marker));
    CHECK(all(r, 5, 7, Marker));
}

TEST_CASE(italic)
{
    const auto r = parseInline(u"*x* _y_");
    CHECK(all(r, 0, 1, Marker));
    CHECK(all(r, 1, 2, Italic));
    CHECK(all(r, 2, 3, Marker));
    CHECK(all(r, 4, 5, Marker));
    CHECK(all(r, 5, 6, Italic));
    CHECK(all(r, 6, 7, Marker));
}

TEST_CASE(bold_italic)
{
    const auto r = parseInline(u"***bi***");
    CHECK(all(r, 0, 3, Marker));
    CHECK(all(r, 3, 5, Bold | Italic));
    CHECK(all(r, 5, 8, Marker));
}

TEST_CASE(bold_containing_asterisk)
{
    // CommonMark: **a*b** -> <strong>a*b</strong>
    const auto r = parseInline(u"**a*b**");
    CHECK(all(r, 0, 2, Marker));
    CHECK(all(r, 2, 5, Bold));
    CHECK(none(r, 3, 4, Marker | Italic));
    CHECK(all(r, 5, 7, Marker));
}

TEST_CASE(unmatched_delimiters_stay_literal)
{
    CHECK(none(parseInline(u"**open"), 0, 6, 0xFFFF));
    CHECK(none(parseInline(u"2 * 3 * 4"), 0, 9, 0xFFFF));
    CHECK(none(parseInline(u"snake_case_name"), 0, 15, 0xFFFF));
}

TEST_CASE(code_span_wins)
{
    const auto r = parseInline(u"`**no**`");
    CHECK(all(r, 0, 8, Code));
    CHECK(all(r, 0, 1, Marker));
    CHECK(none(r, 1, 7, Marker | Bold));
    CHECK(all(r, 7, 8, Marker));

    const auto two = parseInline(u"``a ` b``");
    CHECK(all(two, 0, 2, Marker));
    CHECK(none(two, 2, 7, Marker));
    CHECK(all(two, 2, 7, Code));
}

TEST_CASE(escapes)
{
    const auto r = parseInline(u"\\*not\\*");
    CHECK(all(r, 0, 1, Marker));
    CHECK(none(r, 0, 7, Italic));
}

TEST_CASE(strike_and_highlight)
{
    const auto s = parseInline(u"~~s~~ ==h==");
    CHECK(all(s, 0, 2, Marker));
    CHECK(all(s, 2, 3, Strike));
    CHECK(all(s, 3, 5, Marker));
    CHECK(all(s, 6, 8, Marker));
    CHECK(all(s, 8, 9, Highlight));
    CHECK(all(s, 9, 11, Marker));

    CHECK(none(parseInline(u"~s~"), 0, 3, 0xFFFF));
}

TEST_CASE(inline_links)
{
    const std::u16string_view text = u"see [t*x*t](http://x.y) end";
    const auto r = parseInline(text);
    CHECK(r.links.size() == 1);
    CHECK(url(text, r.links[0]) == u"http://x.y");
    CHECK(all(r, 4, 5, Marker));
    CHECK(all(r, 5, 10, Link));
    CHECK(all(r, 7, 8, Italic));
    CHECK(all(r, 10, 12, Marker));
    CHECK(all(r, 12, 22, Marker | LinkUrl));
    CHECK(all(r, 22, 23, Marker));
    CHECK(linkAt(r, 6) != nullptr);
    CHECK(linkAt(r, 2) == nullptr);

    const std::u16string_view image = u"![alt](img.png \"title\")";
    const auto ri = parseInline(image);
    CHECK(ri.links.size() == 1);
    CHECK(url(image, ri.links[0]) == u"img.png");
    CHECK(all(ri, 0, 2, Marker));
}

TEST_CASE(wiki_links)
{
    const std::u16string_view plain = u"[[Note]]";
    const auto r = parseInline(plain);
    CHECK(r.links.size() == 1);
    CHECK(url(plain, r.links[0]) == u"Note");
    CHECK(all(r, 2, 6, Link));
    CHECK(none(r, 2, 6, Marker));

    const std::u16string_view alias = u"[[dir/Note|Alias]]";
    const auto a = parseInline(alias);
    CHECK(a.links.size() == 1);
    CHECK(url(alias, a.links[0]) == u"dir/Note");
    CHECK(all(a, 2, 11, Marker | LinkUrl));
    CHECK(all(a, 11, 16, Link));
}

TEST_CASE(images)
{
    const std::u16string_view inlineImage = u"![alt|300](img/a b.png)";
    // Without angle brackets the URL stops at the space (the rest would be a title).
    const auto r = parseInline(inlineImage);
    CHECK(r.links.size() == 1);
    CHECK(r.links[0].image);
    CHECK(!r.links[0].wiki);
    CHECK(url(inlineImage, r.links[0]) == u"img/a");
    CHECK(std::u16string(inlineImage.substr(r.links[0].textStart, r.links[0].textEnd - r.links[0].textStart))
          == u"alt|300");

    const std::u16string_view bracketed = u"![](<img/a b.png>)";
    const auto b = parseInline(bracketed);
    CHECK(b.links.size() == 1);
    CHECK(url(bracketed, b.links[0]) == u"img/a b.png");

    const std::u16string_view embed = u"![[photo.jpg|200]]";
    const auto e = parseInline(embed);
    CHECK(e.links.size() == 1);
    CHECK(e.links[0].image);
    CHECK(e.links[0].wiki);
    CHECK(e.links[0].start == 0);
    CHECK(e.links[0].end == int(embed.size()));
    CHECK(url(embed, e.links[0]) == u"photo.jpg");
    CHECK(all(e, 0, 1, Marker));

    CHECK(!parseInline(u"[link](x)").links[0].image);
    CHECK(!parseInline(u"[[note]]").links[0].image);
}

TEST_CASE(autolinks)
{
    const std::u16string_view text = u"go https://ex.com/a_b_c. now";
    const auto r = parseInline(text);
    CHECK(r.links.size() == 1);
    CHECK(url(text, r.links[0]) == u"https://ex.com/a_b_c");
    CHECK(none(r, 0, int(text.size()), Italic));
    CHECK(none(r, 23, 24, Link));
}

TEST_CASE(inline_footnotes)
{
    const std::u16string_view text = u"Fact^[with a **bold** source] and [^1] and x^2 and ^[] none";
    const InlineResult r = parseInline(text);
    int inlineNotes = 0;
    for (const FootnoteRange &f : r.footnotes) {
        if (!f.inlineNote)
            continue;
        ++inlineNotes;
        CHECK(text.substr(size_t(f.labelStart), size_t(f.labelEnd - f.labelStart)) == u"with a **bold** source");
        CHECK(r.styles[size_t(f.start)] & Marker);
        CHECK(r.styles[size_t(f.labelStart)] & InlineFootnote);
    }
    CHECK(inlineNotes == 1);
    // Emphasis inside still works.
    CHECK(r.styles[text.find(u"bold")] & Bold);
}

TEST_CASE(inline_html_tags)
{
    const auto r = parseInline(u"H<sub>2</sub>O x<sup>2</sup> <u>**a**</u>");
    CHECK(all(r, 1, 6, Marker) && all(r, 6, 7, Subscript) && none(r, 6, 7, Marker) && all(r, 7, 13, Marker));
    CHECK(none(r, 0, 1, 0xFFFFFFFF) && none(r, 13, 15, 0xFFFFFFFF));
    CHECK(all(r, 16, 21, Marker) && all(r, 21, 22, Superscript) && all(r, 22, 28, Marker));
    CHECK(all(r, 29, 32, Marker) && all(r, 32, 37, Underline) && all(r, 34, 35, Bold)); // Markdown inside
    CHECK(all(r, 37, 41, Marker) && r.styles.size() == 41);

    const auto keys = parseInline(u"Press <KBD>Ctrl</kbd> or <mark>this</mark>");
    CHECK(all(keys, 6, 11, Marker) && all(keys, 11, 15, Kbd) && all(keys, 15, 21, Marker));
    CHECK(all(keys, 31, 35, Highlight));
    // Unclosed, empty, with attributes, or in code: left alone.
    for (std::u16string_view text : {std::u16string_view(u"a <u>b"), std::u16string_view(u"<u></u>"),
                                     std::u16string_view(u"<u class=x>b</u>"), std::u16string_view(u"`<u>b</u>`")}) {
        const auto plain = parseInline(text);
        CHECK(none(plain, 0, int(text.size()), Underline));
        CHECK(text.front() == u'`' || none(plain, 0, int(text.size()), Marker));
    }
    const auto b = parseInline(u"<b>x</b><i>y</i><s>z</s><del>w</del>");
    CHECK(all(b, 3, 4, Bold) && all(b, 11, 12, Italic) && all(b, 19, 20, Strike) && all(b, 29, 30, Strike));
}
