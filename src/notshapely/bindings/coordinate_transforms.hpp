#pragma once
#include <extras/coordinate_transforms.hpp>

namespace binding
{
inline auto coordinate_array(nb::handle input)
{
    // Always work on a private, aligned copy, including for strided views.
    auto data = batch::numpy().attr("array")(input, "float64", "order"_a = "C",
                                             "copy"_a = true);
    return nb::cast<nb::ndarray<nb::numpy, double, nb::c_contig>>(data);
}

inline Position anchor_lla(nb::handle value)
{
    if (batch::is_geometry_handle(value)) {
        const auto &n = unbox(batch::node(value));
        if (auto p = std::get_if<Position>(&n.data))
            return *p;
    } else {
        const auto a = coordinate_array(value);
        if ((a.ndim() == 1 || a.ndim() == 2) &&
            (a.size() == 2 || a.size() == 3)) {
            auto p = a.data();
            return {p[0], p[1], a.size() == 3 ? p[2] : 0};
        }
    }
    throw nb::value_error(
        "Expected anchor_lla as a non-empty Point or XY/XYZ vector");
}

template <class Op> auto convert_array(nb::handle input, Op op)
{
    auto a = coordinate_array(input);
    auto dim = a.ndim() ? a.shape(a.ndim() - 1) : 0;
    if (dim != 2 && dim != 3)
        throw nb::value_error(
            "Expected coordinates of shape (..., 2) or (..., 3)");
    {
        nb::gil_scoped_release release;
        ns::extras::convert_coordinates(a.data(), a.size() / dim, dim, op);
    }
    return a;
}

template <class Op> GeoJSON &convert_in_place(GeoJSON &g, Op op)
{
    ns::extras::convert_coordinates(g.node, op);
    return g;
}

template <class Op>
nb::typed<nb::object, GeoJSON> convert_copy(const GeoJSON &g, Op op)
{
    Node out = g.node;
    ns::extras::convert_coordinates(out, op);
    if (out.fields.is_null())
        return g.kind == 1 ? nb::cast(Geometry{}) : nb::cast(GeoJSON{});
    return wrap(std::move(out));
}

inline void bind_coordinate_transforms(nb::module_ &m,
                                       nb::class_<GeoJSON> &base)
{
    constexpr auto ref = nb::rv_policy::reference_internal;
    auto local = [&](const char *name, const char *input, auto make,
                     auto anchor) {
        base.def(
            name,
            [make](GeoJSON &g, nb::object a) -> GeoJSON & {
                return convert_in_place(g, make(a));
            },
            anchor, ref);
        m.def(
            name,
            [make](const GeoJSON &g, nb::object a) {
                return convert_copy(g, make(a));
            },
            "geometry"_a, anchor);
        m.def(
            name,
            [make](nb::object coords, nb::object a) {
                return convert_array(coords, make(a));
            },
            nb::arg(input), anchor);
    };
    local(
        "lla2enu_cheap", "llas",
        [](nb::handle a) {
            return a.is_none() ? ns::extras::lla2enu_cheap()
                               : ns::extras::lla2enu_cheap(anchor_lla(a));
        },
        "anchor_lla"_a = nb::none());
    local(
        "enu2lla_cheap", "enus",
        [](nb::handle a) { return ns::extras::enu2lla_cheap(anchor_lla(a)); },
        "anchor_lla"_a);

    auto gcj = [&](const char *name, auto op) {
        base.def(
            name,
            [op](GeoJSON &g) -> GeoJSON & { return convert_in_place(g, op); },
            ref);
        m.def(
            name, [op](const GeoJSON &g) { return convert_copy(g, op); },
            "geometry"_a);
        m.def(
            name, [op](nb::object coords) { return convert_array(coords, op); },
            "coords"_a);
        m.def(
            name,
            [op](double lng,
                 double lat) -> nb::typed<nb::tuple, double, double> {
                auto p = op(Position(lng, lat));
                return nb::make_tuple(p.x, p.y);
            },
            "lng"_a, "lat"_a);
    };
    gcj("wgs84_to_gcj02", ns::extras::wgs84_to_gcj02);
    gcj("gcj02_to_wgs84", ns::extras::gcj02_to_wgs84);
}
} // namespace binding
