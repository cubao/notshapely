#pragma once
#include <cmath>
#include <mapbox/geojson.hpp>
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
                            double v = d < int(l[i].size())
                                           ? l[i][d].as<double>() * scale
                                           : 0;
                            if (!std::isfinite(v) || std::abs(v) > 4e18)
                                throw std::overflow_error(
                                    "Coordinate overflow");
                            auto x = std::llround(v);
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
    std::string encode(const Json &j, int dimensions)
    {
        dim = dimensions;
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
        h.add_uint32(2, dim);
        h.add_uint32(3, 6);
        return head + body;
    }
    Json read(R r, int kind, int depth = 0)
    {
        if (depth > 100)
            throw std::invalid_argument("Nested too deeply");
        Json j, children = array(), props;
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
                j["geometry"] = read(r.get_message(), 6, depth + 1);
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
            j["features"] = children;
        } else if (kind == 5) {
            j["type"] = "Feature";
            j["properties"] = props;
        } else {
            j["type"] = types.at(k);
            if (k == 6)
                j["geometries"] = children;
            else {
                size_t i = 0, b = 0;
                auto line = [&](size_t n) {
                    Json l = array();
                    double x[3] = {};
                    for (size_t a = 0; a < n; a++) {
                        Json p = array();
                        for (int d = 0; d < dim; d++) {
                            x[d] += coords.at(i++);
                            p.push_back(x[d] / scale);
                        }
                        l.push_back(p);
                    }
                    if (n && (k == 4 || k == 5)) {
                        Json start = l[0];
                        l.push_back(start);
                    }
                    return l;
                };
                Json a = array();
                if (k == 0) {
                    if (!coords.empty())
                        a = line(1).at(0);
                } else if (k < 3)
                    a = line(coords.size() / dim);
                else if (lengths.empty()) {
                    if (!coords.empty()) {
                        a.push_back(line(coords.size() / dim));
                        if (k == 5) {
                            Json p = array();
                            p.push_back(a);
                            a = p;
                        }
                    }
                } else if (k < 5) {
                    for (auto n : lengths)
                        a.push_back(line(n));
                } else {
                    auto count = lengths.at(b++);
                    while (count--) {
                        Json p = array();
                        auto n = lengths.at(b++);
                        while (n--)
                            p.push_back(line(lengths.at(b++)));
                        a.push_back(p);
                    }
                }
                if (i != coords.size())
                    throw std::invalid_argument("Invalid coordinates");
                j["coordinates"] = a;
            }
        }
        return j;
    }
    Json decode(const char *p, size_t n)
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
