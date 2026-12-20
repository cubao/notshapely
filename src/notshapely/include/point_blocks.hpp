#pragma once
#include <aggregate.hpp>
#include <numeric>
#include <packedrtree.hpp>

namespace ns
{
// For large arrays of plain points the coordinates alone are a lossless
// snapshot. The Hilbert key only determines the block order. All
// envelopes, predicates and distances still use the original doubles.
class PointBlocks
{
    std::vector<Position> points;
    std::vector<uint32_t> ids, block_offsets;
    size_t capacity = 0;
    bool xyz = false;

    using Extent = FlatGeobuf::NodeItem;
    Extent bounds(size_t first, size_t end) const
    {
        auto box = Extent::create(first);
        for (size_t i = first; i < end; ++i) {
            auto &p = points[ids[i]];
            box.expand({p.x, p.y, p.x, p.y, 0});
        }
        return box;
    }
    // Finish a partial block at a cluster boundary. Otherwise a single
    // leaf could span the gap and force unrelated nearest searches into it.
    void pack_until(size_t end)
    {
        size_t first = block_offsets.back();
        while (first < end) {
            first = std::min(end, first + capacity);
            block_offsets.push_back(uint32_t(first));
        }
    }
    // Two stable radix passes on the high 22 bits of the Hilbert key.
    void order(size_t first, size_t end, const Extent &extent,
               std::vector<uint32_t> &keys, std::vector<uint32_t> &tmp,
               int depth = 0)
    {
        if (extent.width() == 0 && extent.height() == 0)
            return pack_until(end);
        constexpr unsigned bits = 11, bins = 1 << bits;
        auto scale = [](double x, double low, double width) {
            return width > 0 ? uint32_t((x - low) / width * 65535) : 0u;
        };
        std::array<uint32_t, bins> low{}, high{};
        for (size_t i = first; i < end; ++i) {
            auto &p = points[ids[i]];
            auto x = scale(p.x, extent.minX, extent.width());
            auto y = scale(p.y, extent.minY, extent.height());
            auto key = FlatGeobuf::hilbert(x, y) >> (32 - 2 * bits);
            keys[ids[i]] = key;
            ++low[key % bins];
            ++high[key / bins];
        }
        std::exclusive_scan(low.begin(), low.end(), low.begin(),
                            uint32_t(first));
        std::exclusive_scan(high.begin(), high.end(), high.begin(),
                            uint32_t(first));
        for (size_t i = first; i < end; ++i)
            tmp[low[keys[ids[i]] % bins]++] = ids[i];
        for (size_t i = first; i < end; ++i)
            ids[high[keys[tmp[i]] / bins]++] = tmp[i];

        // Distant outliers can collapse an entire cluster onto one key.
        // Reorder large runs locally, with bounded work for nested clusters.
        if (depth == 2)
            return pack_until(end);
        for (size_t i = first; i < end;) {
            size_t j = i + 1;
            while (j < end && keys[ids[i]] == keys[ids[j]])
                ++j;
            if (j - i >= 128 && j - i > capacity) {
                pack_until(i);
                order(i, j, bounds(i, j), keys, tmp, depth + 1);
            }
            i = j;
        }
        pack_until(end);
    }
    void group(const Extent &extent)
    {
        block_offsets.reserve(2 + points.size() / capacity);
        block_offsets.push_back(0);
        ids.resize(points.size());
        std::iota(ids.begin(), ids.end(), 0u);
        std::vector<uint32_t> keys(points.size()), tmp(points.size());
        order(0, ids.size(), extent, keys, tmp);
    }

  public:
    bool build(const Inputs &inputs, int cap, op::BoxHierarchy &boxes)
    {
        if (cap < 2 || inputs.size() < 256 || inputs.size() > UINT32_MAX ||
            !inputs.front())
            return false;
        xyz = inputs.front()->xyz;
        auto extent = FlatGeobuf::NodeItem::create(0);
        for (auto n : inputs) {
            if (!n || n->kind != Kind::Point || !n->fields.empty() ||
                n->xyz != xyz || n->srid || n->precision || n->cache)
                return false;
            auto p = std::get_if<Position>(&n->data);
            if (!p || !std::isfinite(p->x) || !std::isfinite(p->y))
                return false;
            extent.expand({p->x, p->y, p->x, p->y, 0});
        }
        if (!std::isfinite(extent.width()) || !std::isfinite(extent.height()))
            return false;
        capacity = size_t(cap);
        points.reserve(inputs.size());
        for (auto n : inputs)
            points.push_back(std::get<Position>(n->data));
        group(extent);
        std::vector<op::Box> items;
        items.reserve(block_offsets.size() - 1);
        for (size_t i = 0; i + 1 < block_offsets.size(); ++i) {
            auto box = bounds(block_offsets[i], block_offsets[i + 1]);
            items.push_back({{box.minX, box.minY}, {box.maxX, box.maxY}});
        }
        boxes = op::BoxHierarchy(std::move(items));
        return true;
    }
    size_t size() const { return points.size(); }
    Node geometry(size_t i) const { return make_node(points[i], xyz); }

    template <class F> void indices(size_t first, size_t last, F fn) const
    {
        auto end = block_offsets[last];
        for (auto i = block_offsets[first]; i < end; ++i)
            fn(ids[i]);
    }
    template <class F> void visit(size_t block, F fn) const
    {
        indices(block, block + 1, [&](size_t i) { fn(i, points[i]); });
    }
};
} // namespace ns
