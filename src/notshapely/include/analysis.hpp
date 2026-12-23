#pragma once
#include <accessors.hpp>
#include <boost/geometry/algorithms/point_on_surface.hpp>
#include <queue>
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
    auto single = [&](const Node &v) {
        if (auto p = std::get_if<Line>(&v.data))
            fn(*p, v.xyz);
        else if (auto p = std::get_if<Ring>(&v.data))
            fn(*p, v.xyz);
        else
            throw std::invalid_argument("Expected linear geometry");
    };
    if (auto p = std::get_if<MultiLine>(&n.data)) {
        for (auto &line : *p)
            fn(line, n.xyz);
    } else if (auto parts = std::get_if<Node::Children>(&n.data)) {
        for (auto &part : *parts)
            single(part);
    } else
        single(n);
}
namespace op
{
// Index single long lines only. MultiLineString offsets must never include
// a fictitious segment between two components.
using Path = std::vector<Position>;

// Douglas-Peucker is evaluated on the stored Mapbox coordinates so XYZ input
// participates in both the projection and the distance comparison. This
// follows cubao's douglas_simplify implementation without converting the path
// to Boost.Geometry's XY-only point type.
struct DouglasLineSegment
{
    const Position &a;
    const Position &b;
    const double dx;
    const double dy;
    const double dz;
    const double len2;
    const double inv_len2;

    DouglasLineSegment(const Position &a_, const Position &b_)
        : a(a_), b(b_), dx(b.x - a.x), dy(b.y - a.y), dz(b.z - a.z),
          len2(dx * dx + dy * dy + dz * dz), inv_len2(1. / len2)
    {
    }

    double distance2(const Position &p) const
    {
        const double px = p.x - a.x;
        const double py = p.y - a.y;
        const double pz = p.z - a.z;
        const double dot = px * dx + py * dy + pz * dz;
        if (dot <= 0)
            return px * px + py * py + pz * pz;
        if (dot >= len2) {
            const double qx = p.x - b.x;
            const double qy = p.y - b.y;
            const double qz = p.z - b.z;
            return qx * qx + qy * qy + qz * qz;
        }
        const double qx = a.x + dot * inv_len2 * dx - p.x;
        const double qy = a.y + dot * inv_len2 * dy - p.y;
        const double qz = a.z + dot * inv_len2 * dz - p.z;
        return qx * qx + qy * qy + qz * qz;
    }
};

using DouglasMask = std::vector<unsigned char>;

inline void douglas_simplify(const Path &coords, DouglasMask &to_keep, size_t i,
                             size_t j, double epsilon2)
{
    to_keep[i] = to_keep[j] = 1;
    if (j - i <= 1)
        return;
    DouglasLineSegment line(coords[i], coords[j]);
    double max_dist2 = 0;
    size_t max_index = i;
    for (size_t k = i + 1; k < j; ++k) {
        const double dist2 = line.distance2(coords[k]);
        if (dist2 > max_dist2) {
            max_dist2 = dist2;
            max_index = k;
        }
    }
    if (max_dist2 <= epsilon2)
        return;
    douglas_simplify(coords, to_keep, i, max_index, epsilon2);
    douglas_simplify(coords, to_keep, max_index, j, epsilon2);
}

inline void douglas_simplify_iter(const Path &coords, DouglasMask &to_keep,
                                  double epsilon2)
{
    std::queue<std::pair<size_t, size_t>> q;
    q.emplace(0, to_keep.size() - 1);
    while (!q.empty()) {
        auto [i, j] = q.front();
        q.pop();
        to_keep[i] = to_keep[j] = 1;
        if (j - i <= 1)
            continue;
        DouglasLineSegment line(coords[i], coords[j]);
        double max_dist2 = 0;
        size_t max_index = i;
        for (size_t k = i + 1; k < j; ++k) {
            const double dist2 = line.distance2(coords[k]);
            if (dist2 > max_dist2) {
                max_dist2 = dist2;
                max_index = k;
            }
        }
        if (max_dist2 <= epsilon2)
            continue;
        q.emplace(i, max_index);
        q.emplace(max_index, j);
    }
}

inline DouglasMask douglas_simplify_mask(const Path &coords, double epsilon,
                                         bool recursive = true)
{
    DouglasMask mask(coords.size(), 0);
    if (coords.empty())
        return mask;
    const double epsilon2 = epsilon * epsilon;
    if (recursive)
        douglas_simplify(coords, mask, 0, mask.size() - 1, epsilon2);
    else
        douglas_simplify_iter(coords, mask, epsilon2);
    return mask;
}

inline std::vector<size_t> douglas_simplify_indexes(const Path &coords,
                                                    double epsilon,
                                                    bool recursive = true)
{
    auto mask = douglas_simplify_mask(coords, epsilon, recursive);
    std::vector<size_t> indexes;
    indexes.reserve(coords.size());
    for (size_t i = 0; i < mask.size(); ++i)
        if (mask[i])
            indexes.push_back(i);
    return indexes;
}

inline Path douglas_simplify(const Path &coords, double epsilon,
                             bool recursive = true)
{
    Path out;
    for (auto i : douglas_simplify_indexes(coords, epsilon, recursive))
        out.push_back(coords[i]);
    return out;
}

inline const Path *single_line(const Node &v)
{
    const Path *p = std::get_if<Line>(&v.data);
    return p ? p : std::get_if<Ring>(&v.data);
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
    if (!line) {
        if (auto parts = std::get_if<MultiLine>(&v.data);
            parts && !parts->empty() && parts->front().empty())
            return op::output(Kind::Point);
        if (auto parts = std::get_if<Node::Children>(&v.data);
            parts && !parts->empty() && op::single_line(parts->front()) &&
            is_empty(parts->front()))
            return op::output(Kind::Point);
    }
    if (normalized)
        d *= len;
    if (d < 0)
        d += len;
    // Keep the endpoint's own Z even when the final XY segment has zero length.
    if (line && !line->empty()) {
        if (d <= 0)
            return make_node(line->front(), v.xyz);
        if (d >= len)
            return make_node(line->back(), v.xyz);
    }
    d = std::clamp(d, 0., len);
    if (offsets && std::isfinite(len)) {
        auto &s = *offsets;
        size_t i = std::lower_bound(s.begin() + 1, s.end(), d) - s.begin();
        if (d == s[i])
            return make_node((*line)[i], v.xyz);
        double t = (d - s[i - 1]) / (s[i] - s[i - 1]);
        return make_node(interpolate_xy((*line)[i - 1], (*line)[i], t), v.xyz);
    }
    auto out = op::output(Kind::Point);
    bool done = false;
    linear_parts(v, [&](auto &l, bool z) {
        if (l.empty() || done)
            return;
        for (size_t i = 1; i < l.size(); ++i) {
            double seg = segment_length(l[i - 1], l[i]);
            if (d <= seg) {
                out = make_node(
                    interpolate_xy(l[i - 1], l[i], seg ? d / seg : 0), z);
                done = true;
                return;
            }
            d -= seg;
        }
        out = make_node(l.back(), z);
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
        auto [len, t, d] = op::segment_projection(*p, a, b, best);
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
        auto &tree = op::line_index(v).index(*line);
        if (!tree.empty()) {
            auto &offsets = op::line_offsets(v, *line);
            tree.nearest(op::project(*p), [&](size_t first) {
                auto last = std::min(first + op::block_size, line->size() - 1);
                for (size_t i = first; i < last; ++i)
                    consider((*line)[i], (*line)[i + 1], offsets[i]);
                return op::pruning_limit(best);
            });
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
        linear_parts(v, [&](const op::Path &l, bool) { scan(l); });
    if (indexable)
        geometry_cache(v).length = offset;
    return normalized && offset ? where / offset : where;
}
inline Node segmentize(const Node &n, double max_length)
{
    if (std::isnan(max_length))
        return missing();
    if (!(max_length > 0))
        throw std::invalid_argument("Expected positive segment length");
    return transform_node(n, [&](Node &v) {
        std::visit(
            [&](auto &x) {
                visit_lines(x, [&](auto &line) {
                    if (line.empty())
                        return;
                    std::decay_t<decltype(line)> out;
                    out.reserve(line.size());
                    out.push_back(line.front());
                    for (size_t i = 1; i < line.size(); ++i) {
                        auto &a = line[i - 1];
                        auto &b = line[i];
                        if (a.x == b.x && a.y == b.y)
                            continue;
                        double parts =
                            std::ceil(segment_length(a, b) / max_length);
                        if (parts > std::numeric_limits<int>::max())
                            throw std::length_error("Too many vertices");
                        for (int j = 1; j < parts; ++j)
                            out.push_back(interpolate_xy(a, b, j / parts));
                        out.push_back(b);
                    }
                    if (line.size() > 1 && out.size() == 1)
                        throw std::invalid_argument(
                            "Expected two distinct points");
                    line = std::move(out);
                });
            },
            v.data);
    });
}
inline Node remove_repeated_points(const Node &n, double tol)
{
    if (std::isnan(tol))
        return missing();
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
                    else if (line[k - 1].x != line.back().x ||
                             line[k - 1].y != line.back().y)
                        line[k - 1] = line.back();
                    line.resize(k);
                });
            },
            v.data);
    });
}
inline Node simplify(const Node &n, double tol, bool preserve)
{
    if (std::isnan(tol))
        return missing();
    if (tol < 0)
        throw std::invalid_argument("Negative tolerance");
    auto out = transform_node(n, [&](Node &v) {
        std::visit(
            [&](auto &x) {
                visit_lines(x, [&](auto &line) {
                    if (line.size() < 3)
                        return;
                    auto reduced = op::douglas_simplify(line, tol);
                    if constexpr (std::is_same_v<std::decay_t<decltype(line)>,
                                                 Ring>) {
                        if (reduced.size() < 4 && preserve)
                            return;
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
