#pragma once
#include <api.hpp>
#include <boost/geometry.hpp>
#include <boost/geometry/geometries/adapted/std_variant.hpp>
#include <boost/geometry/geometries/geometry_collection.hpp>
#include <boost/geometry/index/rtree.hpp>
#include <optional>
#include <polygon_query.hpp>
namespace mapbox::geojson
{
namespace bg = boost::geometry;
namespace planar
{
using P = bg::model::d2::point_xy<double>;
using L = bg::model::linestring<P>;
using A = bg::model::polygon<P>;
using Points = bg::model::multi_point<P>;
using Lines = bg::model::multi_linestring<L>;
using Areas = bg::model::multi_polygon<A>;
using Part = std::variant<Points, Lines, Areas>;
using Shape = bg::model::geometry_collection<Part>;
using Box = bg::model::box<P>;
using BoxItem = std::pair<Box, size_t>;
using BoxTree = bg::index::rtree<BoxItem, bg::index::dynamic_rstar>;

inline P project(const Point &p) { return {p.x, p.y}; }
template <class T, class U> void copy_line(T &out, const U &in)
{
    out.reserve(in.size());
    for (auto &p : in)
        out.push_back(project(p));
}
inline void polygon(Areas &out, const g::polygon<double> &poly)
{
    if (poly.empty() || poly.front().empty())
        return;
    auto &a = out.emplace_back();
    copy_line(a.outer(), poly.front());
    for (size_t i = 1; i < poly.size(); ++i)
        copy_line(a.inners().emplace_back(), poly[i]);
    bg::correct(a);
}
inline void append(Shape &out, const Node &node)
{
    std::visit(
        [&](const auto &v) {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, Node::Children>) {
                for (auto &child : v)
                    append(out, child);
            } else if constexpr (std::is_same_v<T, Point>) {
                out.emplace_back(Points{project(v)});
            } else if constexpr (std::is_same_v<T, g::multi_point<double>>) {
                Points p;
                copy_line(p, v);
                if (!p.empty())
                    out.emplace_back(std::move(p));
            } else if constexpr (std::is_same_v<T, g::polygon<double>> ||
                                 std::is_same_v<T, g::multi_polygon<double>>) {
                Areas a;
                if constexpr (std::is_same_v<T, g::polygon<double>>)
                    polygon(a, v);
                else
                    for (auto &poly : v)
                        polygon(a, poly);
                if (!a.empty())
                    out.emplace_back(std::move(a));
            } else if constexpr (!std::is_same_v<T, std::monostate>) {
                Lines lines;
                if constexpr (std::is_same_v<T, g::multi_line_string<double>>) {
                    for (auto &line : v)
                        if (!line.empty())
                            copy_line(lines.emplace_back(), line);
                } else if (!v.empty())
                    copy_line(lines.emplace_back(), v);
                if (!lines.empty())
                    out.emplace_back(std::move(lines));
            }
        },
        node.data);
}
} // namespace planar
// No pointers into the source line: a snapshot may outlive its original.
struct LineIndex
{
    std::vector<double> offsets;
    std::optional<planar::BoxTree> blocks;
};
struct GeometryCache
{
    std::unique_ptr<LineIndex> line;
    std::optional<planar::Shape> geom;
    std::unique_ptr<PolygonQuery> polygon;
    std::optional<double> area;
    std::optional<double> length;
    std::optional<std::array<double, 4>> bounds;
    std::optional<Point> centroid;
    bool prepared = false;
};
inline const Node &unbox(const Node &n)
{
    if (!std::holds_alternative<Node::Children>(n.data))
        return n;
    if (n.kind == Kind::FeatureCollection)
        throw std::invalid_argument("Expected geometry or Feature");
    return n.kind == Kind::Feature ? std::get<Node::Children>(n.data).at(0) : n;
}
inline GeometryCache &geometry_cache(const Node &v)
{
    if (!v.cache)
        v.cache = std::make_shared<GeometryCache>();
    return *v.cache;
}
inline GeometryCache &planar_cache(const Node &n)
{
    auto &v = unbox(n);
    auto &cache = geometry_cache(v);
    if (!cache.geom) {
        planar::Shape s;
        planar::append(s, v);
        cache.geom.emplace(std::move(s));
    }
    return cache;
}
inline const planar::Shape &shape(const Node &n)
{
    return *planar_cache(n).geom;
}
inline const PolygonQuery *polygon_query(const Node &n)
{
    auto &v = unbox(n);
    if (!std::holds_alternative<g::polygon<double>>(v.data) &&
        !std::holds_alternative<g::multi_polygon<double>>(v.data))
        return nullptr;
    auto &polygon = geometry_cache(v).polygon;
    if (!polygon)
        polygon = std::make_unique<PolygonQuery>(v);
    return polygon.get();
}
inline Node snapshot(const Node &n)
{
    // Share only the cache of the current value. Setters replace the whole
    // node.
    geometry_cache(n);
    return n;
}
} // namespace mapbox::geojson
namespace ns
{
namespace op
{
using namespace mapbox::geojson::planar;
namespace bg = boost::geometry;
inline Node output(Kind type)
{
    Node n(Json::null());
    n.fields = Json();
    n.kind = type;
    return n;
}
inline mapbox::geojson::Point point(const P &p) { return {p.x(), p.y()}; }
template <class Ring> inline auto ring(const Ring &r)
{
    g::linear_ring<double> out;
    for (auto &p : r)
        out.push_back(point(p));
    return out;
}
inline auto polygon(const A &a)
{
    g::polygon<double> out;
    if (!a.outer().empty())
        out.push_back(ring(a.outer()));
    for (auto &r : a.inners())
        out.push_back(ring(r));
    return out;
}
inline Node polygons(const Areas &a)
{
    if (a.size() <= 1) {
        auto n = output(Kind::Polygon);
        n.data = a.empty() ? g::polygon<double>{} : polygon(a[0]);
        return n;
    }
    auto n = output(Kind::MultiPolygon);
    auto &v = n.data.emplace<g::multi_polygon<double>>();
    for (auto &p : a)
        v.push_back(polygon(p));
    return n;
}
inline Node unpack(const Part &part)
{
    if (auto a = std::get_if<Areas>(&part))
        return polygons(*a);
    if (auto p = std::get_if<Points>(&part)) {
        if (p->size() == 1) {
            auto n = output(Kind::Point);
            n.data = point(p->front());
            return n;
        }
        auto n = output(Kind::MultiPoint);
        auto &pts = n.data.emplace<g::multi_point<double>>();
        for (auto &v : *p)
            pts.push_back(point(v));
        return n;
    }
    auto &lines = std::get<Lines>(part);
    auto line = [](auto &l) {
        g::line_string<double> v;
        for (auto &p : l)
            v.push_back(point(p));
        return v;
    };
    if (lines.size() == 1) {
        auto n = output(Kind::LineString);
        n.data = line(lines.front());
        return n;
    }
    auto n = output(Kind::MultiLineString);
    auto &ls = n.data.emplace<g::multi_line_string<double>>();
    for (auto &v : lines)
        ls.push_back(line(v));
    return n;
}
inline Node collection()
{
    Json j;
    j["type"] = "GeometryCollection";
    j["geometries"] = array();
    return Node(std::move(j));
}
// Work on nonempty native parts. Preserve the same empty-shell semantics as
// planar::append, but avoid copying, orienting and closing rings for metrics.
template <class F> bool any_part(const Node &n, const F &fn)
{
    return std::visit(
        [&](const auto &x) {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, std::monostate>)
                return false;
            else if constexpr (std::is_same_v<T, mapbox::geojson::Point>)
                return fn(x);
            else if constexpr (std::is_same_v<T, Node::Children>) {
                for (auto &child : x)
                    if (any_part(child, fn))
                        return true;
                return false;
            } else if constexpr (std::is_same_v<T, g::multi_polygon<double>> ||
                                 std::is_same_v<T,
                                                g::multi_line_string<double>>) {
                for (auto &part : x) {
                    if (part.empty())
                        continue;
                    if constexpr (std::is_same_v<T, g::multi_polygon<double>>)
                        if (part.front().empty())
                            continue;
                    if (fn(part))
                        return true;
                }
                return false;
            } else if constexpr (std::is_same_v<T, g::polygon<double>>)
                return !x.empty() && !x.front().empty() && fn(x);
            else
                return !x.empty() && fn(x);
        },
        n.data);
}
} // namespace op
template <class L> double signed_area(const L &l)
{
    // Translate to the first vertex so a large common origin cancels before
    // multiplication. The two edges touching the origin contribute zero.
    double a = 0;
    for (size_t i = 2; i < l.size(); ++i) {
        auto &p = l[i - 1], &q = l[i];
        a += (p.x - l[0].x) * (q.y - l[0].y) - (q.x - l[0].x) * (p.y - l[0].y);
    }
    return a / 2;
}
inline double area(const Node &n)
{
    auto &v = unbox(n);
    if (v.kind != Kind::Polygon && v.kind != Kind::MultiPolygon &&
        v.kind != Kind::GeometryCollection)
        return 0;
    auto &cached = geometry_cache(v).area;
    if (cached)
        return *cached;
    double sum = 0;
    op::any_part(v, [&](const auto &part) {
        using T = std::decay_t<decltype(part)>;
        if constexpr (std::is_same_v<T, g::polygon<double>>) {
            double a = std::abs(signed_area(part.front()));
            for (size_t i = 1; i < part.size(); ++i)
                a -= std::abs(signed_area(part[i]));
            sum += a;
        }
        return false;
    });
    return cached.emplace(sum);
}
// Prefix lengths, per-segment projection and total length must use the
// same rounding. Scale via hypot if squaring the deltas would lose range.
inline double segment_length(const mapbox::geojson::Point &a,
                             const mapbox::geojson::Point &b)
{
    double dx = b.x - a.x, dy = b.y - a.y;
    double square = dx * dx + dy * dy;
    return std::isnormal(square) ? std::sqrt(square) : std::hypot(dx, dy);
}
inline double length(const Node &n)
{
    auto &v = unbox(n);
    if (v.kind == Kind::Point || v.kind == Kind::MultiPoint)
        return 0;
    auto &cached = geometry_cache(v).length;
    if (cached)
        return *cached;
    double sum = 0;
    auto line = [&](const auto &l) {
        for (size_t i = 1; i < l.size(); ++i)
            sum += segment_length(l[i - 1], l[i]);
    };
    op::any_part(v, [&](const auto &part) {
        using T = std::decay_t<decltype(part)>;
        if constexpr (std::is_same_v<T, g::polygon<double>>) {
            for (auto &ring : part) {
                line(ring);
                if (!ring.empty())
                    sum += segment_length(ring.front(), ring.back());
            }
        } else if constexpr (std::is_same_v<T, g::line_string<double>> ||
                             std::is_same_v<T, g::linear_ring<double>>)
            line(part);
        return false;
    });
    return cached.emplace(sum);
}
inline int get_type_id(const Node &input)
{
    auto &n = unbox(input);
    if (n.fields.is_null())
        return -1;
    constexpr int ids[] = {0, 0, 4, 1, 2, 5, 3, 6, 7};
    return ids[n.data.index()];
}
inline std::string geom_type(const Node &input)
{
    auto &n = unbox(input);
    return n.fields.is_null() ? "" : kinds[int(n.kind)];
}
inline int get_dimensions(const Node &input)
{
    auto &n = unbox(input);
    int id = get_type_id(n);
    if (id < 0)
        return -1;
    if (id != 7) {
        constexpr int dims[] = {0, 1, 1, 2, 0, 1, 2};
        return dims[id];
    }
    int d = -1;
    for (auto &child : std::get<Node::Children>(n.data))
        d = std::max(d, get_dimensions(child));
    return d;
}
inline bool is_empty(const Node &n)
{
    auto &v = unbox(n);
    if (std::holds_alternative<mapbox::geojson::Point>(v.data))
        return false;
    if (v.cache && v.cache->geom)
        return v.cache->geom->empty();
    return !op::any_part(v, [](const auto &) { return true; });
}
inline bool is_valid(const Node &n)
{
    for (auto &part : shape(n)) {
        // Relative coordinate tolerances can collapse small triangles far from
        // the origin.
        if (auto a = std::get_if<op::Areas>(&part);
            a && a->size() == 1 && a->front().inners().empty()) {
            const auto &r = a->front().outer();
            if (r.size() == 4 && r.front().x() == r.back().x() &&
                r.front().y() == r.back().y()) {
                using Side = boost::geometry::strategy::side::side_robust<
                    double, boost::geometry::strategy::side::fp_equals_policy>;
                if (!Side::apply(r[0], r[1], r[2]))
                    return false;
                continue;
            }
        }
        if (!std::visit([](auto &v) { return boost::geometry::is_valid(v); },
                        part))
            return false;
    }
    return true;
}
namespace op
{
inline void expand_bounds(std::array<double, 4> &b,
                          const mapbox::geojson::Point &p)
{
    b[0] = std::min(b[0], p.x);
    b[1] = std::min(b[1], p.y);
    b[2] = std::max(b[2], p.x);
    b[3] = std::max(b[3], p.y);
}
} // namespace op
inline std::array<double, 4> bounds(const Node &n)
{
    auto &v = unbox(n);
    if (auto p = std::get_if<mapbox::geojson::Point>(&v.data))
        return {p->x, p->y, p->x, p->y};
    auto &cached = geometry_cache(v).bounds;
    if (cached)
        return *cached;
    std::array<double, 4> box{INFINITY, INFINITY, -INFINITY, -INFINITY};
    auto scan = [&](const auto &line) {
        // Four independent min/max chains. Merge contiguous chunks in
        // input order to preserve the sign of the first tied zero.
        size_t i = 0;
        if (line.size() >= 32) {
            auto b = box, c = box, d = box;
            size_t step = line.size() / 4;
            for (; i < step; ++i) {
                op::expand_bounds(box, line[i]);
                op::expand_bounds(b, line[i + step]);
                op::expand_bounds(c, line[i + 2 * step]);
                op::expand_bounds(d, line[i + 3 * step]);
            }
            for (auto part : {b, c, d}) {
                for (int j = 0; j < 4; ++j)
                    box[j] = j < 2 ? std::min(box[j], part[j])
                                   : std::max(box[j], part[j]);
            }
            i = 4 * step;
        }
        for (; i < line.size(); ++i)
            op::expand_bounds(box, line[i]);
    };
    op::any_part(v, [&](const auto &part) {
        using T = std::decay_t<decltype(part)>;
        if constexpr (std::is_same_v<T, g::polygon<double>>)
            scan(part.front());
        else if constexpr (std::is_same_v<T, mapbox::geojson::Point>)
            op::expand_bounds(box, part);
        else
            scan(part);
        return false;
    });
    if (box[0] > box[2])
        box.fill(NAN);
    return cached.emplace(box);
}
inline Node envelope(const Node &n)
{
    if (is_empty(n))
        return op::output(Kind::Point);
    auto [a, b, c, d] = bounds(n);
    if (a == c && b == d) {
        auto p = op::output(Kind::Point);
        p.data.emplace<mapbox::geojson::Point>(a, b);
        return p;
    }
    op::A poly;
    poly.outer() = {{a, b}, {a, d}, {c, d}, {c, b}, {a, b}};
    return op::polygons({poly});
}
inline Node convex_hull(const Node &n)
{
    if (is_empty(n))
        return op::collection();
    op::Points pts;
    for (auto &part : shape(n))
        std::visit(
            [&](auto &v) {
                boost::geometry::for_each_point(
                    v, [&](auto &p) { pts.push_back(p); });
            },
            part);
    op::A poly;
    boost::geometry::convex_hull(pts, poly);
    if (boost::geometry::area(poly) != 0)
        return op::polygons({poly});
    auto ends =
        std::minmax_element(pts.begin(), pts.end(), [](auto &a, auto &b) {
            return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y());
        });
    if (boost::geometry::equals(*ends.first, *ends.second))
        return op::unpack(op::Points{*ends.first});
    return op::unpack(op::Lines{op::L{*ends.first, *ends.second}});
}
inline Node centroid(const Node &n)
{
    auto &cache = planar_cache(n);
    auto out = op::output(Kind::Point);
    if (cache.geom->empty())
        return out;
    // Cache only the position. Every caller owns its mutable Point result.
    if (cache.centroid) {
        out.data = *cache.centroid;
        return out;
    }
    double x = 0, y = 0, w = 0;
    int dim = -1;
    for (auto &part : *cache.geom) {
        int k = int(part.index());
        if (k < dim)
            continue;
        if (k > dim) {
            x = y = w = 0;
            dim = k;
        }
        std::visit(
            [&](auto &v) {
                op::P p;
                boost::geometry::centroid(v, p);
                double weight = 1;
                using T = std::decay_t<decltype(v)>;
                if constexpr (std::is_same_v<T, op::Areas>)
                    weight = boost::geometry::area(v);
                else if constexpr (std::is_same_v<T, op::Lines>)
                    weight = boost::geometry::length(v);
                else
                    weight = v.size();
                if (!weight)
                    weight = 1;
                x += p.x() * weight;
                y += p.y() * weight;
                w += weight;
            },
            part);
    }
    if (w)
        out.data = cache.centroid.emplace(x / w, y / w);
    return out;
}
inline double point_distance(const mapbox::geojson::Point &a,
                             const mapbox::geojson::Point &b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}
inline double distance(const Node &a, const Node &b)
{
    auto p = std::get_if<mapbox::geojson::Point>(&unbox(a).data);
    auto q = std::get_if<mapbox::geojson::Point>(&unbox(b).data);
    if (p && q)
        return point_distance(*p, *q);
    if (p || q) {
        auto &other = shape(p ? b : a);
        if (other.empty())
            return NAN;
        auto pt = op::project(p ? *p : *q);
        double best = INFINITY;
        for (auto &part : other)
            best =
                std::min(best, std::visit(
                                   [&](auto &v) -> double {
                                       return boost::geometry::distance(pt, v);
                                   },
                                   part));
        return best;
    }
    if (is_empty(a) || is_empty(b))
        return NAN;
    double d = INFINITY;
    for (auto &x : shape(a))
        for (auto &y : shape(b))
            d = std::min(d, std::visit(
                                [](auto &u, auto &v) -> double {
                                    return boost::geometry::distance(u, v);
                                },
                                x, y));
    return d;
}
inline bool intersects(const Node &a, const Node &b)
{
    for (auto pair : {std::make_pair(&a, &b), std::make_pair(&b, &a)})
        if (auto pt =
                std::get_if<mapbox::geojson::Point>(&unbox(*pair.first).data))
            if (auto q = polygon_query(*pair.second))
                return q->test(pt->x, pt->y, true);
    for (auto &x : shape(a))
        for (auto &y : shape(b))
            if (std::visit(
                    [](auto &u, auto &v) {
                        return boost::geometry::intersects(u, v);
                    },
                    x, y))
                return true;
    return false;
}
inline bool disjoint(const Node &a, const Node &b) { return !intersects(a, b); }
template <bool Boundary> inline bool inclusion(const Node &a, const Node &b)
{
    if (auto pt = std::get_if<mapbox::geojson::Point>(&unbox(a).data))
        if (auto q = polygon_query(b))
            return q->test(pt->x, pt->y, Boundary);
    if (is_empty(a) || is_empty(b))
        return false;
    if (auto pt = std::get_if<mapbox::geojson::Point>(&unbox(a).data);
        pt && shape(b).size() == 1) {
        auto p = op::project(*pt);
        return std::visit(
            [&](auto &v) {
                if constexpr (Boundary)
                    return boost::geometry::covered_by(p, v);
                else
                    return boost::geometry::within(p, v);
            },
            shape(b).front());
    }
    if (shape(a).size() > 1 || shape(b).size() > 1) {
        if constexpr (Boundary)
            return boost::geometry::covered_by(shape(a), shape(b));
        else
            return boost::geometry::within(shape(a), shape(b));
    }
    for (auto &x : shape(a)) {
        auto &y = shape(b).front();
        if (!std::visit(
                [](auto &u, auto &v) {
                    using U = std::decay_t<decltype(u)>;
                    using V = std::decay_t<decltype(v)>;
                    if constexpr (boost::geometry::topological_dimension<
                                      U>::value >
                                  boost::geometry::topological_dimension<
                                      V>::value)
                        return false;
                    else if constexpr (Boundary)
                        return boost::geometry::covered_by(u, v);
                    else
                        return boost::geometry::within(u, v);
                },
                x, y))
            return false;
    }
    return true;
}
inline bool within(const Node &a, const Node &b)
{
    return inclusion<false>(a, b);
}
inline bool contains(const Node &a, const Node &b) { return within(b, a); }
inline bool covers(const Node &a, const Node &b)
{
    return inclusion<true>(b, a);
}
inline bool covered_by(const Node &a, const Node &b) { return covers(b, a); }
inline bool equals(const Node &a, const Node &b)
{
    if (is_empty(a) || is_empty(b))
        return is_empty(a) && is_empty(b);
    return covers(a, b) && covers(b, a);
}
enum class SetOp
{
    intersection,
    unite,
    difference,
    symmetric
};
inline Node overlay(const Node &a, const Node &b, SetOp which)
{
    auto &x = shape(a);
    auto &y = shape(b);
    // Polygon overlays stay areal except for intersections, where touching
    // edges and vertices must survive as lines and points.
    if (which != SetOp::intersection && x.size() == 1 && y.size() == 1) {
        auto p = std::get_if<op::Areas>(&x.front());
        auto q = std::get_if<op::Areas>(&y.front());
        if (p && q) {
            op::Areas result;
            if (which == SetOp::unite)
                boost::geometry::union_(*p, *q, result);
            else if (which == SetOp::difference)
                boost::geometry::difference(*p, *q, result);
            else {
                // A\B and B\A can round the same crossing differently.
                // Union and intersection use the same operand order, so
                // subtracting the shared area keeps matching vertices.
                op::Areas joined, shared;
                boost::geometry::union_(*p, *q, joined);
                boost::geometry::intersection(*p, *q, shared);
                if (shared.empty())
                    return op::polygons(joined);
                boost::geometry::difference(joined, shared, result);
            }
            return op::polygons(result);
        }
    }
    op::Shape out;
    switch (which) {
    case SetOp::intersection:
        boost::geometry::intersection(x, y, out);
        break;
    case SetOp::unite:
        boost::geometry::union_(x, y, out);
        break;
    case SetOp::difference:
        boost::geometry::difference(x, y, out);
        break;
    case SetOp::symmetric:
        boost::geometry::sym_difference(x, y, out);
        break;
    }
    // Split the surviving linework at crossings, including point contacts
    // which Boost leaves inside a segment when subtracting another line.
    if (which != SetOp::intersection && x.size() == 1 && y.size() == 1 &&
        std::holds_alternative<op::Lines>(x.front()) &&
        std::holds_alternative<op::Lines>(y.front())) {
        op::Points cuts;
        boost::geometry::intersection(std::get<op::Lines>(x.front()),
                                      std::get<op::Lines>(y.front()), cuts);
        if (!cuts.empty())
            for (auto &part : out)
                if (auto lines = std::get_if<op::Lines>(&part)) {
                    op::Lines split;
                    for (auto &line : *lines) {
                        if (line.empty())
                            continue;
                        op::L piece{line.front()};
                        for (size_t i = 1; i < line.size(); ++i) {
                            auto &a = line[i - 1];
                            auto &b = line[i];
                            boost::geometry::model::segment<op::P> segment(a,
                                                                           b);
                            op::Points points;
                            for (const auto &p : cuts)
                                if (!boost::geometry::equals(p, a) &&
                                    boost::geometry::covered_by(p, segment))
                                    points.push_back(p);
                            std::sort(
                                points.begin(), points.end(),
                                [&](auto &p, auto &q) {
                                    return boost::geometry::comparable_distance(
                                               p, a) <
                                           boost::geometry::comparable_distance(
                                               q, a);
                                });
                            for (auto &p : points) {
                                if (boost::geometry::equals(piece.back(), p))
                                    continue;
                                piece.push_back(p);
                                split.push_back(std::move(piece));
                                piece = op::L{p};
                            }
                            if (!boost::geometry::equals(piece.back(), b))
                                piece.push_back(b);
                        }
                        if (piece.size() > 1)
                            split.push_back(std::move(piece));
                    }
                    *lines = std::move(split);
                }
    }
    // Drop isolated points already represented by another output component.
    if (out.size() > 1) {
        for (auto &part : out)
            if (auto pts = std::get_if<op::Points>(&part)) {
                pts->erase(
                    std::remove_if(
                        pts->begin(), pts->end(),
                        [&](auto &p) {
                            for (auto &other : out) {
                                if (auto lines = std::get_if<op::Lines>(&other);
                                    lines &&
                                    boost::geometry::covered_by(p, *lines))
                                    return true;
                                if (auto areas = std::get_if<op::Areas>(&other);
                                    areas &&
                                    boost::geometry::covered_by(p, *areas))
                                    return true;
                            }
                            return false;
                        }),
                    pts->end());
            }
        out.erase(std::remove_if(out.begin(), out.end(),
                                 [](auto &v) {
                                     return std::visit(
                                         [](auto &m) { return m.empty(); }, v);
                                 }),
                  out.end());
    }
    // Boost may emit one multi-geometry per disconnected component.
    if (out.size() > 1 && std::all_of(out.begin(), out.end(), [&](auto &part) {
            return part.index() == out.front().index();
        })) {
        std::visit(
            [&](auto &first) {
                using Multi = std::decay_t<decltype(first)>;
                for (size_t i = 1; i < out.size(); ++i) {
                    auto &next = std::get<Multi>(out[i]);
                    first.insert(first.end(),
                                 std::make_move_iterator(next.begin()),
                                 std::make_move_iterator(next.end()));
                }
            },
            out.front());
        out.resize(1);
    }
    if (out.size() == 1)
        return op::unpack(out.front());
    if (out.empty()) {
        // Empty shapes have no projected parts. Preserve the dimensionality
        // of the original operands, including empty collections.
        auto k = which == SetOp::difference
                     ? get_dimensions(a)
                     : std::min(get_dimensions(a), get_dimensions(b));
        if (k == 0)
            return op::output(Kind::Point);
        if (k == 1) {
            auto n = op::output(Kind::LineString);
            n.data.emplace<g::line_string<double>>();
            return n;
        }
        if (k == 2)
            return op::polygons({});
    }
    auto n = op::collection();
    for (auto &part : out)
        std::get<Node::Children>(n.data).push_back(op::unpack(part));
    return n;
}
inline Node intersection(const Node &a, const Node &b)
{
    return overlay(a, b, SetOp::intersection);
}
inline Node union_(const Node &a, const Node &b)
{
    return overlay(a, b, SetOp::unite);
}
inline Node difference(const Node &a, const Node &b)
{
    return overlay(a, b, SetOp::difference);
}
inline Node symmetric_difference(const Node &a, const Node &b)
{
    return overlay(a, b, SetOp::symmetric);
}
} // namespace ns
