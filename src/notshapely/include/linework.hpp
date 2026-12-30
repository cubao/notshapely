#pragma once
#include <aggregate.hpp>
#include <metrics.hpp>
namespace ns
{
inline Node collection(Node::Children v)
{
    auto out = op::collection();
    out.data = std::move(v);
    return out;
}
namespace graph
{
using Key = std::pair<double, double>;
inline Key key(const Position &p) { return {p.x, p.y}; }
using Edge = std::pair<Key, Key>;
inline Edge edge(Key a, Key b) { return a < b ? Edge{a, b} : Edge{b, a}; }
inline Position point(Key p) { return {p.first, p.second}; }
inline void gather(const Node &n, MultiLine &lines)
{
    auto &v = unbox(n);
    if (auto c = std::get_if<Node::Children>(&v.data)) {
        for (auto &child : *c)
            gather(child, lines);
        return;
    }
    std::visit(
        [&](auto &x) {
            visit_lines(x, [&](auto &l) {
                if (l.size() > 1)
                    lines.emplace_back(l.begin(), l.end());
            });
        },
        v.data);
}
struct Segment
{
    Position a, b;
    std::vector<Position> cuts;
    Segment(Position p, Position q) : a(p), b(q), cuts{p, q} {}
    void order()
    {
        std::sort(cuts.begin(), cuts.end(), [&](auto &p, auto &q) {
            return length_xy(a, p) < length_xy(a, q);
        });
        cuts.erase(std::unique(cuts.begin(), cuts.end(), same_xy), cuts.end());
    }
};
inline std::vector<Segment> segments(const MultiLine &lines)
{
    std::vector<Segment> s;
    for (auto &l : lines)
        for (size_t i = 1; i < l.size(); ++i)
            if (!same_xy(l[i - 1], l[i]))
                s.emplace_back(l[i - 1], l[i]);
    return s;
}
inline auto hits(const Segment &s, const Segment &t)
{
    using S = boost::geometry::model::segment<op::P>;
    std::vector<op::P> pts;
    boost::geometry::intersection(S(op::project(s.a), op::project(s.b)),
                                  S(op::project(t.a), op::project(t.b)), pts);
    return pts;
}
inline MultiLine subdivide(const MultiLine &lines)
{
    auto parts = segments(lines);
    for (size_t i = 0; i < parts.size(); ++i)
        for (size_t j = 0; j < i; ++j) {
            auto &a = parts[i];
            auto &b = parts[j];
            for (auto &p : hits(a, b)) {
                a.cuts.push_back(op::point(p));
                b.cuts.push_back(op::point(p));
            }
        }
    MultiLine out;
    std::set<Edge> seen;
    for (auto &s : parts) {
        s.order();
        for (size_t i = 1; i < s.cuts.size(); ++i) {
            auto a = s.cuts[i - 1], b = s.cuts[i];
            if (seen.insert(edge(key(a), key(b))).second)
                out.push_back(Line{a, b});
        }
    }
    return out;
}
struct Faces
{
    Node::Children polygons, cuts, dangles, invalid;
    std::vector<size_t> depth;
    explicit Faces(const MultiLine &lines)
    {
        std::map<Key, std::vector<Key>> adj;
        std::set<Edge> edges;
        for (auto &s : segments(lines)) {
            auto a = key(s.a), b = key(s.b);
            if (edges.insert(edge(a, b)).second) {
                adj[a].push_back(b);
                adj[b].push_back(a);
            }
        }
        // Strip degree-one edges before walking the bounded faces.
        std::vector<Key> leaves;
        for (auto &[p, v] : adj)
            if (v.size() == 1)
                leaves.push_back(p);
        while (!leaves.empty()) {
            auto p = leaves.back();
            leaves.pop_back();
            if (adj[p].empty())
                continue;
            auto q = adj[p][0];
            adj[p].clear();
            auto &v = adj[q];
            v.erase(std::remove(v.begin(), v.end(), p), v.end());
            if (v.size() == 1)
                leaves.push_back(q);
            edges.erase(edge(p, q));
            dangles.push_back(make_node(Line{point(p), point(q)}));
        }
        for (auto &[p, v] : adj) {
            auto angle = [origin = p](Key q) {
                return std::atan2(q.second - origin.second,
                                  q.first - origin.first);
            };
            std::sort(v.begin(), v.end(),
                      [&](auto a, auto b) { return angle(a) < angle(b); });
        }
        std::set<Edge> visited, used;
        std::vector<Poly> rings;
        for (auto &[start, neighbors] : adj)
            for (auto next : neighbors) {
                Key a = start, b = next;
                Ring ring;
                while (visited.insert({a, b}).second) {
                    ring.push_back(point(a));
                    auto &list = adj.at(b);
                    auto it = std::find(list.begin(), list.end(), a);
                    auto c = it == list.begin() ? list.back() : *std::prev(it);
                    a = b;
                    b = c;
                }
                if (ring.size() < 3)
                    continue;
                ring.push_back(ring.front());
                auto signed_size = signed_area(ring);
                if (signed_size <= 0)
                    continue;
                if (!is_valid(make_node(Poly{ring}))) {
                    invalid.push_back(
                        make_node(Line(ring.begin(), ring.end())));
                    continue;
                }
                for (size_t i = 1; i < ring.size(); ++i)
                    used.insert(edge(key(ring[i - 1]), key(ring[i])));
                rings.emplace_back(Poly{ring});
            }
        for (auto &e : edges)
            if (!used.count(e))
                cuts.push_back(
                    make_node(Line{point(e.first), point(e.second)}));
        // A disconnected nested ring defines a hole and a separate bounded
        // face.
        std::sort(rings.begin(), rings.end(), [](auto &a, auto &b) {
            return signed_area(a[0]) > signed_area(b[0]);
        });
        depth.resize(rings.size());
        for (size_t i = 0; i < rings.size(); ++i) {
            auto child = make_node(rings[i]);
            for (size_t j = i; j-- > 0;) {
                auto outer = make_node(Poly{rings[j].front()});
                if (within(child, outer)) {
                    auto hole = rings[i][0];
                    std::reverse(hole.begin(), hole.end());
                    rings[j].push_back(std::move(hole));
                    depth[i] = depth[j] + 1;
                    break;
                }
            }
        }
        for (auto &p : rings)
            polygons.push_back(make_node(p));
    }
};
inline Node combine(const Node::Children &parts)
{
    if (parts.empty())
        return op::collection();
    if (parts.size() == 1)
        return parts.front();
    Inputs list;
    for (auto &v : parts)
        list.push_back(&v);
    return union_all(list);
}
} // namespace graph
inline Node node(const Node &n)
{
    MultiLine lines;
    graph::gather(n, lines);
    auto out = graph::subdivide(lines);
    if (out.empty())
        return make_node(out);
    auto merged = line_merge(make_node(out), false);
    if (auto l = std::get_if<Line>(&merged.data))
        return make_node(MultiLine{*l});
    return merged;
}
inline std::array<Node, 4> polygonize_full(const Inputs &inputs)
{
    MultiLine lines;
    for (auto p : inputs)
        if (p)
            graph::gather(*p, lines);
    graph::Faces f(lines);
    return {collection(std::move(f.polygons)), collection(std::move(f.cuts)),
            collection(std::move(f.dangles)), collection(std::move(f.invalid))};
}
inline Node polygonize(const Inputs &v) { return polygonize_full(v)[0]; }
inline Node build_area(const Node &n)
{
    MultiLine lines;
    graph::gather(n, lines);
    graph::Faces f(lines);
    Node::Children parts;
    for (size_t i = 0; i < f.polygons.size(); ++i)
        if (!(f.depth[i] % 2))
            parts.push_back(f.polygons[i]);
    return graph::combine(parts);
}
inline Node make_valid(const Node &n)
{
    if (is_valid(n))
        return unbox(n);
    MultiLine lines;
    graph::gather(n, lines);
    auto split = graph::subdivide(lines);
    graph::Faces f(split);
    if (f.polygons.empty()) {
        if (split.empty()) {
            auto points = extract_unique_points(n);
            if (get_num_geometries(points) == 1)
                return get_geometry(points, 0);
            return points;
        }
        return line_merge(make_node(split), false);
    }
    Node::Children selected;
    for (auto &face : f.polygons) {
        auto inside = point_on_surface(face);
        auto p = std::get<Position>(inside.data);
        bool odd = false;
        for (auto &line : lines)
            for (size_t i = 1; i < line.size(); ++i) {
                auto &a = line[i - 1];
                auto &b = line[i];
                if ((a.y > p.y) != (b.y > p.y) &&
                    p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)
                    odd = !odd;
            }
        if (odd)
            selected.push_back(face);
    }
    return graph::combine(selected);
}
inline Node split(const Node &n, const Node &by)
{
    MultiLine lines, cut;
    graph::gather(n, lines);
    graph::gather(by, cut);
    Node::Children parts;
    if (get_dimensions(n) == 2) {
        lines.insert(lines.end(), cut.begin(), cut.end());
        graph::Faces faces(graph::subdivide(lines));
        for (auto &p : faces.polygons)
            if (contains(n, point_on_surface(p)))
                parts.push_back(p);
    } else if (get_dimensions(n) == 1) {
        auto cutters = graph::segments(cut);
        for (auto &line : lines) {
            Line run;
            run.push_back(line.front());
            for (size_t i = 1; i < line.size(); ++i) {
                graph::Segment s(line[i - 1], line[i]);
                std::set<graph::Key> breaks;
                for (auto &c : cutters) {
                    auto pts = graph::hits(s, c);
                    if (pts.size() > 1)
                        throw std::invalid_argument("Splitter overlaps input");
                    for (auto &p : pts) {
                        s.cuts.push_back(op::point(p));
                        breaks.insert(graph::key(op::point(p)));
                    }
                }
                if (get_dimensions(by) == 0)
                    visit_points(unbox(by), [&](auto &p) {
                        if (boost::geometry::covered_by(
                                op::project(p),
                                boost::geometry::model::segment<op::P>{
                                    op::project(s.a), op::project(s.b)})) {
                            s.cuts.push_back(p);
                            breaks.insert(graph::key(p));
                        }
                    });
                s.order();
                for (size_t j = 1; j < s.cuts.size(); ++j) {
                    auto p = s.cuts[j];
                    run.push_back(p);
                    if (breaks.count(graph::key(p))) {
                        parts.push_back(make_node(run));
                        run = Line{p};
                    }
                }
            }
            if (run.size() > 1)
                parts.push_back(make_node(run));
        }
    } else
        throw std::invalid_argument("Expected line or polygon");
    return collection(std::move(parts));
}
inline Node shared_paths(const Node &a, const Node &b)
{
    MultiLine one, two, forward, backward;
    graph::gather(a, one);
    graph::gather(b, two);
    auto other = graph::segments(two);
    for (auto &s : graph::segments(one))
        for (auto &t : other) {
            auto pts = graph::hits(s, t);
            if (pts.size() != 2)
                continue;
            auto x = op::point(pts[0]), y = op::point(pts[1]);
            if (length_xy(x, s.a) > length_xy(y, s.a))
                std::swap(x, y);
            auto &group =
                length_xy(x, t.a) < length_xy(y, t.a) ? forward : backward;
            group.push_back(Line{x, y});
        }
    return collection({make_node(forward), make_node(backward)});
}
} // namespace ns
