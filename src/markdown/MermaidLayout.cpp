// Layered graph layout for Mermaid flowcharts, state and class diagrams.
//
// Every edge is made to span an even number of ranks: real nodes sit on even ranks, and the odd rank in
// between holds the edge's label (as a node of the label's size), so labels never overlap nodes or each
// other. Long edges run through dummy nodes, one per rank, which become the bends of the drawn line.

#include "markdown/Mermaid.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numeric>

namespace mermaid {

namespace {

constexpr double nodeSpacing = 36;   // between neighbors in a rank
constexpr double dummySpacing = 14;  // next to the bends of long edges
constexpr double halfRankGap = 22;   // between a rank of nodes and the rank of labels below it
constexpr double groupPadding = 14;  // inside a group's box
constexpr double margin = 8;

struct LayerNode {
    int node = -1;  // the graph's node, or -1 for a dummy
    int edge = -1;  // dummies: the edge they belong to
    bool label = false;
    double width = 0;  // across the ranks
    double height = 0; // along the ranks
    int rank = 0;
    std::vector<int> groups; // outermost first
    std::vector<int> up, down;
    double x = 0;
    int position = 0;
};

std::vector<int> groupChain(const Graph &graph, int group)
{
    std::vector<int> chain;
    for (int g = group; g >= 0; g = graph.groups[size_t(g)].parent)
        chain.push_back(g);
    std::reverse(chain.begin(), chain.end());
    return chain;
}

std::vector<int> commonChain(const std::vector<int> &a, const std::vector<int> &b)
{
    std::vector<int> common;
    for (size_t i = 0; i < a.size() && i < b.size() && a[i] == b[i]; ++i)
        common.push_back(a[i]);
    return common;
}

// Number of groups only one of two neighbors is in: each needs a box border between them.
int borderCount(const std::vector<int> &a, const std::vector<int> &b)
{
    const size_t common = commonChain(a, b).size();
    return int(a.size() - common + b.size() - common);
}

// The isotonic projection: positions as close as possible (least squares) to `desired` while keeping
// x[i] - x[i-1] >= gap[i].
std::vector<double> project(const std::vector<double> &desired, const std::vector<double> &gaps,
                            const std::vector<double> &weights)
{
    const size_t n = desired.size();
    std::vector<double> offset(n, 0);
    for (size_t i = 1; i < n; ++i)
        offset[i] = offset[i - 1] + gaps[i];
    struct Block {
        double sum, weight;
        size_t count;
    };
    std::vector<Block> blocks;
    for (size_t i = 0; i < n; ++i) {
        blocks.push_back({(desired[i] - offset[i]) * weights[i], weights[i], 1});
        while (blocks.size() > 1) {
            const Block &last = blocks.back();
            const Block &before = blocks[blocks.size() - 2];
            if (before.sum / before.weight <= last.sum / last.weight)
                break;
            const Block merged{before.sum + last.sum, before.weight + last.weight, before.count + last.count};
            blocks.pop_back();
            blocks.back() = merged;
        }
    }
    std::vector<double> x(n);
    size_t i = 0;
    for (const Block &b : blocks) {
        for (size_t k = 0; k < b.count; ++k, ++i)
            x[i] = b.sum / b.weight + offset[i];
    }
    return x;
}

Point clip(const Rect &rect, Shape shape, Point toward)
{
    const Point c = rect.center();
    const double dx = toward.x - c.x;
    const double dy = toward.y - c.y;
    if (std::abs(dx) < 1e-9 && std::abs(dy) < 1e-9)
        return c;
    const double hw = rect.width / 2;
    const double hh = rect.height / 2;
    double scale = 1;
    switch (shape) {
    case Shape::Circle:
    case Shape::DoubleCircle:
    case Shape::Start:
    case Shape::End: {
        const double r = std::min(hw, hh);
        scale = r / std::hypot(dx, dy);
        break;
    }
    case Shape::Diamond:
    case Shape::Choice:
        scale = 1 / (std::abs(dx) / hw + std::abs(dy) / hh);
        break;
    default:
        scale = std::min(std::abs(dx) > 1e-9 ? hw / std::abs(dx) : std::numeric_limits<double>::max(),
                         std::abs(dy) > 1e-9 ? hh / std::abs(dy) : std::numeric_limits<double>::max());
        break;
    }
    scale = std::min(scale, 1.0);
    return {c.x + dx * scale, c.y + dy * scale};
}

} // namespace

GraphLayout layoutGraph(const Graph &graph, const LayoutSizes &sizes)
{
    GraphLayout result;
    const size_t nodeCount = graph.nodes.size();
    const size_t edgeCount = graph.edges.size();
    result.nodes.resize(nodeCount);
    result.edges.resize(edgeCount);
    result.edgeLabels.resize(edgeCount);
    result.groups.resize(graph.groups.size());
    if (nodeCount == 0)
        return result;

    const bool horizontal = graph.direction == Direction::LeftRight || graph.direction == Direction::RightLeft;
    const auto sizeOf = [&](const std::vector<Size> &list, size_t i) {
        const Size s = i < list.size() ? list[i] : Size{};
        return horizontal ? Size{s.height, s.width} : s; // in layout space ranks always go down
    };
    double maxGroupLabel = 0;
    for (const Size &s : sizes.groupLabels)
        maxGroupLabel = std::max(maxGroupLabel, s.height);
    // Left-right layouts have group labels across the ranks: the borders between neighbors make room.
    const double borderSpacing = horizontal ? groupPadding + maxGroupLabel : groupPadding;

    // --- 1. Break cycles: edges back to a node on the DFS stack are turned around for ranking ---
    std::vector<std::vector<int>> outEdges(nodeCount);
    for (size_t e = 0; e < edgeCount; ++e) {
        const Edge &edge = graph.edges[e];
        if (edge.from != edge.to)
            outEdges[size_t(edge.from)].push_back(int(e));
    }
    std::vector<bool> reversed(edgeCount, false);
    {
        std::vector<int> state(nodeCount, 0); // 0 new, 1 on the stack, 2 done
        for (size_t root = 0; root < nodeCount; ++root) {
            if (state[root])
                continue;
            std::vector<std::pair<int, size_t>> stack{{int(root), 0}};
            state[root] = 1;
            while (!stack.empty()) {
                auto &[v, next] = stack.back();
                if (next < outEdges[size_t(v)].size()) {
                    const int e = outEdges[size_t(v)][next++];
                    const int w = graph.edges[size_t(e)].to;
                    if (state[size_t(w)] == 1)
                        reversed[size_t(e)] = true;
                    else if (state[size_t(w)] == 0) {
                        state[size_t(w)] = 1;
                        stack.emplace_back(w, 0);
                    }
                } else {
                    state[size_t(v)] = 2;
                    stack.pop_back();
                }
            }
        }
    }
    const auto source = [&](size_t e) { return reversed[e] ? graph.edges[e].to : graph.edges[e].from; };
    const auto target = [&](size_t e) { return reversed[e] ? graph.edges[e].from : graph.edges[e].to; };

    // --- 2. Ranks: longest path, then sources pulled down next to what they point at ---
    std::vector<int> rank(nodeCount, 0);
    std::vector<std::vector<int>> dagOut(nodeCount), dagIn(nodeCount);
    for (size_t e = 0; e < edgeCount; ++e) {
        if (graph.edges[e].from == graph.edges[e].to)
            continue;
        dagOut[size_t(source(e))].push_back(int(e));
        dagIn[size_t(target(e))].push_back(int(e));
    }
    std::vector<int> order; // topological
    {
        std::vector<int> indegree(nodeCount);
        for (size_t v = 0; v < nodeCount; ++v)
            indegree[v] = int(dagIn[v].size());
        std::vector<int> ready;
        for (size_t v = nodeCount; v-- > 0;) {
            if (indegree[v] == 0)
                ready.push_back(int(v));
        }
        while (!ready.empty()) {
            const int v = ready.back();
            ready.pop_back();
            order.push_back(v);
            for (int e : dagOut[size_t(v)]) {
                const int w = target(size_t(e));
                rank[size_t(w)] = std::max(rank[size_t(w)], rank[size_t(v)] + 2 * graph.edges[size_t(e)].length);
                if (--indegree[size_t(w)] == 0)
                    ready.push_back(w);
            }
        }
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            const size_t v = size_t(*it);
            if (!dagIn[v].empty() || dagOut[v].empty())
                continue;
            int best = std::numeric_limits<int>::max();
            for (int e : dagOut[v])
                best = std::min(best, rank[size_t(target(size_t(e)))] - 2 * graph.edges[size_t(e)].length);
            rank[v] = best;
        }
        const int lowest = *std::min_element(rank.begin(), rank.end());
        for (int &r : rank)
            r -= lowest;
    }

    // --- 3. The layered graph: dummies on every rank an edge crosses ---
    std::vector<LayerNode> nodes(nodeCount);
    for (size_t v = 0; v < nodeCount; ++v) {
        const Size s = sizeOf(sizes.nodes, v);
        nodes[v].node = int(v);
        nodes[v].width = s.width;
        nodes[v].height = s.height;
        nodes[v].rank = rank[v];
        nodes[v].groups = groupChain(graph, graph.nodes[v].group);
    }
    std::vector<std::vector<int>> paths(edgeCount); // layer nodes from source to target (DAG direction)
    std::vector<int> labelNode(edgeCount, -1);
    for (size_t e = 0; e < edgeCount; ++e) {
        const Edge &edge = graph.edges[e];
        if (edge.from == edge.to)
            continue;
        const int u = source(e);
        const int v = target(e);
        const int span = rank[size_t(v)] - rank[size_t(u)];
        int labelRank = rank[size_t(u)] + span / 2;
        if ((labelRank - rank[size_t(u)]) % 2 == 0)
            --labelRank;
        const std::vector<int> groups = commonChain(nodes[size_t(u)].groups, nodes[size_t(v)].groups);
        std::vector<int> &path = paths[e];
        path.push_back(u);
        for (int r = rank[size_t(u)] + 1; r < rank[size_t(v)]; ++r) {
            LayerNode dummy;
            dummy.edge = int(e);
            dummy.rank = r;
            dummy.groups = groups;
            if (r == labelRank) {
                const Size s = sizeOf(sizes.edgeLabels, e);
                if (s.width > 0 && s.height > 0) {
                    dummy.label = true;
                    dummy.width = s.width;
                    dummy.height = s.height;
                }
                labelNode[e] = int(nodes.size());
            }
            nodes.push_back(std::move(dummy));
            path.push_back(int(nodes.size()) - 1);
        }
        path.push_back(v);
        for (size_t i = 0; i + 1 < path.size(); ++i) {
            nodes[size_t(path[i])].down.push_back(path[i + 1]);
            nodes[size_t(path[i + 1])].up.push_back(path[i]);
        }
    }

    int maxRank = 0;
    for (const LayerNode &n : nodes)
        maxRank = std::max(maxRank, n.rank);
    std::vector<std::vector<int>> layers(size_t(maxRank) + 1);
    {
        // First order: depth first from each node in the order they were written.
        std::vector<bool> placed(nodes.size(), false);
        std::function<void(int)> visit = [&](int n) {
            if (placed[size_t(n)])
                return;
            placed[size_t(n)] = true;
            layers[size_t(nodes[size_t(n)].rank)].push_back(n);
            for (int d : nodes[size_t(n)].down)
                visit(d);
        };
        for (size_t v = 0; v < nodeCount; ++v)
            visit(int(v));
    }

    // --- 4. Order within ranks: barycenter sweeps, groups kept together ---
    const auto renumber = [&](std::vector<std::vector<int>> &ls) {
        for (auto &layer : ls) {
            for (size_t i = 0; i < layer.size(); ++i)
                nodes[size_t(layer[i])].position = int(i);
        }
    };
    const auto arrange = [&](std::vector<int> &layer, const std::vector<double> &keyOf) {
        // keyOf is indexed by layer node. Units are single nodes or whole groups (recursively).
        std::function<std::vector<int>(std::vector<int>, size_t)> sortUnits = [&](std::vector<int> items, size_t depth) {
            struct Unit {
                int group; // -1: a single node
                std::vector<int> members;
                double key = 0;
            };
            std::vector<Unit> units;
            for (int n : items) {
                const auto &chain = nodes[size_t(n)].groups;
                const int g = depth < chain.size() ? chain[depth] : -1;
                auto found = g < 0 ? units.end()
                                   : std::find_if(units.begin(), units.end(), [g](const Unit &u) { return u.group == g; });
                if (found == units.end()) {
                    units.push_back({g, {n}, 0});
                } else {
                    found->members.push_back(n);
                }
            }
            for (Unit &u : units) {
                double sum = 0;
                for (int m : u.members)
                    sum += keyOf[size_t(m)];
                u.key = sum / double(u.members.size());
            }
            std::stable_sort(units.begin(), units.end(), [](const Unit &a, const Unit &b) { return a.key < b.key; });
            std::vector<int> result;
            for (Unit &u : units) {
                if (u.group >= 0 && u.members.size() > 1) {
                    std::stable_sort(u.members.begin(), u.members.end(),
                                     [&](int a, int b) { return keyOf[size_t(a)] < keyOf[size_t(b)]; });
                    const std::vector<int> inner = sortUnits(u.members, depth + 1);
                    result.insert(result.end(), inner.begin(), inner.end());
                } else {
                    result.insert(result.end(), u.members.begin(), u.members.end());
                }
            }
            return result;
        };
        layer = sortUnits(layer, 0);
    };
    const auto crossings = [&]() {
        long total = 0;
        for (size_t r = 0; r + 1 < layers.size(); ++r) {
            std::vector<std::pair<int, int>> links;
            for (int n : layers[r]) {
                for (int d : nodes[size_t(n)].down)
                    links.emplace_back(nodes[size_t(n)].position, nodes[size_t(d)].position);
            }
            for (size_t i = 0; i < links.size(); ++i) {
                for (size_t j = i + 1; j < links.size(); ++j) {
                    if ((links[i].first - links[j].first) * (links[i].second - links[j].second) < 0)
                        ++total;
                }
            }
        }
        return total;
    };

    std::vector<double> key(nodes.size(), 0);
    for (auto &layer : layers) { // groups together from the start
        renumber(layers);
        for (int n : layer)
            key[size_t(n)] = nodes[size_t(n)].position;
        arrange(layer, key);
    }
    renumber(layers);
    std::vector<std::vector<int>> best = layers;
    long fewest = crossings();
    for (int iteration = 0; iteration < 24 && fewest > 0; ++iteration) {
        const bool downward = iteration % 2 == 0;
        for (size_t step = 1; step < layers.size(); ++step) {
            const size_t r = downward ? step : layers.size() - 1 - step;
            for (int n : layers[r]) {
                const auto &neighbors = downward ? nodes[size_t(n)].up : nodes[size_t(n)].down;
                if (neighbors.empty()) {
                    key[size_t(n)] = nodes[size_t(n)].position;
                    continue;
                }
                double sum = 0;
                for (int m : neighbors)
                    sum += nodes[size_t(m)].position;
                key[size_t(n)] = sum / double(neighbors.size());
            }
            // Ties keep their current order, nudged slightly towards it.
            for (int n : layers[r])
                key[size_t(n)] += nodes[size_t(n)].position * 1e-3;
            arrange(layers[r], key);
            for (size_t i = 0; i < layers[r].size(); ++i)
                nodes[size_t(layers[r][i])].position = int(i);
        }
        const long now = crossings();
        if (now < fewest) {
            fewest = now;
            best = layers;
        }
    }
    layers = best;
    renumber(layers);

    // --- 5. Positions across the ranks ---
    const auto gapBetween = [&](int a, int b) {
        const LayerNode &na = nodes[size_t(a)];
        const LayerNode &nb = nodes[size_t(b)];
        const bool dummyA = na.node < 0 && !na.label;
        const bool dummyB = nb.node < 0 && !nb.label;
        const double spacing = (dummyA || dummyB) ? dummySpacing : nodeSpacing;
        return (na.width + nb.width) / 2 + spacing + borderSpacing * borderCount(na.groups, nb.groups);
    };
    for (auto &layer : layers) {
        double x = 0;
        for (size_t i = 0; i < layer.size(); ++i) {
            if (i > 0)
                x += gapBetween(layer[i - 1], layer[i]);
            nodes[size_t(layer[i])].x = x;
        }
    }
    for (int round = 0; round < 60; ++round) {
        const bool downward = round % 2 == 0;
        double moved = 0;
        for (size_t step = 0; step < layers.size(); ++step) {
            const size_t r = downward ? step : layers.size() - 1 - step;
            const auto &layer = layers[r];
            std::vector<double> desired(layer.size()), gaps(layer.size(), 0), weights(layer.size(), 1);
            for (size_t i = 0; i < layer.size(); ++i) {
                const LayerNode &n = nodes[size_t(layer[i])];
                double sum = 0;
                double weight = 0;
                for (const auto *list : {&n.up, &n.down}) {
                    for (int m : *list) {
                        // Long edges are kept straight: bends pull hard on each other.
                        const double w = (n.node < 0 && nodes[size_t(m)].node < 0) ? 8 : 1;
                        sum += nodes[size_t(m)].x * w;
                        weight += w;
                    }
                }
                desired[i] = weight > 0 ? sum / weight : n.x;
                weights[i] = n.node < 0 ? 2 : 1;
                if (i > 0)
                    gaps[i] = gapBetween(layer[i - 1], layer[i]);
            }
            const std::vector<double> x = project(desired, gaps, weights);
            for (size_t i = 0; i < layer.size(); ++i) {
                moved = std::max(moved, std::abs(nodes[size_t(layer[i])].x - x[i]));
                nodes[size_t(layer[i])].x = x[i];
            }
        }
        if (moved < 0.01)
            break;
    }

    // Sibling groups sharing ranks are moved apart: the spacing within each rank can't see a group's whole
    // box, which also spans the ranks above and below.
    {
        const auto memberOf = [&](const LayerNode &n, int g) {
            return std::find(n.groups.begin(), n.groups.end(), g) != n.groups.end();
        };
        struct Extent {
            double left = std::numeric_limits<double>::max();
            double right = std::numeric_limits<double>::lowest();
            int firstRank = std::numeric_limits<int>::max();
            int lastRank = -1;
        };
        for (int pass = 0; pass < 16; ++pass) {
            std::vector<Extent> extents(graph.groups.size());
            for (size_t v = 0; v < nodeCount; ++v) {
                const LayerNode &n = nodes[v];
                for (size_t depth = 0; depth < n.groups.size(); ++depth) {
                    Extent &x = extents[size_t(n.groups[depth])];
                    const double pad = groupPadding * double(n.groups.size() - depth);
                    x.left = std::min(x.left, n.x - n.width / 2 - pad);
                    x.right = std::max(x.right, n.x + n.width / 2 + pad);
                    x.firstRank = std::min(x.firstRank, n.rank);
                    x.lastRank = std::max(x.lastRank, n.rank);
                }
            }
            bool moved = false;
            for (size_t g = 0; g < graph.groups.size() && !moved; ++g) {
                for (size_t h = g + 1; h < graph.groups.size() && !moved; ++h) {
                    if (graph.groups[g].parent != graph.groups[h].parent || extents[g].lastRank < 0
                        || extents[h].lastRank < 0 || extents[g].lastRank < extents[h].firstRank
                        || extents[h].lastRank < extents[g].firstRank)
                        continue;
                    const bool gFirst = extents[g].left + extents[g].right <= extents[h].left + extents[h].right;
                    const int left = int(gFirst ? g : h);
                    const int right = int(gFirst ? h : g);
                    const double needed = extents[size_t(left)].right + 8 - extents[size_t(right)].left;
                    if (needed <= 0.5)
                        continue;
                    // Only when every shared rank already has them in this order: moving one group through
                    // the other would make nodes overlap.
                    bool ordered = true;
                    for (const auto &layer : layers) {
                        int lastLeft = -1;
                        int firstRight = std::numeric_limits<int>::max();
                        for (size_t i = 0; i < layer.size(); ++i) {
                            const LayerNode &n = nodes[size_t(layer[i])];
                            if (n.node < 0)
                                continue;
                            if (memberOf(n, left))
                                lastLeft = int(i);
                            if (memberOf(n, right))
                                firstRight = std::min(firstRight, int(i));
                        }
                        ordered = ordered && lastLeft < firstRight;
                    }
                    if (!ordered)
                        continue;
                    const double oldLeft = extents[size_t(right)].left;
                    for (const auto &layer : layers) {
                        int from = -1;
                        for (size_t i = 0; i < layer.size() && from < 0; ++i) {
                            if (nodes[size_t(layer[i])].node >= 0 && memberOf(nodes[size_t(layer[i])], right))
                                from = int(i);
                        }
                        for (size_t i = 0; i < layer.size(); ++i) {
                            LayerNode &n = nodes[size_t(layer[i])];
                            if (memberOf(n, left) && n.node >= 0)
                                continue;
                            if (from >= 0 ? int(i) >= from : n.x + n.width / 2 >= oldLeft)
                                n.x += needed;
                        }
                    }
                    moved = true;
                }
            }
            if (!moved)
                break;
        }
    }

    // --- 6. Positions along the ranks, with room for group boxes and their labels ---
    std::vector<double> layerHeight(layers.size(), 0);
    for (const LayerNode &n : nodes)
        layerHeight[size_t(n.rank)] = std::max(layerHeight[size_t(n.rank)], n.height);
    std::vector<double> extraBefore(layers.size(), 0), extraAfter(layers.size(), 0);
    {
        std::vector<int> firstRank(graph.groups.size(), std::numeric_limits<int>::max());
        std::vector<int> lastRank(graph.groups.size(), -1);
        for (size_t v = 0; v < nodeCount; ++v) {
            for (int g : nodes[v].groups) {
                firstRank[size_t(g)] = std::min(firstRank[size_t(g)], rank[v]);
                lastRank[size_t(g)] = std::max(lastRank[size_t(g)], rank[v]);
            }
        }
        for (size_t g = 0; g < graph.groups.size(); ++g) {
            if (lastRank[g] < 0)
                continue;
            const double label = g < sizes.groupLabels.size() ? sizes.groupLabels[g].height : 0;
            extraBefore[size_t(firstRank[g])] += groupPadding + (horizontal ? 0 : label + 4);
            extraAfter[size_t(lastRank[g])] += groupPadding;
        }
    }
    std::vector<double> layerTop(layers.size(), 0);
    {
        double y = 0;
        for (size_t r = 0; r < layers.size(); ++r) {
            y += extraBefore[r];
            layerTop[r] = y;
            y += layerHeight[r] + extraAfter[r] + halfRankGap;
        }
    }
    const auto centerOf = [&](int n) {
        const LayerNode &ln = nodes[size_t(n)];
        return Point{ln.x, layerTop[size_t(ln.rank)] + layerHeight[size_t(ln.rank)] / 2};
    };

    // --- 7. Back to the diagram's direction ---
    double extentY = 0;
    for (const LayerNode &n : nodes) {
        extentY = std::max(extentY, layerTop[size_t(n.rank)] + layerHeight[size_t(n.rank)]);
    }
    const auto toDiagram = [&](Point p) {
        switch (graph.direction) {
        case Direction::TopDown:
            return p;
        case Direction::BottomUp:
            return Point{p.x, extentY - p.y};
        case Direction::LeftRight:
            return Point{p.y, p.x};
        case Direction::RightLeft:
            return Point{extentY - p.y, p.x};
        }
        return p;
    };
    for (size_t v = 0; v < nodeCount; ++v) {
        const Point c = toDiagram(centerOf(int(v)));
        const Size s = v < sizes.nodes.size() ? sizes.nodes[v] : Size{};
        result.nodes[v] = {c.x - s.width / 2, c.y - s.height / 2, s.width, s.height};
    }
    for (size_t e = 0; e < edgeCount; ++e) {
        const Edge &edge = graph.edges[e];
        const Rect &from = result.nodes[size_t(edge.from)];
        if (edge.from == edge.to) { // a loop on the node's right side
            const double right = from.x + from.width;
            const double cy = from.y + from.height / 2;
            const double h = std::max(6.0, from.height / 4);
            result.edges[e] = {{right, cy - h}, {right + 22, cy - h - 4}, {right + 22, cy + h + 4}, {right, cy + h}};
            const Size label = e < sizes.edgeLabels.size() ? sizes.edgeLabels[e] : Size{};
            result.edgeLabels[e] = {right + 26 + label.width / 2, cy};
            continue;
        }
        std::vector<Point> points;
        for (int n : paths[e])
            points.push_back(toDiagram(centerOf(n)));
        if (reversed[e])
            std::reverse(points.begin(), points.end());
        const Rect &to = result.nodes[size_t(edge.to)];
        points.front() = clip(from, graph.nodes[size_t(edge.from)].shape, points[1]);
        points.back() = clip(to, graph.nodes[size_t(edge.to)].shape, points[points.size() - 2]);
        // Bends of dummies that only continue straight aren't needed.
        std::vector<Point> simplified{points.front()};
        for (size_t i = 1; i + 1 < points.size(); ++i) {
            const Point a = simplified.back();
            const Point b = points[i];
            const Point c = points[i + 1];
            const double cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
            if (std::abs(cross) > 0.5 * std::hypot(c.x - a.x, c.y - a.y))
                simplified.push_back(b);
        }
        simplified.push_back(points.back());
        result.edges[e] = std::move(simplified);
        if (labelNode[e] >= 0)
            result.edgeLabels[e] = toDiagram(centerOf(labelNode[e]));
        else
            result.edgeLabels[e] = {(points.front().x + points.back().x) / 2, (points.front().y + points.back().y) / 2};
    }

    // Group boxes, innermost first so outer boxes include them.
    std::vector<size_t> groupOrder(graph.groups.size());
    std::iota(groupOrder.begin(), groupOrder.end(), 0);
    std::stable_sort(groupOrder.begin(), groupOrder.end(), [&](size_t a, size_t b) {
        return groupChain(graph, int(a)).size() > groupChain(graph, int(b)).size();
    });
    std::vector<bool> hasBox(graph.groups.size(), false);
    for (size_t g : groupOrder) {
        double left = std::numeric_limits<double>::max(), top = left;
        double right = std::numeric_limits<double>::lowest(), bottom = right;
        const auto include = [&](const Rect &r) {
            left = std::min(left, r.x);
            top = std::min(top, r.y);
            right = std::max(right, r.x + r.width);
            bottom = std::max(bottom, r.y + r.height);
        };
        for (size_t v = 0; v < nodeCount; ++v) {
            if (graph.nodes[v].group == int(g))
                include(result.nodes[v]);
        }
        for (size_t child = 0; child < graph.groups.size(); ++child) {
            if (graph.groups[child].parent == int(g) && hasBox[child])
                include(result.groups[child]);
        }
        if (right < left)
            continue;
        const Size label = g < sizes.groupLabels.size() ? sizes.groupLabels[g] : Size{};
        left -= groupPadding;
        right += groupPadding;
        top -= groupPadding + label.height + 4;
        bottom += groupPadding;
        if (right - left < label.width + 2 * groupPadding) {
            const double grow = (label.width + 2 * groupPadding - (right - left)) / 2;
            left -= grow;
            right += grow;
        }
        result.groups[g] = {left, top, right - left, bottom - top};
        hasBox[g] = true;
    }

    // Everything moved inside the margin.
    double minX = std::numeric_limits<double>::max(), minY = minX;
    double maxX = std::numeric_limits<double>::lowest(), maxY = maxX;
    const auto extend = [&](double x0, double y0, double x1, double y1) {
        minX = std::min(minX, x0);
        minY = std::min(minY, y0);
        maxX = std::max(maxX, x1);
        maxY = std::max(maxY, y1);
    };
    for (const Rect &r : result.nodes)
        extend(r.x, r.y, r.x + r.width, r.y + r.height);
    for (size_t g = 0; g < result.groups.size(); ++g) {
        if (hasBox[g])
            extend(result.groups[g].x, result.groups[g].y, result.groups[g].x + result.groups[g].width,
                   result.groups[g].y + result.groups[g].height);
    }
    for (size_t e = 0; e < edgeCount; ++e) {
        for (const Point &p : result.edges[e])
            extend(p.x, p.y, p.x, p.y);
        const Size s = e < sizes.edgeLabels.size() ? sizes.edgeLabels[e] : Size{};
        if (s.width > 0) {
            const Point c = result.edgeLabels[e];
            extend(c.x - s.width / 2, c.y - s.height / 2, c.x + s.width / 2, c.y + s.height / 2);
        }
    }
    const double dx = margin - minX;
    const double dy = margin - minY;
    for (Rect &r : result.nodes) {
        r.x += dx;
        r.y += dy;
    }
    for (size_t g = 0; g < result.groups.size(); ++g) {
        if (hasBox[g]) {
            result.groups[g].x += dx;
            result.groups[g].y += dy;
        }
    }
    for (auto &points : result.edges) {
        for (Point &p : points) {
            p.x += dx;
            p.y += dy;
        }
    }
    for (Point &p : result.edgeLabels) {
        p.x += dx;
        p.y += dy;
    }
    result.size = {maxX - minX + 2 * margin, maxY - minY + 2 * margin};
    return result;
}

} // namespace mermaid
