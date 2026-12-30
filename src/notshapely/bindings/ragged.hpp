#pragma once
#include "coordinates.hpp"
#include <nanobind/stl/optional.h>
#include <ragged.hpp>
namespace binding
{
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
            return nb::make_tuple(
                types(data.id),
                position_matrix(data.points.data(), data.points.size(), data.z),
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
}
} // namespace binding
