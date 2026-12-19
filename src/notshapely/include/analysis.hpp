#pragma once
#include <accessors.hpp>
#include <boost/geometry/algorithms/point_on_surface.hpp>
namespace ns
{
inline std::string relate(const Node &a, const Node &b)
{
    if (is_empty(a) || is_empty(b)) {
        std::string m = "FFFFFFFF2";
        auto mark = [&](const Node &n, int i, int j) {
            if (is_empty(n))
                return;
            int d = get_dimensions(n);
            m[i] = '0' + d;
            if (d == 2)
                m[j] = '1';
            if (d == 1 && !is_empty(boundary(n)))
                m[j] = '0';
        };
        mark(a, 2, 5);
        mark(b, 6, 7);
        return m;
    }
    auto matrix = boost::geometry::relation(shape(a), shape(b)).str();
    // Finite planar inputs always have a two-dimensional common exterior.
    matrix[8] = '2';
    return matrix;
}
inline bool matches(const std::string &m, const std::string &pat)
{
    if (pat.size() != 9 || pat.find_first_not_of("FT012*") != std::string::npos)
        throw std::invalid_argument("Expected a DE-9IM mask");
    for (int i = 0; i < 9; ++i)
        if (pat[i] != '*' && pat[i] != m[i] && !(pat[i] == 'T' && m[i] != 'F'))
            return false;
    return true;
}
inline bool touches(const Node &a, const Node &b)
{
    auto m = relate(a, b);
    return m[0] == 'F' && (m[1] != 'F' || m[3] != 'F' || m[4] != 'F');
}
inline bool overlaps(const Node &a, const Node &b)
{
    int d = get_dimensions(a);
    if (d != get_dimensions(b))
        return false;
    return matches(relate(a, b), d == 1 ? "1*T***T**" : "T*T***T**");
}
inline bool crosses(const Node &a, const Node &b)
{
    int x = get_dimensions(a), y = get_dimensions(b);
    if (x == y)
        return x == 1 && matches(relate(a, b), "0********");
    return matches(relate(a, b), x < y ? "T*T******" : "T*****T**");
}
inline bool contains_properly(const Node &a, const Node &b)
{
    return matches(relate(a, b), "T**FF*FF*");
}
inline bool dwithin(const Node &a, const Node &b, double d)
{
    return d >= 0 && distance(a, b) <= d;
}
inline bool exact(const Node &a, const Node &b, double tol, bool z = false)
{
    auto &l = unbox(a);
    auto &r = unbox(b);
    if (l.data.index() != r.data.index() || (z && l.xyz != r.xyz))
        return false;
    auto compare = [&](auto &&self, const auto &x, const auto &y) -> bool {
        using T = std::decay_t<decltype(x)>;
        if constexpr (std::is_same_v<T, Node>)
            return exact(x, y, tol, z);
        else if constexpr (std::is_same_v<T, Position>)
            return std::hypot(x.x - y.x, x.y - y.y) <= tol &&
                   (!z || x.z == y.z);
        else if constexpr (std::is_same_v<T, std::monostate>)
            return true;
        else {
            if (x.size() != y.size())
                return false;
            for (size_t i = 0; i < x.size(); ++i)
                if (!self(self, x[i], y[i]))
                    return false;
            return true;
        }
    };
    return std::visit(
        [&](auto &v) {
            return compare(compare, v,
                           std::get<std::decay_t<decltype(v)>>(r.data));
        },
        l.data);
}
inline bool equals_identical(const Node &a, const Node &b)
{
    return exact(a, b, 0, true);
}
inline Position interpolate_xy(const Position &a, const Position &b, double t)
{
    return {a.x + t * (b.x - a.x), a.y + t * (b.y - a.y),
            a.z + t * (b.z - a.z)};
}
inline double length_xy(const Position &a, const Position &b)
{
    return std::hypot(b.x - a.x, b.y - a.y);
}
template <class F> void linear_parts(const Node &input, F fn)
{
    auto &n = unbox(input);
    if (auto p = std::get_if<Line>(&n.data))
        fn(*p);
    else if (auto p = std::get_if<Ring>(&n.data))
        fn(*p);
    else if (auto p = std::get_if<MultiLine>(&n.data)) {
        for (auto &line : *p)
            fn(line);
    } else
        throw std::invalid_argument("Expected linear geometry");
}
namespace op
{
// Index single long lines only. MultiLineString offsets must never include
// a fictitious segment between two components.
using Path = std::vector<Position>;
inline const Path *single_line(const Node &v)
{
    const Path *p = std::get_if<Line>(&v.data);
    return p ? p : std::get_if<Ring>(&v.data);
}
constexpr size_t line_index_threshold = 128;
inline LineIndex &line_index(const Node &v)
{
    auto &idx = geometry_cache(v).line;
    if (!idx)
        idx = std::make_unique<LineIndex>();
    return *idx;
}
inline const std::vector<double> &line_offsets(const Node &v, const Path &line)
{
    auto &offsets = line_index(v).offsets;
    if (offsets.empty()) {
        offsets.resize(line.size());
        double sum = 0;
        for (size_t i = 1; i < line.size(); ++i) {
            sum += segment_length(line[i - 1], line[i]);
            offsets[i] = sum;
        }
        v.cache->length = sum;
    }
    return offsets;
}
// Index consecutive runs of segments. Adjacent blocks share an endpoint.
constexpr size_t block_size = 16;
inline const BoxTree &line_blocks(LineIndex &idx, const Path &line)
{
    if (!idx.blocks) {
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
            Box box{{b[0], b[1]}, {b[2], b[3]}};
            bg::expand(extent, box);
            items.emplace_back(box, first);
        }
        // Jumping between distant vertices can make nearly every block cover
        // the same region. Remember an empty tree to keep scanning in order.
        auto &lo = extent.min_corner(), &hi = extent.max_corner();
        P center(lo.x() / 2 + hi.x() / 2, lo.y() / 2 + hi.y() / 2);
        size_t overlap =
            std::count_if(items.begin(), items.end(), [&](const auto &item) {
                return bg::covered_by(center, item.first);
            });
        if (overlap * 2 > items.size())
            idx.blocks.emplace(bg::index::dynamic_rstar(8));
        else
            idx.blocks.emplace(items.begin(), items.end(),
                               bg::index::dynamic_rstar(8));
    }
    return *idx.blocks;
}
} // namespace op
inline Node line_interpolate_point(const Node &input, double d, bool normalized)
{
    if (std::isnan(d))
        return missing();
    auto &v = unbox(input);
    auto line = op::single_line(v);
    auto offsets = line && line->size() >= op::line_index_threshold
                       ? &op::line_offsets(v, *line)
                       : nullptr;
    double len = offsets ? offsets->back() : length(v);
    if (normalized)
        d *= len;
    if (d < 0)
        d += len;
    d = std::clamp(d, 0., len);
    if (offsets && std::isfinite(len)) {
        auto &s = *offsets;
        if (d <= 0 || len == 0)
            return make_node(line->front(), v.xyz);
        if (d >= len)
            return make_node(line->back(), v.xyz);
        size_t i = std::lower_bound(s.begin() + 1, s.end(), d) - s.begin();
        if (d == s[i])
            return make_node((*line)[i], v.xyz);
        double t = (d - s[i - 1]) / (s[i] - s[i - 1]);
        return make_node(interpolate_xy((*line)[i - 1], (*line)[i], t), v.xyz);
    }
    auto out = op::output(Kind::Point);
    bool done = false;
    linear_parts(v, [&](auto &l) {
        if (l.empty() || done)
            return;
        for (size_t i = 1; i < l.size(); ++i) {
            double seg = segment_length(l[i - 1], l[i]);
            if (d <= seg) {
                out = make_node(
                    interpolate_xy(l[i - 1], l[i], seg ? d / seg : 0), v.xyz);
                done = true;
                return;
            }
            d -= seg;
        }
        out = make_node(l.back(), v.xyz);
    });
    return out;
}
inline double line_locate_point(const Node &input, const Node &point,
                                bool normalized)
{
    auto &v = unbox(input);
    auto line = op::single_line(v);
    if (line ? line->empty() : is_empty(v))
        return NAN;
    auto &probe = unbox(point);
    auto p = std::get_if<Position>(&probe.data);
    if (!p) {
        if (is_empty(probe))
            return NAN;
        throw std::invalid_argument("Expected Point");
    }
    bool indexable = line && line->size() >= op::line_index_threshold;
    double best = INFINITY, offset = 0, where = 0;
    auto consider = [&](const Position &a, const Position &b, double start) {
        double len = segment_length(a, b);
        double dx = b.x - a.x, dy = b.y - a.y;
        double x = p->x - a.x, y = p->y - a.y;
        double square = dx * dx + dy * dy;
        bool scaled = !std::isnormal(square);
        if (scaled && len) {
            dx /= len;
            dy /= len;
            square = len;
        }
        // Distance to the supporting line bounds distance to the segment.
        // Allow for cancellation in the cross product near a collinear edge.
        double lhs = x * dy, rhs = y * dx;
        double cross = std::abs(lhs - rhs);
        constexpr double eps = 8 * std::numeric_limits<double>::epsilon();
        if (!scaled &&
            cross > best * len + eps * (std::abs(lhs) + std::abs(rhs)))
            return len;
        // Independently rounded products keep retraced segments comparable.
        double dot = x * dx + y * dy;
        double t, d;
        if (dot <= 0 || !len) {
            t = 0;
            d = segment_length(*p, a);
        } else if (dot >= square) {
            t = 1;
            d = segment_length(*p, b);
        } else {
            t = dot / square;
            d = scaled ? cross : (cross / square) * len;
        }
        // Tree traversal can encounter equal-distance segments out of order.
        if (d < best) {
            best = d;
            where = start + t * len;
        } else if (d == best)
            where = std::min(where, start + t * len);
        return len;
    };
    if (indexable && v.cache && v.cache->length &&
        std::isfinite(*v.cache->length) && std::isfinite(p->x) &&
        std::isfinite(p->y)) {
        if (*v.cache->length == 0)
            return 0;
        auto &tree = op::line_blocks(op::line_index(v), *line);
        if (!tree.empty()) {
            auto &offsets = op::line_offsets(v, *line);
            auto xy = op::project(*p);
            op::Box query(xy, xy);
            auto nearest = boost::geometry::index::nearest(query, tree.size());
            for (auto it = tree.qbegin(nearest); it != tree.qend(); ++it) {
                // The box and segment distances may round an exact tie in
                // opposite directions. Do not prune an earlier segment.
                double bound = boost::geometry::distance(query, it->first);
                if (std::isfinite(bound) &&
                    bound > std::nextafter(best, INFINITY))
                    break;
                size_t first = it->second;
                auto last = std::min(first + op::block_size, line->size() - 1);
                for (size_t i = first; i < last; ++i)
                    consider((*line)[i], (*line)[i + 1], offsets[i]);
            }
            return normalized ? where / offsets.back() : where;
        }
    }
    // A one-off projection computes the length for free. Only build the
    // index when a subsequent query can reuse it.
    auto scan = [&](const op::Path &l) {
        for (size_t i = 1; i < l.size(); ++i)
            offset += consider(l[i - 1], l[i], offset);
    };
    if (line)
        scan(*line);
    else
        linear_parts(v, scan);
    if (indexable)
        geometry_cache(v).length = offset;
    return normalized && offset ? where / offset : where;
}
inline Node segmentize(const Node &n, double max_length)
{
    if (!(max_length > 0))
        throw std::invalid_argument("Expected positive segment length");
    return transform_node(n, [&](Node &v) {
        std::visit(
            [&](auto &x) {
                visit_lines(x, [&](auto &line) {
                    if (line.empty())
                        return;
                    std::decay_t<decltype(line)> out;
                    out.push_back(line.front());
                    for (size_t i = 1; i < line.size(); ++i) {
                        auto &a = line[i - 1];
                        auto &b = line[i];
                        double parts = std::ceil(length_xy(a, b) / max_length);
                        if (parts > std::numeric_limits<int>::max())
                            throw std::length_error("Too many vertices");
                        for (int j = 1; j < parts; ++j)
                            out.push_back(interpolate_xy(a, b, j / parts));
                        out.push_back(b);
                    }
                    line = std::move(out);
                });
            },
            v.data);
    });
}
inline Node remove_repeated_points(const Node &n, double tol)
{
    return transform_node(n, [&](Node &v) {
        std::visit(
            [&](auto &x) {
                visit_lines(x, [&](auto &line) {
                    if (line.size() < 2)
                        return;
                    size_t k = 1;
                    for (size_t i = 1; i < line.size(); ++i)
                        if (length_xy(line[k - 1], line[i]) > tol)
                            line[k++] = line[i];
                    if (k == 1)
                        line[k++] = line.back();
                    line.resize(k);
                });
            },
            v.data);
    });
}
inline Node simplify(const Node &n, double tol, bool preserve)
{
    if (tol < 0)
        throw std::invalid_argument("Negative tolerance");
    auto out = transform_node(n, [&](Node &v) {
        std::visit(
            [&](auto &x) {
                visit_lines(x, [&](auto &line) {
                    if (line.size() < 3)
                        return;
                    op::L l, s;
                    op::copy_line(l, line);
                    boost::geometry::simplify(l, s, tol);
                    if constexpr (std::is_same_v<std::decay_t<decltype(line)>,
                                                 Ring>) {
                        if (s.size() < 4 && preserve)
                            return;
                    }
                    auto it = line.begin();

                    std::decay_t<decltype(line)> reduced;
                    it = line.begin();
                    for (auto &p : s) {
                        while (it != line.end() &&
                               (it->x != p.x() || it->y != p.y()))
                            ++it;
                        if (it == line.end())
                            return;
                        reduced.push_back(*it++);
                    }
                    line = std::move(reduced);
                });
            },
            v.data);
    });
    if (preserve && !is_valid(out))
        return unbox(n);
    return out;
}
inline Node point_on_surface(const Node &n)
{
    if (is_empty(n))
        return op::output(Kind::Point);
    const op::Part *best = nullptr;
    for (auto &part : shape(n))
        if (!best || part.index() > best->index())
            best = &part;
    op::P p;
    if (auto a = std::get_if<op::Areas>(best))
        boost::geometry::point_on_surface(*a, p);
    else {
        auto center = centroid(n);
        auto c = std::get<Position>(center.data);
        double d = INFINITY;
        std::visit(
            [&](auto &v) {
                boost::geometry::for_each_point(v, [&](auto &pt) {
                    double dist = length_xy(c, op::point(pt));
                    if (dist < d) {
                        p = pt;
                        d = dist;
                    }
                });
            },
            *best);
    }
    return make_node(op::point(p));
}
inline double hausdorff_distance(const Node &a, const Node &b)
{
    if (is_empty(a) || is_empty(b))
        return NAN;
    double max = 0;
    auto directed = [&](const Node &x, const Node &y) {
        visit_points(unbox(x), [&](auto &p) {
            double d = INFINITY;
            for (auto &part : shape(y))
                d = std::min(d, std::visit(
                                    [&](auto &v) -> double {
                                        return boost::geometry::distance(
                                            op::project(p), v);
                                    },
                                    part));
            max = std::max(max, d);
        });
    };
    directed(a, b);
    directed(b, a);
    return max;
}
inline double frechet_distance(const Node &a, const Node &b)
{
    std::vector<Position> x, y;
    visit_points(unbox(a), [&](auto &p) { x.push_back(p); });
    visit_points(unbox(b), [&](auto &p) { y.push_back(p); });
    if (x.empty() || y.empty())
        return NAN;
    std::vector<double> prev(y.size() + 1, INFINITY);
    prev[0] = 0;
    for (auto &p : x) {
        double diagonal = prev[0];
        prev[0] = INFINITY;
        for (size_t j = 1; j <= y.size(); ++j) {
            double old = prev[j];
            prev[j] = std::max(length_xy(p, y[j - 1]),
                               std::min({diagonal, old, prev[j - 1]}));
            diagonal = old;
        }
    }
    return prev.back();
}
struct JoinStyle
{
    int style, points;
    double limit;
    template <class T> T max_distance(T d) const
    {
        return style == 2 ? d * limit : d;
    }
    template <class P, class D, class Range>
    bool apply(const P &i, const P &v, const P &a, const P &b, const D &d,
               Range &out) const
    {
        namespace st = boost::geometry::strategy::buffer;
        if (style == 1)
            return st::join_round(points).apply(i, v, a, b, d, out);
        if (style == 2)
            return st::join_miter(limit).apply(i, v, a, b, d, out);
        out.push_back(a);
        out.push_back(b);
        return true;
    }
};
inline Node buffer(const Node &n, double d, int quad_segs, int cap = 1,
                   int join = 1, double limit = 5, bool single = false)
{
    if (std::isnan(d))
        return missing();
    if (!std::isfinite(d) || quad_segs < 1 || quad_segs > 100000 || cap < 1 ||
        cap > 3 || join < 1 || join > 3 || !(limit > 0))
        throw std::invalid_argument("Invalid buffer parameters");
    namespace st = boost::geometry::strategy::buffer;
    int points = 4 * quad_segs;
    JoinStyle corner{join, points, limit};
    op::Areas out;
    for (auto &part : shape(n)) {
        if (d <= 0 && part.index() != 2 && !(single && part.index() == 1))
            continue;
        op::Areas next;
        auto round = [&](auto &v) {
            boost::geometry::buffer(
                v, next, st::distance_symmetric<double>(d), st::side_straight(),
                corner, st::end_round(points), st::point_circle(points));
        };
        if (auto p = std::get_if<op::Points>(&part)) {
            if (cap == 2)
                continue;
            if (cap == 3)
                boost::geometry::buffer(*p, next,
                                        st::distance_symmetric<double>(d),
                                        st::side_straight(), corner,
                                        st::end_flat(), st::point_square());
            else
                round(*p);
        } else if (auto l = std::get_if<op::Lines>(&part)) {
            if (single) {
                boost::geometry::buffer(*l, next,
                                        st::distance_asymmetric<double>(
                                            std::max(d, 0.), std::max(-d, 0.)),
                                        st::side_straight(), corner,
                                        st::end_flat(),
                                        st::point_circle(points));
            } else if (cap == 1)
                round(*l);
            else {
                auto flat = [&](auto &v) {
                    boost::geometry::buffer(
                        v, next, st::distance_symmetric<double>(d),
                        st::side_straight(), corner, st::end_flat(),
                        st::point_circle(points));
                };
                if (cap == 2)
                    flat(*l);
                else {
                    auto lines = *l;
                    auto extend = [&](auto &a, const auto &b) {
                        double dist = boost::geometry::distance(a, b);
                        if (!dist)
                            return;
                        a = op::P(a.x() + d * (a.x() - b.x()) / dist,
                                  a.y() + d * (a.y() - b.y()) / dist);
                    };
                    for (auto &line : lines)
                        if (line.size() > 1 && !boost::geometry::equals(
                                                   line.front(), line.back())) {
                            extend(line.front(), line[1]);
                            extend(line.back(), line[line.size() - 2]);
                        }
                    flat(lines);
                }
            }
        } else
            round(std::get<op::Areas>(part));
        if (out.empty())
            out = std::move(next);
        else {
            op::Areas merged;
            boost::geometry::union_(out, next, merged);
            out = std::move(merged);
        }
    }
    return op::polygons(out);
}
} // namespace ns
