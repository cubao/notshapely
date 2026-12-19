#pragma once
#include <coordinates.hpp>
#include <jsoncons/json_cursor.hpp>
#include <jsoncons/json_decoder.hpp>
namespace ns
{
// Stream coordinate arrays directly. Retain jsoncons number formatting and
// the order of all foreign members rather than building a JSON node per point.
inline std::string geometry_json(const Node &n, bool ring_as_line = false)
{
    if (n.kind < Kind::Point || n.kind > Kind::MultiPolygon)
        return n.value().to_string();
    std::string out;
    out.reserve(48 + 24 * get_num_coordinates(n));
    jsoncons::compact_json_string_encoder encoder(out);
    auto coordinates = [&](auto &&self, const auto &v) -> void {
        using T = std::decay_t<decltype(v)>;
        encoder.begin_array();
        if constexpr (std::is_same_v<T, mapbox::geojson::Point>) {
            encoder.double_value(v.x);
            encoder.double_value(v.y);
            if (n.xyz)
                encoder.double_value(v.z);
        } else if constexpr (!std::is_same_v<T, std::monostate> &&
                             !std::is_same_v<T, Node::Children>)
            for (auto &part : v)
                self(self, part);
        encoder.end_array();
    };
    auto fields = n.materialized_fields();
    encoder.begin_object();
    for (auto &field : fields.object_range()) {
        encoder.key(field.key());
        if (field.key() == "coordinates")
            std::visit([&](auto &v) { coordinates(coordinates, v); }, n.data);
        else if (ring_as_line && n.kind == Kind::LinearRing &&
                 field.key() == "type")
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
