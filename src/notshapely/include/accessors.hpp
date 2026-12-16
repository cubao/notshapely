#pragma once
#include <operations.hpp>
#include <set>
namespace ns
{
using Position = mapbox::geojson::Point;
using Line = g::line_string<double>;
using Ring = g::linear_ring<double>;
using Poly = g::polygon<double>;
using MultiLine = g::multi_line_string<double>;
using MultiPoly = g::multi_polygon<double>;
using MultiPt = g::multi_point<double>;
inline Node missing() { return Node(Json::null()); }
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
    return n.fields.is_null() ? "" : n.fields.at("type").as<std::string>();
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
inline bool has_z(const Node &n) { return xyz(unbox(n)); }
inline int get_coordinate_dimension(const Node &n)
{
    return get_type_id(n) < 0 ? -1 : has_z(n) ? 3 : 2;
}
template <class T, class F> void visit_points(T &value, F &&fn)
{
    using V = std::decay_t<T>;
    if constexpr (std::is_same_v<V, Position>)
        fn(value);
    else if constexpr (std::is_same_v<V, Node>)
        std::visit([&](auto &v) { visit_points(v, fn); }, value.data);
    else if constexpr (!std::is_same_v<V, std::monostate>)
        for (auto &v : value)
            visit_points(v, fn);
}
inline size_t get_num_coordinates(const Node &n)
{
    size_t count = 0;
    visit_points(unbox(n), [&](auto &) { ++count; });
    return count;
}
inline int get_num_geometries(const Node &n)
{
    auto &v = unbox(n);
    if (v.fields.is_null())
        return 0;
    return std::visit(
        [](auto &x) -> int {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, MultiPt> ||
                          std::is_same_v<T, MultiLine> ||
                          std::is_same_v<T, MultiPoly> ||
                          std::is_same_v<T, Node::Children>)
                return x.size();
            else
                return 1;
        },
        v.data);
}
inline int get_num_points(const Node &n)
{
    auto &d = unbox(n).data;
    if (auto p = std::get_if<Line>(&d))
        return p->size();
    if (auto p = std::get_if<Ring>(&d))
        return p->size();
    return 0;
}
inline int get_num_interior_rings(const Node &n)
{
    auto p = std::get_if<Poly>(&unbox(n).data);
    return p && !p->empty() ? int(p->size()) - 1 : 0;
}
template <class T> Node make_node(const T &v, bool z = false)
{
    constexpr auto name = std::is_same_v<T, Position>    ? "Point"
                          : std::is_same_v<T, Line>      ? "LineString"
                          : std::is_same_v<T, Ring>      ? "LinearRing"
                          : std::is_same_v<T, Poly>      ? "Polygon"
                          : std::is_same_v<T, MultiPt>   ? "MultiPoint"
                          : std::is_same_v<T, MultiLine> ? "MultiLineString"
                                                         : "MultiPolygon";
    auto n = op::output(name);
    n.data = v;
    n.xyz = z;
    return n;
}
inline Node get_geometry(const Node &n, int i)
{
    auto &v = unbox(n);
    int size = get_num_geometries(v);
    if (i < 0)
        i += size;
    if (i < 0 || i >= size)
        return missing();
    return std::visit(
        [&](auto &x) -> Node {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, MultiPt> ||
                          std::is_same_v<T, MultiLine> ||
                          std::is_same_v<T, MultiPoly>)
                return make_node(x[i], v.xyz);
            else if constexpr (std::is_same_v<T, Node::Children>)
                return x[i];
            else
                return v;
        },
        v.data);
}
inline Node get_point(const Node &n, int i)
{
    auto &v = unbox(n);
    int size = get_num_points(v);
    if (i < 0)
        i += size;
    if (i < 0 || i >= size)
        return missing();
    if (auto p = std::get_if<Line>(&v.data))
        return make_node(p->at(i), v.xyz);
    return make_node(std::get<Ring>(v.data).at(i), v.xyz);
}
inline Node get_interior_ring(const Node &n, int i)
{
    int size = get_num_interior_rings(n);
    if (i < 0)
        i += size;
    if (i < 0 || i >= size)
        return missing();
    return make_node(std::get<Poly>(unbox(n).data)[i + 1], has_z(n));
}
inline Node get_exterior_ring(const Node &n)
{
    auto p = std::get_if<Poly>(&unbox(n).data);
    if (!p)
        return missing();
    return make_node(p->empty() ? Ring{} : p->front(), has_z(n));
}
inline double ordinate(const Node &n, int i)
{
    auto &v = unbox(n);
    auto p = std::get_if<Position>(&v.data);
    if (!p && get_type_id(n) == 0)
        throw std::invalid_argument(std::string("get") + "XYZM"[i] +
                                    " called on empty Point");
    return !p                ? NAN
           : i == 0          ? p->x
           : i == 1          ? p->y
           : i == 2 && v.xyz ? p->z
                             : NAN;
}
inline double get_x(const Node &n) { return ordinate(n, 0); }
inline double get_y(const Node &n) { return ordinate(n, 1); }
inline double get_z(const Node &n) { return ordinate(n, 2); }
inline Node box(double x0, double y0, double x1, double y1, bool ccw = true)
{
    Ring r{{x1, y0}, {x1, y1}, {x0, y1}, {x0, y0}, {x1, y0}};
    if (!ccw)
        r = Ring{{x0, y0}, {x0, y1}, {x1, y1}, {x1, y0}, {x0, y0}};
    return make_node(Poly{r});
}
inline bool same_xy(const Position &a, const Position &b)
{
    return a.x == b.x && a.y == b.y;
}
template <class L> double signed_area(const L &l)
{
    double a = 0;
    if (l.empty())
        return 0;
    for (size_t i = 0; i < l.size(); i++) {
        auto &p = l[i];
        auto &q = l[(i + 1) % l.size()];
        a += (p.x - l[0].x) * (q.y - l[0].y) - (q.x - l[0].x) * (p.y - l[0].y);
    }
    return a / 2;
}
inline bool is_ccw(const Node &n)
{
    auto &d = unbox(n).data;
    if (auto p = std::get_if<Line>(&d))
        return p->size() >= 4 && signed_area(*p) > 0;
    if (auto p = std::get_if<Ring>(&d))
        return signed_area(*p) > 0;
    return false;
}
inline bool is_closed(const Node &n)
{
    auto &d = unbox(n).data;
    auto closed = [](auto &l) {
        return !l.empty() && same_xy(l.front(), l.back());
    };
    if (auto p = std::get_if<Line>(&d))
        return closed(*p);
    if (auto p = std::get_if<Ring>(&d))
        return p->empty() || closed(*p);
    if (auto p = std::get_if<MultiLine>(&d))
        return !p->empty() && std::all_of(p->begin(), p->end(), closed);
    return false;
}
inline bool is_simple(const Node &n)
{
    if (get_type_id(n) == 7)
        return false;
    for (auto &part : shape(n)) {
        if (auto polys = std::get_if<op::Areas>(&part)) {
            if (is_valid(n))
                return true;
            // Polygon simplicity is defined independently for each boundary
            // ring.
            auto simple = [](const auto &ring) {
                return ring.size() >= 4 && boost::geometry::is_simple(
                                               op::L(ring.begin(), ring.end()));
            };
            for (auto &poly : *polys)
                if (!simple(poly.outer()) ||
                    !std::all_of(poly.inners().begin(), poly.inners().end(),
                                 simple))
                    return false;
        } else if (!std::visit(
                       [](auto &v) { return boost::geometry::is_simple(v); },
                       part))
            return false;
    }
    return true;
}
inline bool is_ring(const Node &n)
{
    return (get_type_id(n) == 2 || get_type_id(n) == 1) && is_closed(n) &&
           is_simple(n);
}
template <class F> Node transform_node(const Node &input, F fn)
{
    Node n = unbox(input);
    n.cache.reset();
    if (auto children = std::get_if<Node::Children>(&n.data)) {
        for (auto &v : *children)
            v = transform_node(v, fn);
    } else
        fn(n);
    return n;
}
inline Node force_2d(const Node &n)
{
    return transform_node(n, [](Node &v) {
        v.xyz = false;
        visit_points(v, [](Position &p) { p.z = 0; });
    });
}
inline Node force_3d(const Node &n, double z)
{
    if (!std::isfinite(z))
        throw std::invalid_argument("Expected finite Z");
    return transform_node(n, [z](Node &v) {
        if (!v.xyz)
            visit_points(v, [z](Position &p) { p.z = z; });
        v.xyz = true;
    });
}
template <class T, class F> void visit_lines(T &v, F fn)
{
    using U = std::decay_t<T>;
    if constexpr (std::is_same_v<U, Line> || std::is_same_v<U, Ring>)
        fn(v);
    else if constexpr (std::is_same_v<U, Poly> ||
                       std::is_same_v<U, MultiPoly> ||
                       std::is_same_v<U, MultiLine>)
        for (auto &x : v)
            visit_lines(x, fn);
}
inline Node reverse(const Node &n)
{
    return transform_node(n, [](Node &v) {
        std::visit(
            [](auto &x) {
                visit_lines(x,
                            [](auto &l) { std::reverse(l.begin(), l.end()); });
            },
            v.data);
    });
}
inline Node orient_polygons(const Node &n, bool clockwise)
{
    return transform_node(n, [&](Node &v) {
        auto orient = [&](Poly &p) {
            for (size_t i = 0; i < p.size(); ++i)
                if ((signed_area(p[i]) > 0) ==
                    (i == 0 ? clockwise : !clockwise))
                    std::reverse(p[i].begin(), p[i].end());
        };
        if (auto p = std::get_if<Poly>(&v.data))
            orient(*p);
        if (auto m = std::get_if<MultiPoly>(&v.data))
            for (auto &p : *m)
                orient(p);
    });
}
inline Node extract_unique_points(const Node &n)
{
    std::set<std::pair<double, double>> seen;
    MultiPt pts;
    visit_points(unbox(n), [&](auto &p) {
        if (seen.emplace(p.x, p.y).second)
            pts.push_back(p);
    });
    return make_node(pts, has_z(n));
}
inline Node boundary(const Node &src)
{
    auto &n = unbox(src);
    if (get_type_id(n) == 7)
        return missing();
    if (get_dimensions(n) == 0)
        return op::collection();
    if (get_dimensions(n) == 2) {
        MultiLine lines;
        std::visit(
            [&](auto &x) {
                visit_lines(x, [&](auto &l) {
                    lines.emplace_back(l.begin(), l.end());
                });
            },
            n.data);
        if (lines.size() == 1)
            return make_node(lines.front(), n.xyz);
        return make_node(lines, n.xyz);
    }
    std::map<std::pair<double, double>, Position> ends;
    auto add = [&](auto &p) {
        auto k = std::make_pair(p.x, p.y);
        if (!ends.erase(k))
            ends.emplace(k, p);
    };
    std::visit(
        [&](auto &x) {
            visit_lines(x, [&](auto &l) {
                if (!l.empty()) {
                    add(l.front());
                    add(l.back());
                }
            });
        },
        n.data);
    MultiPt pts;
    for (auto &kv : ends)
        pts.push_back(kv.second);
    return make_node(pts, n.xyz);
}
} // namespace ns
