#include <algorithm>
#include <array>
#include <bindings/json_values.hpp>
#include <geobuf/geobuf.hpp>
#include <geojson_io.hpp>
#include <nanobind/nanobind.h>
#include <nanobind/stl/array.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/variant.h>

namespace nb = nanobind;
using namespace nb::literals;

namespace
{
using namespace mapbox::geojson;
using GeoJSONInput = std::variant<std::string, nb::dict>;
using EncodeInput = std::variant<std::string, nb::dict, nb::bytes>;

struct ReadGeoJSON
{
    Node operator()(const std::string &text) const
    {
        return ns::json_input::parse(text);
    }
    Node operator()(const nb::dict &value) const
    {
        return Node(binding::from_python(value));
    }
    Node operator()(const nb::bytes &msgpack) const
    {
        return ns::read_msgpack({msgpack.c_str(), msgpack.size()});
    }
};

// Keep Python argument errors separate from malformed values on the wire.
template <class Read> Node read_node(Read read)
{
    try {
        auto node = read();
        if (node.kind == Kind::Null)
            throw nb::value_error("Expected a GeoJSON object");
        return node;
    } catch (const jsoncons::json_exception &e) {
        throw nb::value_error(e.what());
    } catch (const protozero::exception &e) {
        throw nb::value_error(e.what());
    } catch (const std::out_of_range &e) {
        throw nb::value_error(e.what());
    }
}

Node decode(const nb::bytes &data)
{
    return read_node([&] { return Codec().decode(data.c_str(), data.size()); });
}

template <class... Ts> Node parse(const std::variant<Ts...> &data)
{
    return read_node([&] { return std::visit(ReadGeoJSON{}, data); });
}

nb::dict geojson_brief(const std::optional<nb::bytes> &geobuf,
                       const std::optional<GeoJSONInput> &geojson,
                       const std::optional<nb::bytes> &msgpack)
{
    if (geobuf.has_value() + geojson.has_value() + msgpack.has_value() != 1)
        throw nb::value_error(
            "Provide exactly one of geobuf, geojson or msgpack");
    const auto node = geobuf    ? decode(*geobuf)
                      : geojson ? parse(*geojson)
                                : parse(EncodeInput(*msgpack));

    size_t features = node.kind == Kind::Feature;
    if (node.kind == Kind::FeatureCollection)
        features = std::get<Node::Children>(node.data).size();
    size_t count = 0;
    std::array<double, 4> bounds{};
    visit_points(node, [&](const Point &p) {
        if (count == 0)
            bounds = {p.x, p.y, p.x, p.y};
        else {
            bounds[0] = std::min(bounds[0], p.x);
            bounds[1] = std::min(bounds[1], p.y);
            bounds[2] = std::max(bounds[2], p.x);
            bounds[3] = std::max(bounds[3], p.y);
        }
        ++count;
    });
    nb::dict result;
    result["type"] = kinds[int(node.kind)];
    result["num_features"] = features;
    result["num_coordinates"] = count;
    result["has_z"] = ns::xyz(node);
    result["bbox"] = count ? nb::cast(bounds) : nb::none();
    return result;
}

nb::bytes geojson2geobuf(const EncodeInput &data)
{
    const auto node = parse(data);
    const auto bytes = Codec().encode(node, ns::xyz(node) ? 3 : 2);
    return nb::bytes(bytes.data(), bytes.size());
}

nb::dict geobuf2geojson(const nb::bytes &data)
{
    return nb::cast<nb::dict>(binding::python(decode(data).value()));
}
} // namespace

NB_MODULE(_core, m)
{
    m.def("geojson_brief", &geojson_brief, nb::kw_only(),
          "geobuf"_a = nb::none(), "geojson"_a = nb::none(),
          "msgpack"_a = nb::none(),
          "Summarize one GeoJSON, Geobuf or MessagePack value.");
    m.def("geojson2geobuf", &geojson2geobuf, "data"_a,
          "Encode GeoJSON text, a dict or MessagePack bytes as Geobuf.");
    m.def("geobuf2geojson", &geobuf2geojson, "data"_a,
          "Decode Geobuf bytes to a GeoJSON dict.");
}
