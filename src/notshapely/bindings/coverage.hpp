#pragma once
#include <coverage.hpp>
namespace binding
{
inline nb::object as_array(Node::Children items)
{
    nb::list rows;
    for (auto &v : items)
        rows.append(wrap(std::move(v)));
    return batch::objects(rows);
}
inline void bind_coverage(nb::module_ &m, nb::class_<GeoJSON> &base)
{
    auto offset = [](const GeoJSON &g, double d, int q, std::string style,
                     double limit) {
        return wrap(ns::offset_curve(g.node, d, q, style, limit));
    };
    m.def("offset_curve", offset, "geometry"_a, "distance"_a, "quad_segs"_a = 8,
          "join_style"_a = "round", "mitre_limit"_a = 5.);
    base.def("offset_curve", offset, "distance"_a, "quad_segs"_a = 16,
             "join_style"_a = "round", "mitre_limit"_a = 5.);
    batch::unary(m, "has_m", ns::has_m);
    batch::unary(m, "get_m", ns::get_m);
    base.def_prop_ro("has_m",
                     [](const GeoJSON &g) { return ns::has_m(g.node); });
    m.def(
        "coverage_is_valid",
        [](nb::object x, double gap) {
            return ns::coverage::valid(InputArray(x).values, gap);
        },
        "geometry"_a, "gap_width"_a = 0.);
    m.def(
        "coverage_invalid_edges",
        [](nb::object x, double gap) {
            return as_array(
                ns::coverage::invalid_edges(InputArray(x).values, gap));
        },
        "geometry"_a, "gap_width"_a = 0.);
    m.def(
        "coverage_clean",
        [](nb::object x, double gap, double snap, std::string strategy) {
            return as_array(
                ns::coverage::clean(InputArray(x).values, gap, snap, strategy));
        },
        "geometry"_a, "gap_width"_a = 0., "snapping_distance"_a = -1.,
        "merge_strategy"_a = "longest_border");
    m.def(
        "coverage_simplify",
        [](nb::object x, double t, bool outer) -> nb::object {
            auto v =
                ns::coverage::simplify_shared(InputArray(x).values, t, outer);
            if (batch::is_geometry_handle(x))
                return wrap(std::move(v.at(0)));
            return as_array(std::move(v));
        },
        "geometry"_a, "tolerance"_a, "simplify_boundary"_a = true);
}
} // namespace binding
