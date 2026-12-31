#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <mapbox/geojson.hpp>
#include <optional>
#include <protozero/pbf_reader.hpp>
#include <protozero/pbf_writer.hpp>
#include <protozero/varint.hpp>
namespace mapbox::geojson
{
using W = protozero::pbf_writer;
using R = protozero::pbf_reader;
inline Json array() { return Json(jsoncons::json_array_arg); }
struct Codec
{
    std::vector<std::string> keys;
    int dim = 2;
    double scale = 1e6;
    std::optional<double> z_scale;
    inline static constexpr Kind types[] = {Kind::Point,
                                            Kind::MultiPoint,
                                            Kind::LineString,
                                            Kind::MultiLineString,
                                            Kind::Polygon,
                                            Kind::MultiPolygon,
                                            Kind::GeometryCollection};
    void write(W &w, const Node &node)
    {
        auto &j = node.fields;
        auto t = node.kind;
        if (t == Kind::FeatureCollection) {
            for (auto &f : std::get<Node::Children>(node.data)) {
                // protozero rolls back empty submessages, even on commit.
                if (std::get<Node::Children>(f.data).at(0).kind == Kind::Null) {
                    std::string payload;
                    W feature(payload);
                    write(feature, f);
                    w.add_bytes(1, payload);
                    continue;
                }
                W sub(w, 1);
                write(sub, f);
                sub.commit();
            }
        } else if (t == Kind::Feature) {
            auto &geometry = std::get<Node::Children>(node.data).at(0);
            if (geometry.kind != Kind::Null) {
                W sub(w, 1);
                write(sub, geometry);
                sub.commit();
            }
            if (j.contains("id") && !j.at("id").is_null()) {
                auto &id = j.at("id");
                if (id.is_string())
                    w.add_string(11, id.as<std::string>());
                else
                    w.add_int64(12, id.as<int64_t>());
            }
        } else {
            auto k = std::find(std::begin(types), std::end(types), t) -
                     std::begin(types);
            if (k == std::size(types))
                throw std::invalid_argument("Unsupported Geobuf geometry");
            w.add_uint32(1, k);
            if (k == 6) {
                for (auto &g : std::get<Node::Children>(node.data)) {
                    W sub(w, 4);
                    write(sub, g);
                    sub.commit();
                }
            } else {
                std::vector<uint32_t> lengths;
                std::vector<int64_t> coords;
                auto line = [&](const auto &l, bool closed) {
                    size_t n = l.size();
                    // Geobuf omits a ring's closing point.  Accept both
                    // GeoJSON rings that already include it and polygon
                    // rings that need to be closed while decoding.
                    if (closed && n && l[0] == l[n - 1])
                        --n;
                    if (k >= 3)
                        lengths.push_back(n);
                    int64_t prev[3] = {};
                    for (size_t i = 0; i < n; i++) {
                        double point[] = {l[i].x, l[i].y, l[i].z};
                        for (int d = 0; d < dim; d++) {
                            double v = point[d];
                            if (d == 2 && z_scale)
                                v = std::floor(v * *z_scale + 0.5) / *z_scale;
                            v *= scale;
                            if (!std::isfinite(v) || std::abs(v) > 4e18)
                                throw std::overflow_error(
                                    "Coordinate overflow");
                            auto x = static_cast<int64_t>(std::floor(v + 0.5));
                            coords.push_back(x - prev[d]);
                            prev[d] = x;
                        }
                    }
                };
                switch (t) {
                case Kind::Point:
                    if (auto pt = std::get_if<Point>(&node.data))
                        line(std::array<Point, 1>{*pt}, false);
                    break;
                case Kind::MultiPoint:
                    line(std::get<g::multi_point<double>>(node.data), false);
                    break;
                case Kind::LineString:
                    line(std::get<g::line_string<double>>(node.data), false);
                    break;
                case Kind::MultiLineString:
                    for (auto &l :
                         std::get<g::multi_line_string<double>>(node.data))
                        line(l, false);
                    break;
                case Kind::Polygon:
                    for (auto &l : std::get<g::polygon<double>>(node.data))
                        line(l, true);
                    break;
                case Kind::MultiPolygon: {
                    auto &polys = std::get<g::multi_polygon<double>>(node.data);
                    lengths.push_back(polys.size());
                    for (auto &p : polys) {
                        lengths.push_back(p.size());
                        for (auto &l : p)
                            line(l, true);
                    }
                    break;
                }
                default:
                    throw std::invalid_argument("Unsupported Geobuf geometry");
                }
                if (!lengths.empty())
                    w.add_packed_uint32(2, lengths.begin(), lengths.end());
                if (!coords.empty())
                    w.add_packed_sint64(3, coords.begin(), coords.end());
            }
        }

        auto props = [&](const Json &obj, int tag) {
            uint32_t idx = 0;
            std::vector<uint32_t> pairs;
            for (auto &it : obj.object_range()) {
                auto key = std::string(it.key());
                if (tag == 15 && node.reserved(key))
                    continue;
                auto pos =
                    std::find(keys.begin(), keys.end(), key) - keys.begin();
                if (size_t(pos) == keys.size())
                    keys.push_back(key);
                pairs.push_back(pos);
                pairs.push_back(idx++);
                auto &v = it.value();
                W sub(w, 13);
                if (v.is_string())
                    sub.add_string(1, v.as<std::string>());
                else if (v.is_bool())
                    sub.add_bool(5, v.as<bool>());
                else if (v.is_uint64())
                    sub.add_uint64(3, v.as<uint64_t>());
                else if (v.is_int64())
                    sub.add_uint64(4, 0 - uint64_t(v.as<int64_t>()));
                else if (v.is_double())
                    sub.add_double(2, v.as<double>());
                else
                    sub.add_string(6, v.to_string());
            }
            if (!pairs.empty())
                w.add_packed_uint32(tag, pairs.begin(), pairs.end());
        };
        if (t == Kind::Feature && j.contains("properties") &&
            !j.at("properties").is_null())
            props(j.at("properties"), 14);
        props(j, 15);
    }
    std::string encode(const Json &j, int dimensions, int precision = 8,
                       std::optional<int> round_z = {})
    {
        return encode(Node(j), dimensions, precision, round_z);
    }
    std::string encode(const Node &node, int dimensions, int precision = 8,
                       std::optional<int> round_z = {})
    {
        if (dimensions != 2 && dimensions != 3)
            throw std::invalid_argument("Invalid Geobuf dimension");
        if (precision < 0 || precision > 18 ||
            (round_z && (*round_z < -18 || *round_z > 18)))
            throw std::invalid_argument("Invalid Geobuf precision");
        dim = dimensions;
        keys.clear();
        z_scale.reset();
        if (round_z)
            z_scale = std::pow(10., *round_z);
        scale = 1;
        int digits = 0;
        // Analyze coordinates only. Numbers in properties must not affect
        // precision.
        visit_points(node, [&](const Point &p) {
            if (digits == precision)
                return;
            double point[] = {p.x, p.y, p.z};
            for (int i = 0; i < dim; ++i) {
                double x = point[i];
                while (digits < precision &&
                       std::floor(x * scale + 0.5) / scale != x) {
                    scale *= 10;
                    ++digits;
                }
            }
        });
        int tag = node.kind == Kind::FeatureCollection ? 4
                  : node.kind == Kind::Feature         ? 5
                                                       : 6;
        std::string body, head;
        {
            W w(body);
            W sub(w, tag);
            write(sub, node);
            sub.commit();
        }
        if (body.empty()) {
            W w(body);
            w.add_bytes(tag, "", 0);
        }
        W h(head);
        for (auto &k : keys)
            h.add_string(1, k);
        if (dim != 2)
            h.add_uint32(2, dim);
        if (digits != 6)
            h.add_uint32(3, digits);
        return head + body;
    }
    Node read(R r, int kind, int depth = 0)
    {
        if (depth > 100)
            throw std::invalid_argument("Nested too deeply");
        Node result(Json::null());
        Json j, props;
        Node::Children children;
        std::vector<Json> values;
        std::vector<uint32_t> lengths;
        std::vector<int64_t> coords;
        unsigned k = 0;
        if (kind == 5)
            j["geometry"] = Json::null();
        while (r.next()) {
            auto tag = r.tag();
            if (tag == 1 && kind == 4)
                children.push_back(read(r.get_message(), 5, depth + 1));
            else if (tag == 1 && kind == 5)
                children.push_back(read(r.get_message(), 6, depth + 1));
            else if (tag == 1)
                k = r.get_uint32();
            else if (tag == 2) {
                for (auto v : r.get_packed_uint32())
                    lengths.push_back(v);
            } else if (tag == 3) {
                // Decode and advance once per delta. Each packed field has
                // its own end, even when the coordinates span several fields.
                const auto packed = r.get_view();
                auto p = packed.data();
                const auto end = p + packed.size();
                while (p != end)
                    coords.push_back(protozero::decode_zigzag64(
                        protozero::decode_varint(&p, end)));
            } else if (tag == 4)
                children.push_back(read(r.get_message(), 6, depth + 1));
            else if (tag == 11)
                j["id"] = r.get_string();
            else if (tag == 12)
                j["id"] = r.get_int64();
            else if (tag == 13) {
                auto v = r.get_message();
                Json x = Json::null();
                while (v.next())
                    switch (v.tag()) {
                    case 1:
                        x = v.get_string();
                        break;
                    case 2:
                        x = v.get_double();
                        break;
                    case 3:
                        x = v.get_uint64();
                        break;
                    case 4: {
                        auto u = v.get_uint64();
                        if (u > uint64_t(INT64_MAX) + 1)
                            throw std::overflow_error("Invalid integer");
                        x = int64_t(0 - u);
                        break;
                    }
                    case 5:
                        x = v.get_bool();
                        break;
                    case 6:
                        x = Json::parse(v.get_string());
                        break;
                    default:
                        v.skip();
                    }
                values.push_back(x);
            } else if (tag == 14 || tag == 15) {
                auto p = r.get_packed_uint32();
                auto it = p.begin();
                while (it != p.end()) {
                    auto key = *it++;
                    if (it == p.end())
                        throw std::invalid_argument("Invalid properties");
                    (tag == 14 ? props : j)[keys.at(key)] = values.at(*it++);
                }
                values.clear();
            } else
                r.skip();
        }
        if (kind != 4 && kind != 5 && k >= std::size(types))
            throw std::invalid_argument("Unknown Geobuf geometry");
        result.kind = kind == 4   ? Kind::FeatureCollection
                      : kind == 5 ? Kind::Feature
                                  : types[k];
        j["type"] = kinds[int(result.kind)];
        if (kind == 4) {
            j["features"] = array();
            result.data = std::move(children);
        } else if (kind == 5) {
            j["properties"] = std::move(props);
            if (children.empty())
                children.emplace_back(Json::null());
            if (children.size() != 1)
                throw std::invalid_argument("Multiple geometries in Feature");
            result.data = std::move(children);
        } else if (k == 6) {
            j["geometries"] = array();
            result.data = std::move(children);
        } else {
            j["coordinates"] = array();
            result.xyz = dim == 3;
            size_t i = 0, b = 0;
            // Each part restarts the delta accumulator. Geobuf omits the
            // closing point.
            auto line = [&](auto &out, size_t n, bool closed = false) {
                if (n > (coords.size() - i) / dim)
                    throw std::invalid_argument(
                        "Incomplete coordinate sequence");
                out.reserve(n + closed);
                double x[3] = {};
                for (size_t a = 0; a < n; ++a) {
                    for (int d = 0; d < dim; ++d)
                        x[d] += coords[i++];
                    out.emplace_back(x[0] / scale, x[1] / scale, x[2] / scale);
                }
                if (n && closed)
                    out.push_back(out.front());
            };
            auto parts = [&](auto &out, size_t count, bool closed) {
                while (count--) {
                    out.emplace_back();
                    line(out.back(),
                         lengths.empty() ? coords.size() / dim
                                         : lengths.at(b++),
                         closed);
                }
            };
            const auto count =
                lengths.empty() ? size_t(!coords.empty()) : lengths.size();
            switch (k) {
            case 0:
                if (!coords.empty()) {
                    if (coords.size() != size_t(dim))
                        throw std::invalid_argument("Invalid point");
                    result.data.emplace<Point>(
                        coords[0] / scale, coords[1] / scale,
                        dim == 3 ? coords[2] / scale : 0);
                    i = dim;
                }
                break;
            case 1:
                line(result.data.emplace<g::multi_point<double>>(),
                     coords.size() / dim);
                break;
            case 2:
                line(result.data.emplace<g::line_string<double>>(),
                     coords.size() / dim);
                break;
            case 3:
                parts(result.data.emplace<g::multi_line_string<double>>(),
                      count, false);
                break;
            case 4:
                parts(result.data.emplace<g::polygon<double>>(), count, true);
                break;
            case 5: {
                auto &polys = result.data.emplace<g::multi_polygon<double>>();
                auto n = lengths.empty() ? count : lengths.at(b++);
                while (n--) {
                    polys.emplace_back();
                    parts(polys.back(), lengths.empty() ? 1 : lengths.at(b++),
                          true);
                }
            }
            }
            if (i != coords.size() || b != lengths.size())
                throw std::invalid_argument("Invalid coordinate lengths");
        }
        result.fields = std::move(j);
        return result;
    }
    // Leave the reader on the payload tag. Decoding, indexing and random
    // access must interpret the same keys, dimensions and precision.
    size_t read_header(R &r)
    {
        keys.clear();
        dim = 2;
        scale = 1e6;
        size_t size = r.data().size();
        while (r) {
            size_t offset = size - r.data().size();
            r.next();
            auto t = r.tag();
            if (t == 1)
                keys.push_back(r.get_string());
            else if (t == 2) {
                dim = r.get_uint32();
                if (dim != 2 && dim != 3)
                    throw std::invalid_argument("Invalid dimension");
            } else if (t == 3) {
                auto e = r.get_uint32();
                if (e > 18)
                    throw std::invalid_argument("Invalid precision");
                scale = std::pow(10, e);
            } else if (t >= 4 && t <= 6) {
                if (r.wire_type() != protozero::pbf_wire_type::length_delimited)
                    throw std::invalid_argument("Invalid Geobuf payload");
                return offset;
            } else
                r.skip();
        }
        throw std::invalid_argument("Missing Geobuf payload");
    }
    Node decode(const char *p, size_t n)
    {
        R r(p, n);
        read_header(r);
        auto kind = r.tag();
        return read(r.get_message(), kind);
    }
};
} // namespace mapbox::geojson
