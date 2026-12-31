#pragma once
#include <charconv>
#include <coordinates.hpp>
#include <jsoncons/json_cursor.hpp>
#include <jsoncons/json_decoder.hpp>
#include <jsoncons_ext/msgpack/msgpack.hpp>
namespace ns
{
inline std::string msgpack_bytes(const Node &n)
{
    std::string out;
    jsoncons::msgpack::encode_msgpack(n.value(), out);
    return out;
}
inline Node read_msgpack(std::string_view input)
{
    auto data = reinterpret_cast<const uint8_t *>(input.data());
    return Node(jsoncons::msgpack::decode_msgpack<Json>(
        jsoncons::byte_string_view(data, input.size())));
}

// Stream directly into the output string. Coordinate numbers need to
// round-trip as doubles, including integral values. Leave foreign members
// (including large integers and escaped keys) entirely to jsoncons.
inline std::string geometry_json(const Node &n, bool ring_as_line = false)
{
    if (n.kind < Kind::Point || n.kind > Kind::MultiPolygon)
        return n.value().to_string();
    std::string out;
    out.reserve(48 + (n.xyz ? 64 : 44) * get_num_coordinates(n));
#if JSONCONS_HAS_STD_FROM_CHARS ||                                             \
    _LIBCPP_AVAILABILITY_HAS_TO_CHARS_FLOATING_POINT
    auto number = [&](double v) {
        if (!std::isfinite(v)) {
            out += "null";
            return;
        }
        // Force a decimal point for integers in the ordinary fixed range.
        // 32 bytes also fit the longest shortest scientific representation.
        char buf[32];
        bool integer = std::abs(v) < 1e17 && v == std::trunc(v);
        auto result = std::to_chars(buf, buf + sizeof(buf), v == 0 ? 0 : v,
                                    integer ? std::chars_format::fixed
                                            : std::chars_format::general);
        if (result.ec != std::errc{})
            throw std::invalid_argument("Cannot format GeoJSON number");
        out.append(buf, result.ptr);
        if (integer)
            out += ".0";
    };
#else
    jsoncons::write_double format(jsoncons::float_chars_format::general, 0);
    auto number = [&](double v) {
        if (std::isfinite(v))
            format(v, out);
        else
            out += "null";
    };
#endif
    auto coordinates = [&](auto &&self, const auto &v) -> void {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, mapbox::geojson::Point>) {
            number(v.x);
            out += ',';
            number(v.y);
            if (n.xyz) {
                out += ',';
                number(v.z);
            }
        } else if constexpr (!std::is_same_v<T, std::monostate> &&
                             !std::is_same_v<T, Node::Children>) {
            for (size_t i = 0; i < v.size(); ++i) {
                if (i)
                    out += ',';
                out += '[';
                self(self, v[i]);
                out += ']';
            }
        }
    };
    auto write = [&] {
        std::visit([&](auto &v) { coordinates(coordinates, v); }, n.data);
    };
    bool line = ring_as_line && n.kind == Kind::LinearRing;
    if (n.fields.empty()) {
        out += R"({"type":")";
        out += line ? "LineString" : kinds[int(n.kind)];
        out += R"(","coordinates":[)";
        write();
        out += "]}";
        return out;
    }
    jsoncons::compact_json_string_encoder encoder(out);
    encoder.begin_object();
    for (auto &field : n.fields.object_range()) {
        encoder.key(field.key());
        if (field.key() == "coordinates") {
            encoder.begin_array();
            encoder.flush();
            write();
            encoder.end_array();
        } else if (line && field.key() == "type")
            encoder.string_value("LineString");
        else
            field.value().dump(encoder);
    }
    encoder.end_object();
    encoder.flush();
    return out;
}
// Read large coordinate arrays from jsoncons events without a JSON allocation
// per position. For unusual layouts defer to the full ordered DOM reader.
namespace json_input
{
using Cursor = jsoncons::json_string_cursor;
using Event = jsoncons::staj_events;
template <class T> bool coordinates(Cursor &c, T &value, bool &xyz)
{
    if (c.current().event_type() != Event::begin_array)
        return false;
    c.next();
    if constexpr (std::is_same_v<T, mapbox::geojson::Point>) {
        double v[3] = {};
        size_t i = 0;
        while (c.current().event_type() != Event::end_array) {
            auto kind = c.current().event_type();
            if (i == 3 ||
                (kind != Event::double_value && kind != Event::int64_value &&
                 kind != Event::uint64_value))
                return false;
            v[i++] = c.current().get<double>();
            c.next();
        }
        if (i < 2)
            return false;
        xyz |= i == 3;
        value = {v[0], v[1], v[2]};
    } else {
        while (c.current().event_type() != Event::end_array)
            if (!coordinates(c, value.emplace_back(), xyz))
                return false;
    }
    c.next();
    return true;
}
inline Node parse(const std::string &s)
{
    auto dom = [&] { return Node(Json::parse(s)); };
    // For short inputs there is little to save by bypassing the DOM.
    if (s.size() < 4096)
        return dom();
    Cursor c(s);
    if (c.current().event_type() != Event::begin_object)
        return dom();
    auto next_key = [&](std::string_view name) {
        c.next();
        return c.current().event_type() == Event::key &&
               c.current().get<std::string_view>() == name;
    };
    if (!next_key("type"))
        return dom();
    c.next();
    if (c.current().event_type() != Event::string_value)
        return dom();
    auto type = parse_kind(c.current().get<std::string_view>());
    if (type <= Kind::Point || type > Kind::MultiPolygon ||
        !next_key("coordinates"))
        return dom();
    Json fields;
    fields["type"] = kinds[int(type)];
    fields["coordinates"] = Json(jsoncons::json_array_arg);
    Node out(std::move(fields));
    c.next();
    bool parsed = std::visit(
        [&](auto &v) {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, std::monostate> ||
                          std::is_same_v<T, mapbox::geojson::Point> ||
                          std::is_same_v<T, Node::Children>)
                return false;
            else
                return coordinates(c, v, out.xyz);
        },
        out.data);
    if (!parsed)
        return dom();
    while (c.current().event_type() == Event::key) {
        auto key = c.current().get<std::string>();
        if (out.fields.contains(key))
            return dom();
        c.next();
        jsoncons::json_decoder<Json> decoder;
        c.read_to(decoder);
        out.fields[key] = decoder.get_result();
        c.next();
    }
    if (c.current().event_type() != Event::end_object)
        return dom();
    c.check_done();
    return out;
}
} // namespace json_input
} // namespace ns
