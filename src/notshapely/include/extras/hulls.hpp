#pragma once
#include "concave_hull/concaveman.h"
#include "cubao/crs_transform.hpp"

namespace ns::extras::hull
{
inline Points read_points(const double *data, size_t n, size_t stride,
                          bool wgs84)
{
    if (n > std::numeric_limits<int>::max() || stride < 2)
        throw std::invalid_argument("Expected an N by 2 or larger point array");
    Points points;
    points.reserve(n);
    for (size_t i = 0; i < n; ++i, data += stride) {
        if (!std::isfinite(data[0]) || !std::isfinite(data[1]))
            throw std::invalid_argument("Expected finite XY coordinates");
        points.push_back({data[0], data[1]});
    }
    if (wgs84 && n) {
        const auto origin = points.front();
        const auto k = cheap_ruler_k(origin[1]);
        for (auto &v : points) {
            v[0] = (v[0] - origin[0]) * k[0];
            v[1] = (v[1] - origin[1]) * k[1];
        }
    }
    return points;
}
} // namespace ns::extras::hull
