#include "TestHarness.h"
#include "markdown/BlockParser.h"
#include "markdown/InlineParser.h"
#include "markdown/NoteScan.h"

#include <string>
#include <vector>

using namespace md;

namespace {

std::u16string at(std::u16string_view text, int start, int end)
{
    return std::u16string(text.substr(start, end - start));
}

} // namespace

TEST_CASE(tags_follow_obsidian_rules)
{
    const std::u16string_view text = u"#start, mid #a/b-c_d end #zażółć #1 #12a x#no `#code` [#l](u) #trail/";
    const InlineResult r = parseInline(text);
    std::vector<std::u16string> tags;
    for (const TagRange &tag : r.tags)
        tags.push_back(at(text, tag.start, tag.end));
    CHECK(tags.size() == 5);
    CHECK(tags.size() == 5 && tags[0] == u"#start" && tags[1] == u"#a/b-c_d" && tags[2] == u"#zażółć"
          && tags[3] == u"#12a" && tags[4] == u"#trail");
    CHECK(r.styles[0] & Tag);
    CHECK(!(r.styles[text.find(u"_d")] & Italic)); // no emphasis inside a tag
    CHECK(parseInline(u"# heading-like").tags.empty());
    CHECK(parseInline(u"https://x.com/#anchor").tags.empty());
}

TEST_CASE(footnotes_are_parsed)
{
    const std::u16string_view text = u"Text[^1] and [^note].";
    const InlineResult r = parseInline(text);
    CHECK(r.footnotes.size() == 2);
    CHECK(at(text, r.footnotes[0].labelStart, r.footnotes[0].labelEnd) == u"1");
    CHECK(!r.footnotes[0].definition);
    CHECK((r.styles[4] & Marker) && (r.styles[6] & Footnote));
    CHECK(r.links.empty());

    const InlineResult def = parseInline(u"[^1]: The note.");
    CHECK(def.footnotes.size() == 1 && def.footnotes[0].definition);
    CHECK(parseInline(u"[^ x]").footnotes.empty());
}

TEST_CASE(frontmatter_only_on_the_first_line)
{
    BlockState state;
    LineResult r = parseLine(u"---", state, std::nullopt, true);
    CHECK(r.info.type == BlockType::FrontmatterOpen);
    CHECK(BlockState::decode(r.next.encode()).block == BlockState::Block::Frontmatter);
    r = parseLine(u"title: X", r.next);
    CHECK(r.info.type == BlockType::FrontmatterLine);
    r = parseLine(u"---", r.next);
    CHECK(r.info.type == BlockType::FrontmatterClose);
    CHECK(r.next.block == BlockState::Block::None);
    CHECK(parseLine(u"---", {}, std::nullopt, false).info.type == BlockType::HorizontalRule);
}

TEST_CASE(callouts_are_recognized)
{
    LineResult r = parseLine(u"> [!warning]- Careful", {});
    CHECK(r.info.type == BlockType::Quote);
    CHECK(r.info.calloutStart == 2 && r.info.calloutEnd == 13 && r.info.calloutFold == u'-');
    r = parseLine(u"> [!NOTE]", {});
    CHECK(r.info.calloutStart == 2 && r.info.calloutEnd == 9 && r.info.calloutFold == 0);
    CHECK(parseLine(u"> [!] no", {}).info.calloutStart < 0);
    CHECK(parseLine(u"> plain", {}).info.calloutStart < 0);
}

TEST_CASE(notes_are_scanned)
{
    const NoteScan scan = scanNote(u"---\r\n"
                                   u"title: \"My note\"\r\n"
                                   u"tags: [alpha, \"#beta\"]\r\n"
                                   u"aliases:\r\n"
                                   u"  - one\r\n"
                                   u"  - two\r\n"
                                   u"---\r\n"
                                   u"# Intro *here*\r\n"
                                   u"See [[Other note#Part|alias]] and [x](sub/file.md) and https://x.com #gamma\r\n"
                                   u"```\r\n"
                                   u"# not a heading #nottag [[nolink]]\r\n"
                                   u"```\r\n"
                                   u"## Second\r\n"
                                   u"![[pic.png]] #alpha [[#Local]]\r\n");
    CHECK(scan.frontmatterEnd == 6);
    CHECK(scan.properties.size() == 3);
    CHECK(scan.properties.size() == 3 && scan.properties[0].key == u"title" && scan.properties[0].value == u"My note");
    CHECK(scan.properties.size() == 3 && scan.properties[2].key == u"aliases" && scan.properties[2].value == u"one, two");
    CHECK(scan.tags == std::vector<std::u16string>({u"alpha", u"beta", u"gamma"}));
    CHECK(scan.headings.size() == 2);
    CHECK(scan.headings.size() == 2 && scan.headings[0].text == u"Intro here" && scan.headings[0].line == 7
          && scan.headings[1].level == 2);
    CHECK(scan.links.size() == 3);
    CHECK(scan.links.size() == 3 && scan.links[0].target == u"Other note" && scan.links[0].anchor == u"Part"
          && scan.links[0].wiki);
    CHECK(scan.links.size() == 3 && scan.links[1].target == u"sub/file.md" && !scan.links[1].wiki);
    CHECK(scan.links.size() == 3 && scan.links[2].target == u"pic.png" && scan.links[2].embed);

    const NoteScan listTags = scanNote(u"---\ntags:\n  - x\n  - y\n---\n");
    CHECK(listTags.tags == std::vector<std::u16string>({u"x", u"y"}));
}

TEST_CASE(fold_ranges)
{
    const std::u16string text = u"# A\n"       // 0
                                u"text\n"      // 1
                                u"## B\n"      // 2
                                u"- item\n"    // 3
                                u"  - child\n" // 4
                                u"    more\n"  // 5
                                u"- next\n"    // 6
                                u"\n"          // 7
                                u"> [!tip]- T\n" // 8
                                u"> body\n"    // 9
                                u"> more\n"    // 10
                                u"\n"          // 11
                                u"# C\n"       // 12
                                u"end";        // 13
    const std::vector<BlockInfo> blocks = parseBlocks(splitLines(text));
    CHECK(foldEnd(blocks, 0) == 10); // up to # C, trailing blank kept
    CHECK(foldEnd(blocks, 2) == 10);
    CHECK(foldEnd(blocks, 3) == 5);
    CHECK(foldEnd(blocks, 4) == 5);
    CHECK(foldEnd(blocks, 6) == 6);
    CHECK(foldEnd(blocks, 8) == 10);
    CHECK(foldEnd(blocks, 1) == 1);
    CHECK(foldEnd(blocks, 12) == 13);
}

TEST_CASE(footnotes_of_a_note)
{
    const auto notes = md::scanFootnotes(u"Text with a note[^1] and another[^long].\n"
                                         u"Again[^1].\n"
                                         u"\n"
                                         u"```\n[^1] in code\n```\n"
                                         u"[^1]: The first note.\n"
                                         u"[^long]: A longer one\n"
                                         u"    over two lines.\n"
                                         u"[^unused]: Never referenced.\n"
                                         u"Missing[^none].\n");
    CHECK(notes.size() == 4);
    CHECK(notes[0].label == u"1" && notes[0].text == u"The first note." && notes[0].definitionLine == 6);
    CHECK((notes[0].references == std::vector<int>{0, 1}));
    CHECK(notes[1].label == u"long" && notes[1].text == u"A longer one over two lines.");
    CHECK(notes[2].label == u"unused" && notes[2].references.empty());
    CHECK(notes[3].label == u"none" && notes[3].definitionLine == -1);
}

TEST_CASE(inline_footnotes_in_the_list)
{
    const auto notes = md::scanFootnotes(u"A^[first] and B[^x].\nC^[second]\n[^x]: def\n");
    CHECK(notes.size() == 3);
    CHECK(notes[0].label == u"^1" && notes[0].text == u"first" && notes[0].definitionLine == 0);
    CHECK(notes[1].label == u"x");
    CHECK(notes[2].label == u"^2" && notes[2].text == u"second" && notes[2].references == std::vector<int>{1});
}

TEST_CASE(moving_a_section)
{
    const std::u16string text = u"# A\na\n## A1\na1\n# B\nb\n```\n# not a heading\n```\n# C\nc";
    // B (with its code block) before A.
    CHECK(md::moveSection(text, 4, 0) == u"# B\nb\n```\n# not a heading\n```\n# A\na\n## A1\na1\n# C\nc");
    // A (with A1) to the end: the old last line gets a line break.
    CHECK(md::moveSection(text, 0, -1) == u"# B\nb\n```\n# not a heading\n```\n# C\nc\n# A\na\n## A1\na1\n");
    // A1 alone, before C.
    CHECK(md::moveSection(text, 2, 9) == u"# A\na\n# B\nb\n```\n# not a heading\n```\n## A1\na1\n# C\nc");
    CHECK(md::sectionEnd(text, 0) == 4 && md::sectionEnd(text, 2) == 4 && md::sectionEnd(text, 9) == 11);
    // Into itself, or not a heading: nothing changes.
    CHECK(md::moveSection(text, 0, 2) == text);
    CHECK(md::moveSection(text, 0, 4) == text);
    CHECK(md::moveSection(text, 1, 0) == text);
    CHECK(md::moveSection(text, 7, 0) == text); // inside the code block
    // Line breaks are kept as they are.
    CHECK(md::moveSection(u"# A\r\na\r\n# B\r\nb", 2, 0) == u"# B\r\nb\r\n# A\r\na\r\n");
}

TEST_CASE(moving_a_section_keeps_blank_lines_between_sections)
{
    const std::u16string text = u"# Drag\n\n## First\n\none\n\n## Second\n\ntwo\n\n## Third\n\nthree\n";
    CHECK(md::moveSection(text, 10, 2) == u"# Drag\n\n## Third\n\nthree\n\n## First\n\none\n\n## Second\n\ntwo\n");
    CHECK(md::moveSection(text, 2, -1) == u"# Drag\n\n## Second\n\ntwo\n\n## Third\n\nthree\n\n## First\n\none\n");
}

TEST_CASE(hard_line_breaks_like_obsidian)
{
    CHECK(md::hardLineBreaks(u"one\ntwo\nthree\n\nnext\n") == u"one  \ntwo  \nthree\n\nnext\n");
    CHECK(md::hardLineBreaks(u"> a\n> b\n") == u"> a  \n> b\n");
    // Code, tables, headings and lists stay as they are; lines that break already too.
    const std::u16string other = u"```\nx\ny\n```\n| a | b |\n|---|---|\n| 1 | 2 |\n# H\ntext\\\nmore  \nend";
    CHECK(md::hardLineBreaks(other) == other);
    CHECK(md::hardLineBreaks(u"- a\n- b\n") == u"- a\n- b\n");
    CHECK(md::hardLineBreaks(u"a\r\nb\r\n") == u"a  \r\nb\r\n");
    CHECK(md::hardLineBreaks(u"") == u"");
}

TEST_CASE(deleting_a_footnote_and_its_references)
{
    const std::u16string text = u"Text[^a] and more[^b].\nAgain[^a] here.\n\n[^a]: The note\n    continued.\n[^b]: Other.\n";
    CHECK(md::deleteFootnote(text, u"a") == u"Text and more[^b].\nAgain here.\n\n[^b]: Other.\n");
    CHECK(md::deleteFootnote(text, u"b") == u"Text[^a] and more.\nAgain[^a] here.\n\n[^a]: The note\n    continued.\n");
    CHECK(md::deleteFootnote(text, u"none") == text);
    // Inline ones by number; code stays.
    CHECK(md::deleteFootnote(u"One^[first] two^[second]\n```\n[^a]\n```\n", u"^2") == u"One^[first] two\n```\n[^a]\n```\n");
    CHECK(md::deleteFootnote(u"a[^a]\r\n[^a]: x\r\n", u"a") == u"a\r\n");
}
