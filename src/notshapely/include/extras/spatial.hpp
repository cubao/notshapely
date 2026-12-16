#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <packedrtree.hpp>
#include <queue>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace ns::extras
{
using Box = FlatGeobuf::NodeItem;
using Tree = FlatGeobuf::PackedRTree;
using Id = uint64_t;
using Hit = std::pair<double, Id>;
using Filter = std::function<bool(const Box &)>;
inline void validate(const Box &b)
{
    if (!std::isfinite(b.minX) || !std::isfinite(b.minY) ||
        !std::isfinite(b.maxX) || !std::isfinite(b.maxY) || b.minX > b.maxX ||
        b.minY > b.maxY)
        throw std::invalid_argument("Expected finite ordered bounds");
}
inline uint16_t fanout(int n)
{
    if (n < 2 || n > 65535)
        throw std::invalid_argument("Expected node size between 2 and 65535");
    return uint16_t(n);
}
inline double distance(const Box &b, double x, double y)
{
    return std::hypot(std::max({0., b.minX - x, x - b.maxX}),
                      std::max({0., b.minY - y, y - b.maxY}));
}
// PackedRTree owns the nodes. Read its level boundaries for best-first KNN
// and early-exit collision queries without making a second copy of the tree.
class Packed
{
    std::unique_ptr<Tree> tree;
    std::vector<std::pair<uint64_t, uint64_t>> levels;
    const Box *nodes = nullptr;

  public:
    Packed(std::vector<Box> entries, uint16_t size)
    {
        if (entries.empty())
            throw std::invalid_argument("Empty packed tree");
        auto extent = FlatGeobuf::calcExtent(entries);
        if (entries.size() > size && std::isfinite(extent.width()) &&
            std::isfinite(extent.height()) &&
            std::max({std::abs(extent.minX), std::abs(extent.minY),
                      std::abs(extent.maxX), std::abs(extent.maxY)}) < 1e300)
            FlatGeobuf::hilbertSort(entries, extent);
        tree = std::make_unique<Tree>(entries, extent, size);
        levels = Tree::generateLevelBounds(entries.size(), size);
        tree->streamWrite([&](const uint8_t *p, size_t) {
            nodes = reinterpret_cast<const Box *>(p);
        });
    }
    Box extent() const { return tree->getExtent(); }
    size_t count() const { return tree->getNumItems(); }
    uint16_t size() const { return tree->getNodeSize(); }
    template <class F> void leaves(F fn) const
    {
        for (auto i = levels[0].first; i < levels[0].second; ++i)
            fn(nodes[i]);
    }
    template <class F> bool visit(const Box &q, F fn) const
    {
        auto walk = [&](auto &&self, size_t i, size_t level) -> bool {
            auto &v = nodes[i];
            if (!v.intersects(q))
                return false;
            if (!level)
                return fn(v);
            auto end = std::min(v.offset + size(), levels[level - 1].second);
            for (auto j = v.offset; j < end; ++j)
                if (self(self, j, level - 1))
                    return true;
            return false;
        };
        return walk(walk, 0, levels.size() - 1);
    }
    std::vector<Hit> nearest(double x, double y, size_t k, double radius,
                             const Filter &accept) const
    {
        using Entry = std::tuple<double, size_t, size_t>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>>
            pending;
        pending.emplace(distance(nodes[0], x, y), levels.size() - 1, 0);
        std::vector<Hit> hits;
        while (k && !pending.empty()) {
            auto [d, level, i] = pending.top();
            pending.pop();
            if (d > radius)
                break;
            auto &v = nodes[i];
            if (!level) {
                if (!accept || accept(v)) {
                    hits.emplace_back(d, v.offset);
                    if (hits.size() == k)
                        radius = d;
                }
                continue;
            }
            auto end = std::min(v.offset + size(), levels[level - 1].second);
            for (auto j = v.offset; j < end; ++j) {
                auto dist = distance(nodes[j], x, y);
                if (dist <= radius)
                    pending.emplace(dist, level - 1, j);
            }
        }
        std::sort(hits.begin(), hits.end());
        if (hits.size() > k)
            hits.resize(k);
        return hits;
    }
    // Flatbush v3: leaves first, then parent levels. Child references count
    // coordinate slots, whereas PackedRTree uses top-down node offsets.
    std::string bytes() const
    {
        std::string out;
        auto put = [&](auto v) {
            out.append(reinterpret_cast<const char *>(&v), sizeof(v));
        };
        put(uint8_t(0xfb));
        put(uint8_t(0x38));
        put(size());
        put(uint32_t(count()));
        std::vector<uint32_t> ids;
        for (size_t l = 0; l < levels.size(); ++l) {
            auto [a, b] = levels[l];
            for (auto i = a; i < b; ++i) {
                auto &v = nodes[i];
                put(v.minX);
                put(v.minY);
                put(v.maxX);
                put(v.maxY);
                auto ref = l ? (tree->getNumNodes() - levels[l - 1].second +
                                v.offset - levels[l - 1].first) *
                                   4
                             : v.offset;
                ids.push_back(uint32_t(ref));
            }
        }
        for (auto id : ids)
            if (ids.size() < 16384)
                put(uint16_t(id));
            else
                put(id);
        return out;
    }
};
inline void check_query(double x, double y, double r)
{
    if (!std::isfinite(x) || !std::isfinite(y) || std::isnan(r) || r < 0)
        throw std::invalid_argument("Invalid nearest-neighbor query");
}
class Flatbush
{
    size_t limit;
    uint16_t size;
    std::vector<Box> items;
    std::unique_ptr<Packed> packed;
    const Packed &index() const
    {
        if (!packed)
            throw std::logic_error("Call finish() first");
        return *packed;
    }

  public:
    explicit Flatbush(size_t n, int node_size = 16)
        : limit(n), size(fanout(node_size))
    {
        if (!n || n > UINT32_MAX / 8)
            throw std::invalid_argument("Invalid item count");
    }
    size_t capacity() const { return limit; }
    size_t count() const { return packed ? limit : items.size(); }
    uint16_t node_size() const { return size; }
    Box extent() const { return index().extent(); }
    Id add(Box b)
    {
        if (packed || items.size() >= limit)
            throw std::logic_error("Index is full");
        validate(b);
        b.offset = items.size();
        items.push_back(b);
        return b.offset;
    }
    Flatbush &trim()
    {
        if (packed || items.empty())
            throw std::logic_error("Cannot trim an empty or finished index");
        limit = items.size();
        return *this;
    }
    Flatbush &finish()
    {
        if (!packed) {
            if (items.size() != limit)
                throw std::logic_error(
                    "Incomplete index: add remaining items or trim()");
            packed = std::make_unique<Packed>(std::move(items), size);
        }
        return *this;
    }
    std::vector<Id> search(const Box &q, const Filter &f = {}) const
    {
        validate(q);
        std::vector<Id> ids;
        index().visit(q, [&](auto &b) {
            if (!f || f(b))
                ids.push_back(b.offset);
            return false;
        });
        return ids;
    }
    bool collides(const Box &q, const Filter &f = {}) const
    {
        validate(q);
        return index().visit(q, [&](auto &b) { return !f || f(b); });
    }
    std::vector<Id> neighbors(double x, double y, size_t k = SIZE_MAX,
                              double r = INFINITY, const Filter &f = {}) const
    {
        check_query(x, y, r);
        std::vector<Id> ids;
        for (auto hit : index().nearest(x, y, k, r, f))
            ids.push_back(hit.second);
        return ids;
    }
    std::string data() const { return index().bytes(); }
    static Flatbush from_bytes(std::string_view bytes, size_t offset = 0)
    {
        if (offset % 8 || offset > bytes.size())
            throw std::invalid_argument("Invalid byte offset");
        bytes.remove_prefix(offset);
        if (bytes.size() < 8 || uint8_t(bytes[0]) != 0xfb ||
            uint8_t(bytes[1]) != 0x38)
            throw std::invalid_argument("Expected Flatbush v3 Float64");
        uint16_t size;
        uint32_t n;
        std::memcpy(&size, bytes.data() + 2, 2);
        std::memcpy(&n, bytes.data() + 4, 4);
        Flatbush out(n, size);
        auto total = Tree::generateLevelBounds(n, size)[0].second;
        size_t stride = total < 16384 ? 2 : 4;
        if (total > (bytes.size() - 8) / (32 + stride))
            throw std::invalid_argument("Truncated Flatbush data");
        std::vector<bool> seen(n);
        out.items.resize(n);
        for (size_t i = 0; i < n; ++i) {
            uint32_t id = 0;
            std::memcpy(&id, bytes.data() + 8 + 32 * total + i * stride,
                        stride);
            if (id >= n || seen[id])
                throw std::invalid_argument("Invalid item ID");
            seen[id] = true;
            double a[4];
            std::memcpy(a, bytes.data() + 8 + 32 * i, 32);
            auto &b = out.items[id];
            b = {a[0], a[1], a[2], a[3], id};
            validate(b);
        }
        out.finish();
        return out;
    }
};
// Mutable packed forest. Insertions merge equal-sized blocks; deletion marks
// an ID inactive until the next bulk rebuild. IDs are never renumbered.
class RBush
{
    uint16_t size;
    Id next = 0;
    std::map<Id, Box> live;
    std::vector<std::unique_ptr<Packed>> blocks;
    size_t stale = 0;
    void rebuild()
    {
        std::vector<Box> v;
        v.reserve(live.size());
        for (auto &pair : live)
            v.push_back(pair.second);
        std::vector<std::unique_ptr<Packed>> fresh;
        if (!v.empty())
            fresh.push_back(std::make_unique<Packed>(std::move(v), size));
        blocks.swap(fresh);
        stale = 0;
    }

  public:
    RBush(RBush &&) = default;
    RBush &operator=(RBush &&) = default;
    explicit RBush(int max_entries = 9) : size(fanout(max_entries)) {}
    size_t count() const { return live.size(); }
    uint16_t node_size() const { return size; }
    const auto &entries() const { return live; }
    Id insert(Box b)
    {
        validate(b);
        b.offset = next;
        std::vector<Box> group{b};
        size_t keep = blocks.size();
        while (keep && blocks[keep - 1]->count() <= group.size()) {
            blocks[--keep]->leaves([&](auto &item) {
                if (live.count(item.offset))
                    group.push_back(item);
            });
        }
        auto packed = std::make_unique<Packed>(std::move(group), size);
        live.emplace(next, b);
        blocks.resize(keep);
        blocks.push_back(std::move(packed));
        return next++;
    }
    Id load(const std::vector<Box> &boxes)
    {
        for (auto &b : boxes)
            validate(b);
        Id first = next;
        for (auto b : boxes) {
            b.offset = next;
            live.emplace(next++, b);
        }
        rebuild();
        return first;
    }
    bool remove(Id id)
    {
        if (!live.erase(id))
            return false;
        if (++stale > live.size())
            rebuild();
        return true;
    }
    void clear()
    {
        live.clear();
        blocks.clear();
        stale = 0;
    }
    std::vector<Id> search(const Box &q) const
    {
        validate(q);
        std::vector<Id> result;
        for (auto &tree : blocks)
            tree->visit(q, [&](auto &b) {
                if (live.count(b.offset))
                    result.push_back(b.offset);
                return false;
            });
        return result;
    }
    bool collides(const Box &q) const
    {
        validate(q);
        for (auto &tree : blocks)
            if (tree->visit(q,
                            [&](auto &b) { return live.count(b.offset) != 0; }))
                return true;
        return false;
    }
    std::vector<Id> neighbors(double x, double y, size_t k = SIZE_MAX,
                              double r = INFINITY) const
    {
        check_query(x, y, r);
        std::vector<Hit> all;
        for (auto &tree : blocks) {
            auto hits = tree->nearest(
                x, y, k, r, [&](auto &b) { return live.count(b.offset) != 0; });
            all.insert(all.end(), hits.begin(), hits.end());
        }
        std::sort(all.begin(), all.end());
        std::vector<Id> ids;
        for (auto [d, id] : all) {
            if (ids.size() == k)
                break;
            ids.push_back(id);
        }
        return ids;
    }
};
} // namespace ns::extras
