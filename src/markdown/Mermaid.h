#pragma once

// Mermaid diagrams (```mermaid fences), Qt-free: the parser for the diagram types MDEditor draws and the
// layered layout of node-and-edge graphs. Text is measured and everything is painted by the editor
// (editor/MermaidRenderer).

#include <string>
#include <string_view>
#include <vector>

namespace mermaid {

enum class DiagramType { Unsupported, Flowchart, Sequence, Pie, State, Class, Gantt, Er, Mindmap, Timeline };

enum class Direction { TopDown, BottomUp, LeftRight, RightLeft };

enum class Shape {
    Rect, Round, Stadium, Subroutine, Cylinder, Circle, DoubleCircle, Asymmetric, Diamond, Hexagon,
    Parallelogram, ParallelogramAlt, Trapezoid, TrapezoidAlt,
    Start, End, Fork, Choice, // state diagrams
    Class,                    // class diagrams: name, members and methods in compartments
    Entity,                   // ER diagrams: name and attributes
};

enum class LineStyle { Solid, Dotted, Thick, Invisible };

// What an edge ends in. Normal is a filled arrowhead; Triangle a hollow one (inheritance); Open two lines.
enum class Arrow { None, Normal, Open, Circle, Cross, Triangle, Diamond, DiamondFilled };

struct Node {
    std::u16string id;
    std::u16string label; // lines separated by '\n'
    Shape shape = Shape::Rect;
    int group = -1;       // the innermost subgraph (composite state) it was declared in
    std::u16string annotation;              // class diagrams: <<interface>>
    std::vector<std::u16string> attributes; // class diagrams
    std::vector<std::u16string> methods;
    std::u16string fill, stroke, color;     // CSS colors from `style` / `classDef`, as written
};

struct Edge {
    int from = 0;
    int to = 0;
    std::u16string label;
    LineStyle line = LineStyle::Solid;
    Arrow startArrow = Arrow::None;
    Arrow endArrow = Arrow::Normal;
    std::u16string fromLabel, toLabel; // class diagrams: cardinalities ("1", "*")
    int length = 1;                    // ranks to span at least: longer links ("--->") span more
};

struct Group {
    std::u16string id;
    std::u16string label;
    int parent = -1;
};

// Flowcharts, state diagrams and class diagrams.
struct Graph {
    Direction direction = Direction::TopDown;
    std::vector<Node> nodes;
    std::vector<Edge> edges;
    std::vector<Group> groups;
};

struct Participant {
    std::u16string id;
    std::u16string label;
    bool actor = false;
};

struct SequenceItem {
    enum class Kind { Message, Note, BlockStart, BlockElse, BlockEnd, Activate, Deactivate };
    enum class Placement { LeftOf, RightOf, Over };
    Kind kind = Kind::Message;
    int from = -1; // Message: sender; Note: first participant; Activate/Deactivate: the participant
    int to = -1;   // Message: receiver; Note over two: the second participant
    std::u16string text;
    bool dotted = false;
    Arrow arrow = Arrow::Normal; // None (->), Normal (->>), Cross (-x), Open (-) async)
    bool bidirectional = false;  // <<->>
    bool activate = false;       // A->>+B: activates B
    bool deactivate = false;     // A-->>-B: deactivates A
    Placement placement = Placement::Over;
    std::u16string block; // BlockStart: "loop", "alt", "opt", "par", "critical", "break", "rect"
};

struct Sequence {
    std::vector<Participant> participants;
    std::vector<SequenceItem> items;
    bool autonumber = false;
};

struct PieSlice {
    std::u16string label;
    double value = 0;
};

struct Pie {
    bool showData = false;
    std::vector<PieSlice> slices;
};

// Gantt charts: times in days from 1970-01-01 (fractions for hours).
struct GanttTask {
    std::u16string name;
    std::u16string id;
    int section = -1;
    double start = 0;
    double end = 0;
    bool done = false, active = false, critical = false, milestone = false;
};

struct Gantt {
    std::vector<std::u16string> sections;
    std::vector<GanttTask> tasks;
    std::u16string axisFormat; // strftime-like ("%m-%d"); empty: the default
};

struct TimelinePeriod {
    std::u16string label;
    std::vector<std::u16string> events;
    int section = -1;
};

struct Timeline {
    std::vector<std::u16string> sections;
    std::vector<TimelinePeriod> periods;
};

struct Diagram {
    DiagramType type = DiagramType::Unsupported;
    std::u16string typeName; // the first word ("graph", "gantt"), also for unsupported types
    std::u16string title;    // front matter `title:`, or the pie's / sequence's `title`
    Graph graph;
    Sequence sequence;
    Pie pie;
    Gantt gantt;
    Timeline timeline;

    bool isEmpty() const;
};

Diagram parse(std::u16string_view source);

// Days from 1970-01-01 for a date (and back), proleptic Gregorian.
double daysFromDate(int year, int month, int day);
void dateFromDays(double days, int *year, int *month, int *day);

// --- Layout of graphs ---

struct Size {
    double width = 0;
    double height = 0;
};

struct Point {
    double x = 0;
    double y = 0;
};

struct Rect {
    double x = 0;
    double y = 0;
    double width = 0;
    double height = 0;
    Point center() const { return {x + width / 2, y + height / 2}; }
};

struct GraphLayout {
    std::vector<Rect> nodes;                // by node index
    std::vector<std::vector<Point>> edges;  // by edge index: from the source's border to the target's
    std::vector<Point> edgeLabels;          // centers of the labels, by edge index
    std::vector<Rect> groups;               // by group index; empty rects for groups without nodes
    Size size;
};

struct LayoutSizes {
    std::vector<Size> nodes;       // by node index, as drawn (not swapped for left-right layouts)
    std::vector<Size> edgeLabels;  // by edge index; empty for edges without a label
    std::vector<Size> groupLabels; // by group index
};

// Layered (Sugiyama-style) layout: ranks along the direction, crossings reduced by barycenters, positions
// straightened towards neighbors. Groups stay contiguous within each rank and get a box around their nodes.
GraphLayout layoutGraph(const Graph &graph, const LayoutSizes &sizes);

} // namespace mermaid
