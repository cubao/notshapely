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
struct CoordinateRows
{
    CoordinateBuffer buffer;
    explicit CoordinateRows(nb::handle obj) : buffer(aligned_doubles(obj))
    {
        if (buffer.ndim() != 2 ||
            (buffer.shape(1) != 2 && buffer.shape(1) != 3))
            throw nb::value_error(
                "Expected coordinates shaped (N, 2) or (N, 3)");
    }
    bool xyz() const { return buffer.shape(1) == 3; }
    size_t size() const { return buffer.shape(0); }
    Position operator()(size_t i) const
    {
        auto p = buffer.data() + i * buffer.shape(1);
        return {p[0], p[1], xyz() ? p[2] : 0};
    }
};
inline nb::object transform(nb::object x, nb::callable fn,
                            std::optional<bool> include_z, bool interleaved,
                            bool per_sequence)
{
    auto np = batch::numpy();
    InputArray a(x);
    bool z = include_z ? *include_z
                       : std::any_of(a.values.begin(), a.values.end(),
                                     [](auto p) { return p && ns::xyz(*p); });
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
        auto input = coordinate_matrix(a, z, false);
        auto result = call(input);
        if (!nb::cast<bool>(np.attr("array_equal")(np.attr("shape")(result),
                                                   input.attr("shape"))))
            throw nb::value_error(
                "Transformation must preserve coordinate shape");
        return assigned_coordinates(x, result, true);
    }
    return batch::apply<Node>(a.array, [&](size_t i) -> nb::object {
        auto p = a.values[i];
        if (!p)
            return nb::none();
        return wrap(ns::transform_sequences(
            *p,
            [&](const auto &pts, bool xyz) {
                CoordinateRows rows(call(matrix(pts, z, xyz)));
                if (rows.xyz() != z)
                    throw nb::value_error(
                        "Transformation changed coordinate dimension");
                std::vector<Position> seq;
                seq.reserve(rows.size());
                for (size_t i = 0; i < rows.size(); ++i) {
                    auto pt = rows(i);
                    if (!xyz)
                        pt.z = 0;
                    seq.push_back(pt);
                }
                return seq;
            },
            z));
    });
}
inline std::vector<size_t> ragged_offsets(nb::handle values)
{
    auto np = batch::numpy();
    auto a = np.attr("asarray")(values);
    auto kind = nb::cast<std::string>(a.attr("dtype").attr("kind"));
    if (nb::cast<int>(a.attr("ndim")) != 1 || (kind != "i" && kind != "u"))
        throw nb::value_error("Expected one-dimensional integer offsets");
    using Indices = nb::ndarray<nb::numpy, const int64_t, nb::c_contig>;
    auto src = nb::cast<Indices>(np.attr("require")(a, "int64", "CA"));
    std::vector<size_t> result;
    result.reserve(src.size());
    for (size_t i = 0; i < src.size(); ++i) {
        auto v = src.data()[i];
        if (v < 0 || uint64_t(v) > SIZE_MAX)
            throw nb::value_error("Invalid offsets");
        result.push_back(size_t(v));
    }
    return result;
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
            for (const auto &idx : data.offsets)
                offsets.append(
                    idx.back() > INT32_MAX
                        ? batch::numeric_array<int64_t>(idx, "int64")
                        : batch::numeric_array<int32_t>(idx, "int32"));
            return nb::make_tuple(types(data.id), matrix(data.points, data.z),
                                  nb::tuple(offsets));
        },
        "geometries"_a, "include_z"_a = nb::none());
    m.def(
        "from_ragged_array",
        [](int id, nb::object coords, nb::object offsets) {
            CoordinateRows rows(coords);
            ns::Ragged data(id, rows.xyz());
            data.offsets.clear();
            if (!offsets.is_none())
                for (auto a : nb::borrow<nb::iterable>(offsets))
                    data.offsets.push_back(ragged_offsets(a));
            return data.decode(rows.size(), rows, [](size_t count, auto get) {
                return batch::geometry_array(batch::numpy(), count, get);
            });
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
