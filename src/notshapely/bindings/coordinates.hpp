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

// The capsule assumes ownership only after its construction succeeds.
template <class T>
auto export_buffer(std::unique_ptr<std::remove_const_t<T>[]> data,
                   std::initializer_list<size_t> shape)
{
    nb::capsule owner(data.get(), [](void *v) noexcept {
        delete[] static_cast<std::remove_const_t<T> *>(v);
    });
    return nb::ndarray<nb::numpy, T>(data.release(), shape, owner);
}

inline auto allocate_rows(size_t count, size_t dim)
{
    if (count > size_t(PY_SSIZE_T_MAX) / sizeof(double) / dim)
        throw std::length_error("Too many coordinates");
    return std::unique_ptr<double[]>(new double[dim * count]);
}
inline auto snapshot_array(const Node &n)
{
    size_t count = get_num_coordinates(n);
    auto data = allocate_rows(count, 3);
    write_coordinates(n, data.get(), 3, 0);
    return export_buffer<const double>(std::move(data), {count, 3});
}
inline nb::object coordinate_matrix(const ns::Inputs &values, bool z,
                                    bool index)
{
    // Do not call Python between measuring and filling the buffers. A
    // callback can change the number of rows or replace a view's owner.
    size_t count = ns::count_coordinates(values), dim = z ? 3 : 2;
    auto data = allocate_rows(count, dim);
    std::unique_ptr<intptr_t[]> indices;
    if (index)
        indices.reset(new intptr_t[count]);
    size_t k = 0;
    for (size_t i = 0; i < values.size(); ++i)
        if (auto p = values[i]) {
            auto rows =
                ns::write_coordinates(*p, data.get() + dim * k, dim, NAN);
            if (index)
                std::fill_n(indices.get() + k, rows, intptr_t(i));
            k += rows;
        }
    auto out = export_buffer<double>(std::move(data), {count, dim});
    if (index)
        return nb::make_tuple(
            out, export_buffer<intptr_t>(std::move(indices), {count}));
    return out.cast();
}
inline nb::object position_matrix(const Position *pts, size_t count, bool z,
                                  bool xyz = true)
{
    size_t dim = z ? 3 : 2;
    auto data = allocate_rows(count, dim);
    ns::write_positions(pts, count, xyz, data.get(), dim, NAN);
    return export_buffer<double>(std::move(data), {count, dim}).cast();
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
            batch::object_array(batch::numpy(), nodes.size(),
                                [&](size_t i) { return std::move(nodes[i]); });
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
