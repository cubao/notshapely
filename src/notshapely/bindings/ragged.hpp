#pragma once
#include <nanobind/stl/optional.h>
#include <ragged.hpp>
namespace binding
{
inline nb::object matrix(const std::vector<Position> &pts, bool z,
                         bool xyz = true)
{
    size_t dim = z ? 3 : 2;
    auto out = batch::numpy().attr("empty")(nb::make_tuple(pts.size(), dim),
                                            "float64");
    auto view = nb::cast<nb::ndarray<nb::numpy, double, nb::c_contig>>(out);
    size_t i = 0;
    for (auto &p : pts) {
        auto ptr = view.data() + dim * i++;
        ptr[0] = p.x;
        ptr[1] = p.y;
        if (z)
            ptr[2] = xyz ? p.z : NAN;
    }
    return out;
}
inline std::vector<Position> positions(nb::handle obj, bool &z)
{
    auto data = batch::numpy().attr("ascontiguousarray")(obj, "float64");
    auto a = nb::cast<nb::ndarray<nb::numpy, const double, nb::c_contig>>(data);
    if (a.ndim() != 2 || (a.shape(1) != 2 && a.shape(1) != 3))
        throw nb::value_error("Expected coordinates shaped (N, 2) or (N, 3)");
    z = a.shape(1) == 3;
    std::vector<Position> pts;
    pts.reserve(a.shape(0));
    for (size_t i = 0; i < a.shape(0); ++i) {
        auto p = a.data() + i * a.shape(1);
        pts.emplace_back(p[0], p[1], z ? p[2] : 0);
    }
    return pts;
}
inline nb::object transform(nb::object x, nb::callable fn,
                            std::optional<bool> include_z, bool interleaved,
                            bool per_sequence)
{
    auto np = batch::numpy();
    InputArray a(x);
    bool z =
        include_z.value_or(std::any_of(a.values.begin(), a.values.end(),
                                       [](auto p) { return p && has_z(*p); }));
    auto call = [&](nb::object data) {
        nb::object out;
        if (interleaved)
            out = fn(data);
        else {
            auto cols = data.attr("T");
            auto res = z ? fn(cols[0], cols[1], cols[2]) : fn(cols[0], cols[1]);
            out = np.attr("stack")(res, -1);
        }
        return out;
    };
    if (!per_sequence) {
        auto input = coordinates(x, z, false);
        auto result = call(input);
        if (!nb::cast<bool>(np.attr("array_equal")(np.attr("shape")(result),
                                                   input.attr("shape"))))
            throw nb::value_error(
                "Transformation must preserve coordinate shape");
        if (nb::cast<int>(a.array.attr("ndim")) == 0)
            return assign_coords(x, result);
        return assign_coords(a.array.attr("copy")(), result);
    }
    return batch::apply<Node>(a.array, [&](size_t i) -> nb::object {
        auto p = a.values[i];
        if (!p)
            return nb::none();
        return wrap(ns::transform_sequences(
            *p,
            [&](const auto &pts, bool xyz) {
                bool out_z = false;
                auto seq = positions(call(matrix(pts, z, xyz)), out_z);
                if (out_z != z)
                    throw nb::value_error(
                        "Transformation changed coordinate dimension");
                if (!xyz)
                    for (auto &pt : seq)
                        pt.z = 0;
                return seq;
            },
            z));
    });
}
inline void bind_ragged(nb::module_ &m)
{
    nb::dict labels;
    labels["MISSING"] = -1;
    for (int i = 0; i < 8; ++i)
        labels[nb::cast(ns::io::upper(ns::io::names[i]))] = i;
    auto types =
        nb::module_::import_("enum").attr("IntEnum")("GeometryType", labels);
    m.attr("GeometryType") = types;
    m.def(
        "empty",
        [](nb::object shape, nb::object type, std::string order) {
            auto np = batch::numpy();
            auto a = np.attr("empty")(shape, "object", "order"_a = order);
            if (!type.is_none()) {
                int id = nb::cast<int>(type);
                if (id < 0 || id > 7)
                    throw nb::value_error("Invalid geometry type");
                for (size_t i = 0; i < nb::cast<size_t>(a.attr("size")); ++i)
                    a.attr("flat").attr("__setitem__")(i,
                                                       wrap(ns::io::empty(id)));
            }
            return a;
        },
        "shape"_a, "geom_type"_a = nb::none(), "order"_a = "C");
    m.def(
        "to_ragged_array",
        [types](nb::object x, std::optional<bool> z) {
            auto data = ns::Ragged::encode(InputArray(x).values, z);
            nb::list offsets;
            for (auto &idx : data.offsets)
                offsets.append(batch::numpy().attr("array")(
                    nb::cast(idx), idx.back() > INT32_MAX ? "int64" : "int32"));
            return nb::make_tuple(types(data.id), matrix(data.points, data.z),
                                  nb::tuple(offsets));
        },
        "geometries"_a, "include_z"_a = nb::none());
    m.def(
        "from_ragged_array",
        [](int id, nb::object coords, nb::object offsets) {
            ns::Ragged data(id, false);
            data.points = positions(coords, data.z);
            data.offsets.clear();
            if (!offsets.is_none())
                for (auto a : nb::borrow<nb::iterable>(offsets))
                    data.offsets.push_back(nb::cast<std::vector<size_t>>(
                        batch::numpy().attr("asarray")(a).attr("tolist")()));
            nb::list out;
            for (auto &n : data.decode())
                out.append(wrap(std::move(n)));
            return batch::objects(out);
        },
        "geometry_type"_a, "coords"_a, "offsets"_a = nb::none());
    for (auto name : {"transform", "transform_coordseq"})
        m.def(
            name,
            [per = std::string_view(name) == "transform_coordseq"](
                nb::object x, nb::callable f, std::optional<bool> z,
                bool interleaved) {
                return transform(x, f, z, interleaved, per);
            },
            "geometry"_a.none(), "transformation"_a, "include_z"_a = false,
            "interleaved"_a = true);
}
} // namespace binding
