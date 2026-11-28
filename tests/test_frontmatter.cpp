#include "TestHarness.h"
#include "markdown/Frontmatter.h"

using namespace md;

namespace {

using Values = std::vector<std::u16string>;

const std::u16string note = u"---\n"
                            u"title: My note\n"
                            u"tags:\n"
                            u"  - one\n"
                            u"  - two\n"
                            u"count: 3\n"
                            u"# a comment\n"
                            u"done: false\n"
                            u"due: 2024-05-01\n"
                            u"when: 2024-05-01T10:30\n"
                            u"code: \"123\"\n"
                            u"aliases: [First, \"Sec, ond\"]\n"
                            u"empty:\n"
                            u"nested:\n"
                            u"  a: 1\n"
                            u"---\n"
                            u"Body\n";

} // namespace

TEST_CASE(frontmatter_reads_properties_and_types)
{
    const Frontmatter f = parseFrontmatter(note);
    CHECK(f.present && !f.broken && f.closeLine == 15);
    CHECK(f.properties.size() == 10);
    const auto *title = f.find(u"title");
    CHECK(title && title->values == Values{u"My note"} && !title->list && inferType(*title) == PropertyType::Text);
    const auto *tags = f.find(u"tags");
    CHECK(tags && tags->list && tags->values == (Values{u"one", u"two"}) && tags->line == 2 && tags->lastLine == 4);
    CHECK(inferType(*tags) == PropertyType::Tags);
    CHECK(inferType(*f.find(u"count")) == PropertyType::Number);
    CHECK(inferType(*f.find(u"done")) == PropertyType::Checkbox);
    CHECK(inferType(*f.find(u"due")) == PropertyType::Date);
    CHECK(inferType(*f.find(u"when")) == PropertyType::DateTime);
    const auto *code = f.find(u"code");
    CHECK(code->quoted && code->values == Values{u"123"} && inferType(*code) == PropertyType::Text);
    const auto *aliases = f.find(u"aliases");
    CHECK(aliases->inlineList && aliases->values == (Values{u"First", u"Sec, ond"}));
    CHECK(inferType(*aliases) == PropertyType::List);
    CHECK(f.find(u"empty")->values == Values{u""} && !f.find(u"empty")->list);
    const auto *nested = f.find(u"nested");
    CHECK(nested->complex && nested->lastLine == 14);

    CHECK(!parseFrontmatter(u"Body\n---\n").present);
    CHECK(parseFrontmatter(u"---\ntitle: x\n").broken);
    CHECK(parseFrontmatter(u"---\r\ntitle: x\r\n...\r\n").find(u"title")->values == Values{u"x"});
    CHECK(parseFrontmatter(u"---\n\"my key\": v # note\n---\n").find(u"my key")->values == Values{u"v"});
    CHECK(parseFrontmatter(u"---\nurl: http://a.b/c\n---\n").find(u"url")->values == Values{u"http://a.b/c"});
    CHECK(parseFrontmatter(u"---\ntext: |\n  long\n---\n").properties[0].complex);
}

TEST_CASE(frontmatter_values_convert_between_types)
{
    const Frontmatter f = parseFrontmatter(note);
    CHECK(fits(PropertyType::Number, *f.find(u"count")) && !fits(PropertyType::Number, *f.find(u"title")));
    CHECK(fits(PropertyType::List, *f.find(u"title")) && !fits(PropertyType::Text, *f.find(u"tags")));
    CHECK(convertValues(PropertyType::Text, *f.find(u"tags")) == Values{u"one, two"});
    CHECK(convertValues(PropertyType::List, *f.find(u"title")) == Values{u"My note"});
    CHECK(convertValues(PropertyType::List, *f.find(u"empty")).empty());
    CHECK(convertValues(PropertyType::Number, *f.find(u"title")) == Values{u""});
    CHECK(convertValues(PropertyType::DateTime, *f.find(u"due")) == Values{u"2024-05-01T00:00"});
    CHECK(convertValues(PropertyType::Date, *f.find(u"when")) == Values{u"2024-05-01"});
    CHECK(isNumber(u"-1.5e3") && !isNumber(u"1.2.3") && !isNumber(u"-") && !isNumber(u"12a"));
    CHECK(isDate(u"2024-12-31") && !isDate(u"2024-13-01") && isDateTime(u"2024-01-01 08:00:05.5Z"));
}

TEST_CASE(frontmatter_yaml_values_are_quoted_when_needed)
{
    CHECK(yamlValue(u"plain text", false) == u"plain text");
    CHECK(yamlValue(u"[[Note]]", false) == u"\"[[Note]]\"");
    CHECK(yamlValue(u"a: b", false) == u"\"a: b\"");
    CHECK(yamlValue(u"#tag", false) == u"\"#tag\"");
    CHECK(yamlValue(u"123", false) == u"\"123\"" && yamlValue(u"123", true) == u"123");
    CHECK(yamlValue(u"true", false) == u"\"true\"" && yamlValue(u"true", true) == u"true");
    CHECK(yamlValue(u"say \"hi\"", false) == u"say \"hi\"");
    CHECK(yamlValue(u"\"hi\"", false) == u"\"\\\"hi\\\"\"");
    CHECK(yamlValue(u"a, b", false, true) == u"\"a, b\"" && yamlValue(u"a, b", false) == u"a, b");
    CHECK(yamlValue(u"", false) == u"\"\"");
}

TEST_CASE(frontmatter_edits_keep_everything_else)
{
    // A value: only its line changes.
    std::u16string text = setProperty(note, u"title", {u"New: title"}, false, false);
    CHECK(text.find(u"title: \"New: title\"\ntags:\n  - one\n") == 4);
    CHECK(text.substr(text.find(u"count")) == note.substr(note.find(u"count")));
    // A block list keeps its indentation; an inline list stays inline.
    text = setProperty(note, u"tags", {u"one", u"three"}, true, false);
    CHECK(text.find(u"tags:\n  - one\n  - three\ncount: 3\n") != std::u16string::npos);
    text = setProperty(note, u"aliases", {u"A", u"B, C"}, true, false);
    CHECK(text.find(u"aliases: [A, \"B, C\"]\n") != std::u16string::npos);
    // An emptied list leaves "key:".
    text = setProperty(note, u"tags", {}, true, false);
    CHECK(text.find(u"tags:\ncount: 3\n") != std::u16string::npos);
    // New properties go before the closing line; numbers stay plain when typed.
    text = setProperty(note, u"rating", {u"4.5"}, false, true);
    CHECK(text.find(u"  a: 1\nrating: 4.5\n---\nBody\n") != std::u16string::npos);
    text = setProperty(note, u"my key: x", {u"v"}, false, false);
    CHECK(text.find(u"\"my key: x\": v\n---") != std::u16string::npos);
    // No front matter yet: created at the top, with the text's line endings.
    CHECK(setProperty(u"Body\r\n", u"a", {u"b"}, false, false) == u"---\r\na: b\r\n---\r\nBody\r\n");
    CHECK(setProperty(u"", u"a", {}, false, false) == u"---\na:\n---\n");
    // A broken one is left alone.
    CHECK(setProperty(u"---\nx: 1\n", u"a", {u"b"}, false, false) == u"---\nx: 1\n");
}

TEST_CASE(frontmatter_remove_rename_sort_clear)
{
    std::u16string text = removeProperty(note, u"tags");
    CHECK(text.find(u"title: My note\ncount: 3\n") != std::u16string::npos);
    text = removeProperty(note, u"nested");
    CHECK(text.find(u"empty:\n---\nBody") != std::u16string::npos);
    CHECK(removeProperty(note, u"missing") == note);

    text = renameProperty(note, u"count", u"total");
    CHECK(text.find(u"\ntotal: 3\n") != std::u16string::npos);
    CHECK(renameProperty(note, u"count", u"title") == note); // taken
    CHECK(renameProperty(note, u"count", u"  ") == note);
    CHECK(renameProperty(u"---\n\"a b\": 1\n---\n", u"a b", u"c") == u"---\nc: 1\n---\n");

    const std::u16string small = u"---\nb: 2\n# about c\nc:\n  - x\na: 1\n---\nBody";
    CHECK(sortProperties(small, false) == u"---\na: 1\nb: 2\n# about c\nc:\n  - x\n---\nBody");
    CHECK(sortProperties(small, true) == u"---\nc:\n  - x\nb: 2\n# about c\na: 1\n---\nBody");

    CHECK(clearProperties(note) == u"Body\n");
    CHECK(clearProperties(u"---\na: 1\n---") == u"");
    CHECK(clearProperties(u"Body") == u"Body");
}

TEST_CASE(frontmatter_copy_and_paste)
{
    CHECK(propertySource(note, u"tags") == u"tags:\n  - one\n  - two\n");
    const std::u16string pasted = pasteProperties(u"Body", u"tags:\n  - x\ncount: 7\nname: \"12\"");
    CHECK(pasted == u"---\ntags:\n  - x\ncount: 7\nname: \"12\"\n---\nBody");
    CHECK(pasteProperties(note, u"title: Other").find(u"title: Other\ntags:") == 4);
}
