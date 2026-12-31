#pragma once
#include <algorithm>
#include <cmath>
#include <mapbox/geojson.hpp>

namespace ns
{
using namespace mapbox::geojson;
inline bool xyz(const Node &n)
{
    if (auto c = std::get_if<Node::Children>(&n.data))
        return std::any_of(c->begin(), c->end(), xyz);
    return n.xyz;
}

// Visit contiguous runs in snapshot order. Dimension belongs to the leaf,
// including when several XY and XYZ leaves share a collection.
template <class F> void coordinate_sequences(const Node &n, F &&fn)
{
    auto visit = [&](auto &&self, const auto &value, bool xyz) -> void {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, Node>)
            std::visit([&](const auto &v) { self(self, v, value.xyz); },
                       value.data);
        else if constexpr (std::is_same_v<T, Point>)
            fn(&value, size_t(1), xyz, false);
        else if constexpr (!std::is_same_v<T, std::monostate>) {
            if constexpr (std::is_same_v<typename T::value_type, Point>) {
                if (!value.empty())
                    fn(value.data(), value.size(), xyz,
                       std::is_same_v<T, g::linear_ring<double>>);
            } else
                for (const auto &v : value)
                    self(self, v, xyz);
        }
    };
    visit(visit, n, false);
}
inline size_t get_num_coordinates(const Node &n)
{
    size_t count = 0;
    coordinate_sequences(
        n, [&](const Point *, size_t size, bool, bool) { count += size; });
    return count;
}

inline void write_positions(const Point *p, size_t size, bool xyz, double *out,
                            size_t dim, double missing_z)
{
    if (dim == 2) {
        for (size_t i = 0; i < size; ++i) {
            out[2 * i] = p[i].x;
            out[2 * i + 1] = p[i].y;
        }
    } else {
        for (size_t i = 0; i < size; ++i) {
            out[3 * i] = p[i].x;
            out[3 * i + 1] = p[i].y;
            out[3 * i + 2] = xyz ? p[i].z : missing_z;
        }
    }
}
// The caller provides space for get_num_coordinates(n) rows. Object
// snapshots pad XY with zero, while Shapely-style exports use NaN.
inline size_t write_coordinates(const Node &n, double *out, size_t dim,
                                double missing_z)
{
    size_t written = 0;
    coordinate_sequences(n, [&](const Point *p, size_t size, bool xyz, bool) {
        write_positions(p, size, xyz, out, dim, missing_z);
        out += size * dim;
        written += size;
    });
    return written;
}
inline std::vector<double> coordinates3(const Node &n)
{
    std::vector<double> out(3 * get_num_coordinates(n));
    write_coordinates(n, out.data(), 3, 0);
    return out;
}

enum class CoordinateMode
{
    XY,
    XYZ,
    Transform, // Retain XY unless the transform creates nonzero Z.
    Preserve // Shapely's three-column assignment retains each input dimension.
};

inline CoordinateMode assignment_mode(const Node &n, bool z)
{
    if (!z)
        return CoordinateMode::XY;
    return n.is_feature_like() ? CoordinateMode::XYZ : CoordinateMode::Preserve;
}

// The reader consumes one position per point in as_numpy() order.
// Keep collection nodes and properties, replacing each leaf independently.
template <class Read>
void update_coordinates(Node &n, CoordinateMode mode, Read &read)
{
    if (auto children = std::get_if<Node::Children>(&n.data)) {
        n.cache.reset();
        for (auto &child : *children)
            update_coordinates(child, mode, read);
        return;
    }
    // Empty geometries carry their dimension even without a position to visit.
    if (mode == CoordinateMode::XY)
        n.xyz = false;
    if (std::holds_alternative<std::monostate>(n.data)) {
        n.cache.reset();
        return;
    }
    // Cached leaves need detached storage. Uncached leaves can reuse their
    // buffers.
    Node::Data detached;
    if (n.cache)
        detached = n.data;
    Node next = std::move(n);
    if (next.cache) {
        next.data = std::move(detached);
        next.cache.reset();
    }
    visit_points(next, [&](auto &p) {
        p = read();
        if (mode == CoordinateMode::XYZ ||
            (mode == CoordinateMode::Transform && p.z != 0))
            next.xyz = true;
        if (!next.xyz)
            p.z = 0;
    });
    n = std::move(next);
}

// Check the entire input before changing a node or invalidating a cache.
// An open GeoJSON ring has no closing row to check. Z is not part of XY
// topology, so the heights at the two ends may differ.
inline void assign_buffer(Node &n, const double *&src, size_t dim,
                          CoordinateMode mode)
{
    const double *pos = src;
    coordinate_sequences(n, [&](const Point *p, size_t count, bool, bool ring) {
        if (ring && p[0].x == p[count - 1].x && p[0].y == p[count - 1].y) {
            auto last = pos + (count - 1) * dim;
            if (pos[0] != last[0] || pos[1] != last[1])
                throw std::invalid_argument("Ring must remain closed in XY");
        }
        pos += count * dim;
    });
    auto read = [&]() {
        Point p(src[0], src[1], dim == 3 ? src[2] : 0);
        src += dim;
        return p;
    };
    update_coordinates(n, mode, read);
}

inline void set_coordinate_buffer(Node &n, const double *data, size_t count,
                                  size_t dim, bool transformed = false)
{
    if ((dim != 2 && dim != 3) || count != get_num_coordinates(n) ||
        (transformed && dim != 3))
        throw std::invalid_argument("Invalid coordinate shape");
    bool finite = true;
    for (size_t i = 0; i < count * dim; ++i)
        finite &= std::isfinite(data[i]);
    if (!finite)
        throw std::invalid_argument("Expected finite coordinates");
    auto mode = transformed ? CoordinateMode::Transform
                : dim == 3  ? CoordinateMode::XYZ
                            : CoordinateMode::XY;
    assign_buffer(n, data, dim, mode);
}
} // namespace ns
