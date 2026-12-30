#pragma once
#include <jsoncons/json.hpp>
#include <mapbox/geometry/multi_line_string.hpp>
#include <mapbox/geometry/multi_point.hpp>
#include <mapbox/geometry/multi_polygon.hpp>
#include <memory>
#include <string_view>
#include <variant>
namespace mapbox::geojson
{
using Json = jsoncons::ojson;
namespace g = mapbox::geometry;
using Point = g::point<double>;
inline constexpr const char *kinds[] = {"GeoJSON",         "Geometry",
                                        "Point",           "MultiPoint",
                                        "LineString",      "LinearRing",
                                        "MultiLineString", "Polygon",
                                        "MultiPolygon",    "GeometryCollection",
                                        "Feature",         "FeatureCollection"};
enum class Kind : uint8_t
{
    Null,
    Point = 2,
    MultiPoint,
    LineString,
    LinearRing,
    MultiLineString,
    Polygon,
    MultiPolygon,
    GeometryCollection,
    Feature,
    FeatureCollection
};
inline Kind parse_kind(std::string_view name)
{
    for (size_t i = 2; i < std::size(kinds); ++i)
        if (name == kinds[i])
            return static_cast<Kind>(i);
    throw std::invalid_argument("Unknown GeoJSON type");
}
struct GeometryCache;
struct Node
{
    using Children = std::vector<Node>;
    using Data = std::variant<std::monostate, Point, g::multi_point<double>,
                              g::line_string<double>, g::linear_ring<double>,
                              g::multi_line_string<double>, g::polygon<double>,
                              g::multi_polygon<double>, Children>;
    Data data;
    Kind kind = Kind::Null;
    bool is_feature_like() const
    {
        return kind == Kind::Feature || kind == Kind::FeatureCollection;
    }
    void validate_parent(Kind parent) const
    {
        if (parent == Kind::Feature) {
            if (is_feature_like())
                throw std::invalid_argument("Invalid geometry");
        } else if (kind == Kind::Null || kind == Kind::FeatureCollection ||
                   (kind == Kind::Feature) !=
                       (parent == Kind::FeatureCollection))
            throw std::invalid_argument("Invalid collection member");
    }
    bool reserved(std::string_view key) const
    {
        if (key == "type")
            return true;
        switch (kind) {
        case Kind::Feature:
            return key == "geometry" || key == "properties" || key == "id";
        case Kind::FeatureCollection:
            return key == "features";
        case Kind::GeometryCollection:
            return key == "geometries";
        default:
            return key == "coordinates";
        }
    }
    // Native geometry results with no foreign members need no JSON allocation.
    // An empty object stands for the canonical type/coordinates layout only.
    // Parsed objects keep their original field order; null still means missing.
    Json fields;
    Json materialized_fields() const
    {
        if (kind < Kind::Point || kind > Kind::MultiPolygon || !fields.empty())
            return fields;
        Json out;
        out["type"] = kinds[int(kind)];
        out["coordinates"] = Json(jsoncons::json_array_arg);
        return out;
    }
    // Native results defer the canonical fields until the first write.
    // All writers, including live property handles, must keep those fields.
    Json &writable_fields()
    {
        if (fields.is_null())
            throw std::invalid_argument("Invalid null GeoJSON");
        if (fields.empty())
            fields = materialized_fields();
        return fields;
    }
    Json custom_properties() const
    {
        Json out;
        if (!fields.is_null())
            for (auto &item : fields.object_range())
                if (!reserved(item.key()))
                    out[item.key()] = item.value();
        return out;
    }
    void set_custom_properties(const Json &props, bool replace)
    {
        if (!props.is_object() || fields.is_null())
            throw std::invalid_argument(
                "Expected an object and non-null GeoJSON");
        Json next = fields.empty() ? materialized_fields() : Json();
        for (auto &item : fields.object_range())
            if (!replace || reserved(item.key()))
                next[item.key()] = item.value();
        for (auto &item : props.object_range()) {
            if (reserved(item.key()))
                throw std::invalid_argument("Reserved GeoJSON key");
            next[item.key()] = item.value();
        }
        fields = std::move(next);
    }
    bool xyz = false;
    int32_t srid = 0;
    double precision = 0;
    mutable std::shared_ptr<GeometryCache> cache;
    template <class T> T read(const Json &a)
    {
        if (!a.is_array())
            throw std::invalid_argument("Expected coordinate array");
        if constexpr (std::is_same_v<T, Point>) {
            if (a.size() != 2 && a.size() != 3)
                throw std::invalid_argument("Expected XY or XYZ");
            for (auto &v : a.array_range())
                if (!v.is_number())
                    throw std::invalid_argument("Non-numeric coordinate");
            xyz |= a.size() == 3;
            return Point(a[0].as<double>(), a[1].as<double>(),
                         a.size() == 3 ? a[2].as<double>() : 0);
        } else {
            T result;
            result.reserve(a.size());
            for (auto &v : a.array_range())
                result.push_back(read<typename T::value_type>(v));
            return result;
        }
    }
    explicit Node(Json j) : fields(std::move(j))
    {
        if (fields.is_null())
            return;
        kind = parse_kind(fields.at("type").as<std::string_view>());
        if (kind == Kind::Feature || kind == Kind::GeometryCollection ||
            kind == Kind::FeatureCollection) {
            auto &children = data.emplace<Children>();
            if (kind == Kind::Feature) {
                if (fields.contains("properties") &&
                    !fields.at("properties").is_null() &&
                    !fields.at("properties").is_object())
                    throw std::invalid_argument("Invalid properties");
                auto &geom = fields.at("geometry");
                children.emplace_back(std::move(geom));
                children.back().validate_parent(kind);
                fields["geometry"] = Json::null();
            } else {
                auto key = kind == Kind::GeometryCollection ? "geometries"
                                                            : "features";
                if (!fields.at(key).is_array())
                    throw std::invalid_argument("Expected array");
                children.reserve(fields.at(key).size());
                for (auto &v : fields.at(key).array_range()) {
                    auto &child = children.emplace_back(std::move(v));
                    child.validate_parent(kind);
                }
                fields[key] = Json(jsoncons::json_array_arg);
            }
            return;
        }
        auto &a = fields.at("coordinates");
        if (kind == Kind::Point) {
            if (!a.is_array() || !a.empty())
                data = read<Point>(a);
        } else if (kind == Kind::MultiPoint)
            data = read<g::multi_point<double>>(a);
        else if (kind == Kind::LineString)
            data = read<g::line_string<double>>(a);
        else if (kind == Kind::LinearRing)
            data = read<g::linear_ring<double>>(a);
        else if (kind == Kind::Polygon)
            data = read<g::polygon<double>>(a);
        else if (kind == Kind::MultiLineString)
            data = read<g::multi_line_string<double>>(a);
        else if (kind == Kind::MultiPolygon)
            data = read<g::multi_polygon<double>>(a);
        else
            throw std::invalid_argument("Unknown geometry type");
        fields["coordinates"] = Json(jsoncons::json_array_arg);
    }
    template <class T> Json coords(const T &a) const
    {
        Json out(jsoncons::json_array_arg);
        if constexpr (std::is_same_v<T, Point>) {
            out.push_back(a.x);
            out.push_back(a.y);
            if (xyz)
                out.push_back(a.z);
        } else
            for (auto &v : a)
                out.push_back(coords(v));
        return out;
    }
    Json value() const
    {
        Json out = materialized_fields();
        std::visit(
            [&](auto const &a) {
                using T = std::decay_t<decltype(a)>;
                if constexpr (std::is_same_v<T, Children>) {
                    if (kind == Kind::Feature)
                        out["geometry"] = a.at(0).value();
                    else
                        for (auto &v : a)
                            out.at(kind == Kind::FeatureCollection
                                       ? "features"
                                       : "geometries")
                                .push_back(v.value());
                } else if constexpr (!std::is_same_v<T, std::monostate>)
                    out["coordinates"] = coords(a);
            },
            data);
        return out;
    }
};
template <class T, class F> void visit_points(T &value, F &&fn)
{
    using V = std::decay_t<T>;
    if constexpr (std::is_same_v<V, Point>)
        fn(value);
    else if constexpr (std::is_same_v<V, Node>)
        std::visit([&](auto &v) { visit_points(v, fn); }, value.data);
    else if constexpr (!std::is_same_v<V, std::monostate>)
        for (auto &v : value)
            visit_points(v, fn);
}
} // namespace mapbox::geojson
