// Adapted from cubao/concave_hull. Original C++ port by Stanislaw
// Adaszewski, 2019, from https://github.com/mapbox/concaveman (JS).
#pragma once
#include "convex_hull2.hpp"
#include <deque>
#include <extras/spatial.hpp>
#include <optional>

namespace ns::extras::hull
{
inline double segment_distance2(const XY &p, const XY &a, const XY &b)
{
    double x = a[0], y = a[1];
    const double dx = b[0] - x, dy = b[1] - y;
    if (dx != 0 || dy != 0) {
        const double t =
            ((p[0] - x) * dx + (p[1] - y) * dy) / (dx * dx + dy * dy);
        if (t >= 1)
            return squared_distance(p, b);
        if (t > 0) {
            x += dx * t;
            y += dy * t;
        }
    }
    return squared_distance(p, {x, y});
}

inline Box bounds(const XY &a, const XY &b)
{
    return {std::min(a[0], b[0]), std::min(a[1], b[1]), std::max(a[0], b[0]),
            std::max(a[1], b[1]), 0};
}

// Index the current boundary separately from the immutable point tree.
// The two directed edges adjacent to a vertex share an endpoint.
class Boundary
{
    const Points &p;
    RBush edges;
    Indexes starts;
    std::vector<Id> ids;

  public:
    Indexes prev, next;
    explicit Boundary(const Points &points)
        : p(points), ids(p.size()), prev(p.size()), next(p.size(), -1)
    {
    }
    void connect(int i, int j)
    {
        if (next[i] >= 0)
            edges.remove(ids[i]);
        ids[i] = edges.insert(bounds(p[i], p[j]));
        starts.push_back(i);
        next[i] = j;
        prev[j] = i;
    }
    bool crosses(const XY &a, const XY &b) const
    {
        for (auto id : edges.search(bounds(a, b))) {
            const int i = starts[id];
            const auto &u = p[i], &v = p[next[i]];
            // b is a new candidate. A second input row at an existing
            // vertex must not create a second visit to that vertex.
            if (u == b || v == b)
                return true;
            if (u == a || v == a)
                continue;
            if (orientation(u, v, a) * orientation(u, v, b) <= 0 &&
                orientation(a, b, u) * orientation(a, b, v) <= 0)
                return true;
        }
        return false;
    }
};

inline Indexes concave_hull_indexes(const Points &p, double concavity = 2,
                                    double length_threshold = 0,
                                    std::optional<Indexes> seed = {})
{
    if (!(concavity >= 0) || !(length_threshold >= 0))
        throw std::invalid_argument(
            "Expected nonnegative concavity and length_threshold");
    auto hull = seed ? std::move(*seed) : convex_hull_indexes(p);
    if (seed) {
        if (hull.size() > 1 && hull.front() == hull.back())
            hull.pop_back();
        std::vector<bool> seen(p.size());
        for (int i : hull) {
            if (i < 0 || size_t(i) >= p.size() || seen[i])
                throw std::invalid_argument("Invalid convex hull index");
            seen[i] = true;
        }
        if (hull.size() < 3 && hull != convex_hull_indexes(p))
            throw std::invalid_argument("Incomplete convex hull");
    }
    if (hull.size() < 3 || hull.size() == p.size() || std::isinf(concavity))
        return hull;

    Boundary ring(p);
    int last = hull.back();
    for (int i : hull) {
        ring.connect(last, i);
        last = i;
    }
    std::vector<Box> items;
    items.reserve(p.size() - hull.size());
    for (size_t i = 0; i < p.size(); ++i)
        if (ring.next[i] == -1)
            items.push_back({p[i][0], p[i][1], p[i][0], p[i][1], i});
    Tree points(std::move(items));
    std::deque<int> queue(hull.begin(), hull.end());
    const double threshold2 = length_threshold * length_threshold;
    while (!queue.empty()) {
        const int i = queue.front(), j = ring.next[i];
        queue.pop_front();
        const auto &a = p[ring.prev[i]], &b = p[i], &c = p[j],
                   &d = p[ring.next[j]];
        const double len2 = squared_distance(b, c);
        if (len2 < threshold2 || len2 == 0)
            continue;
        const double limit =
            concavity == 0 ? INFINITY : len2 / (concavity * concavity);
        const double r = std::sqrt(limit);
        auto box = bounds(b, c);
        int candidate = -1;
        double best = limit;
        points.visit(
            {box.minX - r, box.minY - r, box.maxX + r, box.maxY + r, 0},
            [&](const Box &item) {
                const int k = int(item.offset);
                if (ring.next[k] >= 0)
                    return false;
                const auto &v = p[k];
                const double dist = segment_distance2(v, b, c);
                if (dist <= best &&
                    (dist < best || candidate < 0 || k < candidate) &&
                    dist < segment_distance2(v, a, b) &&
                    dist < segment_distance2(v, c, d) && !ring.crosses(b, v) &&
                    !ring.crosses(c, v)) {
                    best = dist;
                    candidate = k;
                }
                return false;
            });
        if (candidate < 0 ||
            std::min(squared_distance(p[candidate], b),
                     squared_distance(p[candidate], c)) > limit)
            continue;
        ring.connect(i, candidate);
        ring.connect(candidate, j);
        queue.push_back(i);
        queue.push_back(candidate);
    }
    hull.clear();
    for (int i = ring.next[last]; i != last; i = ring.next[i])
        hull.push_back(i);
    hull.push_back(last);
    return hull;
}
} // namespace ns::extras::hull
