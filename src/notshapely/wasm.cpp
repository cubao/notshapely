// Direct JavaScript/WASM bindings for notshapely.
//
// This translation unit intentionally binds the C++ geometry model instead of
// translating the nanobind module.  A WasmGeometry keeps one Node alive and
// child geometries are path views into that Node, so geometry operations do not
// serialize through JavaScript between calls.
#include <emscripten/bind.h>
#include <emscripten/val.h>

#include <aggregate.hpp>
#include <analysis.hpp>
#include <api.hpp>
#include <coverage.hpp>
#include <editing.hpp>
#include <extras/coordinate_transforms.hpp>
#include <extras/cubao/densify_polyline.hpp>
#include <extras/hulls.hpp>
#include <extras/spatial.hpp>
#include <geobuf/index.hpp>
#include <interchange.hpp>
#include <linework.hpp>
#include <metrics.hpp>
#include <operations.hpp>
#include <polyline.hpp>
#include <strtree.hpp>
#include <triangulation.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wasm
{
using emscripten::val;
using ns::Json;
using ns::Node;
using ns::Position;
using namespace mapbox::geojson;

namespace
{

std::string type_of(const val &v) { return v.typeOf().as<std::string>(); }

Json from_js(const val &v)
{
    if (v.isNull() || v.isUndefined())
        return Json::null();
    const auto type = type_of(v);
    if (type == "boolean")
        return Json(v.as<bool>());
    if (type == "number") {
        const auto x = v.as<double>();
        if (!std::isfinite(x))
            throw std::invalid_argument("Expected finite JSON numbers");
        return Json(x);
    }
    if (type == "string")
        return Json(v.as<std::string>());
    if (type != "object")
        throw std::invalid_argument("Expected a JSON-compatible value");
    const bool is_array = val::global("Array").call<bool>("isArray", v);
    if (is_array || (val::global("ArrayBuffer").call<bool>("isView", v) &&
                     !v["length"].isUndefined())) {
        Json out(jsoncons::json_array_arg);
        const auto n = v["length"].as<uint32_t>();
        for (uint32_t i = 0; i < n; ++i)
            out.push_back(from_js(v[i]));
        return out;
    }
    Json out;
    const val keys = val::global("Object").call<val>("keys", v);
    const auto n = keys["length"].as<uint32_t>();
    for (uint32_t i = 0; i < n; ++i) {
        const auto key = keys[i].as<std::string>();
        out[key] = from_js(v[key]);
    }
    return out;
}

val to_js(const Json &j)
{
    if (j.is_null())
        return val::null();
    if (j.is_bool())
        return val(j.as<bool>());
    if (j.is_string())
        return val(j.as<std::string>());
    if (j.is_double())
        return val(j.as<double>());
    if (j.is_uint64())
        return val(j.as<double>());
    if (j.is_int64())
        return val(j.as<double>());
    if (j.is_array()) {
        val out = val::array();
        for (const auto &v : j.array_range())
            out.call<void>("push", to_js(v));
        return out;
    }
    val out = val::object();
    for (const auto &item : j.object_range())
        out.set(std::string(item.key()), to_js(item.value()));
    return out;
}

// A memory view only borrows WASM storage. Copy synchronously in either
// direction so a returned typed array survives edits and heap growth.
template <class T> void copy_from_js(const val &source, T *out, size_t n)
{
    if (n) {
        val view(emscripten::typed_memory_view(n, out));
        view.call<void>("set", source);
    }
}
template <class T> val copy_to_js(const char *type, const T *data, size_t n)
{
    auto constructor = val::global(type);
    if (!n)
        return constructor.new_(0);
    val view(emscripten::typed_memory_view(n, data));
    return constructor.new_(view);
}

std::vector<double> numbers(const val &input)
{
    if (input.isNull() || input.isUndefined())
        throw std::invalid_argument("Expected numeric coordinates");
    std::vector<double> out;
    if (val::global("ArrayBuffer").call<bool>("isView", input) &&
        !input["length"].isUndefined()) {
        out.resize(input["length"].as<uint32_t>());
        copy_from_js(input, out.data(), out.size());
        for (double x : out)
            if (!std::isfinite(x))
                throw std::invalid_argument("Expected finite coordinates");
        return out;
    }
    auto visit = [&](auto &&self, const val &v) -> void {
        const auto type = type_of(v);
        if (type == "number") {
            const auto x = v.as<double>();
            if (!std::isfinite(x))
                throw std::invalid_argument("Expected finite coordinates");
            out.push_back(x);
            return;
        }
        if (type != "object" || !!v["length"].isUndefined())
            throw std::invalid_argument("Expected a numeric array");
        const auto n = v["length"].as<uint32_t>();
        for (uint32_t i = 0; i < n; ++i)
            self(self, v[i]);
    };
    visit(visit, input);
    return out;
}

val array(const std::vector<double> &v) { return val::array(v); }
val array(const std::vector<size_t> &v)
{
    std::vector<double> out(v.begin(), v.end());
    return val::array(out);
}
val array(const std::vector<intptr_t> &v)
{
    std::vector<double> out(v.begin(), v.end());
    return val::array(out);
}
val array(const std::vector<uint64_t> &v)
{
    std::vector<double> out(v.begin(), v.end());
    return val::array(out);
}
val bbox(const std::array<double, 4> &b)
{
    return val::array(std::vector<double>(b.begin(), b.end()));
}

Node parse_geojson(const std::string &s) { return ns::json_input::parse(s); }

std::string bytes_to_string(const val &v)
{
    if (type_of(v) == "string")
        return v.as<std::string>();
    if (v.isNull() || type_of(v) != "object" || v["length"].isUndefined())
        throw std::invalid_argument("Expected a byte string or Uint8Array");
    std::string out(v["length"].as<uint32_t>(), '\0');
    copy_from_js(v, reinterpret_cast<uint8_t *>(out.data()), out.size());
    return out;
}
val bytes(const std::string &s)
{
    return copy_to_js("Uint8Array", reinterpret_cast<const uint8_t *>(s.data()),
                      s.size());
}

} // namespace

class WasmGeometry
{
    struct Step
    {
        Kind parent;
        size_t index;
    };
    std::shared_ptr<Node> root_;
    std::vector<Step> path_;

    Node *resolve() const
    {
        if (!root_)
            throw std::logic_error("Invalid geometry");
        Node *n = root_.get();
        for (auto step : path_) {
            auto *children = std::get_if<Node::Children>(&n->data);
            if (n->kind != step.parent || !children ||
                step.index >= children->size())
                throw std::logic_error("Invalid geometry view");
            n = &(*children)[step.index];
        }
        return n;
    }
    Node *mutable_node() { return resolve(); }
    const Node *node() const { return resolve(); }

    // A child change affects all enclosing measurements. Detach the
    // ancestors' caches only after validation and keep independent copies
    // on their old caches. The root object stays alive for existing views.
    template <class Edit> void edit_geometry(Edit edit)
    {
        edit(*resolve());
        Node *parent = root_.get();
        for (auto step : path_) {
            parent->cache.reset();
            parent = &std::get<Node::Children>(parent->data)[step.index];
        }
    }

  public:
    friend class WasmSTRtree;
    explicit WasmGeometry(std::shared_ptr<Node> root, std::vector<Step> path)
        : root_(std::move(root)), path_(std::move(path))
    {
    }

  private:
    void replace(Node n)
    {
        if (!path_.empty())
            n.validate_parent(path_.back().parent);
        edit_geometry([&](Node &current) { current = std::move(n); });
    }
    WasmGeometry result(Node n) const
    {
        return WasmGeometry(std::make_shared<Node>(std::move(n)), {});
    }
    static ns::GeoJSON geo(const Node &n)
    {
        ns::GeoJSON g;
        g.node = n;
        g.kind = n.is_feature_like() ? 0 : 1;
        return g;
    }
    static Node node_of(const WasmGeometry &g) { return *g.node(); }

  public:
    WasmGeometry() : root_(std::make_shared<Node>(Json::null())) {}
    explicit WasmGeometry(const std::string &json)
        : root_(std::make_shared<Node>(parse_geojson(json)))
    {
    }

    static WasmGeometry from_json(const std::string &json)
    {
        return WasmGeometry(json);
    }
    static WasmGeometry from_wkt(const std::string &wkt)
    {
        return WasmGeometry(std::make_shared<Node>(ns::from_wkt(wkt)), {});
    }
    static WasmGeometry parse_wkb(const val &data)
    {
        auto s = bytes_to_string(data);
        return WasmGeometry(std::make_shared<Node>(ns::from_wkb(s)), {});
    }

    WasmGeometry copy() const { return result(*node()); }
    std::string type() const
    {
        const auto &n = *node();
        return n.kind == Kind::FeatureCollection ? "FeatureCollection"
                                                 : ns::geom_type(n);
    }
    bool is_empty() const
    {
        const auto &n = *node();
        return n.kind == Kind::FeatureCollection
                   ? std::get<Node::Children>(n.data).empty()
                   : ns::is_empty(n);
    }
    bool is_valid() const { return ns::is_valid(*node()); }
    bool is_simple() const { return ns::is_simple(*node()); }
    bool is_closed() const { return ns::is_closed(*node()); }
    bool is_ccw() const { return ns::is_ccw(*node()); }
    bool is_ring() const { return ns::is_ring(*node()); }
    bool is_feature() const { return node()->kind == Kind::Feature; }
    bool is_collection() const
    {
        return node()->kind == Kind::GeometryCollection ||
               node()->kind == Kind::FeatureCollection;
    }
    bool has_z() const { return ns::xyz(*node()); }
    int coordinate_dimension() const
    {
        const auto &n = *node();
        if (n.kind == Kind::FeatureCollection)
            return ns::xyz(n) ? 3 : 2;
        return ns::get_coordinate_dimension(n);
    }
    int type_id() const { return ns::get_type_id(*node()); }
    int dimensions() const { return ns::get_dimensions(*node()); }
    size_t num_coordinates() const { return ns::get_num_coordinates(*node()); }
    size_t num_geometries() const
    {
        const auto &n = *node();
        if (auto children = std::get_if<Node::Children>(&n.data))
            return children->size();
        return ns::get_num_geometries(n);
    }
    int num_points() const { return ns::get_num_points(*node()); }
    int num_interior_rings() const
    {
        return ns::get_num_interior_rings(*node());
    }
    double x() const { return ns::get_x(*node()); }
    double y() const { return ns::get_y(*node()); }
    double z() const { return ns::get_z(*node()); }
    double area() const { return ns::area(*node()); }
    double length() const { return ns::length(*node()); }
    std::string wkt(int precision = 6, bool trim = true) const
    {
        return ns::to_wkt(*node(), precision, trim);
    }
    std::string json() const { return ns::geometry_json(*node()); }
    val geojson() const { return to_js(node()->value()); }
    val coordinates() const
    {
        auto value = node()->value();
        if (!value.contains("coordinates"))
            return val::null();
        return to_js(value.at("coordinates"));
    }
    val as_array() const
    {
        auto data = ns::coordinates3(*node());
        return copy_to_js("Float64Array", data.data(), data.size());
    }
    val bounds() const { return bbox(ns::bounds(*node())); }
    WasmGeometry centroid() const { return result(ns::centroid(*node())); }
    WasmGeometry convex_hull() const
    {
        return result(ns::convex_hull(*node()));
    }
    WasmGeometry envelope() const { return result(ns::envelope(*node())); }
    WasmGeometry boundary() const { return result(ns::boundary(*node())); }
    WasmGeometry extract_unique_points() const
    {
        return result(ns::extract_unique_points(*node()));
    }
    WasmGeometry point_on_surface() const
    {
        return result(ns::point_on_surface(*node()));
    }
    WasmGeometry representative_point() const { return point_on_surface(); }
    WasmGeometry exterior() const
    {
        return result(ns::get_exterior_ring(*node()));
    }
    WasmGeometry interior(size_t i) const
    {
        return result(ns::get_interior_ring(*node(), int(i)));
    }
    WasmGeometry child(size_t i) const
    {
        const auto &n = *node();
        auto children = std::get_if<Node::Children>(&n.data);
        if (!children)
            return result(ns::get_geometry(n, int(i)));
        if (i >= children->size())
            throw std::out_of_range("Geometry index out of range");
        auto path = path_;
        path.push_back({n.kind, i});
        return WasmGeometry(root_, std::move(path));
    }
    WasmGeometry geometry() const
    {
        if (node()->kind != Kind::Feature)
            throw std::invalid_argument("Expected a Feature");
        return child(0);
    }
    WasmGeometry point(size_t i) const
    {
        return result(ns::get_point(*node(), int(i)));
    }
    WasmGeometry reverse() const { return result(ns::reverse(*node())); }
    WasmGeometry force_2d() const { return result(ns::force_2d(*node())); }
    WasmGeometry force_3d(double v = 0) const
    {
        return result(ns::force_3d(*node(), v));
    }
    WasmGeometry normalize() const { return result(ns::normalize(*node())); }
    WasmGeometry set_precision(double step,
                               const std::string &mode = "valid_output") const
    {
        return result(ns::set_precision(*node(), step, mode));
    }
    WasmGeometry orient_polygons(bool clockwise = false) const
    {
        return result(ns::orient_polygons(*node(), clockwise));
    }
    WasmGeometry segmentize(double max_segment_length) const
    {
        return result(ns::segmentize(*node(), max_segment_length));
    }
    WasmGeometry simplify(double tolerance, bool preserve = true) const
    {
        return result(ns::simplify(*node(), tolerance, preserve));
    }
    WasmGeometry remove_repeated_points(double tolerance = 0) const
    {
        return result(ns::remove_repeated_points(*node(), tolerance));
    }
    WasmGeometry buffer(double distance, int quad_segs = 16, int cap_style = 1,
                        int join_style = 1, double mitre_limit = 5,
                        bool single_sided = false) const
    {
        return result(ns::buffer(*node(), distance, quad_segs, cap_style,
                                 join_style, mitre_limit, single_sided));
    }
    WasmGeometry line_interpolate_point(double distance,
                                        bool normalized = false) const
    {
        return result(
            ns::line_interpolate_point(*node(), distance, normalized));
    }
    double line_locate_point(const WasmGeometry &other,
                             bool normalized = false) const
    {
        return ns::line_locate_point(*node(), *other.node(), normalized);
    }
    WasmGeometry minimum_rotated_rectangle() const
    {
        return result(ns::minimum_rotated_rectangle(*node()));
    }
    WasmGeometry minimum_width() const
    {
        return result(ns::minimum_width(*node()));
    }
    WasmGeometry minimum_clearance_line() const
    {
        return result(ns::minimum_clearance_line(*node()));
    }
    double minimum_clearance() const { return ns::minimum_clearance(*node()); }
    double minimum_bounding_radius() const
    {
        return ns::minimum_bounding_radius(*node());
    }
    WasmGeometry minimum_bounding_circle() const
    {
        return result(ns::minimum_bounding_circle(*node()));
    }
    std::string is_valid_reason() const { return ns::is_valid_reason(*node()); }
    double precision() const { return ns::get_precision(*node()); }

    double distance(const WasmGeometry &other) const
    {
        return ns::distance(*node(), *other.node());
    }
    bool intersects(const WasmGeometry &other) const
    {
        return ns::intersects(*node(), *other.node());
    }
    bool disjoint(const WasmGeometry &other) const
    {
        return ns::disjoint(*node(), *other.node());
    }
    bool contains(const WasmGeometry &other) const
    {
        return ns::contains(*node(), *other.node());
    }
    bool within(const WasmGeometry &other) const
    {
        return ns::within(*node(), *other.node());
    }
    bool covers(const WasmGeometry &other) const
    {
        return ns::covers(*node(), *other.node());
    }
    bool covered_by(const WasmGeometry &other) const
    {
        return ns::covered_by(*node(), *other.node());
    }
    bool equals(const WasmGeometry &other) const
    {
        return ns::equals(*node(), *other.node());
    }
    bool equals_identical(const WasmGeometry &other) const
    {
        return ns::equals_identical(*node(), *other.node());
    }
    bool equals_exact(const WasmGeometry &other, double tolerance = 0,
                      bool normalize = false) const
    {
        if (normalize)
            return ns::exact(ns::normalize(*node()),
                             ns::normalize(*other.node()), tolerance);
        return ns::exact(*node(), *other.node(), tolerance);
    }
    bool dwithin(const WasmGeometry &other, double distance) const
    {
        return ns::dwithin(*node(), *other.node(), distance);
    }
    bool touches(const WasmGeometry &other) const
    {
        return ns::touches(*node(), *other.node());
    }
    bool crosses(const WasmGeometry &other) const
    {
        return ns::crosses(*node(), *other.node());
    }
    bool overlaps(const WasmGeometry &other) const
    {
        return ns::overlaps(*node(), *other.node());
    }
    bool contains_properly(const WasmGeometry &other) const
    {
        return ns::contains_properly(*node(), *other.node());
    }
    std::string relate(const WasmGeometry &other) const
    {
        return ns::relate(*node(), *other.node());
    }
    bool relate_pattern(const WasmGeometry &other,
                        const std::string &mask) const
    {
        return ns::matches(ns::relate(*node(), *other.node()), mask);
    }
    double hausdorff_distance(const WasmGeometry &other) const
    {
        return ns::hausdorff_distance(*node(), *other.node());
    }
    double frechet_distance(const WasmGeometry &other) const
    {
        return ns::frechet_distance(*node(), *other.node());
    }
    WasmGeometry intersection(const WasmGeometry &other) const
    {
        return result(ns::intersection(*node(), *other.node()));
    }
    WasmGeometry union_(const WasmGeometry &other) const
    {
        return result(ns::union_(*node(), *other.node()));
    }
    WasmGeometry difference(const WasmGeometry &other) const
    {
        return result(ns::difference(*node(), *other.node()));
    }
    WasmGeometry symmetric_difference(const WasmGeometry &other) const
    {
        return result(ns::symmetric_difference(*node(), *other.node()));
    }
    WasmGeometry shortest_line(const WasmGeometry &other) const
    {
        return result(ns::shortest_line(*node(), *other.node()));
    }
    WasmGeometry line_merge(bool directed = false) const
    {
        return result(ns::line_merge(*node(), directed));
    }
    WasmGeometry offset_curve(double distance, int quad_segs = 16,
                              const std::string &join_style = "round",
                              double mitre_limit = 5) const
    {
        return result(ns::offset_curve(*node(), distance, quad_segs, join_style,
                                       mitre_limit));
    }
    WasmGeometry split(const WasmGeometry &cutter) const
    {
        return result(ns::split(*node(), *cutter.node()));
    }
    WasmGeometry shared_paths(const WasmGeometry &other) const
    {
        return result(ns::shared_paths(*node(), *other.node()));
    }
    WasmGeometry snap(const WasmGeometry &reference, double tolerance) const
    {
        return result(ns::snap(*node(), *reference.node(), tolerance));
    }
    WasmGeometry make_valid() const { return result(ns::make_valid(*node())); }
    WasmGeometry build_area() const { return result(ns::build_area(*node())); }
    WasmGeometry maximum_inscribed_circle(double tolerance = -1) const
    {
        std::optional<double> t;
        if (tolerance >= 0)
            t = tolerance;
        return result(ns::maximum_inscribed_circle(*node(), t));
    }
    WasmGeometry delaunay_triangles(double tolerance = 0,
                                    bool only_edges = false) const
    {
        return result(ns::delaunay_triangles(*node(), tolerance, only_edges));
    }
    WasmGeometry constrained_delaunay_triangles() const
    {
        return result(ns::constrained_delaunay_triangles(*node()));
    }
    WasmGeometry voronoi_polygons(double tolerance = 0, bool only_edges = false,
                                  bool ordered = false) const
    {
        return result(ns::voronoi_polygons(*node(), tolerance, nullptr,
                                           only_edges, ordered));
    }
    WasmGeometry voronoi_polygons_to(const WasmGeometry &extent,
                                     double tolerance = 0,
                                     bool only_edges = false,
                                     bool ordered = false) const
    {
        return result(ns::voronoi_polygons(*node(), tolerance, extent.node(),
                                           only_edges, ordered));
    }

    val custom_properties() const { return to_js(node()->custom_properties()); }
    val property(const std::string &key) const
    {
        if (node()->kind != Kind::Feature)
            return val::null();
        const auto &fields = node()->fields;
        if (!fields.contains("properties") ||
            !fields.at("properties").is_object() ||
            !fields.at("properties").contains(key))
            return val::null();
        return to_js(fields.at("properties").at(key));
    }
    val properties() const
    {
        if (node()->kind != Kind::Feature ||
            !node()->fields.contains("properties") ||
            node()->fields.at("properties").is_null())
            return val::null();
        return to_js(node()->fields.at("properties"));
    }
    val id() const
    {
        if (node()->kind != Kind::Feature || !node()->fields.contains("id"))
            return val::null();
        return to_js(node()->fields.at("id"));
    }
    void set_property(const std::string &key, const val &value)
    {
        auto converted = from_js(value);
        if (node()->kind != Kind::Feature)
            throw std::invalid_argument("Expected a Feature");
        auto &props = mutable_node()->fields["properties"];
        if (converted.is_null()) {
            if (props.is_object())
                props.erase(key);
        } else {
            if (!props.is_object())
                props = Json();
            props[key] = std::move(converted);
        }
    }
    void set_properties(const val &value)
    {
        auto p = from_js(value);
        if (node()->kind != Kind::Feature)
            throw std::invalid_argument("Expected a Feature");
        if (!p.is_object() && !p.is_null())
            throw std::invalid_argument(
                "Expected an object or null properties");
        mutable_node()->fields["properties"] = std::move(p);
    }
    void set_id(const val &value)
    {
        auto converted = from_js(value);
        if (node()->kind != Kind::Feature)
            throw std::invalid_argument("Expected a Feature");
        mutable_node()->fields["id"] = std::move(converted);
    }
    void set_custom_property(const std::string &key, const val &value)
    {
        auto converted = from_js(value);
        if (node()->reserved(key))
            throw std::invalid_argument("Reserved GeoJSON key");
        if (converted.is_null()) {
            if (!mutable_node()->fields.is_null())
                mutable_node()->fields.erase(key);
        } else
            mutable_node()->writable_fields()[key] = std::move(converted);
    }
    void set_custom_properties(const val &value)
    {
        auto properties = from_js(value);
        mutable_node()->set_custom_properties(properties, false);
    }
    void set_coordinates(const val &input, int dim = 0)
    {
        auto data = numbers(input);
        if (dim == 0) {
            const auto count = ns::get_num_coordinates(*node());
            const auto current = coordinate_dimension();
            if ((current == 2 || current == 3) &&
                data.size() == count * size_t(current))
                dim = current;
            else if (count && data.size() == count * 3)
                dim = 3;
            else if (count && data.size() == count * 2)
                dim = 2;
            else
                throw std::invalid_argument(
                    "Expected a flat XY or XYZ coordinate array");
        }
        if ((dim != 2 && dim != 3) || data.size() % dim)
            throw std::invalid_argument("Invalid coordinate shape");
        edit_geometry([&](Node &current) {
            ns::set_coordinate_buffer(current, data.data(), data.size() / dim,
                                      dim);
        });
    }
    void affine(const val &matrix)
    {
        auto a = numbers(matrix);
        if (a.size() != 16)
            throw std::invalid_argument("Expected a 4x4 affine matrix");
        Eigen::Map<const Eigen::Matrix<double, 4, 4, Eigen::RowMajor>> m(
            a.data());
        auto g = geo(*node());
        g.affine(m);
        replace(std::move(g.node));
    }
    std::string to_msgpack() const { return ns::msgpack_bytes(*node()); }
    val to_msgpack_bytes() const { return bytes(to_msgpack()); }
    void from_msgpack(const val &data)
    {
        replace(ns::read_msgpack(bytes_to_string(data)));
    }
    val to_geobuf(int precision = 8, bool only_xy = false,
                  int round_z = -1) const
    {
        std::optional<int> z;
        if (round_z >= 0)
            z = round_z;
        return bytes(ns::Codec().encode(
            *node(), !only_xy && ns::xyz(*node()) ? 3 : 2, precision, z));
    }
    void from_geobuf(const val &data)
    {
        const auto s = bytes_to_string(data);
        replace(ns::Codec().decode(s.data(), s.size()));
    }
    val to_wkb(int dim = 3, int order = -1, bool include_srid = false) const
    {
        return bytes(ns::to_wkb(*node(), dim, order, include_srid));
    }
    void read_wkb(const val &data)
    {
        replace(ns::from_wkb(bytes_to_string(data)));
    }
    std::string to_polyline(int precision = 5, int z_precision = -1) const
    {
        std::optional<int> z;
        if (z_precision >= 0)
            z = z_precision;
        return ns::to_polyline(*node(), precision, z);
    }
    static WasmGeometry from_polyline(const std::string &s, int precision = 5,
                                      int z_precision = -1)
    {
        std::optional<int> z;
        if (z_precision >= 0)
            z = z_precision;
        return WasmGeometry(
            std::make_shared<Node>(ns::from_polyline(s, precision, z)), {});
    }
    void load(const std::string &)
    {
        throw std::logic_error(
            "File I/O is unavailable in browser WASM. Use bytes methods.");
    }
};

class Flatbush
{
    ns::extras::Flatbush tree_;
    static ns::extras::Box box_from(const val &v)
    {
        auto a = numbers(v);
        if (a.size() != 2 && a.size() != 4)
            throw std::invalid_argument(
                "Expected (x,y) or (minX,minY,maxX,maxY)");
        return {a[0], a[1], a.size() == 2 ? a[0] : a[2],
                a.size() == 2 ? a[1] : a[3], 0};
    }

  public:
    Flatbush(size_t count, int node_size = 16) : tree_(count, node_size) {}
    size_t size() const { return tree_.count(); }
    size_t num_items() const { return tree_.capacity(); }
    int node_size() const { return tree_.node_size(); }
    bool finished() const { return tree_.finished(); }
    val bounds() const
    {
        auto e = tree_.extent();
        return val::array(std::vector<double>{e.minX, e.minY, e.maxX, e.maxY});
    }
    size_t add(const val &v) { return tree_.add(box_from(v)); }
    size_t add_xy(double x, double y, double max_x = NAN, double max_y = NAN)
    {
        return tree_.add({x, y, std::isnan(max_x) ? x : max_x,
                          std::isnan(max_y) ? y : max_y, 0});
    }
    val add_all(const val &v)
    {
        auto a = v["length"].as<uint32_t>();
        std::vector<ns::extras::Box> boxes;
        boxes.reserve(a);
        for (uint32_t i = 0; i < a; ++i)
            boxes.push_back(box_from(v[i]));
        const auto first = tree_.count();
        tree_.add_all(std::move(boxes));
        std::vector<uint64_t> ids(tree_.count() - first);
        for (size_t i = 0; i < ids.size(); ++i)
            ids[i] = first + i;
        return array(ids);
    }
    Flatbush &finish()
    {
        tree_.finish();
        return *this;
    }
    Flatbush &trim()
    {
        tree_.trim();
        return *this;
    }
    val search(const val &v) const { return array(tree_.search(box_from(v))); }
    bool collides(const val &v) const { return tree_.collides(box_from(v)); }
    val neighbors(double x, double y, size_t max_results = SIZE_MAX,
                  double max_distance = INFINITY) const
    {
        return array(tree_.neighbors(x, y, max_results, max_distance));
    }
    val search_batch(const val &v) const
    {
        std::vector<ns::extras::Box> q;
        auto n = v["length"].as<uint32_t>();
        q.reserve(n);
        for (uint32_t i = 0; i < n; ++i)
            q.push_back(box_from(v[i]));
        auto hit = tree_.search_batch(q);
        val out = val::object();
        out.set("ids", array(hit.ids));
        out.set("offsets", array(hit.offsets));
        return out;
    }
    val data() const { return bytes(tree_.data()); }
    static std::unique_ptr<Flatbush> from_bytes(const val &v, size_t offset = 0)
    {
        auto s = bytes_to_string(v);
        return std::unique_ptr<Flatbush>(
            new Flatbush(ns::extras::Flatbush::from_bytes(s, offset)));
    }

  private:
    explicit Flatbush(ns::extras::Flatbush tree) : tree_(std::move(tree)) {}
};

class WasmSTRtree
{
    std::unique_ptr<ns::STRtree> tree_;

    static Node parse_input(const val &value)
    {
        if (type_of(value) == "string")
            return parse_geojson(value.as<std::string>());
        if (type_of(value) == "object" && !value["toJSON"].isUndefined())
            return parse_geojson(value.call<val>("toJSON").as<std::string>());
        const auto text = val::global("JSON").call<val>("stringify", value);
        return parse_geojson(text.as<std::string>());
    }

  public:
    explicit WasmSTRtree(const val &values, int capacity = 10)
    {
        if (values.isNull() || values.isUndefined() ||
            values["length"].isUndefined())
            throw std::invalid_argument("Expected an array of geometries");
        const auto n = values["length"].as<uint32_t>();
        // Pin source handles only during construction. STRtree owns the
        // snapshot, including the compact point and segment representations.
        auto geometry = val::module_property("Geometry");
        std::vector<WasmGeometry> sources;
        sources.reserve(n);
        ns::Inputs inputs;
        inputs.reserve(n);
        for (uint32_t i = 0; i < n; ++i) {
            auto value = values[i];
            if (value.instanceof(geometry))
                sources.push_back(value.as<WasmGeometry>());
            else
                sources.emplace_back(std::make_shared<Node>(parse_input(value)),
                                     std::vector<WasmGeometry::Step>{});
            inputs.push_back(sources.back().node());
        }
        tree_ = std::make_unique<ns::STRtree>(inputs, capacity);
    }
    size_t size() const { return tree_->size(); }
    size_t input_size() const { return tree_->input_size(); }
    WasmGeometry geometry_at(size_t i) const
    {
        return WasmGeometry(std::make_shared<Node>(tree_->geometry_at(i)), {});
    }
    val query(const WasmGeometry &geometry, const std::string &predicate = "",
              double distance = 0) const
    {
        return array(tree_->query(*geometry.node(), predicate, distance));
    }
    val nearest(const WasmGeometry &geometry) const
    {
        auto hits = tree_->nearest(*geometry.node(), INFINITY, false, false);
        if (hits.empty())
            return val::null();
        return val(static_cast<double>(hits.front().first));
    }
    val query_nearest(const WasmGeometry &geometry,
                      double max_distance = INFINITY,
                      bool return_distance = false, bool exclusive = false,
                      bool all_matches = true) const
    {
        auto hits = tree_->nearest(*geometry.node(), max_distance, exclusive,
                                   all_matches);
        std::vector<size_t> ids;
        std::vector<double> distances;
        ids.reserve(hits.size());
        distances.reserve(hits.size());
        for (auto [id, d] : hits) {
            ids.push_back(id);
            distances.push_back(d);
        }
        if (!return_distance)
            return array(ids);
        val result = val::object();
        result.set("ids", array(ids));
        result.set("distances", array(distances));
        return result;
    }
};

class RBush
{
    ns::extras::RBush tree_;
    static ns::extras::Box box_from(const val &v)
    {
        auto a = numbers(v);
        if (a.size() != 2 && a.size() != 4)
            throw std::invalid_argument(
                "Expected (x,y) or (minX,minY,maxX,maxY)");
        return {a[0], a[1], a.size() == 2 ? a[0] : a[2],
                a.size() == 2 ? a[1] : a[3], 0};
    }

  public:
    explicit RBush(int max_entries = 9) : tree_(max_entries) {}
    size_t size() const { return tree_.count(); }
    int max_entries() const { return tree_.node_size(); }
    uint64_t insert(const val &v) { return tree_.insert(box_from(v)); }
    val load(const val &v)
    {
        std::vector<ns::extras::Box> boxes;
        auto n = v["length"].as<uint32_t>();
        boxes.reserve(n);
        for (uint32_t i = 0; i < n; ++i)
            boxes.push_back(box_from(v[i]));
        const auto first = tree_.load(boxes);
        std::vector<uint64_t> ids(n);
        for (size_t i = 0; i < n; ++i)
            ids[i] = first + i;
        return array(ids);
    }
    bool remove(uint64_t id) { return tree_.remove(id); }
    void clear() { tree_.clear(); }
    val search(const val &v) const { return array(tree_.search(box_from(v))); }
    bool collides(const val &v) const { return tree_.collides(box_from(v)); }
    val neighbors(double x, double y, size_t max_results = SIZE_MAX,
                  double max_distance = INFINITY) const
    {
        return array(tree_.neighbors(x, y, max_results, max_distance));
    }
};

namespace extras
{
using namespace ns::extras;

size_t row_dimension(const val &input, size_t total)
{
    const auto n = input["length"];
    if (!n.isUndefined() && n.as<uint32_t>() > 0) {
        const auto first = input[0];
        if (!first.isUndefined() && !first["length"].isUndefined()) {
            const auto dim = first["length"].as<uint32_t>();
            if (dim == 2 || dim == 3)
                return dim;
        }
    }
    if (total % 3 == 0)
        return 3;
    if (total % 2 == 0)
        return 2;
    throw std::invalid_argument(
        "Expected an N by 2 or N by 3 coordinate array");
}

Position anchor(const val &value)
{
    if (type_of(value) == "object" && !value["x"].isUndefined())
        return {value.call<double>("x"), value.call<double>("y"),
                value.call<double>("z")};
    auto a = numbers(value);
    if (a.size() != 2 && a.size() != 3)
        throw std::invalid_argument("Expected an XY or XYZ anchor");
    return {a[0], a[1], a.size() == 3 ? a[2] : 0};
}

template <class Op> val transform_coordinate_rows(const val &input, Op op)
{
    auto data = numbers(input);
    const auto dim = row_dimension(input, data.size());
    if (data.size() % dim)
        throw std::invalid_argument(
            "Expected an N by 2 or N by 3 coordinate array");
    ns::extras::convert_coordinates(data.data(), data.size() / dim, dim, op);
    return array(data);
}

val transform_rows(
    const val &input,
    const std::function<Eigen::Vector3d(const Eigen::Vector3d &)> &fn)
{
    auto a = numbers(input);
    if (a.size() % 3)
        throw std::invalid_argument("Expected an N by 3 coordinate array");
    std::vector<double> out(a.size());
    for (size_t i = 0; i < a.size(); i += 3) {
        Eigen::Vector3d p(a[i], a[i + 1], a[i + 2]);
        auto q = fn(p);
        out[i] = q.x();
        out[i + 1] = q.y();
        out[i + 2] = q.z();
    }
    return array(out);
}

val lla2ecef(double lon, double lat, double alt)
{
    auto p = ns::extras::lla2ecef(lon, lat, alt);
    return array(std::vector<double>{p.x(), p.y(), p.z()});
}
val ecef2lla(double x, double y, double z)
{
    auto p = ns::extras::ecef2lla(x, y, z);
    return array(std::vector<double>{p.x(), p.y(), p.z()});
}
val lla2ecef_rows(const val &v)
{
    auto a = numbers(v);
    if (a.size() % 3)
        throw std::invalid_argument("Expected an N by 3 coordinate array");
    std::vector<double> out(a.size());
    for (size_t i = 0; i < a.size(); i += 3) {
        auto p = ns::extras::lla2ecef(a[i], a[i + 1], a[i + 2]);
        out[i] = p.x();
        out[i + 1] = p.y();
        out[i + 2] = p.z();
    }
    return array(out);
}
val ecef2lla_rows(const val &v)
{
    auto a = numbers(v);
    if (a.size() % 3)
        throw std::invalid_argument("Expected an N by 3 coordinate array");
    std::vector<double> out(a.size());
    for (size_t i = 0; i < a.size(); i += 3) {
        auto p = ns::extras::ecef2lla(a[i], a[i + 1], a[i + 2]);
        out[i] = p.x();
        out[i + 1] = p.y();
        out[i + 2] = p.z();
    }
    return array(out);
}
val wgs84_to_gcj02_rows(const val &v)
{
    auto a = numbers(v);
    if (a.size() % 3)
        throw std::invalid_argument("Expected an N by 3 coordinate array");
    std::vector<double> out(a.size());
    for (size_t i = 0; i < a.size(); i += 3) {
        auto p = ns::extras::wgs84_to_gcj02(Position(a[i], a[i + 1], a[i + 2]));
        out[i] = p.x;
        out[i + 1] = p.y;
        out[i + 2] = p.z;
    }
    return array(out);
}
val gcj02_to_wgs84_rows(const val &v)
{
    auto a = numbers(v);
    if (a.size() % 3)
        throw std::invalid_argument("Expected an N by 3 coordinate array");
    std::vector<double> out(a.size());
    for (size_t i = 0; i < a.size(); i += 3) {
        auto p = ns::extras::gcj02_to_wgs84(Position(a[i], a[i + 1], a[i + 2]));
        out[i] = p.x;
        out[i + 1] = p.y;
        out[i + 2] = p.z;
    }
    return array(out);
}
val lla2enu_cheap_rows(const val &v, const val &origin)
{
    std::optional<Position> base;
    if (!origin.isNull() && !origin.isUndefined())
        base = anchor(origin);
    return transform_coordinate_rows(v, ns::extras::lla2enu_cheap(base));
}
val enu2lla_cheap_rows(const val &v, const val &origin)
{
    return transform_coordinate_rows(v,
                                     ns::extras::enu2lla_cheap(anchor(origin)));
}
val convex_hull_indexes(const val &v, bool include_colinear = false,
                        bool order_only = false)
{
    auto a = numbers(v);
    if (a.size() % 2)
        throw std::invalid_argument("Expected an N by 2 point array");
    ns::extras::hull::Points points;
    for (size_t i = 0; i < a.size(); i += 2)
        points.push_back({a[i], a[i + 1]});
    auto ids = ns::extras::hull::convex_hull_indexes(points, include_colinear,
                                                     order_only);
    std::vector<size_t> out(ids.begin(), ids.end());
    return array(out);
}
val concave_hull_indexes(const val &v, double concavity = 2,
                         double length_threshold = 0, bool is_wgs84 = false)
{
    auto a = numbers(v);
    if (a.size() % 2)
        throw std::invalid_argument("Expected an N by 2 point array");
    ns::extras::hull::Points points;
    for (size_t i = 0; i < a.size(); i += 2)
        points.push_back({a[i], a[i + 1]});
    auto ids = ns::extras::hull::concave_hull_indexes(points, concavity,
                                                      length_threshold, {});
    std::vector<size_t> out(ids.begin(), ids.end());
    return array(out);
}
val densify_polyline(const val &v, double gap)
{
    auto a = numbers(v);
    size_t dim = 2;
    const auto n = v["length"];
    if (!n.isUndefined() && n.as<uint32_t>() > 0) {
        const auto first = v[0];
        if (!first.isUndefined() && !first["length"].isUndefined()) {
            const auto row_dim = first["length"].as<uint32_t>();
            if (row_dim == 2 || row_dim == 3)
                dim = row_dim;
        }
    }
    if (a.size() % dim)
        throw std::invalid_argument("Expected an N by 2 or N by 3 polyline");
    Eigen::Map<const Coordinates> coords(a.data(), a.size() / dim, dim);
    auto out = ns::extras::densify_polyline(coords, gap);
    std::vector<double> result(static_cast<size_t>(out.rows()) * dim);
    for (size_t i = 0; i < static_cast<size_t>(out.rows()); ++i)
        for (size_t j = 0; j < dim; ++j)
            result[dim * i + j] = out(i, j);
    return array(result);
}
} // namespace extras

WasmGeometry make_box(double xmin, double ymin, double xmax, double ymax,
                      bool ccw = true)
{
    return WasmGeometry(
        std::make_shared<Node>(ns::box(xmin, ymin, xmax, ymax, ccw)), {});
}
WasmGeometry polygonize(const val &geometries)
{
    std::vector<Node> values;
    const auto n = geometries["length"].as<uint32_t>();
    values.reserve(n);
    for (uint32_t i = 0; i < n; ++i)
        values.push_back(
            parse_geojson(geometries[i].call<val>("toJSON").as<std::string>()));
    ns::Inputs inputs;
    inputs.reserve(values.size());
    for (const auto &g : values)
        inputs.push_back(&g);
    return WasmGeometry(std::make_shared<Node>(ns::polygonize(inputs)), {});
}

} // namespace wasm

EMSCRIPTEN_BINDINGS(notshapely)
{
    using namespace wasm;
    emscripten::class_<WasmGeometry>("Geometry")
        .constructor<>()
        .constructor<std::string>()
        .class_function("fromJSON", &WasmGeometry::from_json)
        .class_function("fromWKT", &WasmGeometry::from_wkt)
        .class_function("fromWKB", &WasmGeometry::parse_wkb)
        .class_function("fromPolyline", &WasmGeometry::from_polyline)
        .function("copy", &WasmGeometry::copy)
        .function("type", &WasmGeometry::type)
        .function("isEmpty", &WasmGeometry::is_empty)
        .function("isValid", &WasmGeometry::is_valid)
        .function("isSimple", &WasmGeometry::is_simple)
        .function("isClosed", &WasmGeometry::is_closed)
        .function("isCCW", &WasmGeometry::is_ccw)
        .function("isRing", &WasmGeometry::is_ring)
        .function("isFeature", &WasmGeometry::is_feature)
        .function("isCollection", &WasmGeometry::is_collection)
        .function("hasZ", &WasmGeometry::has_z)
        .function("coordinateDimension", &WasmGeometry::coordinate_dimension)
        .function("typeId", &WasmGeometry::type_id)
        .function("dimensions", &WasmGeometry::dimensions)
        .function("numCoordinates", &WasmGeometry::num_coordinates)
        .function("numGeometries", &WasmGeometry::num_geometries)
        .function("numPoints", &WasmGeometry::num_points)
        .function("numInteriorRings", &WasmGeometry::num_interior_rings)
        .function("x", &WasmGeometry::x)
        .function("y", &WasmGeometry::y)
        .function("z", &WasmGeometry::z)
        .function("area", &WasmGeometry::area)
        .function("length", &WasmGeometry::length)
        .function("bounds", &WasmGeometry::bounds)
        .function("centroid", &WasmGeometry::centroid)
        .function("convexHull", &WasmGeometry::convex_hull)
        .function("envelope", &WasmGeometry::envelope)
        .function("boundary", &WasmGeometry::boundary)
        .function("extractUniquePoints", &WasmGeometry::extract_unique_points)
        .function("pointOnSurface", &WasmGeometry::point_on_surface)
        .function("representativePoint", &WasmGeometry::representative_point)
        .function("exterior", &WasmGeometry::exterior)
        .function("interior", &WasmGeometry::interior)
        .function("child", &WasmGeometry::child)
        .function("geometry", &WasmGeometry::geometry)
        .function("point", &WasmGeometry::point)
        .function("reverse", &WasmGeometry::reverse)
        .function("force2D", &WasmGeometry::force_2d)
        .function("force3D", &WasmGeometry::force_3d)
        .function("normalize", &WasmGeometry::normalize)
        .function("setPrecision", &WasmGeometry::set_precision)
        .function("orientPolygons", &WasmGeometry::orient_polygons)
        .function("segmentize", &WasmGeometry::segmentize)
        .function("simplify", &WasmGeometry::simplify)
        .function("removeRepeatedPoints", &WasmGeometry::remove_repeated_points)
        .function("buffer", &WasmGeometry::buffer)
        .function("lineInterpolatePoint", &WasmGeometry::line_interpolate_point)
        .function("lineLocatePoint", &WasmGeometry::line_locate_point)
        .function("minimumRotatedRectangle",
                  &WasmGeometry::minimum_rotated_rectangle)
        .function("minimumWidth", &WasmGeometry::minimum_width)
        .function("minimumClearanceLine", &WasmGeometry::minimum_clearance_line)
        .function("minimumClearance", &WasmGeometry::minimum_clearance)
        .function("minimumBoundingRadius",
                  &WasmGeometry::minimum_bounding_radius)
        .function("minimumBoundingCircle",
                  &WasmGeometry::minimum_bounding_circle)
        .function("isValidReason", &WasmGeometry::is_valid_reason)
        .function("precision", &WasmGeometry::precision)
        .function("distance", &WasmGeometry::distance)
        .function("intersects", &WasmGeometry::intersects)
        .function("disjoint", &WasmGeometry::disjoint)
        .function("contains", &WasmGeometry::contains)
        .function("within", &WasmGeometry::within)
        .function("covers", &WasmGeometry::covers)
        .function("coveredBy", &WasmGeometry::covered_by)
        .function("equals", &WasmGeometry::equals)
        .function("equalsIdentical", &WasmGeometry::equals_identical)
        .function("equalsExact", &WasmGeometry::equals_exact)
        .function("dwithin", &WasmGeometry::dwithin)
        .function("touches", &WasmGeometry::touches)
        .function("crosses", &WasmGeometry::crosses)
        .function("overlaps", &WasmGeometry::overlaps)
        .function("containsProperly", &WasmGeometry::contains_properly)
        .function("relate", &WasmGeometry::relate)
        .function("relatePattern", &WasmGeometry::relate_pattern)
        .function("hausdorffDistance", &WasmGeometry::hausdorff_distance)
        .function("frechetDistance", &WasmGeometry::frechet_distance)
        .function("intersection", &WasmGeometry::intersection)
        .function("union", &WasmGeometry::union_)
        .function("difference", &WasmGeometry::difference)
        .function("symmetricDifference", &WasmGeometry::symmetric_difference)
        .function("shortestLine", &WasmGeometry::shortest_line)
        .function("lineMerge", &WasmGeometry::line_merge)
        .function("offsetCurve", &WasmGeometry::offset_curve)
        .function("split", &WasmGeometry::split)
        .function("sharedPaths", &WasmGeometry::shared_paths)
        .function("snap", &WasmGeometry::snap)
        .function("makeValid", &WasmGeometry::make_valid)
        .function("buildArea", &WasmGeometry::build_area)
        .function("maximumInscribedCircle",
                  &WasmGeometry::maximum_inscribed_circle)
        .function("delaunayTriangles", &WasmGeometry::delaunay_triangles)
        .function("constrainedDelaunayTriangles",
                  &WasmGeometry::constrained_delaunay_triangles)
        .function("voronoiPolygons", &WasmGeometry::voronoi_polygons)
        .function("voronoiPolygonsTo", &WasmGeometry::voronoi_polygons_to)
        .function("toJSON", &WasmGeometry::json)
        .function("toGeoJSON", &WasmGeometry::geojson)
        .function("coordinates", &WasmGeometry::coordinates)
        .function("asArray", &WasmGeometry::as_array)
        .function("toWKT", &WasmGeometry::wkt)
        .function("toWKB", &WasmGeometry::to_wkb)
        .function("readWKB", &WasmGeometry::read_wkb)
        .function("toMsgpack", &WasmGeometry::to_msgpack)
        .function("toMsgpackBytes", &WasmGeometry::to_msgpack_bytes)
        .function("fromMsgpack", &WasmGeometry::from_msgpack)
        .function("toGeobuf", &WasmGeometry::to_geobuf)
        .function("fromGeobuf", &WasmGeometry::from_geobuf)
        .function("toPolyline", &WasmGeometry::to_polyline)
        .function("customProperties", &WasmGeometry::custom_properties)
        .function("property", &WasmGeometry::property)
        .function("properties", &WasmGeometry::properties)
        .function("id", &WasmGeometry::id)
        .function("setProperty", &WasmGeometry::set_property)
        .function("setProperties", &WasmGeometry::set_properties)
        .function("setId", &WasmGeometry::set_id)
        .function("setCustomProperty", &WasmGeometry::set_custom_property)
        .function("setCustomProperties", &WasmGeometry::set_custom_properties)
        .function("setCoordinates", &WasmGeometry::set_coordinates)
        .function("affine", &WasmGeometry::affine);

    emscripten::class_<Flatbush>("Flatbush")
        .constructor<size_t, int>()
        .function("size", &Flatbush::size)
        .function("numItems", &Flatbush::num_items)
        .function("nodeSize", &Flatbush::node_size)
        .function("finished", &Flatbush::finished)
        .function("bounds", &Flatbush::bounds)
        .function("add", &Flatbush::add)
        .function("addXY", &Flatbush::add_xy)
        .function("addAll", &Flatbush::add_all)
        .function("finish", &Flatbush::finish,
                  emscripten::return_value_policy::reference())
        .function("trim", &Flatbush::trim,
                  emscripten::return_value_policy::reference())
        .function("search", &Flatbush::search)
        .function("collides", &Flatbush::collides)
        .function("neighbors", &Flatbush::neighbors)
        .function("searchBatch", &Flatbush::search_batch)
        .function("data", &Flatbush::data)
        .class_function("fromBytes", &Flatbush::from_bytes,
                        emscripten::return_value_policy::take_ownership());

    emscripten::class_<WasmSTRtree>("STRtree")
        .constructor<val, int>()
        .function("size", &WasmSTRtree::size)
        .function("inputSize", &WasmSTRtree::input_size)
        .function("geometryAt", &WasmSTRtree::geometry_at)
        .function("query", &WasmSTRtree::query)
        .function("nearest", &WasmSTRtree::nearest)
        .function("queryNearest", &WasmSTRtree::query_nearest);

    emscripten::class_<RBush>("RBush")
        .constructor<int>()
        .function("size", &RBush::size)
        .function("maxEntries", &RBush::max_entries)
        .function("insert", &RBush::insert)
        .function("load", &RBush::load)
        .function("remove", &RBush::remove)
        .function("clear", &RBush::clear)
        .function("search", &RBush::search)
        .function("collides", &RBush::collides)
        .function("neighbors", &RBush::neighbors);

    emscripten::function("box", &make_box);
    emscripten::function("polygonize", &polygonize);
    emscripten::function(
        "lla2ecef", emscripten::select_overload<val(double, double, double)>(
                        &extras::lla2ecef));
    emscripten::function(
        "ecef2lla", emscripten::select_overload<val(double, double, double)>(
                        &extras::ecef2lla));
    emscripten::function("lla2ecefRows", &extras::lla2ecef_rows);
    emscripten::function("ecef2llaRows", &extras::ecef2lla_rows);
    emscripten::function("wgs84ToGcj02Rows", &extras::wgs84_to_gcj02_rows);
    emscripten::function("gcj02ToWgs84Rows", &extras::gcj02_to_wgs84_rows);
    emscripten::function("lla2enuCheapRows", &extras::lla2enu_cheap_rows);
    emscripten::function("enu2llaCheapRows", &extras::enu2lla_cheap_rows);
    emscripten::function("convexHullIndexes", &extras::convex_hull_indexes);
    emscripten::function("concaveHullIndexes", &extras::concave_hull_indexes);
    emscripten::function("densifyPolyline", &extras::densify_polyline);
}
