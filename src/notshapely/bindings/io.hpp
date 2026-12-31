#pragma once
#include <interchange.hpp>
#include <nanobind/stl/string_view.h>
#include <nanobind/stl/variant.h>
#include <polyline.hpp>
namespace binding
{
inline int polyline_digits(nb::int_ value)
{
    if (nb::isinstance<nb::bool_>(value))
        throw nb::type_error("Expected an integer polyline precision");
    int digits;
    if (!nb::try_cast(value, digits))
        throw nb::value_error("Invalid polyline precision");
    return digits;
}
inline std::optional<int> polyline_z(const std::optional<nb::int_> &value)
{
    if (value)
        return polyline_digits(*value);
    return {};
}
inline nb::bytes wkb_bytes(const Node &n, int dim = 3, int order = -1,
                           bool srid = false, bool iso = false)
{
    nb::bytes out;
    ns::io::WkbWriter::encode(n, dim, order, srid, iso, [&](size_t size) {
        if (size > PY_SSIZE_T_MAX)
            throw std::length_error("WKB too large for Python");
        out = nb::bytes(nullptr, size);
        return PyBytes_AsString(out.ptr());
    });
    return out;
}
inline void bind_io(nb::module_ &m, nb::class_<GeoJSON> &base)
{
    auto encode = [](const GeoJSON &g, nb::int_ precision,
                     const std::optional<nb::int_> &z) {
        return ns::to_polyline(g.node, polyline_digits(precision),
                               polyline_z(z));
    };
    m.def("to_polyline", encode, "geometry"_a, nb::kw_only(), "precision"_a = 5,
          "z_precision"_a = nb::none());
    base.def("to_polyline", encode, nb::kw_only(), "precision"_a = 5,
             "z_precision"_a = nb::none());
    m.def(
        "from_polyline",
        [](std::string_view data, nb::int_ precision,
           const std::optional<nb::int_> &z)
            -> std::variant<Typed<2>, Typed<4>> {
            auto n = ns::from_polyline(data, polyline_digits(precision),
                                       polyline_z(z));
            if (n.kind == Kind::Point)
                return Typed<2>(std::move(n));
            return Typed<4>(std::move(n));
        },
        "data"_a, nb::kw_only(), "precision"_a = 5,
        "z_precision"_a = nb::none());
    base.def_prop_ro("wkt",
                     [](const GeoJSON &g) { return ns::to_wkt(g.node, -1); });
    base.def_prop_ro("wkb", [](const GeoJSON &g) { return wkb_bytes(g.node); });
    base.def_prop_ro("wkb_hex", [](const GeoJSON &g) {
        return ns::io::hex(ns::to_wkb(g.node));
    });
    m.def(
        "to_wkt",
        [](const GeoJSON &g, int p, bool trim, int dim, bool old) {
            return ns::to_wkt(g.node, p, trim, dim, old);
        },
        "geometry"_a, "rounding_precision"_a = 6, "trim"_a = true,
        "output_dimension"_a = 3, "old_3d"_a = false);
    m.def(
        "to_wkb",
        [](const GeoJSON &g, bool hex, int dim, int order, bool srid,
           std::string flavor) -> nb::object {
            if (flavor != "iso" && flavor != "extended")
                throw nb::value_error("Unknown WKB flavor");
            if (hex)
                return nb::cast(ns::io::hex(
                    ns::to_wkb(g.node, dim, order, srid, flavor == "iso")));
            return wkb_bytes(g.node, dim, order, srid, flavor == "iso");
        },
        "geometry"_a, "hex"_a = false, "output_dimension"_a = 3,
        "byte_order"_a = -1, "include_srid"_a = false, "flavor"_a = "extended");
    batch::unary(m, "to_geojson", ns::to_geojson);
    batch::unary(m, "get_srid", ns::get_srid);
    m.def(
        "set_srid",
        [](const GeoJSON &g, int id) { return wrap(ns::set_srid(g.node, id)); },
        "geometry"_a, "srid"_a);
    auto reader = [&](const char *name, auto fn) {
        m.def(
            name,
            [fn](nb::object x, std::string policy) -> nb::object {
                if (policy != "raise" && policy != "ignore")
                    throw nb::value_error("Expected raise or ignore");
                auto one = [&](nb::handle item) -> Node {
                    if (!item.is_valid() || item.is_none())
                        return missing();
                    try {
                        return fn(item);
                    } catch (const std::exception &e) {
                        if (policy == "ignore")
                            return missing();
                        throw nb::value_error(e.what());
                    }
                };
                if (nb::isinstance<nb::str>(x) ||
                    nb::isinstance<nb::bytes>(x) || x.is_none())
                    return wrap(one(x));
                auto a = batch::numpy().attr("asarray")(x, "object");
                batch::ObjectBuffer data(a);
                return batch::object_apply(a, [&](size_t i) {
                    auto item = nb::borrow<nb::object>(data.get(i));
                    return one(item);
                });
            },
            "geometry"_a.none(), "on_invalid"_a = "raise");
    };
    reader("from_wkt",
           [](nb::handle v) { return ns::from_wkt(nb::cast<std::string>(v)); });
    reader("from_geojson", [](nb::handle v) {
        return ns::from_geojson(nb::cast<std::string>(v));
    });
    reader("from_wkb", [](nb::handle v) {
        if (nb::isinstance<nb::bytes>(v)) {
            auto b = nb::borrow<nb::bytes>(v);
            return ns::from_wkb({b.c_str(), b.size()});
        }
        return ns::from_wkb(ns::io::unhex(nb::cast<std::string>(v)));
    });
}
} // namespace binding
