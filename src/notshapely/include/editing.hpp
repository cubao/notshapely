#pragma once
#include <metrics.hpp>
#include <queue>
namespace ns
{
inline double get_precision(const Node &n) { return unbox(n).precision; }
inline Node set_precision(const Node &n, double step, const std::string &mode)
{
    if (!std::isfinite(step))
        throw std::invalid_argument("Expected finite grid size");
    if (mode != "pointwise" && mode != "valid_output" &&
        mode != "keep_collapsed")
        throw std::invalid_argument("Invalid precision mode");
    step = std::abs(step);
    auto out = transform_node(n, [&](Node &v) {
        v.precision = step;
        if (!step)
            return;
        visit_points(v, [&](auto &p) {
            p.x = std::floor(p.x / step + .5) * step;
            p.y = std::floor(p.y / step + .5) * step;
        });
        if (mode == "pointwise")
            return;
        std::visit(
            [&](auto &x) {
                visit_lines(x, [&](auto &l) {
                    l.erase(std::unique(l.begin(), l.end(), same_xy), l.end());
                    if constexpr (std::is_same_v<std::decay_t<decltype(l)>,
                                                 Ring>) {
                        if (l.size() < 4 || signed_area(l) == 0)
                            l.clear();
                    } else if (l.size() == 1) {
                        if (mode == "keep_collapsed")
                            l.push_back(l.front());
                        else
                            l.clear();
                    }
                });
            },
            v.data);
        auto clean = [](Poly &p) {
            if (!p.empty() && p.front().empty())
                p.clear();
            else
                p.erase(std::remove_if(p.begin(), p.end(),
                                       [](auto &l) { return l.empty(); }),
                        p.end());
        };
        if (auto poly = std::get_if<Poly>(&v.data))
            clean(*poly);
        if (auto mp = std::get_if<MultiPoly>(&v.data)) {
            for (auto &p : *mp)
                clean(p);
            mp->erase(std::remove_if(mp->begin(), mp->end(),
                                     [](auto &p) { return p.empty(); }),
                      mp->end());
        }
        if (auto ml = std::get_if<MultiLine>(&v.data))
            ml->erase(std::remove_if(ml->begin(), ml->end(),
                                     [](auto &l) { return l.empty(); }),
                      ml->end());
    });
    out.precision = step;
    return out;
}
namespace canonical
{
inline bool less(const Position &a, const Position &b)
{
    return std::tie(a.x, a.y) < std::tie(b.x, b.y);
}
template <class T> bool less(const T &a, const T &b)
{
    return std::lexicographical_compare(
        a.begin(), a.end(), b.begin(), b.end(),
        [](auto &x, auto &y) { return less(x, y); });
}
template <class T> void descending(T &v, size_t start = 0)
{
    if (start < v.size())
        std::sort(v.begin() + start, v.end(),
                  [](auto &a, auto &b) { return less(b, a); });
}
inline void ring(Ring &r, bool outer)
{
    if (r.size() < 2)
        return;
    if ((signed_area(r) > 0) == outer)
        std::reverse(r.begin(), r.end());
    auto last = r.end() - 1;
    std::rotate(r.begin(),
                std::min_element(r.begin(), last,
                                 [](auto &a, auto &b) { return less(a, b); }),
                last);
    r.back() = r.front();
}
inline void poly(Poly &p)
{
    for (size_t i = 0; i < p.size(); ++i)
        ring(p[i], i == 0);
    descending(p, 1);
}
inline void line(Line &l)
{
    if (std::lexicographical_compare(
            l.rbegin(), l.rend(), l.begin(), l.end(),
            [](auto &a, auto &b) { return less(a, b); }))
        std::reverse(l.begin(), l.end());
}
} // namespace canonical
inline Node normalize(const Node &n)
{
    auto out = transform_node(n, [](Node &v) {
        if (auto p = std::get_if<Line>(&v.data))
            canonical::line(*p);
        if (auto p = std::get_if<Ring>(&v.data))
            canonical::ring(*p, true);
        if (auto p = std::get_if<Poly>(&v.data))
            canonical::poly(*p);
        if (auto p = std::get_if<MultiPt>(&v.data))
            canonical::descending(*p);
        if (auto p = std::get_if<MultiLine>(&v.data)) {
            for (auto &l : *p)
                canonical::line(l);
            canonical::descending(*p);
        }
        if (auto p = std::get_if<MultiPoly>(&v.data)) {
            for (auto &a : *p)
                canonical::poly(a);
            canonical::descending(*p);
        }
    });
    if (auto c = std::get_if<Node::Children>(&out.data)) {
        std::sort(c->begin(), c->end(), [](auto &a, auto &b) {
            auto x = get_type_id(a), y = get_type_id(b);
            if (x != y)
                return x > y;
            return canonical::less(metric::vertices(b), metric::vertices(a));
        });
    }
    return out;
}
inline Node snap(const Node &n, const Node &reference, double tol)
{
    auto pts = metric::vertices(reference);
    return transform_node(n, [&](Node &v) {
        if (!(tol > 0))
            return;
        visit_points(v, [&](auto &p) {
            double best = tol;
            Position target = p;
            for (auto &q : pts) {
                double d = length_xy(p, q);
                if (d < best) {
                    best = d;
                    target.x = q.x;
                    target.y = q.y;
                }
            }
            p = target;
        });
        std::visit(
            [&](auto &x) {
                visit_lines(x, [&](auto &line) {
                    for (auto &p : pts) {
                        if (std::any_of(line.begin(), line.end(),
                                        [&](auto &q) { return same_xy(p, q); }))
                            continue;
                        size_t idx = 0;
                        double best = tol;
                        Position target = p;
                        for (size_t i = 1; i < line.size(); ++i) {
                            auto &a = line[i - 1];
                            auto &b = line[i];
                            double len = length_xy(a, b);
                            if (!len)
                                continue;
                            double t = ((p.x - a.x) * (b.x - a.x) +
                                        (p.y - a.y) * (b.y - a.y)) /
                                       (len * len);
                            if (t <= 0 || t >= 1)
                                continue;
                            auto q = interpolate_xy(a, b, t);
                            double d = length_xy(p, q);
                            if (d < best) {
                                best = d;
                                idx = i;
                                target.z = q.z;
                            }
                        }
                        if (idx)
                            line.insert(line.begin() + idx, target);
                    }
                });
            },
            v.data);
    });
}
inline Node maximum_inscribed_circle(const Node &n,
                                     std::optional<double> tolerance)
{
    if (get_type_id(n) != 3 && get_type_id(n) != 6)
        throw std::invalid_argument("Expected polygonal geometry");
    if (is_empty(n))
        return missing();
    auto b = bounds(n);
    double w = b[2] - b[0], h = b[3] - b[1], span = std::max(w, h);
    double tol = tolerance.value_or(span / 1000);
    if (!(tol > 0) || !std::isfinite(tol))
        throw std::invalid_argument("Expected positive tolerance");
    auto edges = boundary(n);
    struct Cell
    {
        double x, y, r, d, upper;
        bool operator<(const Cell &other) const { return upper < other.upper; }
    };
    auto cell = [&](double x, double y, double r) {
        auto pt = make_node(Position{x, y});
        double d = distance(pt, edges);
        if (!covers(n, pt))
            d = -d;
        return Cell{x, y, r, d, d + std::sqrt(2.) * r};
    };
    std::priority_queue<Cell> todo;
    auto center = point_on_surface(n);
    auto best = cell(get_x(center), get_y(center), 0);
    todo.push(cell(b[0] + w / 2, b[1] + h / 2, span / 2));
    // Signed distance is 1-Lipschitz, so the half diagonal bounds possible
    // improvement.
    while (!todo.empty()) {
        auto c = todo.top();
        todo.pop();
        if (c.d > best.d)
            best = c;
        if (c.upper <= best.d + tol)
            continue;
        double r = c.r / 2;
        if (c.x + r == c.x || c.y + r == c.y)
            continue;
        for (int i : {-1, 1})
            for (int j : {-1, 1})
                todo.push(cell(c.x + i * r, c.y + j * r, r));
    }
    return shortest_line(make_node(Position{best.x, best.y}), edges);
}
} // namespace ns
