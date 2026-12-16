#pragma once
#include <jsoncons/json.hpp>
#include <mapbox/geometry/multi_line_string.hpp>
#include <mapbox/geometry/multi_point.hpp>
#include <mapbox/geometry/multi_polygon.hpp>
#include <memory>
#include <variant>
namespace mapbox::geojson
{
using Json = jsoncons::ojson;
namespace g = mapbox::geometry;
using Point = g::point<double>;
struct GeometryCache;
struct Node
{
    using Children = std::vector<Node>;
    using Data = std::variant<std::monostate, Point, g::multi_point<double>,
                              g::line_string<double>, g::linear_ring<double>,
                              g::multi_line_string<double>, g::polygon<double>,
                              g::multi_polygon<double>, Children>;
    Data data;
    Json fields;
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
            for (auto &v : a.array_range())
                result.push_back(read<typename T::value_type>(v));
            return result;
        }
    }
    explicit Node(Json j) : fields(std::move(j))
    {
        if (fields.is_null())
            return;
        auto t = fields.at("type").as<std::string>();
        if (t == "Feature" || t == "GeometryCollection" ||
            t == "FeatureCollection") {
            auto &children = data.emplace<Children>();
            if (t == "Feature") {
                if (fields.contains("properties") &&
                    !fields.at("properties").is_null() &&
                    !fields.at("properties").is_object())
                    throw std::invalid_argument("Invalid properties");
                auto &geom = fields.at("geometry");
                if (!geom.is_null() && (geom.at("type") == "Feature" ||
                                        geom.at("type") == "FeatureCollection"))
                    throw std::invalid_argument("Invalid geometry");
                children.emplace_back(geom);
                fields["geometry"] = Json::null();
            } else {
                auto key =
                    t == "GeometryCollection" ? "geometries" : "features";
                if (!fields.at(key).is_array())
                    throw std::invalid_argument("Expected array");
                for (auto &v : fields.at(key).array_range()) {
                    if (!v.is_object() ||
                        (v.at("type") == "Feature") !=
                            (t == "FeatureCollection") ||
                        v.at("type") == "FeatureCollection")
                        throw std::invalid_argument(
                            "Invalid collection member");
                    children.emplace_back(v);
                }
                fields[key] = Json(jsoncons::json_array_arg);
            }
            return;
        }
        auto &a = fields.at("coordinates");
        if (t == "Point") {
            if (!a.is_array() || !a.empty())
                data = read<Point>(a);
        } else if (t == "MultiPoint")
            data = read<g::multi_point<double>>(a);
        else if (t == "LineString")
            data = read<g::line_string<double>>(a);
        else if (t == "LinearRing")
            data = read<g::linear_ring<double>>(a);
        else if (t == "Polygon")
            data = read<g::polygon<double>>(a);
        else if (t == "MultiLineString")
            data = read<g::multi_line_string<double>>(a);
        else if (t == "MultiPolygon")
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
        Json out = fields;
        std::visit(
            [&](auto const &a) {
                using T = std::decay_t<decltype(a)>;
                if constexpr (std::is_same_v<T, Children>) {
                    if (out.contains("geometry"))
                        out["geometry"] = a.at(0).value();
                    else
                        for (auto &v : a)
                            out.at(out.contains("features") ? "features"
                                                            : "geometries")
                                .push_back(v.value());
                } else if constexpr (!std::is_same_v<T, std::monostate>)
                    out["coordinates"] = coords(a);
            },
            data);
        return out;
    }
};
} // namespace mapbox::geojson
