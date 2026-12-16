#pragma once
#include <interchange.hpp>
namespace binding
{
inline void bind_io(nb::module_ &m, nb::class_<GeoJSON> &base)
{
    base.def_prop_ro("wkt",
                     [](const GeoJSON &g) { return ns::to_wkt(g.node, -1); });
    base.def_prop_ro(
        "wkb", [](const GeoJSON &g) { return binary(ns::to_wkb(g.node)); });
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
            auto data = ns::to_wkb(g.node, dim, order, srid, flavor == "iso");
            if (hex)
                return nb::cast(ns::io::hex(data));
            return binary(data);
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
                auto one = [&](nb::handle item) -> nb::object {
                    if (item.is_none())
                        return nb::none();
                    try {
                        return wrap(fn(item));
                    } catch (const std::exception &e) {
                        if (policy == "ignore")
                            return nb::none();
                        throw nb::value_error(e.what());
                    }
                };
                if (nb::isinstance<nb::str>(x) ||
                    nb::isinstance<nb::bytes>(x) || x.is_none())
                    return one(x);
                auto a = batch::numpy().attr("asarray")(x, "object");
                auto flat = a.attr("ravel")();
                return batch::apply<Node>(
                    a, [&](size_t i) { return one(flat[i]); });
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
