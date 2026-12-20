#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <packedrtree.hpp>
#include <vector>

namespace ns::spatial
{
using Box = FlatGeobuf::NodeItem;
// Sort compact ranks, then gather each 40-byte box once. The ordering key
// never replaces the original bounds or the (possibly sparse) insertion ID.
struct Rank
{
    uint32_t key, row;
};
template <unsigned bits> void radix_sort(std::vector<Rank> &ranks)
{
    constexpr unsigned passes = (32 + bits - 1) / bits, bins = 1u << bits;
    std::array<std::array<uint32_t, bins>, passes> offsets{};
    for (auto r : ranks)
        for (unsigned pass = 0; pass < passes; ++pass)
            ++offsets[pass][(r.key >> (bits * pass)) % bins];
    std::vector<Rank> scratch(ranks.size());
    for (unsigned pass = 0; pass < passes; ++pass) {
        auto &pos = offsets[pass];
        std::exclusive_scan(pos.begin(), pos.end(), pos.begin(), 0u);
        for (auto r : ranks)
            scratch[pos[(r.key >> (bits * pass)) % bins]++] = r;
        ranks.swap(scratch);
    }
}
inline uint32_t key(const Box &b, const Box &extent)
{
    // PackedRTree uses descending Hilbert order.
    return ~FlatGeobuf::hilbert(b, FlatGeobuf::HILBERT_MAX, extent.minX,
                                extent.minY, extent.width(), extent.height());
}
inline void sort_ranks(std::vector<Rank> &ranks)
{
    if (ranks.size() < 128)
        std::sort(ranks.begin(), ranks.end(), [](Rank a, Rank b) {
            return a.key == b.key ? a.row < b.row : a.key < b.key;
        });
    else if (ranks.size() < 2048)
        radix_sort<8>(ranks);
    else
        radix_sort<11>(ranks);
}
inline void order(std::vector<Box> &entries, const Box &extent)
{
    // The key calculation scales a center offset by 65535. When that
    // product could overflow, keep input order and use exact leaf bounds.
    if (!std::isfinite(extent.width()) || !std::isfinite(extent.height()) ||
        std::max({std::abs(extent.minX), std::abs(extent.minY),
                  std::abs(extent.maxX), std::abs(extent.maxY)}) >= 1e300)
        return;
    if (entries.size() > UINT32_MAX) {
        FlatGeobuf::hilbertSort(entries, extent);
        return;
    }
    std::vector<Rank> ranks;
    ranks.reserve(entries.size());
    for (auto &b : entries)
        ranks.push_back({key(b, extent), uint32_t(ranks.size())});
    sort_ranks(ranks);
    // A remote outlier can map a dense cluster to a single Hilbert cell.
    // Refine large ties once using the local extent, as in PointBlocks.
    for (size_t i = 0; i < ranks.size();) {
        size_t end = i + 1;
        while (end < ranks.size() && ranks[end].key == ranks[i].key)
            ++end;
        if (end - i >= 128) {
            Box local = Box::create();
            for (size_t j = i; j < end; ++j)
                local.expand(entries[ranks[j].row]);
            if ((local.width() || local.height()) && local != extent) {
                std::vector<Rank> group(ranks.begin() + i, ranks.begin() + end);
                for (auto &rank : group)
                    rank.key = key(entries[rank.row], local);
                sort_ranks(group);
                std::copy(group.begin(), group.end(), ranks.begin() + i);
            }
        }
        i = end;
    }
    std::vector<Box> sorted;
    sorted.reserve(entries.size());
    for (auto r : ranks)
        sorted.push_back(entries[r.row]);
    entries.swap(sorted);
}
} // namespace ns::spatial
