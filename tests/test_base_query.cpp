#include "TestHarness.h"
#include "markdown/BaseQuery.h"
#include "markdown/Yaml.h"

using namespace bases;

namespace {

Value number(double n) { return Value::fromNumber(n); }
Value text(std::u16string s) { return Value::fromString(std::move(s)); }
Value date(int y, int m, int d, int h = -1, int mi = 0) { return Value::fromDate(dateFromParts(y, m, d, h < 0 ? 0 : h, mi), h >= 0); }
Value tags(std::initializer_list<std::u16string> items)
{
    Value v;
    v.type = Value::Type::List;
    for (const auto &item : items)
        v.list.push_back(text(item));
    return v;
}
Value link(std::u16string target)
{
    Value v;
    v.type = Value::Type::Link;
    v.text = std::move(target);
    return v;
}

File file(std::u16string path)
{
    File f;
    f.path = path;
    const size_t slash = path.rfind(u'/');
    f.name = slash == std::u16string::npos ? path : path.substr(slash + 1);
    f.folder = slash == std::u16string::npos ? std::u16string() : path.substr(0, slash);
    const size_t dot = f.name.rfind(u'.');
    f.basename = f.name.substr(0, dot);
    f.ext = f.name.substr(dot + 1);
    f.size = 100;
    return f;
}

// The vault the expected results were read from in Obsidian 1.15.
Context vault()
{
    Context c;
    c.now = dateFromParts(2026, 11, 29, 12, 0);
    File dune = file(u"books/Dune.md");
    dune.properties = {{u"tags", tags({u"book", u"scifi"})}, {u"rating", number(5)}, {u"pages", number(412)},
                       {u"read", Value::fromBool(true)}, {u"started", date(2024, 1, 10)},
                       {u"author", link(u"Frank Herbert")}, {u"status", text(u"done")}};
    dune.tags = {u"book", u"scifi"};
    dune.links = {u"Frank Herbert"};
    File emma = file(u"books/Emma.md");
    emma.properties = {{u"tags", tags({u"book"})}, {u"rating", number(3)}, {u"pages", number(474)},
                       {u"read", Value::fromBool(false)}, {u"started", date(2023, 5, 2)}, {u"status", text(u"reading")}};
    emma.tags = {u"book", u"classic"};
    File neuro = file(u"books/Neuromancer.md");
    neuro.properties = {{u"tags", tags({u"book", u"scifi"})}, {u"rating", number(4)}, {u"pages", number(271)},
                        {u"read", Value::fromBool(true)}, {u"started", date(2024, 3, 15, 18, 30)}, {u"status", text(u"done")}};
    neuro.tags = {u"book", u"scifi"};
    File idea = file(u"notes/Idea.md");
    idea.properties = {{u"tags", tags({u"idea"})}, {u"status", text(u"draft")}};
    idea.tags = {u"idea"};
    idea.links = {u"Dune"};
    c.files = {dune, emma, neuro, idea, file(u"Frank Herbert.md"), file(u"pic.png")};
    c.resolveLinks();
    return c;
}

std::u16string shown(const char16_t *expression, int fileIndex = 0)
{
    static const Context context = vault();
    static const json::Value base = *yaml::parse(u"formulas:\n  ppr: (pages / rating).toFixed(1)\n");
    return display(evaluate(expression, base, fileIndex, context), context);
}

} // namespace

TEST_CASE(base_expressions_match_obsidian)
{
    // Expression => what Obsidian 1.15 showed for Dune (booleans as true/false; dates as YYYY-MM-DD here).
    CHECK(shown(u"file.name") == u"Dune.md");
    CHECK(shown(u"file.basename") == u"Dune");
    CHECK(shown(u"file.folder") == u"books");
    CHECK(shown(u"file.ext") == u"md");
    CHECK(shown(u"file.path") == u"books/Dune.md");
    CHECK(shown(u"started.year") == u"2024");
    CHECK(shown(u"started + \"1 day\"") == u"2024-01-11");
    CHECK(shown(u"started.format(\"DD.MM.YYYY\")") == u"10.01.2024");
    CHECK(shown(u"status.upper()") == u"Cannot find function \"upper\" on type String");
    CHECK(shown(u"tags.contains(\"scifi\")") == u"true");
    CHECK(shown(u"tags.length") == u"2");
    CHECK(shown(u"pages * 2 + 1") == u"825");
    CHECK(shown(u"rating / 2") == u"2.5");
    CHECK(shown(u"author") == u"Frank Herbert");
    CHECK(shown(u"file.hasLink(\"Frank Herbert\")") == u"true");
    CHECK(shown(u"\"x\".repeat(3)") == u"xxx");
    CHECK(shown(u"status.title()") == u"Done");
    CHECK(shown(u"pages.toFixed(2)") == u"412.00");
    CHECK(shown(u"(rating / 3).round(2)") == u"1.67");
    CHECK(shown(u"max(rating, 4)") == u"5");
    CHECK(shown(u"file.inFolder(\"books\")") == u"true");
    CHECK(shown(u"10 % 4") == u"2");
    CHECK(shown(u"!read") == u"false");
    CHECK(shown(u"status == \"done\" && rating >= 5") == u"true");
    CHECK(shown(u"status.contains(\"on\")") == u"true");
    CHECK(shown(u"number(\"3.5\") + 1") == u"4.5");
    CHECK(shown(u"date(\"2024-02-29\") + \"1 year\"") == u"2025-03-01");
    CHECK(shown(u"started.date()") == u"2024-01-10");
    CHECK(shown(u"missing") == u"");
    CHECK(shown(u"missing.isEmpty()") == u"true");
    CHECK(shown(u"\"a\" + 1") == u"a1");
    CHECK(shown(u"started < date(\"2024-02-01\")") == u"true");
    CHECK(shown(u"if(missing, \"y\", \"n\")") == u"n");
    CHECK(shown(u"tags[0]") == u"book");
    CHECK(shown(u"status.slice(0, 2)") == u"do");
    CHECK(shown(u"status.split(\"o\")") == u"d, ne");
    CHECK(shown(u"7 / 2") == u"3.5");
    CHECK(shown(u"0.1 + 0.2") == u"0.30000000000000004");
    CHECK(shown(u"rating.isEmpty()") == u"false");
    CHECK(shown(u"file.hasTag(\"scifi\")") == u"true");
    CHECK(shown(u"file.hasTag(\"sci\")") == u"false");
    CHECK(shown(u"started - date(\"2024-01-01\")") == u"9 days");
    CHECK(shown(u"date(\"2024-01-10 10:30\").hour") == u"10");
    CHECK(shown(u"tags.containsAny(\"x\", \"book\")") == u"true");
    CHECK(shown(u"status.startsWith(\"do\")") == u"true");
    CHECK(shown(u"(pages > 300) + 1") == u"Invalid operator between Boolean and Number");
    CHECK(shown(u"\"abc\".length") == u"3");
    CHECK(shown(u"read == true") == u"true");
    CHECK(shown(u"rating == \"5\"") == u"true");
    CHECK(shown(u"file.backlinks") == u"Idea");
    CHECK(shown(u"author.asFile().name") == u"Frank Herbert.md");
    CHECK(shown(u"list(rating)") == u"5");
    CHECK(shown(u"status.reverse()") == u"enod");
    CHECK(shown(u"tags.unique().length") == u"2");
    CHECK(shown(u"started.month") == u"1");
    CHECK(shown(u"file.hasProperty(\"author\")") == u"true");
    CHECK(shown(u"formula.ppr") == u"82.4");
    CHECK(shown(u"note[\"rating\"] + note.pages") == u"417");
    CHECK(shown(u"tags.map(value + \"!\")") == u"book!, scifi!");
    CHECK(shown(u"tags.filter(value != \"book\")") == u"scifi");
    CHECK(shown(u"[1, 2, 3].reduce(acc + value, 0)") == u"6");
    CHECK(shown(u"file.hasTag(\"classic\")", 1) == u"true"); // an inline tag
    CHECK(shown(u"\"unterminated") == u"Unterminated string");
    CHECK(shown(u"1 +") == u"Unexpected end of the formula");
}

TEST_CASE(base_views_filter_sort_and_group)
{
    const Context context = vault();
    const auto base = yaml::parse(u"filters:\n"
                                  u"  and:\n"
                                  u"    - file.hasTag(\"book\")\n"
                                  u"formulas:\n"
                                  u"  ppr: (pages / rating).toFixed(1)\n"
                                  u"  label: 'if(read, \"yes \" + file.basename, file.basename)'\n"
                                  u"properties:\n"
                                  u"  note.rating:\n"
                                  u"    displayName: Stars\n"
                                  u"views:\n"
                                  u"  - type: table\n"
                                  u"    name: All books\n"
                                  u"    order: [file.name, rating, pages, formula.ppr, formula.label, started]\n"
                                  u"    sort:\n"
                                  u"      - property: rating\n"
                                  u"        direction: DESC\n"
                                  u"    summaries:\n"
                                  u"      pages: Average\n"
                                  u"      rating: Max\n"
                                  u"  - type: cards\n"
                                  u"    name: Long\n"
                                  u"    filters:\n"
                                  u"      and:\n"
                                  u"        - pages > 300\n"
                                  u"    order: [file.basename, pages]\n"
                                  u"    groupBy:\n"
                                  u"      property: status\n"
                                  u"      direction: ASC\n"
                                  u"    limit: 5\n");
    CHECK(base.has_value());
    CHECK((viewNames(*base) == std::vector<std::u16string>{u"All books", u"Long"}));

    // What Obsidian showed: Dune 5 412 82.4 "yes Dune", Neuromancer 4 271 67.8, Emma 3 474 158.0.
    const ViewResult all = run(*base, 0, context);
    CHECK(all.columns.size() == 6);
    CHECK(all.columns[0].label == u"file name");
    CHECK(all.columns[1].id == u"note.rating" && all.columns[1].label == u"Stars");
    CHECK(all.columns[3].label == u"ppr");
    CHECK(all.total == 3 && all.groups.size() == 1);
    std::vector<std::u16string> names, ppr, labels;
    for (const Row &row : all.groups[0].rows) {
        names.push_back(context.files[size_t(row.file)].basename);
        ppr.push_back(display(row.cells[3], context));
        labels.push_back(display(row.cells[4], context));
    }
    CHECK((names == std::vector<std::u16string>{u"Dune", u"Neuromancer", u"Emma"}));
    CHECK((ppr == std::vector<std::u16string>{u"82.4", u"67.8", u"158.0"}));
    CHECK((labels == std::vector<std::u16string>{u"yes Dune", u"yes Neuromancer", u"Emma"}));
    CHECK(display(all.groups[0].rows[1].cells[5], context) == u"2024-03-15 18:30");
    CHECK(all.summaries[2] == u"385.667");
    CHECK(all.summaries[1] == u"5");

    // The second view: its own filter, grouped by status, as cards.
    const ViewResult long_ = run(*base, 1, context);
    CHECK(long_.type == u"cards");
    CHECK(long_.total == 2);
    CHECK(long_.groups.size() == 2);
    CHECK(display(long_.groups[0].key, context) == u"done");
    CHECK(context.files[size_t(long_.groups[0].rows[0].file)].basename == u"Dune");
    CHECK(display(long_.groups[1].key, context) == u"reading");

    // No filters, no views: every file in a table of names, sorted naturally.
    const ViewResult everything = run(*yaml::parse(u""), 0, context);
    CHECK(everything.total == 6);
    CHECK(everything.columns.size() == 1 && everything.columns[0].id == u"file.name");
    CHECK(context.files[size_t(everything.groups[0].rows[0].file)].name == u"Dune.md");
    // Or, not, a limit.
    const auto other = yaml::parse(u"filters:\n  or:\n    - file.ext == \"png\"\n    - not:\n        - file.hasTag(\"book\")\n"
                                   u"views:\n  - type: table\n    limit: 2\n");
    const ViewResult some = run(*other, 0, context);
    CHECK(some.total == 3); // Idea, Frank Herbert, pic.png
    CHECK(some.groups[0].rows.size() == 2);
}

TEST_CASE(base_dates_and_durations)
{
    double ms = 0;
    bool time = false;
    CHECK(parseDate(u"2024-02-29", &ms, &time) && !time);
    CHECK(ms == dateFromParts(2024, 2, 29));
    CHECK(parseDate(u"2024-03-15T18:30", &ms, &time) && time);
    CHECK(!parseDate(u"15.03.2024", &ms, &time));
    CHECK(!parseDate(u"2024-13-01", &ms, &time));
    CHECK(shown(u"date(\"2024-01-31\") + \"1 month\"") == u"2024-03-02"); // JavaScript's overflow
    CHECK(shown(u"date(\"2024-01-10\") - \"2 weeks\"") == u"2023-12-27");
    CHECK(shown(u"date(\"2024-01-10\") + \"3h\"") == u"2024-01-10 03:00");
    CHECK(shown(u"date(\"2024-05-06\").format(\"dddd, MMMM D, YYYY [at] HH:mm\")") == u"Monday, May 6, 2024 at 00:00");
    CHECK(shown(u"(date(\"2024-01-10\") - date(\"2023-01-10\"))") == u"1 year");
    CHECK(shown(u"date(\"2026-11-28 12:00\").relative()") == u"a day ago");
    CHECK(shown(u"date(\"2026-12-01\").relative()") == u"in 2 days");
    CHECK(shown(u"today()") == u"2026-11-29");
    CHECK(shown(u"now().hour") == u"12");
    CHECK(shown(u"date(\"x\")") == u"Invalid date \"x\"");
}

TEST_CASE(base_this_is_the_embedding_note)
{
    const Context context = vault();
    const auto base = yaml::parse(u"filters:\n  and:\n    - file.hasLink(this.file)\n");
    // Notes linking to Dune (index 0): Idea.
    const ViewResult result = run(*base, 0, context, 0);
    CHECK(result.total == 1);
    CHECK(context.files[size_t(result.groups[0].rows[0].file)].basename == u"Idea");
    CHECK(display(evaluate(u"this.file.name", *base, 3, context, 0), context) == u"Dune.md");
}
