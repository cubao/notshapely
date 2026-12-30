#pragma once
#include <strtree.hpp>
namespace binding
{
// Collect sorted tree rows once. Row ends let us write the first output
// axis directly, without keeping a second index per hit during traversal.
template <class Visit> nb::object tree_rows(nb::handle x, Visit visit)
{
    std::vector<size_t> ids;
    if (batch::is_geometry_handle(x)) {
        visit(batch::node(x), 0, ids);
        return batch::index_array(ids);
    }
    auto input = batch::objects(x);
    batch::Operand values(input);
    size_t count = nb::cast<size_t>(input.attr("size"));
    std::vector<size_t> ends(count);
    batch::chunks(count, [&](size_t begin, size_t end) {
        values.reset();
        for (size_t i = begin; i < end; ++i) {
            if (auto p = values.get(i))
                visit(*p, i, ids);
            ends[i] = ids.size();
        }
    });
    if (!nb::cast<int>(input.attr("ndim")))
        return batch::index_array(ids);
    auto out =
        batch::numpy().attr("empty")(nb::make_tuple(2, ids.size()), "intp");
    auto dst = nb::cast<nb::ndarray<nb::numpy, intptr_t, nb::c_contig>>(out);
    size_t start = 0;
    for (size_t i = 0; i < count; ++i) {
        std::fill(dst.data() + start, dst.data() + ends[i], intptr_t(i));
        start = ends[i];
    }
    std::copy(ids.begin(), ids.end(), dst.data() + ids.size());
    return out;
}
inline nb::object tree_query(const ns::STRtree &tree, nb::object x,
                             std::optional<std::string> pred, nb::object d)
{
    ns::STRtree::Filter filter(pred.value_or(""));
    if (filter.needs_distance() && d.is_none())
        throw nb::value_error("dwithin requires distance");
    double radius = 0;
    if (!filter.needs_distance() || batch::scalar_limit(d, radius))
        return tree_rows(x, [&](const Node &g, size_t, auto &ids) {
            tree.append_query(g, filter, radius, ids);
        });
    auto input = batch::objects(x);
    auto np = batch::numpy();
    auto limits = np.attr("broadcast_to")(np.attr("asarray")(d, "float64"),
                                          input.attr("shape"));
    batch::DoubleBuffer distances(limits);
    return tree_rows(input, [&](const Node &g, size_t i, auto &ids) {
        tree.append_query(g, filter, distances.get(i), ids);
    });
}

inline nb::object tree_nearest(const ns::STRtree &tree, nb::object x)
{
    if (!tree.size())
        return nb::none();
    ns::STRtree::Neighbors hits;
    auto nearest = [&](const Node *p) {
        if (p)
            tree.nearest_into(*p, INFINITY, false, false, hits);
        if (!p || hits.empty())
            throw nb::value_error("Missing or empty geometry");
        return hits.front().first;
    };
    if (batch::is_geometry_handle(x))
        return nb::cast(nearest(&batch::node(x)));
    auto input = batch::objects(x);
    batch::Operand values(input);
    if (!nb::cast<int>(input.attr("ndim")))
        return nb::cast(nearest(values.get(0)));
    auto out = batch::numpy().attr("empty")(input.attr("shape"), "intp");
    auto dst = nb::cast<nb::ndarray<nb::numpy, intptr_t, nb::c_contig>>(out);
    batch::chunks(dst.size(), [&](size_t begin, size_t end) {
        values.reset();
        for (size_t i = begin; i < end; ++i)
            dst.data()[i] = intptr_t(nearest(values.get(i)));
    });
    return out;
}
inline nb::object tree_query_nearest(const ns::STRtree &tree, nb::object x,
                                     std::optional<double> max, bool distances,
                                     bool exclude, bool all)
{
    if (max && *max <= 0)
        throw nb::value_error("Expected positive max_distance");
    ns::STRtree::Neighbors hits;
    std::vector<double> d;
    auto ids = tree_rows(x, [&](const Node &g, size_t, auto &rows) {
        tree.nearest_into(g, max.value_or(INFINITY), exclude, all, hits);
        for (auto [id, distance] : hits) {
            rows.push_back(id);
            if (distances)
                d.push_back(distance);
        }
    });
    if (!distances)
        return ids;
    return nb::make_tuple(ids, batch::numeric_array<double>(d, "float64"));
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
        .def("query", &tree_query, "geometry"_a.none(),
             "predicate"_a = nb::none(), "distance"_a = nb::none())
        .def("nearest", &tree_nearest, "geometry"_a.none())
        .def("query_nearest", &tree_query_nearest, "geometry"_a.none(),
             "max_distance"_a = nb::none(), "return_distance"_a = false,
             "exclusive"_a = false, "all_matches"_a = true);
}
} // namespace binding
