#pragma once
#include <cmath>
#include <mapbox/geojson.hpp>
#include <optional>
#include <protozero/pbf_reader.hpp>
#include <protozero/pbf_writer.hpp>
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
    inline static const std::vector<std::string> types = {
        "Point",   "MultiPoint",   "LineString",        "MultiLineString",
        "Polygon", "MultiPolygon", "GeometryCollection"};
    void write(W &w, const Json &j)
    {
        auto t = j.at("type").as<std::string>();
        std::vector<std::string> reserved = {"type"};
        if (t == "FeatureCollection") {
            reserved.push_back("features");
            for (auto &f : j.at("features").array_range()) {
                // protozero rolls back empty submessages, even on commit.
                if (f.at("geometry").is_null()) {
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
        } else if (t == "Feature") {
            reserved = {"type", "geometry", "id", "properties"};
            if (!j.at("geometry").is_null()) {
                W sub(w, 1);
                write(sub, j.at("geometry"));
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
            auto k = std::find(types.begin(), types.end(), t) - types.begin();
            if (k == 7)
                throw std::invalid_argument("Unsupported Geobuf geometry");
            w.add_uint32(1, k);
            if (k == 6) {
                reserved.push_back("geometries");
                for (auto &g : j.at("geometries").array_range()) {
                    W sub(w, 4);
                    write(sub, g);
                    sub.commit();
                }
            } else {
                reserved.push_back("coordinates");
                auto &a = j.at("coordinates");
                std::vector<uint32_t> lengths;
                std::vector<int64_t> coords;
                auto line = [&](const Json &l, bool closed) {
                    size_t n = l.size();
                    if (closed && n) {
                        if (l[0] != l[n - 1])
                            throw std::invalid_argument("Unclosed ring");
                        --n;
                    }
                    if (k >= 3)
                        lengths.push_back(n);
                    int64_t prev[3] = {};
                    for (size_t i = 0; i < n; i++)
                        for (int d = 0; d < dim; d++) {
                            double v =
                                d < int(l[i].size()) ? l[i][d].as<double>() : 0;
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
                };
                if (k == 0) {
                    Json l = array();
                    if (!a.empty())
                        l.push_back(a);
                    line(l, false);
                } else if (k < 3)
                    line(a, false);
                else if (k < 5) {
                    for (auto &l : a.array_range())
                        line(l, k == 4);
                } else {
                    lengths.push_back(a.size());
                    for (auto &p : a.array_range()) {
                        lengths.push_back(p.size());
                        for (auto &l : p.array_range())
                            line(l, true);
                    }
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
                if (tag == 15 && std::find(reserved.begin(), reserved.end(),
                                           key) != reserved.end())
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
        if (t == "Feature" && j.contains("properties") &&
            !j.at("properties").is_null())
            props(j.at("properties"), 14);
        props(j, 15);
    }
    std::string encode(const Json &j, int dimensions, int precision = 8,
                       std::optional<int> round_z = {})
    {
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
        auto analyze = [&](auto &&self, const Json &v) -> void {
            if (digits == precision || v.is_null())
                return;
            if (v.is_object()) {
                auto type = v.at("type").as<std::string>();
                self(self,
                     v.at(type == "FeatureCollection"    ? "features"
                          : type == "Feature"            ? "geometry"
                          : type == "GeometryCollection" ? "geometries"
                                                         : "coordinates"));
            } else if (v.is_array() && !v.empty()) {
                if (v[0].is_number()) {
                    for (size_t i = 0; i < std::min<size_t>(dim, v.size());
                         ++i) {
                        double x = v[i].as<double>();
                        while (digits < precision &&
                               std::floor(x * scale + 0.5) / scale != x) {
                            scale *= 10;
                            ++digits;
                        }
                    }
                } else
                    for (auto &child : v.array_range()) {
                        self(self, child);
                        if (digits == precision)
                            break;
                    }
            }
        };
        analyze(analyze, j);
        auto t = j.at("type").as<std::string>();
        std::string body, head;
        {
            W w(body);
            W sub(w, t == "FeatureCollection" ? 4 : t == "Feature" ? 5 : 6);
            write(sub, j);
            sub.commit();
        }
        if (body.empty()) {
            W w(body);
            w.add_bytes(t == "FeatureCollection" ? 4 : 5, "", 0);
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
                for (auto v : r.get_packed_sint64())
                    coords.push_back(v);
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
        if (kind == 4) {
            j["type"] = "FeatureCollection";
            j["features"] = array();
            result.data = std::move(children);
        } else if (kind == 5) {
            j["type"] = "Feature";
            j["properties"] = std::move(props);
            if (children.empty())
                children.emplace_back(Json::null());
            if (children.size() != 1)
                throw std::invalid_argument("Multiple geometries in Feature");
            result.data = std::move(children);
        } else if (k == 6) {
            j["type"] = types.at(k);
            j["geometries"] = array();
            result.data = std::move(children);
        } else {
            j["type"] = types.at(k);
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
    Node decode(const char *p, size_t n)
    {
        R r(p, n);
        while (r.next()) {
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
            } else if (t >= 4 && t <= 6)
                return read(r.get_message(), t);
            else
                r.skip();
        }
        throw std::invalid_argument("Missing Geobuf payload");
    }
};
} // namespace mapbox::geojson
