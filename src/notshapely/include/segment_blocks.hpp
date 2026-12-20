#pragma once
#include <aggregate.hpp>
#include <packedrtree.hpp>

namespace ns
{
// A batch of two-point lines often represents the successive segments of
// longer roads. Keep both endpoints (including Z) and the original row of
// every segment. A gap starts a new block and never creates an extra edge.
class SegmentBlocks
{
    std::vector<std::array<Position, 2>> segments;
    struct Range
    {
        uint32_t first, last;
    };
    std::vector<Range> rows;
    bool xyz = false;

  public:
    bool build(const Inputs &inputs, int capacity, op::BoxHierarchy &boxes)
    {
        if (capacity < 2 || inputs.size() < 256 || inputs.size() > UINT32_MAX ||
            !inputs.front() || inputs.front()->kind != Kind::LineString)
            return false;
        xyz = inputs.front()->xyz;
        auto extent = FlatGeobuf::NodeItem::create();
        double span = 0;
        for (auto n : inputs) {
            if (!n || n->kind != Kind::LineString || !n->fields.empty() ||
                n->xyz != xyz || n->srid || n->precision || n->cache)
                return false;
            auto line = std::get_if<Line>(&n->data);
            if (!line || line->size() != 2)
                return false;
            for (auto &p : *line) {
                if (!std::isfinite(p.x) || !std::isfinite(p.y))
                    return false;
                extent.expand({p.x, p.y, p.x, p.y, 0});
            }
            const auto &a = line->front(), &b = line->back();
            span += std::max(std::abs(b.x - a.x), std::abs(b.y - a.y));
        }
        // Long segments already span a typical cell of a square grid
        // with one segment per cell. Grouping them would make sparse
        // queries examine many more candidates.
        double spacing = std::max(extent.width(), extent.height()) /
                         std::sqrt(inputs.size());
        const auto limit =
            span / inputs.size() > spacing ? 1 : std::min<size_t>(capacity, 4);
        std::vector<FlatGeobuf::NodeItem> items;
        std::vector<uint32_t> offsets;
        segments.reserve(inputs.size());
        offsets.reserve(inputs.size() / limit + 2);
        items.reserve(inputs.size() / limit + 1);
        for (auto n : inputs) {
            auto &line = std::get<Line>(n->data);
            auto &a = line[0], &b = line[1];
            if (segments.empty() || segments.size() - offsets.back() == limit ||
                segments.back()[1].x != a.x || segments.back()[1].y != a.y) {
                items.push_back({a.x, a.y, a.x, a.y, offsets.size()});
                offsets.push_back(uint32_t(segments.size()));
            }
            items.back().expand({b.x, b.y, b.x, b.y, 0});
            segments.push_back({a, b});
        }
        offsets.push_back(uint32_t(segments.size()));
        FlatGeobuf::hilbertSort(items, extent);
        std::vector<op::Box> leaves;
        leaves.reserve(items.size());
        rows.reserve(items.size());
        for (auto &b : items) {
            auto i = size_t(b.offset);
            rows.push_back({offsets[i], offsets[i + 1]});
            leaves.push_back({{b.minX, b.minY}, {b.maxX, b.maxY}});
        }
        boxes = op::BoxHierarchy(std::move(leaves));
        return true;
    }
    size_t size() const { return segments.size(); }
    auto range(size_t block) const { return rows[block]; }
    template <class F> void indices(size_t first, size_t last, F fn) const
    {
        for (auto k = first; k < last; ++k)
            for (auto i = rows[k].first; i < rows[k].last; ++i)
                fn(i);
    }
    Node geometry(size_t i) const
    {
        auto n = op::output(Kind::LineString);
        n.xyz = xyz;
        n.data.emplace<Line>(segments[i].begin(), segments[i].end());
        return n;
    }
    template <class F> void visit(size_t block, F fn) const
    {
        indices(block, block + 1,
                [&](size_t i) { fn(i, segments[i][0], segments[i][1]); });
    }
};
} // namespace ns
