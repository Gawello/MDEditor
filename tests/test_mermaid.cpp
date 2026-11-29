#include "TestHarness.h"
#include "markdown/Mermaid.h"

#include <algorithm>
#include <cmath>

using namespace mermaid;

namespace {

const Node *nodeNamed(const Graph &graph, std::u16string_view id)
{
    for (const Node &n : graph.nodes) {
        if (n.id == id)
            return &n;
    }
    return nullptr;
}

int indexOf(const Graph &graph, std::u16string_view id)
{
    for (size_t i = 0; i < graph.nodes.size(); ++i) {
        if (graph.nodes[i].id == id)
            return int(i);
    }
    return -1;
}

bool hasEdge(const Graph &graph, std::u16string_view from, std::u16string_view to)
{
    const int a = indexOf(graph, from);
    const int b = indexOf(graph, to);
    return std::any_of(graph.edges.begin(), graph.edges.end(), [&](const Edge &e) { return e.from == a && e.to == b; });
}

const Edge *edgeBetween(const Graph &graph, std::u16string_view from, std::u16string_view to)
{
    const int a = indexOf(graph, from);
    const int b = indexOf(graph, to);
    for (const Edge &e : graph.edges) {
        if (e.from == a && e.to == b)
            return &e;
    }
    return nullptr;
}

LayoutSizes uniformSizes(const Graph &graph, Size node = {60, 30})
{
    LayoutSizes sizes;
    sizes.nodes.assign(graph.nodes.size(), node);
    for (const Edge &e : graph.edges)
        sizes.edgeLabels.push_back(e.label.empty() ? Size{} : Size{double(e.label.size()) * 7, 14});
    sizes.groupLabels.assign(graph.groups.size(), Size{50, 14});
    return sizes;
}

bool overlap(const Rect &a, const Rect &b)
{
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}

bool contains(const Rect &outer, const Rect &inner)
{
    return inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.width <= outer.x + outer.width
        && inner.y + inner.height <= outer.y + outer.height;
}

} // namespace

TEST_CASE(mermaid_diagram_types)
{
    CHECK(parse(u"graph TD\nA-->B").type == DiagramType::Flowchart);
    CHECK(parse(u"flowchart LR\nA-->B").graph.direction == Direction::LeftRight);
    CHECK(parse(u"graph\nA-->B").graph.direction == Direction::TopDown);
    CHECK(parse(u"graph BT\nA-->B").graph.direction == Direction::BottomUp);
    CHECK(parse(u"sequenceDiagram\nA->>B: hi").type == DiagramType::Sequence);
    CHECK(parse(u"pie\n\"a\": 1").type == DiagramType::Pie);
    CHECK(parse(u"stateDiagram-v2\n[*] --> A").type == DiagramType::State);
    CHECK(parse(u"classDiagram\nA <|-- B").type == DiagramType::Class);
    const Diagram block = parse(u"block-beta\na b");
    CHECK(block.type == DiagramType::Unsupported);
    CHECK(block.typeName == u"block-beta");
    CHECK(parse(u"").isEmpty());
    // Front matter, comments and directives before the type.
    const Diagram titled = parse(u"---\ntitle: Flow\n---\n%%{init: {'theme':'dark'}}%%\n%% note\ngraph TD\nA-->B");
    CHECK(titled.type == DiagramType::Flowchart);
    CHECK(titled.title == u"Flow");
    CHECK(titled.graph.nodes.size() == 2);
}

TEST_CASE(mermaid_flowchart_shapes)
{
    const Diagram d = parse(u"flowchart TD\n"
                            u"  a[Rect] --> b(Round) --> c([Stadium]) --> d[[Sub]]\n"
                            u"  e[(Database)] --> f((Circle)) --> g(((Double))) --> h>Flag]\n"
                            u"  i{Decide?} --> j{{Hex}} --> k[/Lean/] --> l[\\Alt\\]\n"
                            u"  m[/Trap\\] --> n[\\TrapAlt/]\n"
                            u"  o[\"Quoted [with] (brackets)\"] --> p[Line<br>break]\n"
                            u"  q@{ shape: diamond, label: \"New syntax\" }\n");
    const Graph &g = d.graph;
    const auto shape = [&](std::u16string_view id) { return nodeNamed(g, id)->shape; };
    CHECK(shape(u"a") == Shape::Rect);
    CHECK(shape(u"b") == Shape::Round);
    CHECK(shape(u"c") == Shape::Stadium);
    CHECK(shape(u"d") == Shape::Subroutine);
    CHECK(shape(u"e") == Shape::Cylinder);
    CHECK(shape(u"f") == Shape::Circle);
    CHECK(shape(u"g") == Shape::DoubleCircle);
    CHECK(shape(u"h") == Shape::Asymmetric);
    CHECK(shape(u"i") == Shape::Diamond);
    CHECK(shape(u"j") == Shape::Hexagon);
    CHECK(shape(u"k") == Shape::Parallelogram);
    CHECK(shape(u"l") == Shape::ParallelogramAlt);
    CHECK(shape(u"m") == Shape::Trapezoid);
    CHECK(shape(u"n") == Shape::TrapezoidAlt);
    CHECK(shape(u"q") == Shape::Diamond);
    CHECK(nodeNamed(g, u"i")->label == u"Decide?");
    CHECK(nodeNamed(g, u"o")->label == u"Quoted [with] (brackets)");
    CHECK(nodeNamed(g, u"p")->label == u"Line\nbreak");
    CHECK(nodeNamed(g, u"q")->label == u"New syntax");
    CHECK(g.nodes.size() == 17);
    CHECK(g.edges.size() == 11);
}

TEST_CASE(mermaid_flowchart_links)
{
    const Diagram d = parse(u"graph LR\n"
                            u"A --> B\n"
                            u"B --- C\n"
                            u"C -.-> D\n"
                            u"D ==> E\n"
                            u"E -->|yes| F\n"
                            u"F -- no --> G\n"
                            u"G -. maybe .-> H\n"
                            u"H == sure ==> I\n"
                            u"I <--> J\n"
                            u"J o--o K\n"
                            u"K x--x L\n"
                            u"L ---> M\n"
                            u"M ~~~ N\n"
                            u"N --x O\n"
                            u"my-node --> other.node\n");
    const Graph &g = d.graph;
    CHECK(edgeBetween(g, u"A", u"B")->endArrow == Arrow::Normal);
    CHECK(edgeBetween(g, u"A", u"B")->line == LineStyle::Solid);
    CHECK(edgeBetween(g, u"B", u"C")->endArrow == Arrow::None);
    CHECK(edgeBetween(g, u"C", u"D")->line == LineStyle::Dotted);
    CHECK(edgeBetween(g, u"D", u"E")->line == LineStyle::Thick);
    CHECK(edgeBetween(g, u"E", u"F")->label == u"yes");
    CHECK(edgeBetween(g, u"F", u"G")->label == u"no");
    CHECK(edgeBetween(g, u"F", u"G")->endArrow == Arrow::Normal);
    CHECK(edgeBetween(g, u"G", u"H")->label == u"maybe");
    CHECK(edgeBetween(g, u"G", u"H")->line == LineStyle::Dotted);
    CHECK(edgeBetween(g, u"H", u"I")->label == u"sure");
    CHECK(edgeBetween(g, u"H", u"I")->line == LineStyle::Thick);
    CHECK(edgeBetween(g, u"I", u"J")->startArrow == Arrow::Normal);
    CHECK(edgeBetween(g, u"I", u"J")->endArrow == Arrow::Normal);
    CHECK(edgeBetween(g, u"J", u"K")->startArrow == Arrow::Circle);
    CHECK(edgeBetween(g, u"J", u"K")->endArrow == Arrow::Circle);
    CHECK(edgeBetween(g, u"K", u"L")->endArrow == Arrow::Cross);
    CHECK(edgeBetween(g, u"L", u"M")->length == 2);
    CHECK(edgeBetween(g, u"M", u"N")->line == LineStyle::Invisible);
    CHECK(edgeBetween(g, u"N", u"O")->endArrow == Arrow::Cross);
    CHECK(hasEdge(g, u"my-node", u"other.node"));
    CHECK(nodeNamed(g, u"o") == nullptr); // markers aren't nodes
}

TEST_CASE(mermaid_flowchart_chains_groups_and_styles)
{
    const Diagram d = parse(u"graph TD; A-->B; B-->C\n"
                            u"A & B --> C & D --> E\n"
                            u"subgraph one [First group]\n"
                            u"  direction LR\n"
                            u"  x1 --> x2\n"
                            u"  subgraph inner\n"
                            u"    y1\n"
                            u"  end\n"
                            u"end\n"
                            u"subgraph Two words\n  z1\nend\n"
                            u"E --> one\n"
                            u"classDef hot fill:#f96,stroke:#333\n"
                            u"class A,B hot\n"
                            u"C:::hot --> F\n"
                            u"style D fill:#bbf,color:red\n"
                            u"click A callback\n"
                            u"linkStyle 0 stroke:red\n");
    const Graph &g = d.graph;
    CHECK(hasEdge(g, u"A", u"B"));
    CHECK(hasEdge(g, u"B", u"C"));
    CHECK(hasEdge(g, u"A", u"D"));
    CHECK(hasEdge(g, u"B", u"D"));
    CHECK(hasEdge(g, u"C", u"E"));
    CHECK(hasEdge(g, u"D", u"E"));
    CHECK(hasEdge(g, u"C", u"F"));
    CHECK(g.groups.size() == 3);
    CHECK(g.groups[0].id == u"one");
    CHECK(g.groups[0].label == u"First group");
    CHECK(g.groups[1].id == u"inner");
    CHECK(g.groups[1].parent == 0);
    CHECK(g.groups[2].label == u"Two words");
    CHECK(nodeNamed(g, u"x1")->group == 0);
    CHECK(nodeNamed(g, u"y1")->group == 1);
    CHECK(nodeNamed(g, u"z1")->group == 2);
    CHECK(nodeNamed(g, u"A")->group == -1);
    // A link to a subgraph goes to its first node; no node is made for the subgraph.
    CHECK(nodeNamed(g, u"one") == nullptr);
    CHECK(hasEdge(g, u"E", u"x1"));
    CHECK(nodeNamed(g, u"A")->fill == u"#f96");
    CHECK(nodeNamed(g, u"B")->stroke == u"#333");
    CHECK(nodeNamed(g, u"C")->fill == u"#f96");
    CHECK(nodeNamed(g, u"D")->fill == u"#bbf");
    CHECK(nodeNamed(g, u"D")->color == u"red");
    CHECK(nodeNamed(g, u"click") == nullptr);
    CHECK(nodeNamed(g, u"linkStyle") == nullptr);
}

TEST_CASE(mermaid_sequence_diagrams)
{
    const Diagram d = parse(u"sequenceDiagram\n"
                            u"  title Login\n"
                            u"  autonumber\n"
                            u"  participant B as Browser\n"
                            u"  actor U as User\n"
                            u"  U->>B: Opens page\n"
                            u"  B-->>+S: GET /\n"
                            u"  S-->>-B: 200 OK\n"
                            u"  loop Every minute\n"
                            u"    B-)S: ping\n"
                            u"  end\n"
                            u"  alt ok\n"
                            u"    S->B: fine\n"
                            u"  else failed\n"
                            u"    S-xB: error\n"
                            u"  end\n"
                            u"  Note right of U: thinks\n"
                            u"  note over B,S: Shared<br/>note\n"
                            u"  box Gray\n  participant Z\n  end\n"
                            u"  B<<->>S: both\n");
    const Sequence &s = d.sequence;
    CHECK(d.title == u"Login");
    CHECK(s.autonumber);
    CHECK(s.participants.size() == 4);
    CHECK(s.participants[0].label == u"Browser");
    CHECK(s.participants[1].actor);
    CHECK(s.participants[1].label == u"User");
    CHECK(s.participants[2].id == u"S");
    CHECK(s.participants[3].id == u"Z");
    std::vector<SequenceItem::Kind> kinds;
    for (const SequenceItem &item : s.items)
        kinds.push_back(item.kind);
    using K = SequenceItem::Kind;
    CHECK((kinds == std::vector<K>{K::Message, K::Message, K::Message, K::BlockStart, K::Message, K::BlockEnd,
                                   K::BlockStart, K::Message, K::BlockElse, K::Message, K::BlockEnd, K::Note, K::Note,
                                   K::Message}));
    CHECK(s.items[0].from == 1);
    CHECK(s.items[0].to == 0);
    CHECK(s.items[0].text == u"Opens page");
    CHECK(!s.items[0].dotted);
    CHECK(s.items[1].dotted);
    CHECK(s.items[1].activate);
    CHECK(s.items[2].deactivate);
    CHECK(s.items[3].block == u"loop");
    CHECK(s.items[3].text == u"Every minute");
    CHECK(s.items[4].arrow == Arrow::Open);
    CHECK(s.items[7].arrow == Arrow::None);
    CHECK(s.items[8].text == u"failed");
    CHECK(s.items[9].arrow == Arrow::Cross);
    CHECK(s.items[11].placement == SequenceItem::Placement::RightOf);
    CHECK(s.items[12].placement == SequenceItem::Placement::Over);
    CHECK(s.items[12].from == 0);
    CHECK(s.items[12].to == 2);
    CHECK(s.items[12].text == u"Shared\nnote");
    CHECK(s.items[13].bidirectional);
}

TEST_CASE(mermaid_pie_charts)
{
    const Diagram d = parse(u"pie showData title Pets\n  \"Dogs\" : 386\n  \"Cats\": 85.5\n  \"Bad\" : x\n");
    CHECK(d.title == u"Pets");
    CHECK(d.pie.showData);
    CHECK(d.pie.slices.size() == 2);
    CHECK(d.pie.slices[1].label == u"Cats");
    CHECK(std::abs(d.pie.slices[1].value - 85.5) < 1e-9);
    const Diagram t = parse(u"pie\ntitle Other\n\"a\" : 0\n");
    CHECK(t.title == u"Other");
    CHECK(t.isEmpty()); // nothing to draw
}

TEST_CASE(mermaid_state_diagrams)
{
    const Diagram d = parse(u"stateDiagram-v2\n"
                            u"  direction LR\n"
                            u"  [*] --> Still\n"
                            u"  Still --> Moving : push\n"
                            u"  Moving --> [*]\n"
                            u"  state \"Long name\" as Long\n"
                            u"  Still : waiting\n"
                            u"  state fork <<fork>>\n"
                            u"  state Busy {\n"
                            u"    [*] --> Working\n"
                            u"    Working --> [*]\n"
                            u"  }\n"
                            u"  Moving --> Busy\n"
                            u"  note right of Still : a note\n"
                            u"  note left of Moving\n    long note\n  end note\n");
    const Graph &g = d.graph;
    CHECK(g.direction == Direction::LeftRight);
    CHECK(nodeNamed(g, u"Still")->label == u"waiting");
    CHECK(nodeNamed(g, u"Still")->shape == Shape::Round);
    CHECK(nodeNamed(g, u"Long")->label == u"Long name");
    CHECK(nodeNamed(g, u"fork")->shape == Shape::Fork);
    const Edge *push = edgeBetween(g, u"Still", u"Moving");
    CHECK(push && push->label == u"push");
    int starts = 0;
    int ends = 0;
    for (const Node &n : g.nodes) {
        starts += n.shape == Shape::Start;
        ends += n.shape == Shape::End;
    }
    CHECK(starts == 2); // one per level
    CHECK(ends == 2);
    CHECK(g.groups.size() == 1);
    CHECK(nodeNamed(g, u"Working")->group == 0);
    CHECK(nodeNamed(g, u"Busy") == nullptr); // a composite state is its group
    CHECK(hasEdge(g, u"Moving", u"Working") || std::any_of(g.edges.begin(), g.edges.end(), [&](const Edge &e) {
              return e.from == indexOf(g, u"Moving") && g.nodes[size_t(e.to)].group == 0;
          }));
    CHECK(nodeNamed(g, u"long") == nullptr); // the note's text isn't a state
}

TEST_CASE(mermaid_class_diagrams)
{
    const Diagram d = parse(u"classDiagram\n"
                            u"  Animal <|-- Duck\n"
                            u"  Animal \"1\" *-- \"many\" Leg : has\n"
                            u"  Animal o-- Zoo\n"
                            u"  Duck ..> Water\n"
                            u"  Duck ..|> Swimmer\n"
                            u"  Animal : +int age\n"
                            u"  Animal : +isMammal() bool\n"
                            u"  class Duck {\n"
                            u"    +String beakColor\n"
                            u"    +swim()$\n"
                            u"  }\n"
                            u"  class List~T~\n"
                            u"  <<interface>> Swimmer\n");
    const Graph &g = d.graph;
    const Node *animal = nodeNamed(g, u"Animal");
    CHECK(animal && animal->shape == Shape::Class);
    CHECK(animal->attributes == std::vector<std::u16string>{u"+int age"});
    CHECK(animal->methods == std::vector<std::u16string>{u"+isMammal() bool"});
    const Node *duck = nodeNamed(g, u"Duck");
    CHECK(duck->attributes == std::vector<std::u16string>{u"+String beakColor"});
    CHECK(duck->methods == std::vector<std::u16string>{u"+swim()"});
    CHECK(nodeNamed(g, u"List")->label == u"List<T>");
    CHECK(nodeNamed(g, u"Swimmer")->annotation == u"<<interface>>");
    CHECK(edgeBetween(g, u"Animal", u"Duck")->startArrow == Arrow::Triangle);
    const Edge *leg = edgeBetween(g, u"Animal", u"Leg");
    CHECK(leg->startArrow == Arrow::DiamondFilled);
    CHECK(leg->fromLabel == u"1");
    CHECK(leg->toLabel == u"many");
    CHECK(leg->label == u"has");
    CHECK(edgeBetween(g, u"Animal", u"Zoo")->startArrow == Arrow::Diamond);
    CHECK(edgeBetween(g, u"Duck", u"Water")->line == LineStyle::Dotted);
    CHECK(edgeBetween(g, u"Duck", u"Water")->endArrow == Arrow::Open);
    CHECK(edgeBetween(g, u"Duck", u"Swimmer")->endArrow == Arrow::Triangle);
}

TEST_CASE(mermaid_layout_ranks_follow_links)
{
    const Diagram d = parse(u"graph TD\nA --> B\nA --> C\nB --> D\nC --> D\nD --> A\nD -->|loop| D");
    const GraphLayout layout = layoutGraph(d.graph, uniformSizes(d.graph));
    const auto &n = layout.nodes;
    const auto center = [&](std::u16string_view id) { return n[size_t(indexOf(d.graph, id))].center(); };
    CHECK(center(u"A").y < center(u"B").y);
    CHECK(std::abs(center(u"B").y - center(u"C").y) < 1e-6);
    CHECK(center(u"B").y < center(u"D").y);
    // No two nodes overlap; everything is inside the size.
    for (size_t i = 0; i < n.size(); ++i) {
        CHECK(n[i].x >= 0 && n[i].y >= 0);
        CHECK(n[i].x + n[i].width <= layout.size.width && n[i].y + n[i].height <= layout.size.height);
        for (size_t j = i + 1; j < n.size(); ++j)
            CHECK(!overlap(n[i], n[j]));
    }
    // Edges start and end on the borders of their nodes.
    for (size_t e = 0; e < d.graph.edges.size(); ++e) {
        const auto &points = layout.edges[e];
        CHECK(points.size() >= 2);
    }
    const Edge &down = d.graph.edges[0];
    const Rect &a = n[size_t(down.from)];
    CHECK(std::abs(layout.edges[0].front().y - (a.y + a.height)) < 1e-6); // the bottom of A
    // The back edge D --> A goes upwards.
    CHECK(layout.edges[4].front().y > layout.edges[4].back().y);
    // B and C side by side, D centered under them (without the back edge pulling it aside).
    const Diagram diamond = parse(u"graph TD\nA --> B\nA --> C\nB --> D\nC --> D");
    const GraphLayout d2 = layoutGraph(diamond.graph, uniformSizes(diamond.graph));
    const auto c2 = [&](std::u16string_view id) { return d2.nodes[size_t(indexOf(diamond.graph, id))].center(); };
    CHECK(std::abs(c2(u"D").x - (c2(u"B").x + c2(u"C").x) / 2) < 1.0);
    CHECK(std::abs(c2(u"A").x - c2(u"D").x) < 1.0);
}

TEST_CASE(mermaid_layout_directions_and_labels)
{
    const Diagram d = parse(u"graph LR\nA -->|a long label| B --> C\nA --> C");
    const GraphLayout layout = layoutGraph(d.graph, uniformSizes(d.graph));
    const auto center = [&](std::u16string_view id) { return layout.nodes[size_t(indexOf(d.graph, id))].center(); };
    CHECK(center(u"A").x < center(u"B").x);
    CHECK(center(u"B").x < center(u"C").x);
    // The label sits between A and B, clear of both.
    const Point label = layout.edgeLabels[0];
    const Rect labelBox{label.x - 49, label.y - 7, 98, 14};
    CHECK(label.x > center(u"A").x && label.x < center(u"B").x);
    CHECK(!overlap(labelBox, layout.nodes[size_t(indexOf(d.graph, u"A"))]));
    CHECK(!overlap(labelBox, layout.nodes[size_t(indexOf(d.graph, u"B"))]));

    const Diagram up = parse(u"graph BT\nA --> B");
    const GraphLayout upLayout = layoutGraph(up.graph, uniformSizes(up.graph));
    CHECK(upLayout.nodes[0].y > upLayout.nodes[1].y);
    const Diagram left = parse(u"graph RL\nA --> B");
    const GraphLayout leftLayout = layoutGraph(left.graph, uniformSizes(left.graph));
    CHECK(leftLayout.nodes[0].x > leftLayout.nodes[1].x);
}

TEST_CASE(mermaid_layout_groups_box_their_nodes)
{
    const Diagram d = parse(u"graph TD\n"
                            u"start --> a1\nstart --> b1\n"
                            u"subgraph A\n a1 --> a2\n a1 --> a3\nend\n"
                            u"subgraph B\n b1 --> b2\n subgraph C\n c1\n end\n b2 --> c1\nend\n"
                            u"a2 --> b2\n");
    const GraphLayout layout = layoutGraph(d.graph, uniformSizes(d.graph));
    const Graph &g = d.graph;
    for (size_t v = 0; v < g.nodes.size(); ++v) {
        for (size_t group = 0; group < g.groups.size(); ++group) {
            bool member = false;
            for (int x = g.nodes[v].group; x >= 0; x = g.groups[size_t(x)].parent)
                member = member || x == int(group);
            if (member)
                CHECK(contains(layout.groups[group], layout.nodes[v]));
        }
    }
    CHECK(contains(layout.groups[1], layout.groups[2])); // C inside B
    // Nodes outside a group stay out of its box in their rank: the groups A and B don't overlap.
    CHECK(!overlap(layout.groups[0], layout.groups[1]));
}

TEST_CASE(mermaid_layout_of_larger_graphs_is_quick_and_untangled)
{
    // A ladder: the barycenter sweeps should find the crossing-free order.
    std::u16string text = u"graph TD\n";
    for (int i = 0; i < 40; ++i) {
        const std::u16string a = u"a" + std::u16string(1, char16_t(u'A' + i % 26)) + std::u16string(1, char16_t(u'0' + i / 26));
        const std::u16string b = u"b" + a.substr(1);
        text += u"root --> " + a + u"\n" + a + u" --> " + b + u"\n" + b + u" --> sink\n";
    }
    const Diagram d = parse(text);
    CHECK(d.graph.nodes.size() == 82);
    const GraphLayout layout = layoutGraph(d.graph, uniformSizes(d.graph));
    // Each a/b pair lines up vertically.
    for (size_t v = 0; v < d.graph.nodes.size(); ++v) {
        const std::u16string &id = d.graph.nodes[v].id;
        if (id.size() == 3 && id[0] == u'a') {
            const int b = indexOf(d.graph, u"b" + id.substr(1));
            CHECK(std::abs(layout.nodes[v].center().x - layout.nodes[size_t(b)].center().x) < 1.0);
        }
    }
}

TEST_CASE(mermaid_survives_every_truncation)
{
    // Half-typed diagrams: every prefix parses and lays out without going out of bounds.
    const std::u16string sources[] = {
        u"flowchart LR\nA[\"q\"] -->|x| B((c)) -.-> C{d} ==> D>e]\nsubgraph s [S]\nE & F --> G\nend\nG --> s\n"
        u"classDef k fill:#fff\nclass A k\nA:::k --o B\nX@{ label: \"y\" }\nA -- t --> C",
        u"sequenceDiagram\nparticipant A as X\nA->>+B: m\nloop l\nB-->>-A: r\nend\nNote over A,B: n\nalt a\nA-xB: q\nelse\nend\n",
        u"stateDiagram-v2\n[*] --> A\nstate B {\n[*] --> C\nC --> [*]\n}\nA --> B : go\nstate f <<fork>>\nB --> [*]",
        u"classDiagram\nA <|-- B\nA \"1\" *-- \"n\" C : has\nclass B {\n+x\n+y()\n}\n<<interface>> A\nB ..|> D",
        u"pie showData title T\n\"a\" : 1\n\"b\" : 2.5",
        u"gantt\ntitle G\nsection S\nA :a1, 2024-01-01, 3d\nB :after a1, 2w\nC :crit, milestone, 2024-02-01, 0d\nD : 12h",
        u"erDiagram\nA ||--o{ B : x\nB }|..|{ C : \"y z\"\nA {\n string name PK\n}",
        u"mindmap\n  root((R))\n    a\n      [b]\n    ))c((",
        u"timeline\n title T\n section S\n 2020 : a : b\n      : c\n 2021 : d",
    };
    for (const std::u16string &source : sources) {
        for (size_t length = 0; length <= source.size(); ++length) {
            const Diagram d = parse(std::u16string_view(source).substr(0, length));
            const GraphLayout layout = layoutGraph(d.graph, uniformSizes(d.graph));
            CHECK(layout.nodes.size() == d.graph.nodes.size());
            for (const Edge &e : d.graph.edges)
                CHECK(e.from >= 0 && e.to >= 0 && size_t(e.from) < d.graph.nodes.size() && size_t(e.to) < d.graph.nodes.size());
        }
    }
}

TEST_CASE(mermaid_gantt_charts)
{
    const Diagram d = parse(u"gantt\n"
                            u"    title A Gantt Diagram\n"
                            u"    dateFormat YYYY-MM-DD\n"
                            u"    axisFormat %d.%m\n"
                            u"    excludes weekends\n"
                            u"    section Section\n"
                            u"    A task           :a1, 2014-01-01, 30d\n"
                            u"    Another task     :after a1, 20d\n"
                            u"    section Another\n"
                            u"    Task in sec      :2014-01-12, 12d\n"
                            u"    another task     : 24d\n"
                            u"    Done task        :done, des1, 2014-01-06,2014-01-08\n"
                            u"    Crit             :crit, active, 2014-01-06, 24h\n"
                            u"    Milestone        :milestone, m1, 2014-01-20, 0d\n");
    CHECK(d.type == DiagramType::Gantt);
    CHECK(d.title == u"A Gantt Diagram");
    const Gantt &g = d.gantt;
    CHECK(g.axisFormat == u"%d.%m");
    CHECK(g.sections.size() == 2);
    CHECK(g.tasks.size() == 7);
    const double jan1 = daysFromDate(2014, 1, 1);
    CHECK(g.tasks[0].id == u"a1" && g.tasks[0].start == jan1 && g.tasks[0].end == jan1 + 30);
    CHECK(g.tasks[1].start == jan1 + 30 && g.tasks[1].end == jan1 + 50); // after a1
    CHECK(g.tasks[2].section == 1 && g.tasks[2].start == jan1 + 11);
    CHECK(g.tasks[3].start == g.tasks[2].end && g.tasks[3].end == g.tasks[2].end + 24); // after the previous one
    CHECK(g.tasks[4].done && g.tasks[4].end == jan1 + 7);
    CHECK(g.tasks[5].critical && g.tasks[5].active && g.tasks[5].end - g.tasks[5].start == 1);
    CHECK(g.tasks[6].milestone && g.tasks[6].start == g.tasks[6].end);
    int y = 0, m = 0, day = 0;
    dateFromDays(jan1 + 59, &y, &m, &day);
    CHECK(y == 2014 && m == 3 && day == 1);
}

TEST_CASE(mermaid_er_mindmap_and_timeline)
{
    const Diagram er = parse(u"erDiagram\n"
                             u"    CUSTOMER ||--o{ ORDER : places\n"
                             u"    ORDER ||--|{ LINE-ITEM : contains\n"
                             u"    CUSTOMER }|..|{ DELIVERY-ADDRESS : uses\n"
                             u"    CUSTOMER {\n"
                             u"        string name\n"
                             u"        string custNumber PK \"the id\"\n"
                             u"    }\n");
    CHECK(er.type == DiagramType::Er);
    CHECK(er.graph.nodes.size() == 4);
    const Edge *places = edgeBetween(er.graph, u"CUSTOMER", u"ORDER");
    CHECK(places && places->fromLabel == u"1" && places->toLabel == u"0..*" && places->label == u"places");
    CHECK(places->endArrow == Arrow::None);
    const Edge *uses = edgeBetween(er.graph, u"CUSTOMER", u"DELIVERY-ADDRESS");
    CHECK(uses && uses->line == LineStyle::Dotted && uses->fromLabel == u"1..*" && uses->toLabel == u"1..*");
    CHECK(nodeNamed(er.graph, u"CUSTOMER")->attributes == (std::vector<std::u16string>{u"string name", u"string custNumber PK the id"}));
    CHECK(nodeNamed(er.graph, u"LINE-ITEM")->shape == Shape::Entity);

    const Diagram mind = parse(u"mindmap\n"
                               u"  root((Mind map))\n"
                               u"    Origins\n"
                               u"      Long history\n"
                               u"      ::icon(fa fa-book)\n"
                               u"    Research\n"
                               u"      [Effectiveness]\n"
                               u"    Tools\n");
    CHECK(mind.type == DiagramType::Mindmap);
    CHECK(mind.graph.nodes.size() == 6);
    CHECK(mind.graph.nodes[0].label == u"Mind map" && mind.graph.nodes[0].shape == Shape::Circle);
    CHECK(mind.graph.edges.size() == 5);
    CHECK(mind.graph.edges[1].from == 1 && mind.graph.edges[1].to == 2); // Long history under Origins
    CHECK(mind.graph.edges[2].from == 0 && mind.graph.edges[2].to == 3); // Research under the root
    CHECK(mind.graph.nodes[4].shape == Shape::Rect && mind.graph.nodes[4].label == u"Effectiveness");

    const Diagram time = parse(u"timeline\n"
                               u"    title History of Social Media\n"
                               u"    section Early\n"
                               u"    2002 : LinkedIn\n"
                               u"    2004 : Facebook : Google\n"
                               u"         : Flickr\n"
                               u"    section Later\n"
                               u"    2005 : YouTube\n");
    CHECK(time.type == DiagramType::Timeline);
    CHECK(time.title == u"History of Social Media");
    CHECK(time.timeline.periods.size() == 3);
    CHECK(time.timeline.periods[1].events == (std::vector<std::u16string>{u"Facebook", u"Google", u"Flickr"}));
    CHECK(time.timeline.periods[2].section == 1);
    // Nothing to draw: empty.
    CHECK(parse(u"gantt\ntitle x\n").isEmpty());
    CHECK(parse(u"timeline\n").isEmpty());
}

TEST_CASE(mermaid_journey_and_quadrant)
{
    const Diagram journey = parse(u"journey\n"
                                  u"    title My working day\n"
                                  u"    section Go to work\n"
                                  u"      Make tea: 5: Me\n"
                                  u"      Go upstairs: 3: Me\n"
                                  u"      Do work: 1: Me, Cat\n"
                                  u"    section Go home\n"
                                  u"      Go downstairs: 7: Me\n"
                                  u"      Sit down: x: Me\n"
                                  u"      Rest: 4\n");
    CHECK(journey.type == DiagramType::Journey);
    CHECK(journey.title == u"My working day");
    CHECK(journey.journey.sections == (std::vector<std::u16string>{u"Go to work", u"Go home"}));
    CHECK(journey.journey.tasks.size() == 5); // "x" isn't a score
    CHECK(journey.journey.tasks[2].name == u"Do work" && journey.journey.tasks[2].score == 1);
    CHECK(journey.journey.tasks[2].actors == (std::vector<std::u16string>{u"Me", u"Cat"}));
    CHECK(journey.journey.tasks[3].score == 5 && journey.journey.tasks[3].section == 1); // clamped
    CHECK(journey.journey.tasks[4].actors.empty());
    CHECK(journey.journey.actors == (std::vector<std::u16string>{u"Me", u"Cat"}));

    const Diagram chart = parse(u"quadrantChart\n"
                                u"    title Reach and engagement of campaigns\n"
                                u"    x-axis Low Reach --> High Reach\n"
                                u"    y-axis Low Engagement\n"
                                u"    quadrant-1 We should expand\n"
                                u"    quadrant-3 Re-evaluate\n"
                                u"    Campaign A: [0.3, 0.6]\n"
                                u"    Campaign: B: [0.45, 1.23] radius: 10\n"
                                u"    Broken: [a, 0.2]\n");
    CHECK(chart.type == DiagramType::Quadrant);
    CHECK(chart.quadrant.xLow == u"Low Reach" && chart.quadrant.xHigh == u"High Reach");
    CHECK(chart.quadrant.yLow == u"Low Engagement" && chart.quadrant.yHigh.empty());
    CHECK(chart.quadrant.quadrants[0] == u"We should expand" && chart.quadrant.quadrants[1].empty());
    CHECK(chart.quadrant.quadrants[2] == u"Re-evaluate");
    CHECK(chart.quadrant.points.size() == 2);
    CHECK(chart.quadrant.points[0].label == u"Campaign A" && chart.quadrant.points[0].x == 0.3 && chart.quadrant.points[0].y == 0.6);
    CHECK(chart.quadrant.points[1].label == u"Campaign: B" && chart.quadrant.points[1].y == 1.0); // clamped
    CHECK(!chart.isEmpty() && !journey.isEmpty() && parse(u"journey\n title x\n").isEmpty());
}

TEST_CASE(mermaid_xy_chart)
{
    const Diagram chart = parse(u"xychart-beta\n"
                                u"    title \"Sales Revenue\"\n"
                                u"    x-axis [jan, feb, \"mar\"]\n"
                                u"    y-axis \"Revenue (in $)\" 4000 --> 11000\n"
                                u"    bar [5000, 6000, 7500]\n"
                                u"    line \"Trend\" [5000, 6500.5, -1]\n");
    CHECK(chart.type == DiagramType::XyChart);
    CHECK(chart.title == u"Sales Revenue");
    CHECK(chart.xy.categories == (std::vector<std::u16string>{u"jan", u"feb", u"mar"}));
    CHECK(chart.xy.xTitle.empty());
    CHECK(chart.xy.yTitle == u"Revenue (in $)" && chart.xy.yRange && chart.xy.yMin == 4000 && chart.xy.yMax == 11000);
    CHECK(chart.xy.series.size() == 2);
    CHECK(!chart.xy.series[0].line && chart.xy.series[0].values == (std::vector<double>{5000, 6000, 7500}));
    CHECK(chart.xy.series[1].line && chart.xy.series[1].title == u"Trend");
    CHECK(chart.xy.series[1].values == (std::vector<double>{5000, 6500.5, -1}));

    const Diagram numeric = parse(u"xychart\n x-axis Year 2000 --> 2004\n y-axis Count\n line [1, 2, 3, 4, 5]\n");
    CHECK(numeric.type == DiagramType::XyChart && numeric.xy.categories.empty());
    CHECK(numeric.xy.xTitle == u"Year" && numeric.xy.xMin == 2000 && numeric.xy.xMax == 2004);
    CHECK(numeric.xy.yTitle == u"Count" && !numeric.xy.yRange);
    CHECK(parse(u"xychart-beta\n title x\n").isEmpty());
}

TEST_CASE(mermaid_git_graph)
{
    const Diagram graph = parse(u"gitGraph\n"
                                u"   commit id: \"Alpha\"\n"
                                u"   commit tag: \"v1.0\"\n"
                                u"   branch develop\n"
                                u"   checkout develop\n"
                                u"   commit type: HIGHLIGHT\n"
                                u"   commit id: \"fix\"\n"
                                u"   checkout main\n"
                                u"   merge develop tag: \"v1.1\"\n"
                                u"   branch hotfix\n"
                                u"   cherry-pick id: \"fix\"\n"
                                u"   merge nowhere\n"
                                u"   checkout main\n"
                                u"   commit type: REVERSE\n");
    CHECK(graph.type == DiagramType::GitGraph);
    const GitGraph &git = graph.git;
    CHECK(git.branches == (std::vector<std::u16string>{u"main", u"develop", u"hotfix"}));
    CHECK(git.commits.size() == 7);
    CHECK(git.commits[0].id == u"Alpha" && git.commits[0].parent == -1);
    CHECK(git.commits[1].tag == u"v1.0" && git.commits[1].id.empty() && git.commits[1].parent == 0);
    CHECK(git.commits[2].branch == 1 && git.commits[2].parent == 1 && git.commits[2].kind == GitCommit::Kind::Highlight);
    CHECK(git.commits[4].kind == GitCommit::Kind::Merge && git.commits[4].branch == 0);
    CHECK(git.commits[4].parent == 1 && git.commits[4].mergeParent == 3 && git.commits[4].tag == u"v1.1");
    CHECK(git.commits[5].kind == GitCommit::Kind::CherryPick && git.commits[5].branch == 2);
    CHECK(git.commits[5].parent == 4 && git.commits[5].mergeParent == 3 && git.commits[5].id.empty());
    CHECK(git.commits[6].kind == GitCommit::Kind::Reverse && git.commits[6].parent == 4);
}

TEST_CASE(mermaid_sankey)
{
    const Diagram d = parse(u"sankey-beta\n"
                            u"%% source,target,value\n"
                            u"Agricultural 'waste',Bio-conversion,124.729\n"
                            u"Bio-conversion,Liquid,0.597\n"
                            u"\"Electricity grid, \"\"UK\"\"\",Losses,56.691\n"
                            u"Bio-conversion,Losses,26.862\n"
                            u"broken line\n"
                            u"A,A,1\n"
                            u"A,B,-3\n");
    CHECK(d.type == DiagramType::Sankey);
    CHECK(d.sankey.nodes == (std::vector<std::u16string>{u"Agricultural 'waste'", u"Bio-conversion", u"Liquid",
                                                         u"Electricity grid, \"UK\"", u"Losses", u"A"}));
    CHECK(d.sankey.links.size() == 4);
    CHECK(d.sankey.links[0].source == 0 && d.sankey.links[0].target == 1 && d.sankey.links[0].value == 124.729);
    CHECK(d.sankey.links[2].source == 3 && d.sankey.links[2].target == 4);
}
