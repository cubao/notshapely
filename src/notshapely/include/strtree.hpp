#pragma once
#include <boost/core/bit.hpp>
#include <point_blocks.hpp>
namespace ns
{
namespace index = boost::geometry::index;
class STRtree
{
    using Box = op::Box;
    using Item = op::BoxItem;
    using Tree = op::BoxTree;
    bool points_only = true;
    PointBlocks blocks;
    Tree tree;
    mutable Node::Children values;
    template <class F> struct Output
    {
        using value_type = Item;
        F &emit;
        void push_back(const Item &entry) { emit(entry); }
    };
    // Each input occurs at most once. Switch to a bitmap while collecting
    // dense results, avoiding a second full-sized, unsorted index vector.
    struct Matches
    {
        size_t size;
        size_t count = 0;
        std::vector<size_t> hits;
        std::vector<uint64_t> bits;

        explicit Matches(size_t n) : size(n) {}
        void mark(size_t i) { bits[i / 64] |= uint64_t(1) << (i % 64); }
        void add(size_t i)
        {
            // Defer the first allocation until a match. A small starting
            // buffer covers most sparse windows without repeated growth.
            if (!count)
                hits.reserve(32);
            ++count;
            if (!bits.empty()) {
                mark(i);
                return;
            }
            hits.push_back(i);
            // Switch when the bitmap has at most eight words per match.
            if (count >= 32 && count >= (size + 511) / 512) {
                bits.resize((size + 63) / 64);
                for (auto k : hits)
                    mark(k);
                hits.clear();
            }
        }
        std::vector<size_t> sorted()
        {
            if (bits.empty())
                std::sort(hits.begin(), hits.end());
            else {
                hits.resize(count);
                auto dst = hits.data();
                for (size_t i = 0; i < bits.size(); ++i)
                    for (auto word = bits[i]; word; word &= word - 1)
                        *dst++ = i * 64 + boost::core::countr_zero(word);
            }
            return std::move(hits);
        }
    };

    // A closed, hole-free rectangle makes the box test exact for points.
    static bool rectangle(const Node &g)
    {
        auto poly = std::get_if<Poly>(&unbox(g).data);
        return poly && poly->size() == 1 &&
               PolygonQuery::rectangle(poly->front());
    }
    // The farthest corner bounds every distance in the block. Leave
    // borderline values to the same hypot test as individual points.
    static bool within_radius(const Box &block, const Position &p, double d)
    {
        double x = std::max(std::abs(p.x - block.min_corner().x()),
                            std::abs(p.x - block.max_corner().x()));
        double y = std::max(std::abs(p.y - block.min_corner().y()),
                            std::abs(p.y - block.max_corner().y()));
        return std::hypot(x, y) <
               d * (1 - 4 * std::numeric_limits<double>::epsilon());
    }
    static Box bbox(const Node &n, double d = 0)
    {
        auto [x, y, u, v] = bounds(n);
        return {{x - d, y - d}, {u + d, v + d}};
    }
    Tree build(const Inputs &inputs, int capacity)
    {
        if (capacity < 2)
            throw std::invalid_argument("Expected node_capacity >= 2");
        std::vector<Item> items;
        if (blocks.build(inputs, capacity, items))
            return Tree(items.begin(), items.end(),
                        index::dynamic_rstar(capacity));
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
    STRtree(const Inputs &inputs, int capacity) : tree(build(inputs, capacity))
    {
        if (blocks.size())
            return;
        values.reserve(inputs.size());
        for (auto p : inputs)
            values.push_back(p ? *p : missing());
    }
    size_t size() const { return blocks.size() ? blocks.size() : tree.size(); }
    // A snapshot includes empty and missing inputs even though size() counts
    // only indexed geometries. Consumers can copy directly to their own buffer.
    size_t input_size() const
    {
        return blocks.size() ? blocks.size() : values.size();
    }
    Node geometry_at(size_t i) const
    {
        if (i >= input_size())
            throw std::out_of_range("STRtree geometry index");
        return blocks.size() ? blocks.geometry(i) : values[i];
    }
    const auto &geometries() const
    {
        if (blocks.size() && values.empty()) {
            Node::Children nodes;
            nodes.reserve(blocks.size());
            for (size_t i = 0; i < blocks.size(); ++i)
                nodes.push_back(blocks.geometry(i));
            values = std::move(nodes);
        }
        return values;
    }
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
        bool inclusive = predicate == "intersects" || predicate == "covers";
        bool rect = inclusive && rectangle(g);
        bool box_only = predicate.empty() || (points_only && rect);
        Predicate fn = nullptr;
        if (!box_only && !is_dwithin) {
            auto it = funcs.find(predicate);
            if (it == funcs.end())
                throw std::invalid_argument("Invalid spatial predicate");
            fn = it->second;
        }
        if (is_empty(g) || (is_dwithin && !(d >= 0)))
            return {};
        auto box = bbox(g, is_dwithin ? d : 0);
        Matches matches(input_size());
        auto center =
            is_dwithin ? std::get_if<Position>(&unbox(g).data) : nullptr;
        auto accept = [&](const Node &n) {
            if (center) {
                auto &v = unbox(n);
                if (auto line = std::get_if<Line>(&v.data);
                    line && line->size() >= 2) {
                    // Testing a radius only needs one matching segment.
                    return op::any_window_segment(
                        v, *line, box,
                        [&](const Position &a, const Position &b) {
                            return op::segment_projection(*center, a, b, d)
                                       .distance <= d;
                        });
                }
            }
            return is_dwithin ? dwithin(g, n, d) : fn(g, n);
        };
        bool check_polygon =
            !box_only && (inclusive || predicate == "contains");
        const PolygonQuery *polygon = nullptr;
        auto accept_point = [&](size_t k, const Position &p) {
            if (center)
                return point_distance(*center, p) <= d;
            if (check_polygon) {
                // A disjoint window should not prepare a large polygon.
                polygon = polygon_query(g);
                check_polygon = false;
            }
            if (polygon)
                return polygon->test(p.x, p.y, inclusive);
            return accept(blocks.geometry(k));
        };
        auto emit = [&](const Item &item) {
            auto &block = item.first;
            auto inside = [&] {
                return block.min_corner().x() >= box.min_corner().x() &&
                       block.max_corner().x() <= box.max_corner().x() &&
                       block.min_corner().y() >= box.min_corner().y() &&
                       block.max_corner().y() <= box.max_corner().y();
            };
            if (!blocks.size()) {
                if (box_only || (rect && inside()) ||
                    accept(values[item.second]))
                    matches.add(item.second);
                return;
            }
            bool contained = inside();
            if (contained &&
                (box_only || (center && within_radius(block, *center, d)))) {
                // No coordinate loads for fully covered leaves.
                if (matches.bits.empty())
                    blocks.visit(item.second, [&](size_t k, const Position &) {
                        matches.add(k);
                    });
                else {
                    auto bits = matches.bits.data();
                    matches.count += blocks.visit(
                        item.second, [&](size_t k, const Position &) {
                            bits[k / 64] |= uint64_t(1) << (k % 64);
                        });
                }
                return;
            }
            blocks.visit(item.second, [&](size_t k, const Position &p) {
                if (!contained &&
                    (p.x < box.min_corner().x() || p.x > box.max_corner().x() ||
                     p.y < box.min_corner().y() || p.y > box.max_corner().y()))
                    return;
                if (box_only || accept_point(k, p))
                    matches.add(k);
            });
        };
        Output<decltype(emit)> out{emit};
        tree.query(index::intersects(box), std::back_inserter(out));
        return matches.sorted();
    }
    std::vector<std::pair<size_t, double>>
    nearest(const Node &g, double limit, bool exclusive, bool all) const
    {
        std::vector<std::pair<size_t, double>> hits;
        if (is_empty(g) || tree.empty())
            return hits;
        auto b = bbox(g);
        auto center =
            !exclusive ? std::get_if<Position>(&unbox(g).data) : nullptr;
        auto record = [&](size_t k, double d) {
            if (d > limit)
                return;
            if (d < limit) {
                hits.clear();
                limit = d;
            }
            if (all || hits.empty())
                hits.emplace_back(k, d);
        };
        auto consider = [&](size_t k, const Node &candidate) {
            if (!exclusive || !equals(g, candidate))
                record(k, distance(g, candidate));
        };
        // Box distance is a lower bound. Stop only after all possible ties.
        for (auto it = tree.qbegin(index::nearest(b, tree.size()));
             it != tree.qend(); ++it) {
            // Boost orders by squared box distance, while point distances
            // use hypot. Allow for rounding in the square, sum and sqrt.
            // Overflowed or subnormal squares cannot safely prune ties.
            auto lower = boost::geometry::distance(b, it->first);
            if (lower > limit &&
                lower >= std::sqrt(std::numeric_limits<double>::min()) &&
                lower - limit >
                    4 * std::numeric_limits<double>::epsilon() * lower)
                break;
            auto k = it->second;
            if (blocks.size())
                blocks.visit(k, [&](size_t i, const Position &p) {
                    if (center)
                        record(i, point_distance(*center, p));
                    else
                        consider(i, blocks.geometry(i));
                });
            else
                consider(k, values[k]);
        }
        std::sort(hits.begin(), hits.end());
        return hits;
    }
};
} // namespace ns
