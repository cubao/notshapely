#pragma once
#include <algorithm>
#include <array>
#include <boost/geometry.hpp>
#include <boost/geometry/index/rtree.hpp>
#include <boost/geometry/strategy/cartesian/side_robust.hpp>
#include <cmath>
#include <cstddef>
#include <mapbox/geojson.hpp>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace mapbox::geojson
{
namespace bg = boost::geometry;
namespace planar
{
using P = bg::model::d2::point_xy<double>;
using Box = bg::model::box<P>;
using BoxItem = std::pair<Box, size_t>;
using BoxTree = bg::index::rtree<BoxItem, bg::index::dynamic_rstar>;
using RobustSide =
    bg::strategy::side::side_robust<double,
                                    bg::strategy::side::fp_equals_policy>;
inline P project(const Point &p) { return {p.x, p.y}; }
// Once segment and box bounds overlap, the only remaining separating
// axis is normal to the segment. Check the two extreme corners on it.
inline bool straddles(const Box &box, const P &a, const P &b)
{
    auto &lo = box.min_corner(), &hi = box.max_corner();
    P left{a.y() < b.y() ? lo.x() : hi.x(), a.x() < b.x() ? hi.y() : lo.y()};
    P right{a.y() < b.y() ? hi.x() : lo.x(), a.x() < b.x() ? lo.y() : hi.y()};
    return RobustSide::apply(a, b, left) >= 0 &&
           RobustSide::apply(a, b, right) <= 0;
}
inline void expand_bounds(std::array<double, 4> &b, const Point &p)
{
    b[0] = std::min(b[0], p.x);
    b[1] = std::min(b[1], p.y);
    b[2] = std::max(b[2], p.x);
    b[3] = std::max(b[3], p.y);
}

template <bool validate = false>
inline void expand_path(std::array<double, 4> &box,
                        const std::vector<Point> &line)
{
    bool finite = true;
    auto add = [&](auto &b, const Point &p) {
        if constexpr (validate)
            finite &= std::isfinite(p.x) && std::isfinite(p.y);
        expand_bounds(b, p);
    };
    // Four independent min/max chains. Merge contiguous chunks in
    // input order to preserve the sign of the first tied zero.
    size_t i = 0;
    if (line.size() >= 32) {
        auto b = box, c = box, d = box;
        size_t step = line.size() / 4;
        for (; i < step; ++i) {
            add(box, line[i]);
            add(b, line[i + step]);
            add(c, line[i + 2 * step]);
            add(d, line[i + 3 * step]);
        }
        for (auto part : {b, c, d}) {
            for (int j = 0; j < 4; ++j)
                box[j] = j < 2 ? std::min(box[j], part[j])
                               : std::max(box[j], part[j]);
        }
        i = 4 * step;
    }
    for (; i < line.size(); ++i)
        add(box, line[i]);
    if (!finite)
        throw std::invalid_argument("Expected finite XY");
}

constexpr size_t line_index_threshold = 128;
constexpr size_t block_size = 16;

// Store bounds for spatially contiguous groups. A leaf is addressed by
// its original position in the input vector. Only the parent levels need
// additional storage, with children in consecutive groups of eight.
class BoxHierarchy
{
    static constexpr size_t flat_limit = 32;
    static constexpr size_t fanout = 8;
    // Keep the top level inline. Small indexes only allocate their leaf array.
    std::vector<Box> roots;
    std::vector<std::vector<Box>> levels;

  public:
    BoxHierarchy() = default;
    explicit BoxHierarchy(std::vector<Box> items)
    {
        while (items.size() > flat_limit) {
            auto &children = levels.emplace_back(std::move(items));
            std::vector<Box> parents;
            parents.reserve((children.size() + fanout - 1) / fanout);
            for (size_t i = 0; i < children.size(); i += fanout) {
                auto &parent = parents.emplace_back(children[i]);
                auto end = std::min(i + fanout, children.size());
                for (size_t j = i + 1; j < end; ++j)
                    bg::expand(parent, children[j]);
            }
            items = std::move(parents);
        }
        roots = std::move(items);
    }

    bool empty() const { return roots.empty(); }

    // A predicate can stop at its first hit. Clipping visits every hit.
    template <class F, class Cover = std::nullptr_t>
    bool visit(const Box &window, F fn, Cover covered = nullptr) const
    {
        auto walk = [&](auto &&self, size_t level, size_t begin,
                        size_t end) -> bool {
            const auto &nodes = level == levels.size() ? roots : levels[level];
            for (auto i = begin; i < end; ++i) {
                if (!bg::intersects(nodes[i], window))
                    continue;
                // A window that completely covers a node also covers all
                // of its leaves. Their positions form a contiguous range.
                if constexpr (!std::is_same_v<Cover, std::nullptr_t>) {
                    if (level && bg::covered_by(nodes[i], window)) {
                        size_t first = i, last = i + 1;
                        for (size_t l = level; l > 0; --l) {
                            first *= fanout;
                            last =
                                std::min(last * fanout, levels[l - 1].size());
                        }
                        covered(first, last);
                        continue;
                    }
                }
                if (level ? self(self, level - 1, i * fanout,
                                 std::min((i + 1) * fanout,
                                          levels[level - 1].size()))
                          : fn(i, nodes[i]))
                    return true;
            }
            return false;
        };
        return !empty() && walk(walk, levels.size(), 0, roots.size());
    }

    // The caller supplies a squared cutoff and updates it after each leaf.
    // A zero cutoff stops the search. Callers that need ties keep a positive
    // cutoff even when a hit is at distance zero.
    template <class F>
    void nearest(const Box &q, F fn, double limit = INFINITY) const
    {
        auto walk = [&](auto &&self, size_t level, size_t begin,
                        size_t end) -> void {
            // Visit the closest child first. Each subsequent descent can
            // tighten the cutoff without allocating a priority queue.
            const auto &nodes = level == levels.size() ? roots : levels[level];
            std::array<double, flat_limit> bounds;
            auto first = begin;
            double minimum = INFINITY;
            for (auto i = begin; i < end; ++i) {
                const auto &box = nodes[i];
                double x =
                    std::max({0., box.min_corner().x() - q.max_corner().x(),
                              q.min_corner().x() - box.max_corner().x()});
                double y =
                    std::max({0., box.min_corner().y() - q.max_corner().y(),
                              q.min_corner().y() - box.max_corner().y()});
                double d = x * x + y * y;
                bounds[i - begin] = d;
                if (d < minimum) {
                    minimum = d;
                    first = i;
                }
            }
            if (minimum > limit)
                return;
            auto child = [&](size_t i) {
                if (level)
                    self(self, level - 1, i * fanout,
                         std::min((i + 1) * fanout, levels[level - 1].size()));
                else
                    limit = fn(i);
            };
            child(first);
            for (auto i = begin; i < end && limit != 0; ++i)
                if (i != first && bounds[i - begin] <= limit)
                    child(i);
        };
        if (!empty())
            walk(walk, levels.size(), 0, roots.size());
    }
};

// Pack consecutive segments in source order (TG's natural indexing).
// Adjacent blocks share an endpoint, never a segment. A leaf's position
// identifies its first segment even if a snapshot outlives the source.
class LineBlocks
{
    BoxHierarchy boxes;

  public:
    explicit LineBlocks(const std::vector<Point> &line)
    {
        if (line.size() < 2)
            return;
        std::vector<Box> items;
        items.reserve((line.size() - 2) / block_size + 1);
        Box extent;
        bg::assign_inverse(extent);
        for (size_t first = 0; first + 1 < line.size(); first += block_size) {
            auto &p = line[first];
            std::array<double, 4> b{p.x, p.y, p.x, p.y};
            auto last = std::min(first + block_size, line.size() - 1);
            for (size_t i = first + 1; i <= last; ++i)
                expand_bounds(b, line[i]);
            if (!std::isfinite(b[0]) || !std::isfinite(b[1]) ||
                !std::isfinite(b[2]) || !std::isfinite(b[3]))
                return;
            Box box{{b[0], b[1]}, {b[2], b[3]}};
            bg::expand(extent, box);
            items.push_back(box);
        }
        // Highly overlapping blocks are cheaper to scan in source order.
        auto &lo = extent.min_corner(), &hi = extent.max_corner();
        P center(lo.x() / 2 + hi.x() / 2, lo.y() / 2 + hi.y() / 2);
        size_t overlap =
            std::count_if(items.begin(), items.end(), [&](const auto &item) {
                return bg::covered_by(center, item);
            });
        if (overlap * 2 > items.size())
            return;
        boxes = BoxHierarchy(std::move(items));
    }
    bool empty() const { return boxes.empty(); }
    template <class F> bool visit(const Box &window, F fn) const
    {
        return boxes.visit(
            window, [&](size_t i, const Box &) { return fn(i * block_size); });
    }
    template <class F> void nearest(const Box &box, F fn) const
    {
        boxes.nearest(box, [&](size_t i) { return fn(i * block_size); });
    }
    template <class F> void nearest(const P &p, F fn) const
    {
        nearest(Box{p, p}, fn);
    }
};
} // namespace planar
struct LineIndex
{
    std::vector<double> offsets;
    std::optional<planar::LineBlocks> blocks;
    const planar::LineBlocks &index(const std::vector<Point> &line)
    {
        if (!blocks)
            blocks.emplace(line);
        return *blocks;
    }
};
} // namespace mapbox::geojson
