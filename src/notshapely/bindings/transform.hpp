#pragma once
#include "coordinates.hpp"
#include <transform.hpp>

namespace binding
{
struct Transformation
{
    nb::callable fn;
    bool interleaved;
    CoordinateRows call(nb::object data, bool z) const
    {
        if (interleaved)
            return CoordinateRows(fn(data));
        auto cols = data.attr("T");
        auto res = z ? fn(cols[0], cols[1], cols[2]) : fn(cols[0], cols[1]);
        return CoordinateRows(batch::numpy().attr("stack")(res, -1));
    }
    void sequences(CoordinateBatch &input, std::optional<bool> include_z) const
    {
        for (auto &n : input.nodes) {
            bool z = include_z ? *include_z : ns::xyz(n);
            auto run = [&](const Position *points, size_t count, bool xyz) {
                auto rows = call(position_matrix(points, count, z, xyz), z);
                if (rows.xyz() != z)
                    throw nb::value_error(
                        "Transformation changed coordinate dimension");
                return rows;
            };
            ns::transform_sequences(n, z, run);
        }
    }
    // With inferred dimensions, make one call per dimension and scatter
    // each group back into the original positions.
    void group(CoordinateBatch &input, bool z, bool infer) const
    {
        auto selected = [&](const Node &n) {
            return !infer || ns::xyz(n) == z;
        };
        ns::Inputs values;
        values.reserve(input.nodes.size());
        for (const auto &n : input.nodes)
            if (selected(n))
                values.push_back(&n);
        auto data = coordinate_matrix(values, z, false);
        size_t count = nb::cast<size_t>(data.attr("shape")[0]);
        auto rows = call(data, z);
        if (rows.size() != count || rows.xyz() != z)
            throw nb::value_error(
                "Transformation must preserve coordinate shape");
        const double *src = rows.buffer.data();
        auto mode = z ? CoordinateMode::Preserve : CoordinateMode::XY;
        for (auto &n : input.nodes)
            if (selected(n))
                assign_buffer(n, src, z ? 3 : 2, mode);
    }
};

inline void bind_transform(nb::module_ &m)
{
    for (auto name : {"transform", "transform_coordseq"})
        m.def(
            name,
            [per = std::string_view(name) == "transform_coordseq"](
                nb::object x, nb::callable fn, std::optional<bool> z,
                bool interleaved) {
                CoordinateBatch input(x);
                Transformation transform{std::move(fn), interleaved};
                if (per)
                    transform.sequences(input, z);
                else if (z)
                    transform.group(input, *z, false);
                else {
                    transform.group(input, true, true);
                    transform.group(input, false, true);
                }
                return input.result();
            },
            "geometry"_a.none(), "transformation"_a, "include_z"_a = false,
            "interleaved"_a = true);
}
} // namespace binding
