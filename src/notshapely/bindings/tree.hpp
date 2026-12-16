#pragma once
#include <strtree.hpp>
namespace binding
{
inline nb::object indices(const std::vector<size_t> &left,
                          const std::vector<size_t> &right, bool scalar)
{
    auto np = batch::numpy();
    auto r = np.attr("asarray")(nb::cast(right), "intp");
    if (scalar)
        return r;
    return np.attr("stack")(
        nb::make_tuple(np.attr("asarray")(nb::cast(left), "intp"), r));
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
                     [](const T &t) { return as_array(t.geometries()); })
        .def(
            "query",
            [](const T &t, nb::object x, std::optional<std::string> pred,
               nb::object d) {
                InputArray input(x);
                std::vector<size_t> left, right;
                bool is_dwithin = pred == "dwithin";
                if (is_dwithin && d.is_none())
                    throw nb::value_error("dwithin requires distance");
                nb::object limits = nb::none();
                if (is_dwithin)
                    limits =
                        batch::numpy()
                            .attr("broadcast_to")(d, input.array.attr("shape"))
                            .attr("ravel")();
                for (size_t i = 0; i < input.values.size(); ++i)
                    if (auto p = input.values[i]) {
                        for (auto k :
                             t.query(*p, pred.value_or(""),
                                     is_dwithin ? nb::cast<double>(limits[i])
                                                : 0)) {
                            left.push_back(i);
                            right.push_back(k);
                        }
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
                InputArray input(x);
                std::vector<size_t> ids;
                for (auto p : input.values) {
                    if (!p || is_empty(*p))
                        throw nb::value_error("Missing or empty geometry");
                    ids.push_back(
                        t.nearest(*p, INFINITY, false, false).at(0).first);
                }
                if (!nb::cast<int>(input.array.attr("ndim")))
                    return nb::cast(ids.at(0));
                return batch::numpy()
                    .attr("asarray")(nb::cast(ids), "intp")
                    .attr("reshape")(input.array.attr("shape"));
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
                            d.push_back(hit.second);
                        }
                    }
                auto ids = indices(
                    left, right, nb::cast<int>(input.array.attr("ndim")) == 0);
                if (!distances)
                    return ids;
                return nb::make_tuple(ids, batch::numpy().attr("asarray")(
                                               nb::cast(d), "float64"));
            },
            "geometry"_a.none(), "max_distance"_a = nb::none(),
            "return_distance"_a = false, "exclusive"_a = false,
            "all_matches"_a = true);
}
} // namespace binding
