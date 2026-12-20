#pragma once
#include <algorithm>
#include <array>
#include <boost/geometry.hpp>
#include <boost/geometry/index/rtree.hpp>
#include <cmath>
#include <mapbox/geojson.hpp>
#include <optional>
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
inline P project(const Point &p) { return {p.x, p.y}; }
inline void expand_bounds(std::array<double, 4> &b, const Point &p)
{
    b[0] = std::min(b[0], p.x);
    b[1] = std::min(b[1], p.y);
    b[2] = std::max(b[2], p.x);
    b[3] = std::max(b[3], p.y);
}

constexpr size_t line_index_threshold = 128;
constexpr size_t block_size = 16;

// Consecutive blocks share an endpoint, never a segment. Small indexes
// fit in a flat array and need no per-query priority queue. Keep indices
// rather than references so a snapshot can outlive the original line.
class LineBlocks
{
    static constexpr size_t flat_limit = 32;
    std::vector<BoxItem> flat;
    std::optional<BoxTree> tree;

  public:
    explicit LineBlocks(const std::vector<Point> &line)
    {
        if (line.size() < 2)
            return;
        std::vector<BoxItem> items;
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
            items.emplace_back(box, first);
        }
        // Highly overlapping blocks are cheaper to scan in source order.
        auto &lo = extent.min_corner(), &hi = extent.max_corner();
        P center(lo.x() / 2 + hi.x() / 2, lo.y() / 2 + hi.y() / 2);
        size_t overlap =
            std::count_if(items.begin(), items.end(), [&](const auto &item) {
                return bg::covered_by(center, item.first);
            });
        if (overlap * 2 > items.size())
            return;
        if (items.size() <= flat_limit)
            flat = std::move(items);
        else
            tree.emplace(items.begin(), items.end(),
                         bg::index::dynamic_rstar(8));
    }

    bool empty() const { return flat.empty() && !tree; }

    // A predicate can stop at its first hit. Clipping visits every hit.
    template <class F> bool visit(const Box &window, F fn) const
    {
        if (tree) {
            auto query = bg::index::intersects(window);
            for (auto it = tree->qbegin(query); it != tree->qend(); ++it)
                if (fn(it->second))
                    return true;
        } else {
            for (auto &item : flat)
                if (bg::intersects(item.first, window) && fn(item.second))
                    return true;
        }
        return false;
    }

    // The caller supplies the squared cutoff for the next candidate. An
    // exact zero distance can stop a distance query, but projection needs
    // to keep equal-distance candidates for the earliest offset.
    template <class F> void nearest(const P &p, F fn) const
    {
        if (tree) {
            auto query = bg::index::nearest(p, tree->size());
            double limit = INFINITY;
            for (auto it = tree->qbegin(query); it != tree->qend(); ++it) {
                if (bg::comparable_distance(p, it->first) > limit)
                    break;
                limit = fn(it->second);
                if (limit == 0)
                    break;
            }
        } else if (!flat.empty()) {
            std::array<double, flat_limit> bounds;
            size_t first = 0;
            for (size_t i = 0; i < flat.size(); ++i) {
                bounds[i] = bg::comparable_distance(p, flat[i].first);
                if (bounds[i] < bounds[first])
                    first = i;
            }
            double limit = fn(flat[first].second);
            for (size_t i = 0; i < flat.size() && limit != 0; ++i)
                if (i != first && bounds[i] <= limit)
                    limit = fn(flat[i].second);
        }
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
