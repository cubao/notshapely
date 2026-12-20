#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <packedrtree.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace ns::extras
{
using Box = FlatGeobuf::NodeItem;
using Tree = FlatGeobuf::PackedRTree;
using Id = uint64_t;
using Hit = Tree::Hit;
using Filter = Tree::Filter;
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
    std::unique_ptr<Tree> packed;
    const Tree &index() const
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
    bool finished() const { return bool(packed); }
    size_t count() const { return packed ? limit : items.size(); }
    uint16_t node_size() const { return size; }
    Box extent() const { return index().getExtent(); }
    Id add(Box b)
    {
        if (packed || items.size() >= limit)
            throw std::logic_error("Index is full");
        validate(b);
        b.offset = items.size();
        items.push_back(b);
        return b.offset;
    }
    // Validate the entire batch before changing a partly populated tree.
    void add_all(std::vector<Box> boxes)
    {
        if (boxes.size() > limit - count())
            throw std::invalid_argument("Too many boxes");
        auto id = count();
        for (auto &b : boxes) {
            validate(b);
            b.offset = id++;
        }
        if (items.empty())
            items = std::move(boxes);
        else
            items.insert(items.end(), boxes.begin(), boxes.end());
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
            packed = std::make_unique<Tree>(std::move(items), size);
        }
        return *this;
    }
    std::vector<Id> search(const Box &q, const Filter &f = {}) const
    {
        validate(q);
        std::vector<Id> ids;
        if (!f)
            index().append_matches(q, ids);
        else
            index().visit(q, [&](auto &b) {
                if (f(b))
                    ids.push_back(b.offset);
                return false;
            });
        return ids;
    }
    // Store each window's matches in a contiguous slice. Empty windows
    // repeat the preceding offset. No Python objects enter this traversal.
    struct Matches
    {
        std::vector<intptr_t> ids, offsets;
    };
    Matches search_batch(const std::vector<Box> &windows) const
    {
        auto &tree = index();
        Matches out;
        out.ids.reserve(windows.size());
        out.offsets.reserve(windows.size() + 1);
        out.offsets.push_back(0);
        for (auto &q : windows) {
            validate(q);
            tree.append_matches(q, out.ids);
            out.offsets.push_back(intptr_t(out.ids.size()));
        }
        return out;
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
        auto hits = index().nearest(x, y, k, r, f);
        ids.reserve(hits.size());
        for (auto hit : hits)
            ids.push_back(hit.second);
        return ids;
    }
    // Flatbush v3: leaves first, then parent levels. Child references count
    // coordinate slots, whereas PackedRTree uses top-down node offsets.
    template <class Allocate> void write(Allocate allocate) const
    {
        const auto &tree = index();
        const auto &nodes = tree.getNodes();
        const auto &levels = tree.getLevelBounds();
        auto total = tree.getNumNodes();
        size_t stride = total < 16384 ? 2 : 4;
        if (total > (SIZE_MAX - 8) / (32 + stride))
            throw std::length_error("Flatbush data too large");
        auto dst = allocate(8 + (32 + stride) * total);
        auto ids = dst + 8 + 32 * total;
        auto put = [&](auto v) {
            std::memcpy(dst, &v, sizeof(v));
            dst += sizeof(v);
        };
        put(uint8_t(0xfb));
        put(uint8_t(0x38));
        put(size);
        put(uint32_t(count()));
        for (size_t l = 0; l < levels.size(); ++l) {
            auto [a, b] = levels[l];
            for (auto i = a; i < b; ++i) {
                auto &v = nodes[i];
                std::memcpy(dst, &v, 32);
                dst += 32;
                uint32_t ref = l ? (total - levels[l - 1].second + v.offset -
                                    levels[l - 1].first) *
                                       4
                                 : v.offset;
                if (stride == 2) {
                    auto id = uint16_t(ref);
                    std::memcpy(ids, &id, 2);
                } else
                    std::memcpy(ids, &ref, 4);
                ids += stride;
            }
        }
    }
    std::string data() const
    {
        std::string out;
        write([&](size_t n) {
            out.resize(n);
            return out.data();
        });
        return out;
    }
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
        auto total = Tree::nodeCount(n, size);
        // geoindex-rs stores a singleton as a leaf without a separate root.
        if (n == 1 && bytes.size() == 8 + 32 + 2)
            total = 1;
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
            auto &b = out.items[i];
            b = {a[0], a[1], a[2], a[3], id};
            validate(b);
        }
        // Keep the producer's leaf order. Recompute parent boxes and child
        // references from validated leaves rather than trusting input offsets.
        out.packed = std::make_unique<Tree>(std::move(out.items), size,
                                            Tree::LeafOrder::Preserve);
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
    std::vector<std::unique_ptr<Tree>> blocks;
    size_t stale = 0;
    void rebuild()
    {
        std::vector<Box> v;
        v.reserve(live.size());
        for (auto &pair : live)
            v.push_back(pair.second);
        std::vector<std::unique_ptr<Tree>> fresh;
        if (!v.empty())
            fresh.push_back(std::make_unique<Tree>(std::move(v), size));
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
        while (keep && blocks[keep - 1]->getNumItems() <= group.size()) {
            blocks[--keep]->leaves([&](auto &item) {
                if (!stale || live.count(item.offset))
                    group.push_back(item);
            });
        }
        auto packed = std::make_unique<Tree>(std::move(group), size);
        live.emplace_hint(live.end(), next, b);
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
            live.emplace_hint(live.end(), next++, b);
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
        for (auto &tree : blocks) {
            if (!stale)
                tree->append_matches(q, result);
            else
                tree->visit(q, [&](auto &b) {
                    if (live.count(b.offset))
                        result.push_back(b.offset);
                    return false;
                });
        }
        return result;
    }
    bool collides(const Box &q) const
    {
        validate(q);
        for (auto &tree : blocks)
            if (tree->visit(q, [&](auto &b) {
                    return !stale || live.count(b.offset) != 0;
                }))
                return true;
        return false;
    }
    std::vector<Id> neighbors(double x, double y, size_t k = SIZE_MAX,
                              double r = INFINITY) const
    {
        check_query(x, y, r);
        std::vector<Hit> all;
        Filter accept;
        if (stale)
            accept = [&](auto &b) { return live.count(b.offset) != 0; };
        for (auto &tree : blocks) {
            auto hits = tree->nearest(x, y, k, r, accept);
            if (all.empty())
                all = std::move(hits);
            else
                all.insert(all.end(), hits.begin(), hits.end());
        }
        if (blocks.size() > 1)
            std::sort(all.begin(), all.end());
        std::vector<Id> ids;
        ids.reserve(std::min(k, all.size()));
        for (auto [d, id] : all) {
            if (ids.size() == k)
                break;
            ids.push_back(id);
        }
        return ids;
    }
};
} // namespace ns::extras
