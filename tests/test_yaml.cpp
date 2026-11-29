#include "TestHarness.h"
#include "markdown/Yaml.h"

namespace {

// Written by Obsidian 1.15 after sorting a column (a base file).
const std::u16string obsidianBase = u"filters:\n"
                                    u"  and:\n"
                                    u"    - file.hasTag(\"book\")\n"
                                    u"formulas:\n"
                                    u"  ppr: (pages / rating).toFixed(1)\n"
                                    u"  label: if(read, \"yes \" + file.basename, file.basename)\n"
                                    u"properties:\n"
                                    u"  note.rating:\n"
                                    u"    displayName: Stars\n"
                                    u"views:\n"
                                    u"  - type: table\n"
                                    u"    name: All books\n"
                                    u"    order:\n"
                                    u"      - file.name\n"
                                    u"      - rating\n"
                                    u"      - formula.ppr\n"
                                    u"    sort:\n"
                                    u"      - property: pages\n"
                                    u"        direction: DESC\n"
                                    u"      - property: rating\n"
                                    u"        direction: DESC\n"
                                    u"  - type: table\n"
                                    u"    name: Long\n"
                                    u"    filters:\n"
                                    u"      and:\n"
                                    u"        - pages > 300\n"
                                    u"    order:\n"
                                    u"      - file.basename\n"
                                    u"      - pages\n";

} // namespace

TEST_CASE(yaml_reads_base_files)
{
    std::u16string error;
    const auto doc = yaml::parse(obsidianBase, &error);
    CHECK(doc.has_value());
    if (!doc)
        return;
    const json::Value *filters = doc->find(u"filters");
    CHECK(filters && filters->find(u"and") && filters->find(u"and")->array.size() == 1);
    CHECK(filters->find(u"and")->array[0].string == u"file.hasTag(\"book\")");
    CHECK(doc->find(u"formulas")->find(u"label")->string == u"if(read, \"yes \" + file.basename, file.basename)");
    CHECK(doc->find(u"properties")->find(u"note.rating")->find(u"displayName")->string == u"Stars");
    const json::Value *views = doc->find(u"views");
    CHECK(views && views->array.size() == 2);
    CHECK(views->array[0].find(u"order")->array.size() == 3);
    CHECK(views->array[0].find(u"sort")->array[1].find(u"direction")->string == u"DESC");
    CHECK(views->array[1].find(u"filters")->find(u"and")->array[0].string == u"pages > 300");
    // Written back as Obsidian writes it.
    CHECK(yaml::write(*doc) == obsidianBase);
}

TEST_CASE(yaml_scalars_and_quoting)
{
    const auto doc = yaml::parse(u"a: 'status != \"done\"'\n"
                                 u"b: \"tab\\there\"\n"
                                 u"c: 12\n"
                                 u"d: -3.5\n"
                                 u"e: true\n"
                                 u"f: ~\n"
                                 u"g: [x, 'y z', 3]\n"
                                 u"h: {k: v, n: 1}\n"
                                 u"i: it''s # a comment\n"
                                 u"j: 'it''s'\n"
                                 u"k: |\n  line one\n  line two\n"
                                 u"l: >-\n  folded\n  text\n"
                                 u"m:\n- compact\n- list\n"
                                 u"n: \"#not a comment\"\n");
    CHECK(doc.has_value());
    if (!doc)
        return;
    CHECK(doc->find(u"a")->string == u"status != \"done\"");
    CHECK(doc->find(u"b")->string == u"tab\there");
    CHECK(doc->find(u"c")->number == 12);
    CHECK(doc->find(u"d")->number == -3.5);
    CHECK(doc->find(u"e")->boolean);
    CHECK(doc->find(u"f")->type == json::Value::Type::Null);
    CHECK(doc->find(u"g")->array.size() == 3 && doc->find(u"g")->array[1].string == u"y z");
    CHECK(doc->find(u"h")->find(u"n")->number == 1);
    CHECK(doc->find(u"i")->string == u"it''s");
    CHECK(doc->find(u"j")->string == u"it's");
    CHECK(doc->find(u"k")->string == u"line one\nline two\n");
    CHECK(doc->find(u"l")->string == u"folded text");
    CHECK(doc->find(u"m")->array.size() == 2);
    CHECK(doc->find(u"n")->string == u"#not a comment");

    // Quotes only where a plain scalar would read differently.
    json::Value v;
    v.type = json::Value::Type::Object;
    for (const auto &[key, text] : std::vector<std::pair<std::u16string, std::u16string>>{
             {u"plain", u"file.hasTag(\"x\")"}, {u"number", u"12"}, {u"bool", u"true"}, {u"colon", u"a: b"},
             {u"bang", u"!read"}, {u"empty", u""}, {u"quote", u"it's"}, {u"lines", u"a\nb"}})
        v.object.emplace_back(key, json::Value::fromString(text));
    const std::u16string out = yaml::write(v);
    CHECK(out == u"plain: file.hasTag(\"x\")\nnumber: '12'\nbool: 'true'\ncolon: 'a: b'\nbang: '!read'\nempty: ''\n"
                 u"quote: it's\nlines: \"a\\nb\"\n");
    const auto back = yaml::parse(out);
    CHECK(back && back->find(u"number")->string == u"12" && back->find(u"lines")->string == u"a\nb");
}

TEST_CASE(yaml_errors_and_edge_cases)
{
    std::u16string error;
    CHECK(!yaml::parse(u"a: 1\na: 2\n", &error));
    CHECK(error.find(u"duplicate") != std::u16string::npos);
    CHECK(yaml::parse(u"")->type == json::Value::Type::Null);
    CHECK(yaml::parse(u"# only a comment\n")->type == json::Value::Type::Null);
    CHECK(yaml::parse(u"views:\n  - type: table\n    name: Table\n")->find(u"views")->array[0].find(u"name")->string == u"Table");
    // Every prefix of a real file: parsed or refused, never a crash.
    for (size_t n = 0; n < obsidianBase.size(); ++n)
        (void)yaml::parse(std::u16string_view(obsidianBase).substr(0, n));
}
