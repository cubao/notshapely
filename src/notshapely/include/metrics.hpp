#pragma once
#include <analysis.hpp>
#include <boost/geometry/algorithms/closest_points.hpp>
#include <random>
namespace ns
{
namespace metric
{
inline std::vector<Position> vertices(const Node &n)
{
    std::vector<Position> p;
    visit_points(unbox(n), [&](auto &v) { p.emplace_back(v.x, v.y); });
    return p;
}
struct Circle
{
    Position center;
    double radius = -1;
    bool covers(const Position &p) const
    {
        return radius >= 0 && length_xy(center, p) <= radius * (1 + 1e-12);
    }
};
inline Circle diameter(Position a, Position b)
{
    return {interpolate_xy(a, b, .5), length_xy(a, b) / 2};
}
inline Circle circumcircle(Position a, Position b, Position c)
{
    double x = b.x - a.x, y = b.y - a.y, u = c.x - a.x, v = c.y - a.y;
    double det = 2 * (x * v - y * u);
    if (det == 0) {
        auto best = diameter(a, b);
        for (auto d : {diameter(a, c), diameter(b, c)})
            if (d.radius > best.radius)
                best = d;
        return best;
    }
    double ab = x * x + y * y, ac = u * u + v * v;
    Position center{a.x + (v * ab - y * ac) / det,
                    a.y + (x * ac - u * ab) / det};
    return {center, length_xy(center, a)};
}
inline Circle enclosing(const Node &n)
{
    auto pts = vertices(n);
    if (pts.empty())
        return {{}, 0};
    // Randomized incremental minimum disk; keep the shuffle reproducible.
    std::shuffle(pts.begin(), pts.end(), std::mt19937(42));
    Circle c;
    for (size_t i = 0; i < pts.size(); ++i)
        if (!c.covers(pts[i])) {
            c = {pts[i], 0};
            for (size_t j = 0; j < i; ++j)
                if (!c.covers(pts[j])) {
                    c = diameter(pts[i], pts[j]);
                    for (size_t k = 0; k < j; ++k)
                        if (!c.covers(pts[k]))
                            c = circumcircle(pts[i], pts[j], pts[k]);
                }
        }
    return c;
}
inline Node calipers(const Node &n, bool width)
{
    auto hull = convex_hull(n);
    auto pts = vertices(hull);
    if (pts.size() < 4) {
        if (!width)
            return hull;
        if (pts.empty())
            return make_node(Line{});
        return make_node(Line{pts[0], pts[0]});
    }
    pts.pop_back();
    double best = INFINITY;
    Node result = missing();
    // Project the convex hull onto each edge and its perpendicular.
    for (size_t i = 0; i < pts.size(); ++i) {
        auto a = pts[i], b = pts[(i + 1) % pts.size()];
        double d = length_xy(a, b);
        if (!d)
            continue;
        double x = (b.x - a.x) / d, y = (b.y - a.y) / d;
        double lo = 0, hi = 0, bottom = 0, top = 0, far = 0;
        for (auto &p : pts) {
            double u = (p.x - a.x) * x + (p.y - a.y) * y,
                   v = (p.y - a.y) * x - (p.x - a.x) * y;
            lo = std::min(lo, u);
            hi = std::max(hi, u);
            bottom = std::min(bottom, v);
            top = std::max(top, v);
            if (std::abs(v) >= std::max(std::abs(bottom), std::abs(top)))
                far = u;
        }
        double cost = (top - bottom) * (width ? 1 : hi - lo);
        if (cost >= best * (1 - 8 * std::numeric_limits<double>::epsilon()))
            continue;
        best = cost;
        auto at = [&](double u, double v) {
            return Position{a.x + x * u - y * v, a.y + y * u + x * v};
        };
        if (width)
            result = make_node(Line{at(far, bottom), at(far, top)});
        else
            result =
                make_node(Poly{Ring{at(lo, bottom), at(lo, top), at(hi, top),
                                    at(hi, bottom), at(lo, bottom)}});
    }
    return result;
}
inline Line clearance(const Node &n)
{
    auto pts = vertices(n);
    auto collect =
        [](auto &&self, const Node &v,
           std::vector<std::pair<Position, Position>> &edges) -> void {
        if (auto children = std::get_if<Node::Children>(&v.data)) {
            for (auto &child : *children)
                self(self, child, edges);
            return;
        }
        std::visit(
            [&](auto &x) {
                visit_lines(x, [&](auto &line) {
                    for (size_t i = 1; i < line.size(); ++i)
                        edges.emplace_back(line[i - 1], line[i]);
                });
            },
            v.data);
    };
    std::vector<std::pair<Position, Position>> edges;
    collect(collect, unbox(n), edges);
    double best = INFINITY;
    Line answer;
    auto consider = [&](Position p, Position q) {
        double d = length_xy(p, q);
        if (d < best) {
            best = d;
            q.z = 0;
            answer = Line{p, q};
        }
    };
    for (size_t i = 0; i < pts.size(); ++i) {
        auto p = pts[i];
        for (size_t j = 0; j < i; ++j)
            if (!same_xy(p, pts[j]))
                consider(p, pts[j]);
        for (auto &[a, b] : edges) {
            if (same_xy(a, p) || same_xy(b, p) || same_xy(a, b))
                continue;
            double x = b.x - a.x, y = b.y - a.y;
            double t = ((p.x - a.x) * x + (p.y - a.y) * y) / (x * x + y * y);
            if (t > 0 && t < 1)
                consider(p, interpolate_xy(a, b, t));
        }
    }
    return answer;
}
} // namespace metric
inline double minimum_bounding_radius(const Node &n)
{
    return metric::enclosing(n).radius;
}
inline Node minimum_bounding_circle(const Node &n)
{
    if (is_empty(n))
        return make_node(Poly{});
    auto c = metric::enclosing(n);
    auto p = make_node(c.center);
    return c.radius ? buffer(p, c.radius, 8) : p;
}
inline Node minimum_rotated_rectangle(const Node &n)
{
    return metric::calipers(n, false);
}
inline Node minimum_width(const Node &n) { return metric::calipers(n, true); }
inline Node minimum_clearance_line(const Node &n)
{
    return make_node(metric::clearance(n));
}
inline double minimum_clearance(const Node &n)
{
    auto l = metric::clearance(n);
    return l.empty() ? INFINITY : length_xy(l[0], l[1]);
}
inline Node shortest_line(const Node &a, const Node &b)
{
    double best = INFINITY;
    Node out = missing();
    for (auto &x : shape(a))
        for (auto &y : shape(b))
            std::visit(
                [&](auto &u, auto &v) {
                    boost::geometry::model::segment<op::P> segment;
                    boost::geometry::closest_points(u, v, segment);
                    double d = boost::geometry::distance(segment.first,
                                                         segment.second);
                    if (d < best) {
                        best = d;
                        out = make_node(Line{op::point(segment.first),
                                             op::point(segment.second)});
                    }
                },
                x, y);
    return out;
}
inline std::string is_valid_reason(const Node &n)
{
    for (auto &part : shape(n)) {
        if (is_valid(n))
            return "Valid Geometry";
        std::string reason;
        if (!std::visit(
                [&](auto &v) { return boost::geometry::is_valid(v, reason); },
                part))
            return reason;
    }
    return "Valid Geometry";
}
inline Node line_merge(const Node &n, bool directed)
{
    std::vector<Line> lines;
    auto collect = [&](auto &&self, const Node &v) -> void {
        if (auto parts = std::get_if<Node::Children>(&v.data)) {
            for (auto &part : *parts)
                self(self, part);
            return;
        }
        if (auto l = std::get_if<Line>(&v.data)) {
            if (!l->empty())
                lines.push_back(*l);
        } else if (auto m = std::get_if<MultiLine>(&v.data))
            for (auto &l : *m)
                if (!l.empty())
                    lines.push_back(l);
    };
    collect(collect, unbox(n));
    using Key = std::pair<double, double>;
    auto key = [](const Position &p) { return Key{p.x, p.y}; };
    std::map<Key, std::vector<size_t>> ends;
    for (size_t i = 0; i < lines.size(); ++i) {
        ends[key(lines[i].front())].push_back(i);
        ends[key(lines[i].back())].push_back(i);
    }
    MultiLine result;
    std::vector<bool> used(lines.size());
    for (size_t i = 0; i < lines.size(); ++i)
        if (!used[i]) {
            used[i] = true;
            Line chain = lines[i];
            int votes = 1;
            for (int side = 0; side < 2; ++side) {
                while (true) {
                    auto &ids = ends.at(key(chain.back()));
                    if (ids.size() != 2)
                        break;
                    size_t j = used[ids.front()] ? ids.back() : ids.front();
                    if (used[j])
                        break;
                    auto &l = lines[j];
                    bool flip = !same_xy(chain.back(), l.front());
                    if (directed && flip != bool(side))
                        break;
                    if (flip)
                        std::reverse(l.begin(), l.end());
                    votes += flip == bool(side) ? 1 : -1;
                    chain.insert(chain.end(), l.begin() + 1, l.end());
                    used[j] = true;
                }
                std::reverse(chain.begin(), chain.end());
            }
            if (votes < 0)
                std::reverse(chain.begin(), chain.end());
            result.push_back(std::move(chain));
        }
    if (result.empty())
        return op::collection();
    if (result.size() == 1)
        return make_node(result[0], has_z(n));
    return make_node(result, has_z(n));
}
} // namespace ns
