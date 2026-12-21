#pragma once
#include <coordinates.hpp>
#include <filesystem>
#include <fstream>
#include <geobuf/geobuf.hpp>
#include <geojson_io.hpp>
#include <jsoncons_ext/msgpack/msgpack.hpp>
namespace ns
{
using namespace mapbox::geojson;
namespace fs = std::filesystem;
inline std::string load_bytes(const fs::path &p)
{
    std::ifstream f(p, std::ios::binary);
    if (!f)
        throw std::runtime_error("Cannot open " + p.string());
    return {std::istreambuf_iterator<char>(f), {}};
}
inline void dump_bytes(const fs::path &p, const std::string &s)
{
    std::ofstream f(p, std::ios::binary);
    f.exceptions(std::ios::failbit | std::ios::badbit);
    f.write(s.data(), s.size());
    f.close();
}
inline bool xyz(const Node &n)
{
    if (auto c = std::get_if<Node::Children>(&n.data))
        return std::any_of(c->begin(), c->end(), xyz);
    return n.xyz;
}
struct GeoJSON
{
    Node node{Json::null()};
    int kind = 0;
    GeoJSON() = default;
    explicit GeoJSON(int k) : kind(k) {}
    GeoJSON &assign(Node n)
    {
        if (kind >= 2 && int(n.kind) != kind)
            throw std::invalid_argument("Wrong GeoJSON type");
        if (kind == 1 && n.is_feature_like())
            throw std::invalid_argument("Expected geometry");
        node = std::move(n);
        return *this;
    }
    GeoJSON &from_json(const std::string &s)
    {
        return assign(json_input::parse(s));
    }
    std::string to_json() const { return geometry_json(node); }
    std::string to_msgpack() const
    {
        std::vector<uint8_t> b;
        jsoncons::msgpack::encode_msgpack(node.value(), b);
        return {reinterpret_cast<const char *>(b.data()), b.size()};
    }
    GeoJSON &from_msgpack(const std::string &s)
    {
        return assign(Node(
            jsoncons::msgpack::decode_msgpack<Json>(jsoncons::byte_string_view(
                reinterpret_cast<const uint8_t *>(s.data()), s.size()))));
    }
    std::string to_geobuf(int precision = 8, bool only_xy = false,
                          std::optional<int> round_z = {}) const
    {
        return Codec().encode(node, !only_xy && xyz(node) ? 3 : 2, precision,
                              round_z);
    }
    GeoJSON &from_geobuf(const char *p, size_t n)
    {
        return assign(Codec().decode(p, n));
    }
    GeoJSON &from_geobuf(const std::string &s)
    {
        return from_geobuf(s.data(), s.size());
    }
    static int format(const fs::path &p)
    {
        auto e = p.extension();
        if (e == ".json" || e == ".geojson")
            return 0;
        if (e == ".msgpack" || e == ".mpk")
            return 1;
        if (e == ".geobuf" || e == ".pbf")
            return 2;
        throw std::invalid_argument("Unknown extension");
    }
    GeoJSON &load(const fs::path &p)
    {
        auto s = load_bytes(p);
        switch (format(p)) {
        case 0:
            return from_json(s);
        case 1:
            return from_msgpack(s);
        default:
            return from_geobuf(s);
        }
    }
    GeoJSON &dump(const fs::path &p, int precision = 8, bool only_xy = false,
                  std::optional<int> round_z = {})
    {
        int f = format(p);
        dump_bytes(p, f == 0   ? to_json()
                      : f == 1 ? to_msgpack()
                               : to_geobuf(precision, only_xy, round_z));
        return *this;
    }
    std::vector<double> as_numpy() const
    {
        std::vector<double> out;
        out.reserve(3 * get_num_coordinates(node));
        visit_points(node, [&](const auto &p) {
            out.insert(out.end(), {p.x, p.y, p.z});
        });
        return out;
    }
    GeoJSON &set_coordinates(const double *data, size_t count, size_t dim,
                             bool transformed = false)
    {
        if ((dim != 2 && dim != 3) || count != get_num_coordinates(node) ||
            (transformed && dim != 3))
            throw std::invalid_argument("Invalid coordinate shape");
        for (size_t i = 0; i < count * dim; ++i)
            if (!std::isfinite(data[i]))
                throw std::invalid_argument("Expected finite coordinates");
        auto mode = transformed ? CoordinateMode::Transform
                    : dim == 3  ? CoordinateMode::XYZ
                                : CoordinateMode::XY;
        assign_buffer(node, data, dim, mode);
        return *this;
    }
    template <class F> GeoJSON &transform(F fn)
    {
        // Finish all calls on a snapshot before changing any coordinates.
        auto data = as_numpy();
        for (size_t i = 0; i < data.size(); i += 3) {
            Eigen::Map<Eigen::Vector3d> p(data.data() + i);
            p = Eigen::Vector3d(fn(Eigen::Vector3d(p)));
        }
        return set_coordinates(data.data(), data.size() / 3, 3, true);
    }
    GeoJSON &affine(const Eigen::Matrix4d &T)
    {
        if (!T.allFinite() || T.row(3) != Eigen::RowVector4d(0, 0, 0, 1))
            throw std::invalid_argument(
                "Expected finite affine matrix with last row [0, 0, 0, 1]");
        return transform([&](const Eigen::Vector3d &p) -> Eigen::Vector3d {
            return T.topLeftCorner<3, 3>() * p + T.topRightCorner<3, 1>();
        });
    }
    Json custom_properties() const
    {
        Json out;
        if (!node.fields.is_null())
            for (auto &item : node.fields.object_range())
                if (!node.reserved(item.key()))
                    out[item.key()] = item.value();
        return out;
    }
    GeoJSON &custom_properties(const Json &props)
    {
        if (!props.is_object() || node.fields.is_null())
            throw std::invalid_argument(
                "Expected an object and non-null GeoJSON");
        Json fields = node.fields.empty() ? node.materialized_fields() : Json();
        for (auto &item : node.fields.object_range())
            if (node.reserved(item.key()))
                fields[item.key()] = item.value();
        for (auto &item : props.object_range()) {
            if (node.reserved(item.key()))
                throw std::invalid_argument("Reserved GeoJSON key");
            fields[item.key()] = item.value();
        }
        node.fields = std::move(fields);
        return *this;
    }
    const auto &children() const { return std::get<Node::Children>(node.data); }
    GeoJSON &replace(const std::string &key, Json v)
    {
        if (key == "properties" || key == "id") {
            if (key == "properties" && !v.is_object() && !v.is_null())
                throw std::invalid_argument("Expected properties object");
            node.fields[key] = std::move(v);
            return *this;
        }
        auto j = node.materialized_fields();
        j[key] = std::move(v);
        return assign(Node(std::move(j)));
    }
};
struct Geometry : GeoJSON
{
    Geometry() : GeoJSON(1) {}
};
template <int K> struct Typed : std::conditional_t<(K < 10), Geometry, GeoJSON>
{
    explicit Typed(Json v = array())
    {
        this->kind = K;
        Json j;
        j["type"] = kinds[K];
        if constexpr (K == 10) {
            j["geometry"] = Json::null();
            j["properties"] = Json();
        } else
            j[K == 9    ? "geometries"
              : K == 11 ? "features"
                        : "coordinates"] = std::move(v);
        this->assign(Node(std::move(j)));
    }
    Typed &geometry(const GeoJSON &g)
    {
        static_assert(K == 10);
        if (g.node.is_feature_like())
            throw std::invalid_argument("Expected geometry");
        std::get<Node::Children>(this->node.data).at(0) = g.node;
        return *this;
    }
    const Node &geometry() const
    {
        static_assert(K == 10);
        return this->children().at(0);
    }
    Node &geometry()
    {
        static_assert(K == 10);
        return std::get<Node::Children>(this->node.data).at(0);
    }
    Typed &properties(Json v)
    {
        static_assert(K == 10);
        this->replace("properties", std::move(v));
        return *this;
    }
    const Json &properties() const
    {
        static_assert(K == 10);
        return this->node.fields.at("properties");
    }
    Json &properties()
    {
        static_assert(K == 10);
        return this->node.fields.at("properties");
    }
    Typed &id(Json v)
    {
        static_assert(K == 10);
        this->replace("id", std::move(v));
        return *this;
    }
    const Json &id() const
    {
        static_assert(K == 10);
        return this->node.fields.at("id");
    }
    Typed &coordinates(Json v)
    {
        static_assert(K < 9);
        this->replace("coordinates", std::move(v));
        return *this;
    }
    Json coordinates() const
    {
        static_assert(K < 9);
        return this->node.value().at("coordinates");
    }
    explicit Typed(Node n)
    {
        this->kind = K;
        this->assign(std::move(n));
    }
};
using Point = Typed<2>;
using MultiPoint = Typed<3>;
using LineString = Typed<4>;
using LinearRing = Typed<5>;
using MultiLineString = Typed<6>;
using Polygon = Typed<7>;
using MultiPolygon = Typed<8>;
using GeometryCollection = Typed<9>;
using Feature = Typed<10>;
using FeatureCollection = Typed<11>;
struct Encoder
{
    int precision = 0;
    bool only_xy;
    std::optional<int> round_z;
    Encoder(uint32_t factor = 1000000, bool xy = false,
            std::optional<int> z = {})
        : only_xy(xy), round_z(z)
    {
        while (factor > 1 && factor % 10 == 0) {
            factor /= 10;
            ++precision;
        }
        if (factor != 1)
            throw std::invalid_argument("max_precision must be a power of ten");
    }
    std::string encode(const GeoJSON &value) const
    {
        return value.to_geobuf(precision, only_xy, round_z);
    }
};
} // namespace ns
