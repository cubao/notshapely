#pragma once
#include <aggregate.hpp>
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
    InputArray a(x);
    nb::list result;
    std::vector<size_t> ids;
    for (size_t i = 0; i < a.values.size(); ++i)
        if (auto p = a.values[i]) {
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
    InputArray a(x);
    auto np = batch::numpy();
    size_t count = ns::count_coordinates(a.values), dim = z ? 3 : 2;
    auto data = np.attr("empty")(nb::make_tuple(count, dim), "float64");
    auto buf = nb::cast<nb::ndarray<nb::numpy, double, nb::c_contig>>(data);
    size_t k = 0;
    std::vector<size_t> ids;
    for (size_t i = 0; i < a.values.size(); ++i)
        if (auto p = a.values[i]) {
            auto gather = [&](auto &&self, const Node &v) -> void {
                if (auto children = std::get_if<Node::Children>(&v.data)) {
                    for (auto &c : *children)
                        self(self, c);
                    return;
                }
                visit_points(v, [&](auto &pt) {
                    auto out = buf.data() + dim * k++;
                    out[0] = pt.x;
                    out[1] = pt.y;
                    if (z)
                        out[2] = v.xyz ? pt.z : NAN;
                    if (index)
                        ids.push_back(i);
                });
            };
            gather(gather, *p);
        }
    if (index)
        return nb::make_tuple(data, batch::index_array(ids));
    return data;
}
inline nb::object assign_coords(nb::object x, nb::object coords)
{
    InputArray input(x);
    auto np = batch::numpy();
    auto a = np.attr("ascontiguousarray")(coords, "float64");
    auto buf = nb::cast<nb::ndarray<nb::numpy, const double, nb::c_contig>>(a);
    if (buf.ndim() != 2 ||
        buf.shape(0) != ns::count_coordinates(input.values) ||
        (buf.shape(1) != 2 && buf.shape(1) != 3))
        throw nb::value_error("Invalid coordinate shape");
    const double *src = buf.data();
    auto out = batch::apply<Node>(input.array, [&](size_t i) -> nb::object {
        auto p = input.values.at(i);
        if (!p)
            return nb::none();
        Node result = *p;
        assign_buffer(result, src, buf.shape(1),
                      assignment_mode(*p, buf.shape(1) == 3));
        return wrap(std::move(result));
    });
    if (nb::isinstance(x, np.attr("ndarray"))) {
        x[nb::ellipsis()] = out;
        return x;
    }
    return out;
}
template <class T> nb::object new_geometry(nb::handle type, Node &&value)
{
    auto obj = nb::inst_alloc(type);
    new (nb::inst_ptr<T>(obj)) T(std::move(value));
    nb::inst_mark_ready(obj);
    return obj;
}
// Materialize independent Python values directly in a fresh object array.
// This also avoids building a second C++ snapshot for STRtree.geometries.
template <class F> nb::object geometry_array(nb::handle np, size_t count, F get)
{
    auto out = np.attr("empty")(count, "object");
    batch::ObjectBuffer result(out, true);
    auto point = nb::type<ns::Point>();
    auto line = nb::type<ns::LineString>();
    for (size_t i = 0; i < count; ++i) {
        batch::signal_check(i);
        Node value = get(i);
        if (value.kind == Kind::Point && !value.fields.is_null())
            result.set(i, new_geometry<ns::Point>(point, std::move(value)));
        else if (value.kind == Kind::LineString && !value.fields.is_null())
            result.set(i, new_geometry<ns::LineString>(line, std::move(value)));
        else
            result.set(i, wrap(std::move(value)));
    }
    return out;
}
// Retain the sequence path for subclasses (e.g. masked arrays), object
// arrays containing geometries and non-numeric values.
using CoordinateBuffer =
    nb::ndarray<nb::numpy, const double, nb::c_contig, nb::device::cpu>;
inline CoordinateBuffer numeric_coordinates(nb::handle input)
{
    if (!PyObject_CheckBuffer(input.ptr()) ||
        !input.type().is(batch::numpy().attr("ndarray")))
        return {};
    CoordinateBuffer a;
    if (nb::try_cast(input, a, false) &&
        reinterpret_cast<uintptr_t>(a.data()) % alignof(double) == 0)
        return a;
    auto kind = nb::cast<std::string>(input.attr("dtype").attr("kind"));
    if (kind != "f" && kind != "i" && kind != "u")
        return {};
    return nb::cast<CoordinateBuffer>(
        batch::numpy().attr("require")(input, "float64", "CA"));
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
        auto out = geometry_array(np, size, make);
        return shape.size() == 1 ? out : out.attr("reshape")(nb::cast(shape));
    }
    auto out = geometry_array(np, a.size() / dim, [&](size_t i) {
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
    if (nb::isinstance<GeoJSON>(input))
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
    auto reduce = [&](const char *name, auto fn) {
        m.def(
            name,
            [fn](nb::object v, nb::object axis) {
                InputArray a(v);
                if (axis.is_none())
                    return wrap(fn(a.values));
                auto np = batch::numpy();
                auto moved = np.attr("moveaxis")(a.array, axis, -1);
                auto dims = nb::cast<std::vector<size_t>>(moved.attr("shape"));
                size_t width = dims.back();
                dims.pop_back();
                auto base = np.attr("empty")(nb::cast(dims), "object");
                auto rows = moved.attr("reshape")(base.attr("size"), width);
                return batch::apply<Node>(base, [&](size_t i) {
                    return wrap(fn(InputArray(rows[i]).values));
                });
            },
            "geometries"_a, "axis"_a = nb::none());
    };
    for (auto k : {"union_all", "unary_union", "coverage_union_all",
                   "disjoint_subset_union_all"})
        reduce(k, ns::union_all);
    reduce("intersection_all", ns::intersection_all);
    reduce("symmetric_difference_all", ns::symmetric_difference_all);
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
    for (auto k : {"is_missing", "is_geometry", "is_valid_input"}) {
        m.def(
            k,
            [name = std::string(k)](nb::object x) {
                auto a = batch::objects(x);
                auto flat = a.attr("ravel")();
                return batch::apply<bool>(a, [&](size_t i) {
                    nb::object v = flat[i];
                    bool geom = nb::isinstance<GeoJSON>(v);
                    return nb::cast(name == "is_missing" ? v.is_none()
                                    : name == "is_geometry"
                                        ? geom
                                        : geom || v.is_none());
                });
            },
            "geometry"_a.none());
    }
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
            if (nb::isinstance<GeoJSON>(a))
                a = python(unbox(batch::node(a)).value().at("coordinates"));
            Json rings = array();
            rings.push_back(convert(a));
            for (auto h : nb::borrow<nb::iterable>(holes))
                rings.push_back(
                    nb::isinstance<GeoJSON>(h)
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
