#pragma once
#include <aggregate.hpp>
#include <boost/core/bit.hpp>
namespace ns
{
namespace index = boost::geometry::index;
class STRtree
{
    using Box = op::Box;
    using Item = op::BoxItem;
    using Tree = op::BoxTree;
    bool points_only = true;
    Tree tree;
    Node::Children values;
    // Collect only indices from the R-tree's bulk output iterator.
    struct Indices
    {
        using value_type = Item;
        std::vector<size_t> &hits;
        void push_back(const Item &entry) { hits.push_back(entry.second); }
    };

    // Only a closed, hole-free rectangle makes the box test exact for points.
    static bool rectangle(const Node &g)
    {
        auto poly = std::get_if<Poly>(&unbox(g).data);
        if (!poly || poly->size() != 1 || poly->front().size() != 5)
            return false;
        auto &r = poly->front();
        if (r.front().x != r.back().x || r.front().y != r.back().y)
            return false;
        bool vertical = r[0].x == r[1].x;
        for (size_t i = 0; i < 4; ++i) {
            auto &a = r[i], &b = r[i + 1];
            if (!std::isfinite(a.x) || !std::isfinite(a.y) ||
                (a.x == b.x) != vertical || (a.y == b.y) == vertical)
                return false;
            vertical = !vertical;
        }
        return true;
    }

    // Each input has at most one tree entry. Enumerate dense matches in
    // input order without a comparison sort or a bitmap for sparse queries.
    void order(std::vector<size_t> &hits) const
    {
        if (hits.size() < 256 || hits.size() < values.size() / 64) {
            std::sort(hits.begin(), hits.end());
            return;
        }
        std::vector<uint64_t> bits((values.size() + 63) / 64);
        for (auto i : hits)
            bits[i / 64] |= uint64_t(1) << (i % 64);
        hits.clear();
        for (size_t i = 0; i < bits.size(); ++i)
            for (auto word = bits[i]; word; word &= word - 1)
                hits.push_back(i * 64 + boost::core::countr_zero(word));
    }
    static Box bbox(const Node &n, double d = 0)
    {
        auto [x, y, u, v] = bounds(n);
        return {{x - d, y - d}, {u + d, v + d}};
    }
    static Tree build(const Inputs &inputs, int capacity, bool &points_only)
    {
        if (capacity < 2)
            throw std::invalid_argument("Expected node_capacity >= 2");
        std::vector<Item> items;
        items.reserve(inputs.size());
        for (size_t i = 0; i < inputs.size(); ++i) {
            if (!inputs[i] || is_empty(*inputs[i]))
                continue;
            auto &g = unbox(*inputs[i]);
            if (points_only) {
                auto p = std::get_if<Position>(&g.data);
                points_only = p && std::isfinite(p->x) && std::isfinite(p->y);
            }
            items.emplace_back(bbox(g), i);
        }
        return Tree(items.begin(), items.end(), index::dynamic_rstar(capacity));
    }

  public:
    STRtree(const Inputs &inputs, int capacity)
        : tree(build(inputs, capacity, points_only))
    {
        values.reserve(inputs.size());
        for (auto p : inputs)
            values.push_back(p ? *p : missing());
    }
    size_t size() const { return tree.size(); }
    const auto &geometries() const { return values; }
    std::vector<size_t> query(const Node &g, const std::string &predicate,
                              double d) const
    {
        using Predicate = bool (*)(const Node &, const Node &);
        static const std::map<std::string, Predicate> funcs = {
            {"intersects", intersects},
            {"contains", contains},
            {"within", within},
            {"touches", touches},
            {"overlaps", overlaps},
            {"crosses", crosses},
            {"covers", covers},
            {"covered_by", covered_by},
            {"contains_properly", contains_properly}};
        bool is_dwithin = predicate == "dwithin";
        auto fn = funcs.find(predicate);
        if (!predicate.empty() && !is_dwithin && fn == funcs.end())
            throw std::invalid_argument("Invalid spatial predicate");
        std::vector<size_t> hits;
        if (is_empty(g) || (is_dwithin && !(d >= 0)))
            return hits;
        bool box_only = predicate.empty() ||
                        (points_only &&
                         (predicate == "intersects" || predicate == "covers") &&
                         rectangle(g));
        auto test = index::intersects(bbox(g, is_dwithin ? d : 0));
        if (box_only) {
            Indices out{hits};
            tree.query(test, std::back_inserter(out));
        } else
            for (auto it = tree.qbegin(test); it != tree.qend(); ++it) {
                auto k = it->second;
                if (is_dwithin ? dwithin(g, values[k], d)
                               : fn->second(g, values[k]))
                    hits.push_back(k);
            }
        order(hits);
        return hits;
    }
    std::vector<std::pair<size_t, double>>
    nearest(const Node &g, double limit, bool exclusive, bool all) const
    {
        std::vector<std::pair<size_t, double>> hits;
        if (is_empty(g) || tree.empty())
            return hits;
        auto b = bbox(g);
        // Box distance is a lower bound. Stop only after all possible ties.
        for (auto it = tree.qbegin(index::nearest(b, tree.size()));
             it != tree.qend(); ++it) {
            if (boost::geometry::distance(b, it->first) > limit)
                break;
            auto k = it->second;
            if (exclusive && equals(g, values[k]))
                continue;
            double d = distance(g, values[k]);
            if (d > limit)
                continue;
            if (d < limit) {
                hits.clear();
                limit = d;
            }
            if (all || hits.empty())
                hits.emplace_back(k, d);
        }
        std::sort(hits.begin(), hits.end());
        return hits;
    }
};
} // namespace ns
