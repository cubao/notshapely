#pragma once
#include <aggregate.hpp>

namespace binding
{
using CoordinateBuffer =
    nb::ndarray<nb::numpy, const double, nb::c_contig, nb::device::cpu>;
inline CoordinateBuffer aligned_doubles(nb::handle input,
                                        bool numeric_only = false)
{
    CoordinateBuffer a;
    if (nb::try_cast(input, a, false) &&
        reinterpret_cast<uintptr_t>(a.data()) % alignof(double) == 0)
        return a;
    if (numeric_only) {
        auto kind = nb::cast<std::string>(input.attr("dtype").attr("kind"));
        if (kind != "f" && kind != "i" && kind != "u")
            return {};
    }
    return nb::cast<CoordinateBuffer>(
        batch::numpy().attr("require")(input, "float64", "CA"));
}

inline auto snapshot_array(const Node &n)
{
    size_t count = get_num_coordinates(n);
    // Every element is written below. Avoid zero-initializing a large array.
    std::unique_ptr<double[]> data(new double[3 * count]);
    write_coordinates(n, data.get(), 3, 0);
    nb::capsule owner(data.get(), [](void *v) noexcept {
        delete[] static_cast<double *>(v);
    });
    return nb::ndarray<nb::numpy, const double>(data.release(),
                                                {count, size_t(3)}, owner);
}
inline nb::object coordinate_matrix(const ns::Inputs &values, bool z,
                                    bool index)
{
    auto np = batch::numpy();
    size_t count = ns::count_coordinates(values), dim = z ? 3 : 2;
    auto data = np.attr("empty")(nb::make_tuple(count, dim), "float64");
    auto buf = nb::cast<nb::ndarray<nb::numpy, double, nb::c_contig>>(data);
    nb::object ids;
    nb::ndarray<nb::numpy, intptr_t, nb::c_contig> indices;
    if (index) {
        ids = np.attr("empty")(count, "intp");
        indices = nb::cast<decltype(indices)>(ids);
    }
    size_t k = 0;
    for (size_t i = 0; i < values.size(); ++i)
        if (auto p = values[i]) {
            auto rows =
                ns::write_coordinates(*p, buf.data() + dim * k, dim, NAN);
            if (index)
                std::fill_n(indices.data() + k, rows, intptr_t(i));
            k += rows;
        }
    if (index)
        return nb::make_tuple(data, ids);
    return data;
}
inline nb::object position_matrix(const Position *pts, size_t count, bool z,
                                  bool xyz = true)
{
    size_t dim = z ? 3 : 2;
    auto out =
        batch::numpy().attr("empty")(nb::make_tuple(count, dim), "float64");
    auto view = nb::cast<nb::ndarray<nb::numpy, double, nb::c_contig>>(out);
    for (size_t i = 0; i < count; ++i) {
        auto &p = pts[i];
        auto ptr = view.data() + dim * i;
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

// Work on independent copies through every Python callback. Move the
// completed nodes into the output array only after all calls succeed.
struct CoordinateBatch
{
    nb::object shape;
    bool scalar;
    std::vector<Node> nodes;
    explicit CoordinateBatch(nb::handle x)
        : scalar(batch::is_geometry_handle(x) || x.is_none())
    {
        auto array = batch::objects(x);
        shape = array.attr("shape");
        batch::Operand values(array);
        size_t count = nb::cast<size_t>(array.attr("size"));
        nodes.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            if (auto p = values.get(i))
                nodes.push_back(*p);
            else
                nodes.push_back(ns::missing());
        }
    }
    nb::object result()
    {
        if (scalar)
            return wrap(std::move(nodes.front()));
        auto out =
            batch::geometry_array(batch::numpy(), nodes.size(), [&](size_t i) {
                return std::move(nodes[i]);
            });
        return nb::len(shape) == 1 ? out : out.attr("reshape")(shape);
    }
};

inline nb::object assign_coords(nb::object x, nb::object coords)
{
    CoordinateRows rows(coords);
    CoordinateBatch input(x);
    size_t count = 0;
    for (const auto &n : input.nodes)
        count += get_num_coordinates(n);
    if (count != rows.size())
        throw nb::value_error("Invalid coordinate shape");
    const double *src = rows.buffer.data();
    for (auto &n : input.nodes)
        assign_buffer(n, src, rows.buffer.shape(1),
                      assignment_mode(n, rows.xyz()));
    auto out = input.result();
    if (nb::isinstance(x, batch::numpy().attr("ndarray"))) {
        x[nb::ellipsis()] = out;
        return x;
    }
    return out;
}
} // namespace binding
