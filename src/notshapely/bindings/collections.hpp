#pragma once
#include "coordinates.hpp"
namespace binding
{
struct InputArray
{
    nb::object array;
    ns::Inputs values;
    explicit InputArray(nb::handle x) : array(batch::objects(x))
    {
        batch::Operand flat(array);
        size_t count = nb::cast<size_t>(array.attr("size"));
        values.reserve(count);
        for (size_t i = 0; i < count; ++i)
            values.push_back(flat.get(i));
    }
};
inline nb::object many(nb::handle x, int mode, bool z, bool index)
{
    auto array = batch::objects(x);
    batch::Operand items(array);
    size_t count = nb::cast<size_t>(array.attr("size"));
    nb::list result;
    std::vector<size_t> ids;
    for (size_t i = 0; i < count; ++i)
        if (auto p = items.read_uncached(i)) {
            for (auto &part : ns::components(*p, mode, z)) {
                result.append(wrap(std::move(part)));
                if (index)
                    ids.push_back(i);
            }
        }
    auto data = batch::objects(result);
    if (index)
        return nb::make_tuple(data, batch::index_array(ids));
    return data;
}
inline nb::object coordinates(nb::handle x, bool z, bool index)
{
    return coordinate_matrix(InputArray(x).values, z, index);
}
// Retain the sequence path for subclasses (e.g. masked arrays), object
// arrays containing geometries and non-numeric values.
inline CoordinateBuffer numeric_coordinates(nb::handle input)
{
    if (!PyObject_CheckBuffer(input.ptr()) ||
        !input.type().is(batch::numpy().attr("ndarray")))
        return {};
    return aligned_doubles(input, true);
}

inline std::optional<Node> sequence_node(nb::handle input, Kind kind)
{
    auto a = numeric_coordinates(input);
    if (!a.is_valid() || a.ndim() != 2)
        return {};
    return ns::create_sequence(kind, a.data(), a.shape(0), a.shape(1));
}

inline std::optional<Node> polygon_node(nb::handle shell, nb::handle holes)
{
    auto node = sequence_node(shell, Kind::Polygon);
    if (!node || holes.is_none())
        return node;
    // Only inspect reusable sequences. A generator must be consumed once.
    if (!PyList_CheckExact(holes.ptr()) && !PyTuple_CheckExact(holes.ptr()) &&
        !holes.type().is(batch::numpy().attr("ndarray")))
        return {};
    for (auto h : nb::borrow<nb::iterable>(holes)) {
        auto a = numeric_coordinates(h);
        if (!a.is_valid() || a.ndim() != 2)
            return {};
        ns::append_ring(*node, a.data(), a.shape(0), a.shape(1));
    }
    return node;
}

inline nb::object coordinate_array(nb::handle input, const CoordinateBuffer &a,
                                   int id)
{
    auto np = batch::numpy();
    auto dim = a.shape(a.ndim() - 1);
    if (dim != 2 && dim != 3)
        throw nb::value_error("Expected XY or XYZ");
    if (id != 0) {
        size_t count = a.shape(a.ndim() - 2);
        constexpr Kind kinds[] = {Kind::Point, Kind::LineString,
                                  Kind::LinearRing, Kind::Polygon,
                                  Kind::MultiPoint};
        auto make = [&](size_t i) {
            auto data = a.data();
            return ns::create_sequence(
                kinds[id], count ? data + i * count * dim : data, count, dim);
        };
        if (a.ndim() == 2)
            return wrap(make(0));
        auto shape = nb::cast<std::vector<size_t>>(input.attr("shape"));
        shape.resize(shape.size() - 2);
        size_t size = 1;
        for (auto n : shape)
            size *= n;
        auto out = batch::geometry_array(np, size, make);
        return shape.size() == 1 ? out : out.attr("reshape")(nb::cast(shape));
    }
    auto out = batch::geometry_array(np, a.size() / dim, [&](size_t i) {
        auto p = a.data() + dim * i;
        if (!std::isfinite(p[0]) || !std::isfinite(p[1]) ||
            (dim == 3 && !std::isfinite(p[2])))
            throw nb::value_error("Non-finite value");
        return make_node(Position{p[0], p[1], dim == 3 ? p[2] : 0}, dim == 3);
    });
    if (a.ndim() == 2)
        return out;
    auto shape = nb::cast<std::vector<size_t>>(input.attr("shape"));
    shape.pop_back();
    return out.attr("reshape")(nb::cast(shape));
}
inline nb::object factory(nb::object input, int id, int rank)
{
    if (input.is_none())
        return nb::none();
    if (id <= 4) {
        auto data = numeric_coordinates(input);
        if (data.is_valid() && data.ndim() >= 2 &&
            (id || data.shape(data.ndim() - 1)))
            return coordinate_array(input, data, id);
    }
    if (batch::is_geometry_handle(input))
        input = python(unbox(batch::node(input)).value().at("coordinates"));
    Json a = convert(input);
    auto build = [&](auto &&self, Json &v, int depth) -> nb::object {
        if (depth > rank) {
            nb::list items;
            for (auto &child : v.array_range())
                items.append(self(self, child, depth - 1));
            return batch::objects(items);
        }
        if (v.is_object()) {
            Json coords = v.at("coordinates");
            v = std::move(coords);
        }
        if (id >= 4 && id <= 6)
            for (auto &member : v.array_range())
                if (member.is_object()) {
                    Json coords = member.at("coordinates");
                    member = std::move(coords);
                }
        return wrap(ns::create(id, std::move(v)));
    };
    int depth = 0;
    const Json *cur = &a;
    while (cur->is_array()) {
        ++depth;
        if (cur->empty())
            break;
        cur = &cur->at(0);
    }
    if (id == 3 && cur->is_object())
        rank = 0;
    return build(build, a, depth);
}
inline void bind_collections(nb::module_ &m)
{
    m.def("get_coordinates", coordinates, "geometry"_a.none(),
          "include_z"_a = false, "return_index"_a = false);
    m.def("set_coordinates", assign_coords, "geometry"_a, "coordinates"_a);
    m.def(
        "count_coordinates",
        [](nb::object v) {
            return ns::count_coordinates(InputArray(v).values);
        },
        "geometry"_a.none());
    m.def(
        "total_bounds",
        [](nb::object v) {
            return batch::numpy().attr("array")(
                nb::cast(ns::total_bounds(InputArray(v).values)));
        },
        "geometry"_a.none());
    for (auto k : {"get_parts", "get_rings"})
        m.def(
            k,
            [mode = int(std::string_view(k) == "get_rings")](nb::object v,
                                                             bool index) {
                return many(v, mode, false, index);
            },
            "geometry"_a.none(), "return_index"_a = false);
    m.def(
        "get_segments",
        [](nb::object v, bool z, bool index) { return many(v, 2, z, index); },
        "geometry"_a.none(), "include_z"_a = false, "return_index"_a = false);
    auto reduce = [&](const char *name, ns::SetOp op) {
        m.def(
            name,
            [op](nb::object v, nb::object axis) {
                auto items = batch::objects(v);
                size_t width = nb::cast<size_t>(items.attr("size"));
                std::vector<size_t> shape;
                if (!axis.is_none()) {
                    // Moving the axis changes strides only. Reshaping these
                    // rows first could copy the entire broadcast array.
                    items = batch::numpy().attr("moveaxis")(items, axis, -1);
                    shape = nb::cast<std::vector<size_t>>(items.attr("shape"));
                    width = shape.back();
                    shape.pop_back();
                }
                batch::Operand values(items);
                auto row = [&](size_t i) {
                    values.reset();
                    return ns::reduce(width, op, [&](size_t j) {
                        return values.get(i * width + j);
                    });
                };
                if (shape.empty())
                    return wrap(row(0));
                size_t count = 1;
                for (size_t dim : shape)
                    count *= dim;
                auto out = batch::geometry_array(batch::numpy(), count, row);
                return shape.size() == 1 ? out
                                         : out.attr("reshape")(nb::cast(shape));
            },
            "geometries"_a, "axis"_a = nb::none());
    };
    for (auto k : {"union_all", "unary_union", "coverage_union_all",
                   "disjoint_subset_union_all"})
        reduce(k, ns::SetOp::unite);
    reduce("intersection_all", ns::SetOp::intersection);
    reduce("symmetric_difference_all", ns::SetOp::symmetric);
    for (auto k : {"coverage_union", "disjoint_subset_union"})
        batch::binary_fn(m, k, ns::union_);
    m.def("clip_by_rect",
          [](const GeoJSON &g, double x0, double y0, double x1, double y1) {
              return wrap(ns::clip_by_rect(g.node, x0, y0, x1, y1));
          });
    m.def(
        "prepare",
        [](nb::object x) {
            InputArray a(x);
            for (auto p : a.values)
                if (p)
                    ns::prepare(*p);
        },
        "geometry"_a.none());
    m.def(
        "destroy_prepared",
        [](nb::object x) {
            InputArray a(x);
            for (auto p : a.values)
                if (p)
                    ns::destroy_prepared(*p);
        },
        "geometry"_a.none());
    batch::unary(m, "is_prepared", ns::is_prepared);
    // Input tests also accept non-geometries. Inspect the object slots
    // directly, without coercing their contents to nodes.
    auto input_predicate = [&](const char *name, auto test) {
        m.def(
            name,
            [test](nb::object x) {
                if (x.is_none() || batch::is_geometry_handle(x))
                    return nb::cast(test(x));
                auto a = batch::objects(x);
                batch::ObjectBuffer values(a);
                return batch::numeric_apply<bool>(a, [&](size_t i) {
                    auto item = values.get(i);
                    return test(nb::handle(item ? item : Py_None));
                });
            },
            "geometry"_a.none());
    };
    input_predicate("is_missing", [](nb::handle x) { return x.is_none(); });
    input_predicate("is_geometry", batch::is_geometry_handle);
    input_predicate("is_valid_input", [](nb::handle x) {
        return x.is_none() || batch::is_geometry_handle(x);
    });
    for (int id = 0; id < 3; ++id) {
        m.def(
            id == 0   ? "points"
            : id == 1 ? "linestrings"
                      : "linearrings",
            [id](nb::object a, nb::object y, nb::object z) {
                if (!y.is_none()) {
                    auto np = batch::numpy();
                    auto args = z.is_none()
                                    ? np.attr("broadcast_arrays")(a, y)
                                    : np.attr("broadcast_arrays")(a, y, z);
                    a = np.attr("stack")(args, -1);
                }
                return factory(a, id, id == 0 ? 1 : 2);
            },
            "coords"_a, "y"_a = nb::none(), "z"_a = nb::none());
    }
    m.def(
        "polygons",
        [](nb::object a, nb::object holes) {
            if (holes.is_none())
                return factory(a, 3, 2);
            if (auto node = polygon_node(a, holes))
                return wrap(std::move(*node));
            if (batch::is_geometry_handle(a))
                a = python(unbox(batch::node(a)).value().at("coordinates"));
            Json rings = array();
            rings.push_back(convert(a));
            for (auto h : nb::borrow<nb::iterable>(holes))
                rings.push_back(
                    batch::is_geometry_handle(h)
                        ? unbox(batch::node(h)).value().at("coordinates")
                        : convert(h));
            return wrap(ns::create(3, std::move(rings)));
        },
        "geometries"_a, "holes"_a = nb::none());
    for (int id = 4; id <= 7; ++id) {
        const char *names[] = {"multipoints", "multilinestrings",
                               "multipolygons", "geometrycollections"};
        m.def(names[id - 4], [id](nb::object x) {
            return factory(x, id, id == 7 ? 1 : id - 2);
        });
    }
}
} // namespace binding
