#pragma once
#include <aggregate.hpp>
#include <boost/geometry/index/rtree.hpp>
namespace ns
{
namespace index = boost::geometry::index;
class STRtree
{
    using Box = boost::geometry::model::box<op::P>;
    using Item = std::pair<Box, size_t>;
    using Tree = index::rtree<Item, index::dynamic_rstar>;
    Tree tree;
    Node::Children values;
    static Box bbox(const Node &n, double d = 0)
    {
        auto [x, y, u, v] = bounds(n);
        return {{x - d, y - d}, {u + d, v + d}};
    }
    static Tree build(const Inputs &inputs, int capacity)
    {
        if (capacity < 2)
            throw std::invalid_argument("Expected node_capacity >= 2");
        std::vector<Item> items;
        for (size_t i = 0; i < inputs.size(); ++i)
            if (inputs[i] && !is_empty(*inputs[i]))
                items.emplace_back(bbox(*inputs[i]), i);
        return Tree(items.begin(), items.end(), index::dynamic_rstar(capacity));
    }

  public:
    STRtree(const Inputs &inputs, int capacity) : tree(build(inputs, capacity))
    {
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
        auto test = index::intersects(bbox(g, is_dwithin ? d : 0));
        for (auto it = tree.qbegin(test); it != tree.qend(); ++it) {
            auto k = it->second;
            if (predicate.empty() || (is_dwithin ? dwithin(g, values[k], d)
                                                 : fn->second(g, values[k])))
                hits.push_back(k);
        }
        std::sort(hits.begin(), hits.end());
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
