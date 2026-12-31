#pragma once
#include <boost/core/bit.hpp>
#include <point_blocks.hpp>
#include <segment_blocks.hpp>
#include <string_view>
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
    SegmentBlocks segments;
    op::BoxHierarchy compact;
    Tree tree;
    mutable Node::Children values;
    size_t compact_size() const { return blocks.size() + segments.size(); }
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
        size_t size, start;
        size_t count = 0;
        std::vector<size_t> &hits;
        std::vector<uint64_t> bits;

        Matches(size_t n, std::vector<size_t> &out)
            : size(n), start(out.size()), hits(out)
        {
        }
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
                for (size_t i = start; i < hits.size(); ++i)
                    mark(hits[i]);
                hits.resize(start);
            }
        }
        template <class Groups>
        void add_blocks(const Groups &groups, size_t first, size_t last)
        {
            if (bits.empty()) {
                groups.indices(first, last, [&](size_t i) { add(i); });
                return;
            }
            auto words = bits.data();
            size_t n = 0;
            groups.indices(first, last, [&](size_t i) {
                words[i / 64] |= uint64_t(1) << (i % 64);
                ++n;
            });
            count += n;
        }
        void finish()
        {
            if (bits.empty()) {
                if (count > 1)
                    std::sort(hits.begin() + start, hits.end());
            } else {
                hits.resize(start + count);
                auto dst = hits.data() + start;
                for (size_t i = 0; i < bits.size(); ++i)
                    for (auto word = bits[i]; word; word &= word - 1)
                        *dst++ = i * 64 + boost::core::countr_zero(word);
            }
        }
    };

    std::optional<op::SegmentQuery> segment_probe(const Node &g) const
    {
        if (segments.size()) {
            auto line = std::get_if<Line>(&unbox(g).data);
            if (line && line->size() == 2)
                return op::SegmentQuery(line->front(), line->back());
        }
        return {};
    }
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
        // Rounding x - d can exclude a point for which x - p rounds to d.
        // Expand the search radius before subtraction. Candidate distances
        // still have to pass the original, unmodified threshold.
        if (d > 0)
            d = std::nextafter(d, INFINITY);
        return {{x - d, y - d}, {u + d, v + d}};
    }
    Tree build(const Inputs &inputs, int capacity)
    {
        if (capacity < 2)
            throw std::invalid_argument("Expected node_capacity >= 2");
        if (blocks.build(inputs, capacity, compact) ||
            segments.build(inputs, capacity, compact)) {
            points_only = blocks.size() != 0;
            return Tree(index::dynamic_rstar(capacity));
        }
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
    STRtree(const Inputs &inputs, int capacity) : tree(build(inputs, capacity))
    {
        if (compact_size())
            return;
        values.reserve(inputs.size());
        for (auto p : inputs)
            values.push_back(p ? *p : missing());
    }
    size_t size() const
    {
        return compact_size() ? compact_size() : tree.size();
    }
    // A snapshot includes empty and missing inputs even though size() counts
    // only indexed geometries. Consumers can copy directly to their own buffer.
    size_t input_size() const
    {
        return compact_size() ? compact_size() : values.size();
    }
    Node geometry_at(size_t i) const
    {
        if (i >= input_size())
            throw std::out_of_range("STRtree geometry index");
        if (segments.size())
            return segments.geometry(i);
        return blocks.size() ? blocks.geometry(i) : values[i];
    }
    const auto &geometries() const
    {
        if (compact_size() && values.empty()) {
            Node::Children nodes;
            nodes.reserve(compact_size());
            for (size_t i = 0; i < compact_size(); ++i)
                nodes.push_back(geometry_at(i));
            values = std::move(nodes);
        }
        return values;
    }
    // Parse once, even for a batch containing no usable geometries.
    class Filter
    {
        friend class STRtree;
        using Predicate = bool (*)(const Node &, const Node &);
        Predicate fn = nullptr;
        bool radius = false;

      public:
        explicit Filter(std::string_view name)
        {
            if (name.empty())
                return;
            if (name == "dwithin") {
                radius = true;
                return;
            }
            static constexpr std::pair<std::string_view, Predicate> options[] =
                {{"intersects", intersects},
                 {"contains", contains},
                 {"within", within},
                 {"touches", touches},
                 {"overlaps", overlaps},
                 {"crosses", crosses},
                 {"covers", covers},
                 {"covered_by", covered_by},
                 {"contains_properly", contains_properly}};
            for (auto [key, value] : options)
                if (name == key) {
                    fn = value;
                    return;
                }
            throw std::invalid_argument("Invalid spatial predicate");
        }
        bool needs_distance() const { return radius; }
    };
    std::vector<size_t> query(const Node &g, const std::string &predicate,
                              double d) const
    {
        std::vector<size_t> hits;
        append_query(g, Filter(predicate), d, hits);
        return hits;
    }
    // Append a sorted row to the caller's output. Only this row participates
    // in sorting or bitmap conversion, even when the buffer holds other rows.
    void append_query(const Node &g, const Filter &filter, double d,
                      std::vector<size_t> &hits) const
    {
        bool is_dwithin = filter.needs_distance();
        if (is_empty(g) || (is_dwithin && !(d >= 0)))
            return;
        auto fn = filter.fn;
        bool inclusive = fn == intersects || fn == covers;
        bool rect = inclusive && rectangle(g);
        bool box_only = (!fn && !is_dwithin) || (points_only && rect);
        auto box = bbox(g, is_dwithin ? d : 0);
        Matches matches(input_size(), hits);
        auto center =
            is_dwithin ? std::get_if<Position>(&unbox(g).data) : nullptr;
        auto edge = (is_dwithin || fn == intersects) && !center
                        ? segment_probe(g)
                        : std::nullopt;
        auto window = !points_only && fn == intersects
                          ? op::small_window(unbox(g))
                          : nullptr;
        auto accept = [&](const Node &n) {
            if (center || window) {
                auto &v = unbox(n);
                if (auto line = std::get_if<Line>(&v.data);
                    line && line->size() >= 2) {
                    if (window)
                        return op::intersects_window(v, *line, box,
                                                     rect ? nullptr : window);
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
        bool check_polygon = !box_only && (inclusive || fn == contains);
        const PolygonQuery *polygon = nullptr;
        auto accept_point = [&](size_t k, const Position &p) {
            if (center)
                return point_distance(*center, p) <= d;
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
            if (segments.size()) {
                auto [first, last] = segments.range(item.second);
                bool single = last == first + 1;
                if (box_only && single) {
                    matches.add(first);
                    return;
                }
                if ((box_only || rect) && inside()) {
                    matches.add_blocks(segments, item.second, item.second + 1);
                    return;
                }
                segments.visit(item.second, [&](size_t i, const Position &a,
                                                const Position &b) {
                    if (!single && !op::segment_box_overlaps(a, b, box))
                        return;
                    bool hit = box_only;
                    if (center)
                        hit =
                            op::segment_projection(*center, a, b, d).distance <=
                            d;
                    else if (edge)
                        hit = is_dwithin ? edge->distance(a, b) <= d
                                         : edge->intersects(a, b);
                    else if (window)
                        hit = op::segment_intersects(a, b, box,
                                                     rect ? nullptr : window);
                    else if (!hit)
                        hit = accept(segments.geometry(i));
                    if (hit)
                        matches.add(i);
                });
                return;
            }
            if (!blocks.size()) {
                if (box_only || (rect && inside()) ||
                    accept(values[item.second]))
                    matches.add(item.second);
                return;
            }
            bool contained = inside();
            if (check_polygon) {
                // A disjoint window should not prepare a large polygon.
                polygon = polygon_query(g);
                check_polygon = false;
            }
            bool whole =
                contained &&
                (box_only || (center && within_radius(block, *center, d)));
            if (contained && polygon) {
                if (auto state = polygon->classify(block, inclusive)) {
                    if (!*state)
                        return;
                    whole = true;
                }
            }
            if (whole) {
                matches.add_blocks(blocks, item.second, item.second + 1);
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
        if (!compact.empty()) {
            auto visit = [&](size_t k, const Box &b) {
                emit({b, k});
                return false;
            };
            if (box_only || rect)
                compact.visit(box, visit, [&](size_t first, size_t last) {
                    if (blocks.size())
                        matches.add_blocks(blocks, first, last);
                    else
                        matches.add_blocks(segments, first, last);
                });
            else
                compact.visit(box, visit);
        } else {
            Output<decltype(emit)> out{emit};
            tree.query(index::intersects(box), std::back_inserter(out));
        }
        matches.finish();
    }
    using Neighbors = std::vector<std::pair<size_t, double>>;
    Neighbors nearest(const Node &g, double limit, bool exclusive,
                      bool all) const
    {
        Neighbors hits;
        nearest_into(g, limit, exclusive, all, hits);
        return hits;
    }
    void nearest_into(const Node &g, double limit, bool exclusive, bool all,
                      Neighbors &hits) const
    {
        hits.clear();
        if (is_empty(g) || !size())
            return;
        if (std::isnan(limit))
            limit = INFINITY;
        auto b = bbox(g);
        auto center =
            !exclusive ? std::get_if<Position>(&unbox(g).data) : nullptr;
        auto edge = !exclusive && !center ? segment_probe(g) : std::nullopt;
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
        if (!compact.empty()) {
            // Do not discard ties when squaring underflows. All final
            // distances are measured from the original coordinates.
            auto cutoff = [&] {
                if (!all && limit == 0)
                    return 0.;
                return std::max(op::pruning_limit(limit),
                                std::numeric_limits<double>::min());
            };
            auto visit = [&](size_t k) {
                if (segments.size())
                    segments.visit(
                        k, [&](size_t i, const Position &a, const Position &b) {
                            if (center)
                                record(i, op::segment_projection(*center, a, b,
                                                                 INFINITY)
                                              .distance);
                            else if (edge)
                                record(i, edge->distance(a, b));
                            else
                                consider(i, segments.geometry(i));
                        });
                else
                    blocks.visit(k, [&](size_t i, const Position &p) {
                        if (center)
                            record(i, point_distance(*center, p));
                        else
                            consider(i, blocks.geometry(i));
                    });
                return cutoff();
            };
            compact.nearest(b, visit, std::isinf(limit) ? limit : cutoff());
            if (hits.size() > 1)
                std::sort(hits.begin(), hits.end());
            return;
        }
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
            consider(k, values[k]);
        }
        if (hits.size() > 1)
            std::sort(hits.begin(), hits.end());
    }
};
} // namespace ns
