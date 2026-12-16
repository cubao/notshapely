#pragma once
#include <linework.hpp>
namespace ns
{
namespace mesh
{
using Edge = std::pair<int, int>;
inline Edge edge(int a, int b) { return std::minmax(a, b); }
using Triangle = std::array<int, 3>;
inline long double turn(const Position &a, const Position &b, const Position &c)
{
    return (static_cast<long double>(b.x) - a.x) * (c.y - a.y) -
           (static_cast<long double>(b.y) - a.y) * (c.x - a.x);
}
inline bool in_circle(Position a, Position b, Position c, Position p)
{
    long double ax = a.x - p.x, ay = a.y - p.y, bx = b.x - p.x, by = b.y - p.y,
                cx = c.x - p.x, cy = c.y - p.y;
    return (ax * ax + ay * ay) * (bx * cy - by * cx) -
               (bx * bx + by * by) * (ax * cy - ay * cx) +
               (cx * cx + cy * cy) * (ax * by - ay * bx) >
           0;
}
inline std::vector<Position> sites(const Node &n, double tol)
{
    std::vector<Position> pts;
    std::set<graph::Key> keys;
    for (auto p : metric::vertices(n)) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y))
            throw std::invalid_argument("Expected finite sites");
        if (!keys.insert(graph::key(p)).second)
            continue;
        if (tol > 0 && std::any_of(pts.begin(), pts.end(), [&](auto &q) {
                return length_xy(p, q) <= tol;
            }))
            continue;
        pts.push_back(p);
    }
    return pts;
}
inline std::array<Edge, 3> sides(const Triangle &t)
{
    return {edge(t[0], t[1]), edge(t[1], t[2]), edge(t[2], t[0])};
}
struct Mesh
{
    std::vector<Position> pts;
    std::vector<Triangle> tris;
    Triangle ccw(int a, int b, int c) const
    {
        if (turn(pts[a], pts[b], pts[c]) < 0)
            std::swap(a, b);
        return {a, b, c};
    }
    explicit Mesh(const Node &n, double tol = 0) : pts(sites(n, tol))
    {
        int count = pts.size();
        if (count < 3)
            return;
        auto box = bounds(n);
        double span = std::max(box[2] - box[0], box[3] - box[1]);
        double x = box[0] + (box[2] - box[0]) / 2,
               y = box[1] + (box[3] - box[1]) / 2;
        double d = span * 65536;
        pts.emplace_back(x - d, y - d);
        pts.emplace_back(x + d, y - d);
        pts.emplace_back(x, y + d);
        tris.push_back({count, count + 1, count + 2});
        // Bowyer-Watson: join each site to the boundary of its circumcircle
        // cavity.
        for (int i = 0; i < count; ++i) {
            std::map<Edge, int> boundary;
            std::vector<Triangle> next;
            for (auto &t : tris) {
                if (in_circle(pts[t[0]], pts[t[1]], pts[t[2]], pts[i]))
                    for (auto e : sides(t))
                        ++boundary[e];
                else
                    next.push_back(t);
            }
            for (auto &[e, m] : boundary)
                if (m == 1 && turn(pts[e.first], pts[e.second], pts[i]) != 0)
                    next.push_back(ccw(e.first, e.second, i));
            tris.swap(next);
        }
        tris.erase(std::remove_if(tris.begin(), tris.end(),
                                  [&](auto &t) {
                                      return *std::max_element(
                                                 t.begin(), t.end()) >= count;
                                  }),
                   tris.end());
        pts.resize(count);
    }
    std::map<Edge, std::vector<int>> adjacency() const
    {
        std::map<Edge, std::vector<int>> adj;
        for (size_t i = 0; i < tris.size(); ++i)
            for (auto e : sides(tris[i]))
                adj[e].push_back(i);
        return adj;
    }
    double length(Edge e) const
    {
        return length_xy(pts[e.first], pts[e.second]);
    }
    Node face(const Triangle &t) const
    {
        return make_node(
            Poly{Ring{pts[t[0]], pts[t[1]], pts[t[2]], pts[t[0]]}});
    }
    Node output(bool edges) const
    {
        if (edges) {
            MultiLine lines;
            for (auto &kv : adjacency())
                lines.push_back(
                    Line{pts[kv.first.first], pts[kv.first.second]});
            if (tris.empty() && pts.size() > 1) {
                auto v = pts;
                std::sort(v.begin(), v.end(), [](auto &a, auto &b) {
                    return graph::key(a) < graph::key(b);
                });
                for (size_t i = 1; i < v.size(); ++i)
                    lines.push_back(Line{v[i - 1], v[i]});
            }
            return make_node(lines);
        }
        Node::Children out;
        for (auto &t : tris)
            out.push_back(face(t));
        return collection(std::move(out));
    }
    bool crosses(Edge e, Edge f) const
    {
        auto side = [&](Edge a, Edge b) {
            return turn(pts[a.first], pts[a.second], pts[b.first]) *
                       turn(pts[a.first], pts[a.second], pts[b.second]) <
                   0;
        };
        return side(e, f) && side(f, e);
    }
    static int opposite(const Triangle &t, Edge e)
    {
        for (int i : t)
            if (i != e.first && i != e.second)
                return i;
        throw std::logic_error("Invalid mesh edge");
    }
    bool flip(Edge e, const std::vector<int> &ids, bool legalize)
    {
        if (ids.size() != 2)
            return false;
        auto &t = tris[ids[0]];
        auto &u = tris[ids[1]];
        int a = opposite(t, e), b = opposite(u, e);
        if (!crosses(e, edge(a, b)))
            return false;
        if (legalize && !in_circle(pts[t[0]], pts[t[1]], pts[t[2]], pts[b]))
            return false;
        t = ccw(a, b, e.first);
        u = ccw(a, b, e.second);
        return true;
    }
    void constrain(const Node &polygon)
    {
        std::map<graph::Key, int> idx;
        for (size_t i = 0; i < pts.size(); ++i)
            idx[graph::key(pts[i])] = i;
        MultiLine rings;
        graph::gather(polygon, rings);
        std::set<Edge> fixed;
        size_t budget = 8 * (tris.size() + 1) * (tris.size() + 1);
        for (auto &s : graph::segments(rings)) {
            auto goal = edge(idx.at(graph::key(s.a)), idx.at(graph::key(s.b)));
            while (true) {
                auto adj = adjacency();
                if (adj.count(goal))
                    break;
                bool changed = false;
                for (auto &[e, ids] : adj) {
                    if (ids.size() != 2 || fixed.count(e) || !crosses(e, goal))
                        continue;
                    Edge next = edge(opposite(tris[ids[0]], e),
                                     opposite(tris[ids[1]], e));
                    if (crosses(next, goal))
                        continue;
                    if (flip(e, ids, false)) {
                        changed = true;
                        break;
                    }
                }
                if (!changed || !budget--)
                    throw std::invalid_argument(
                        "Cannot recover polygon constraint");
            }
            fixed.insert(goal);
        }
        while (true) {
            bool changed = false;
            for (auto &[e, ids] : adjacency())
                if (!fixed.count(e) && flip(e, ids, true)) {
                    changed = true;
                    break;
                }
            if (!changed)
                break;
            if (!budget--)
                throw std::invalid_argument("Degenerate triangulation");
        }
        tris.erase(std::remove_if(tris.begin(), tris.end(),
                                  [&](auto &t) {
                                      return !contains(polygon,
                                                       centroid(face(t)));
                                  }),
                   tris.end());
    }
};
} // namespace mesh
inline Node delaunay_triangles(const Node &n, double tolerance, bool edges)
{
    return mesh::Mesh(n, tolerance).output(edges);
}
inline Node constrained_delaunay_triangles(const Node &n)
{
    Node::Children out;
    auto visit = [&](auto &&self, const Node &v) -> void {
        if (get_type_id(v) == 3 && !is_empty(v)) {
            mesh::Mesh m(v);
            m.constrain(v);
            for (auto &t : m.tris)
                out.push_back(m.face(t));
        } else if (get_type_id(v) >= 6)
            for (int i = 0; i < get_num_geometries(v); ++i)
                self(self, get_geometry(v, i));
    };
    visit(visit, unbox(n));
    return collection(std::move(out));
}
inline Node concave_hull(const Node &n, double ratio, bool holes)
{
    if (!(ratio >= 0 && ratio <= 1))
        throw std::invalid_argument("Expected ratio in [0,1]");
    if (ratio == 1)
        return convex_hull(n);
    mesh::Mesh m(n);
    if (m.tris.empty())
        return convex_hull(n);
    double lo = INFINITY, hi = 0;
    for (auto &kv : m.adjacency()) {
        double d = m.length(kv.first);
        lo = std::min(lo, d);
        hi = std::max(hi, d);
    }
    double limit = lo + ratio * (hi - lo);
    // Peel long border triangles without dropping any input vertex.
    while (true) {
        auto adj = m.adjacency();
        std::set<int> border;
        for (auto &[e, ids] : adj)
            if (ids.size() == 1) {
                border.insert(e.first);
                border.insert(e.second);
            }
        double best = limit;
        int remove = -1;
        for (auto &[e, ids] : adj)
            if (ids.size() == 1 && m.length(e) > best) {
                if (border.count(mesh::Mesh::opposite(m.tris[ids[0]], e)))
                    continue;
                remove = ids[0];
                best = m.length(e);
            }
        if (remove < 0 && holes)
            for (size_t i = 0; i < m.tris.size(); ++i) {
                auto &t = m.tris[i];
                if (std::any_of(t.begin(), t.end(),
                                [&](int k) { return border.count(k); }))
                    continue;
                for (auto e : mesh::sides(t))
                    if (m.length(e) > best) {
                        remove = i;
                        best = m.length(e);
                    }
            }
        if (remove < 0)
            break;
        m.tris.erase(m.tris.begin() + remove);
    }
    Node::Children parts;
    for (auto &t : m.tris)
        parts.push_back(m.face(t));
    return graph::combine(parts);
}
inline Node voronoi_polygons(const Node &n, double tol, const Node *extent,
                             bool only_edges, bool ordered)
{
    auto pts = mesh::sites(n, tol);
    if (ordered && pts.size() != get_num_coordinates(n))
        throw std::invalid_argument("Ordered Voronoi requires unique sites");
    if (pts.size() < 2)
        return only_edges ? make_node(MultiLine{}) : op::collection();
    auto b = bounds(n);
    double d = std::max(b[2] - b[0], b[3] - b[1]);
    for (int i = 0; i < 4; ++i)
        b[i] += i < 2 ? -d : d;
    if (extent && !is_empty(*extent)) {
        auto e = bounds(*extent);
        for (int i = 0; i < 4; ++i)
            b[i] = i < 2 ? std::min(b[i], e[i]) : std::max(b[i], e[i]);
    }
    Node::Children cells;
    MultiLine edges;
    for (size_t i = 0; i < pts.size(); ++i) {
        auto &p = pts[i];
        Ring ring{{b[0], b[1]}, {b[2], b[1]}, {b[2], b[3]}, {b[0], b[3]}};
        for (auto &q : pts) {
            if (same_xy(p, q))
                continue;
            auto mid = interpolate_xy(p, q, .5);
            auto side = [&](auto &v) {
                return (v.x - mid.x) * (q.x - p.x) +
                       (v.y - mid.y) * (q.y - p.y);
            };
            Ring next;
            for (size_t j = 0; j < ring.size(); ++j) {
                auto &a = ring[j];
                auto &c = ring[(j + 1) % ring.size()];
                double u = side(a), v = side(c);
                if (u <= 0)
                    next.push_back(a);
                if ((u < 0 && v > 0) || (u > 0 && v < 0))
                    next.push_back(interpolate_xy(a, c, u / (u - v)));
            }
            ring = std::move(next);
        }
        if (ring.size() < 3)
            throw std::invalid_argument("Degenerate Voronoi cell");
        ring.push_back(ring.front());
        if (!only_edges)
            cells.push_back(make_node(Poly{ring}));
        else
            for (size_t j = 1; j < ring.size(); ++j) {
                auto &a = ring[j - 1];
                auto &c = ring[j];
                auto mid = interpolate_xy(a, c, .5);
                for (size_t k = i + 1; k < pts.size(); ++k)
                    if (std::abs(length_xy(mid, p) - length_xy(mid, pts[k])) <
                        d * 1e-10) {
                        edges.push_back(Line{a, c});
                        break;
                    }
            }
    }
    return only_edges ? make_node(edges) : collection(std::move(cells));
}
} // namespace ns
