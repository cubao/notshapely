#pragma once
#include <Eigen/Core>
#include <cmath>
#include <mapbox/geojson.hpp>

namespace ns
{
using namespace mapbox::geojson;
inline size_t get_num_coordinates(const Node &n)
{
    size_t count = 0;
    visit_points(n, [&](auto &) { ++count; });
    return count;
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
    if (std::holds_alternative<std::monostate>(n.data))
        return;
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
        if (mode == CoordinateMode::XY)
            next.xyz = false;
        else if (mode == CoordinateMode::XYZ ||
                 (mode == CoordinateMode::Transform && p.z != 0))
            next.xyz = true;
        if (!next.xyz)
            p.z = 0;
    });
    n = std::move(next);
}

inline void assign_buffer(Node &n, const double *&src, size_t dim,
                          CoordinateMode mode)
{
    auto read = [&]() {
        Point p(src[0], src[1], dim == 3 ? src[2] : 0);
        src += dim;
        return p;
    };
    update_coordinates(n, mode, read);
}
} // namespace ns
