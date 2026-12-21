#pragma once
#include <strtree.hpp>
namespace binding
{
inline nb::object indices(const std::vector<size_t> &left,
                          const std::vector<size_t> &right, bool scalar)
{
    if (scalar)
        return batch::index_array(right);
    auto out =
        batch::numpy().attr("empty")(nb::make_tuple(2, right.size()), "intp");
    auto dst = nb::cast<nb::ndarray<nb::numpy, intptr_t, nb::c_contig>>(out);
    std::copy(left.begin(), left.end(), dst.data());
    std::copy(right.begin(), right.end(), dst.data() + right.size());
    return out;
}
inline void bind_tree(nb::module_ &m)
{
    using T = ns::STRtree;
    nb::class_<T>(m, "STRtree")
        .def(
            "__init__",
            [](T *self, nb::object x, int cap) {
                InputArray a(x);
                new (self) T(a.values, cap);
            },
            "geometries"_a, "node_capacity"_a = 10)
        .def("__len__", &T::size)
        .def_prop_ro("geometries",
                     [](const T &t) {
                         return batch::geometry_array(
                             batch::numpy(), t.input_size(),
                             [&](size_t i) { return t.geometry_at(i); });
                     })
        .def(
            "query",
            [](const T &t, nb::object x, std::optional<std::string> pred,
               nb::object d) {
                bool is_dwithin = pred == "dwithin";
                if (is_dwithin && d.is_none())
                    throw nb::value_error("dwithin requires distance");
                auto predicate = pred.value_or("");
                double radius = 0;
                if (batch::is_geometry_handle(x) &&
                    (!is_dwithin || batch::scalar_limit(d, radius)))
                    return batch::index_array(
                        t.query(batch::node(x), predicate, radius));
                InputArray input(x);
                std::vector<size_t> left, right;
                nb::object limits = nb::none();
                if (is_dwithin)
                    limits =
                        batch::numpy()
                            .attr("broadcast_to")(d, input.array.attr("shape"))
                            .attr("ravel")();
                for (size_t i = 0; i < input.values.size(); ++i)
                    if (auto p = input.values[i]) {
                        auto hits = t.query(
                            *p, predicate,
                            is_dwithin ? nb::cast<double>(limits[i]) : 0);
                        left.insert(left.end(), hits.size(), i);
                        right.insert(right.end(), hits.begin(), hits.end());
                    }
                return indices(left, right,
                               nb::cast<int>(input.array.attr("ndim")) == 0);
            },
            "geometry"_a.none(), "predicate"_a = nb::none(),
            "distance"_a = nb::none())
        .def(
            "nearest",
            [](const T &t, nb::object x) -> nb::object {
                if (!t.size())
                    return nb::none();
                if (batch::is_geometry_handle(x)) {
                    auto &g = batch::node(x);
                    if (is_empty(g))
                        throw nb::value_error("Missing or empty geometry");
                    return nb::cast(
                        t.nearest(g, INFINITY, false, false).at(0).first);
                }
                InputArray input(x);
                std::vector<size_t> ids;
                ids.reserve(input.values.size());
                for (auto p : input.values) {
                    if (!p || is_empty(*p))
                        throw nb::value_error("Missing or empty geometry");
                    ids.push_back(
                        t.nearest(*p, INFINITY, false, false).at(0).first);
                }
                if (!nb::cast<int>(input.array.attr("ndim")))
                    return nb::cast(ids.at(0));
                return batch::index_array(ids).attr("reshape")(
                    input.array.attr("shape"));
            },
            "geometry"_a.none())
        .def(
            "query_nearest",
            [](const T &t, nb::object x, std::optional<double> max,
               bool distances, bool exclude, bool all) -> nb::object {
                if (max && *max <= 0)
                    throw nb::value_error("Expected positive max_distance");
                InputArray input(x);
                std::vector<size_t> left, right;
                std::vector<double> d;
                for (size_t i = 0; i < input.values.size(); ++i)
                    if (auto p = input.values[i]) {
                        for (auto hit : t.nearest(*p, max.value_or(INFINITY),
                                                  exclude, all)) {
                            left.push_back(i);
                            right.push_back(hit.first);
                            if (distances)
                                d.push_back(hit.second);
                        }
                    }
                auto ids = indices(
                    left, right, nb::cast<int>(input.array.attr("ndim")) == 0);
                if (!distances)
                    return ids;
                return nb::make_tuple(
                    ids, batch::numeric_array<double>(d, "float64"));
            },
            "geometry"_a.none(), "max_distance"_a = nb::none(),
            "return_distance"_a = false, "exclusive"_a = false,
            "all_matches"_a = true);
}
} // namespace binding
