#include "TestHarness.h"
#include "markdown/JsonCanvas.h"

namespace {

// What Obsidian 1.x writes.
const std::u16string obsidian =
    u"{\n"
    u"\t\"nodes\":[\n"
    u"\t\t{\"id\":\"a1b2c3d4e5f60718\",\"type\":\"group\",\"x\":-400,\"y\":-300,\"width\":800,\"height\":600,\"label\":\"Ideas\"},\n"
    u"\t\t{\"id\":\"8132d4d894c80022\",\"type\":\"text\",\"text\":\"# Hello\\n\\n**world** \\\"quoted\\\" é\",\"x\":-125,\"y\":-30,\"width\":250,\"height\":60,\"color\":\"4\"},\n"
    u"\t\t{\"id\":\"f00\",\"type\":\"file\",\"file\":\"notes/Plan.md\",\"subpath\":\"#Goals\",\"x\":200,\"y\":100,\"width\":400,\"height\":400,\"styleAttributes\":{\"border\":\"dashed\"}},\n"
    u"\t\t{\"id\":\"l1\",\"type\":\"link\",\"url\":\"https://jsoncanvas.org\",\"x\":0,\"y\":200,\"width\":300,\"height\":200}\n"
    u"\t],\n"
    u"\t\"edges\":[\n"
    u"\t\t{\"id\":\"e1\",\"fromNode\":\"8132d4d894c80022\",\"fromSide\":\"right\",\"toNode\":\"f00\",\"toSide\":\"left\",\"label\":\"leads to\",\"color\":\"#ff0000\"}\n"
    u"\t]\n"
    u"}";

} // namespace

TEST_CASE(json_canvas_reads_obsidian_files)
{
    std::u16string error;
    const auto canvas = canvas::parse(obsidian, &error);
    CHECK(canvas.has_value());
    if (!canvas)
        return;
    CHECK(canvas->nodes.size() == 4);
    CHECK(canvas->edges.size() == 1);
    const canvas::Node *text = canvas->node(u"8132d4d894c80022");
    CHECK(text && text->type == u"text");
    CHECK(text->text == u"# Hello\n\n**world** \"quoted\" é");
    CHECK(text->x == -125 && text->width == 250 && text->color == u"4");
    CHECK(canvas->nodes[0].label == u"Ideas");
    CHECK(canvas->node(u"f00")->file == u"notes/Plan.md");
    CHECK(canvas->node(u"f00")->subpath == u"#Goals");
    CHECK(canvas->node(u"l1")->url == u"https://jsoncanvas.org");
    CHECK(canvas->edges[0].fromSide == u"right");
    CHECK(canvas->edges[0].toEnd.empty()); // the default: an arrow
    CHECK(canvas->edges[0].label == u"leads to");
    // Written back unchanged, byte for byte, unknown keys included.
    CHECK(canvas::write(*canvas) == obsidian);
}

TEST_CASE(json_canvas_edits_change_only_what_changed)
{
    auto canvas = *canvas::parse(obsidian);
    canvas.node(u"8132d4d894c80022")->x = 10;
    canvas.node(u"8132d4d894c80022")->color.clear();
    canvas.node(u"l1")->color = u"2";
    const std::u16string out = canvas::write(canvas);
    CHECK(out.find(u"\"text\":\"# Hello\\n\\n**world** \\\"quoted\\\" é\",\"x\":10,\"y\":-30,\"width\":250,\"height\":60}") != std::u16string::npos);
    CHECK(out.find(u"\"height\":200,\"color\":\"2\"}") != std::u16string::npos);
    CHECK(out.find(u"\"styleAttributes\":{\"border\":\"dashed\"}") != std::u16string::npos);

    // New nodes in Obsidian's key order; removing a node removes its edges.
    canvas::Node added;
    added.id = canvas::newId(canvas);
    CHECK(added.id.size() == 16);
    added.text = u"new";
    canvas.nodes.push_back(added);
    canvas.removeNode(u"f00");
    CHECK(canvas.edges.empty());
    const std::u16string again = canvas::write(canvas);
    CHECK(again.find(u"{\"id\":\"" + added.id + u"\",\"type\":\"text\",\"text\":\"new\",\"x\":0,\"y\":0,\"width\":250,\"height\":60}") != std::u16string::npos);
    CHECK(again.find(u"\"edges\":[]") != std::u16string::npos);
    CHECK(canvas::parse(again).has_value());
}

TEST_CASE(json_canvas_empty_and_broken_files)
{
    CHECK(canvas::parse(u"")->nodes.empty());
    CHECK(canvas::parse(u"{}")->nodes.empty());
    CHECK(canvas::write(*canvas::parse(u"{}")) == u"{\n\t\"nodes\":[],\n\t\"edges\":[]\n}");
    std::u16string error;
    CHECK(!canvas::parse(u"{\"nodes\":[", &error));
    CHECK(!error.empty());
    CHECK(!canvas::parse(u"[1,2]"));
    CHECK(!canvas::parse(u"{\"a\":tru}"));
    // Every prefix of a real file fails cleanly or parses.
    for (size_t n = 0; n < obsidian.size(); ++n)
        (void)canvas::parse(std::u16string_view(obsidian).substr(0, n));
    // JSON details: escapes, numbers, nesting, other top-level keys kept.
    const auto value = json::parse(u"{\"s\":\"a\\u00e9\\ud83d\\ude00\\/\",\"n\":-1.5e2,\"b\":[true,false,null]}");
    CHECK(value && value->find(u"s")->string == u"aé\U0001F600/");
    CHECK(value->find(u"n")->number == -150);
    CHECK(value->find(u"b")->array[0].boolean && !value->find(u"b")->array[1].boolean);
    const auto extra = canvas::parse(u"{\"nodes\":[],\"edges\":[],\"version\":\"1.0\"}");
    CHECK(canvas::write(*extra).find(u"\"version\":\"1.0\"") != std::u16string::npos);
}
