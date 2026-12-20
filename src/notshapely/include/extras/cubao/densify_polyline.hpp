// Adapted from cubao/headers include/cubao/densify_polyline.hpp.
#pragma once
#include <Eigen/Core>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace ns::extras
{
using Coordinates =
    Eigen::Matrix<double, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;

inline Coordinates densify_polyline(const Eigen::Ref<const Coordinates> &coords,
                                    double max_gap)
{
    if (coords.cols() != 2 && coords.cols() != 3)
        throw std::invalid_argument("Expected XY or XYZ coordinates");
    if (std::isnan(max_gap) || !coords.allFinite())
        throw std::invalid_argument(
            "Invalid max_gap or non-finite coordinates");
    if (coords.rows() < 2 || max_gap <= 0)
        return coords;

    // Count first so that the output needs just one allocation. A run
    // of identical coordinates contributes only its final point.
    std::vector<int> parts;
    parts.reserve(coords.rows() - 1);
    Eigen::Index count = 1;
    constexpr auto limit = std::numeric_limits<int>::max();
    for (Eigen::Index i = 1; i < coords.rows(); ++i) {
        double gap = (coords.row(i) - coords.row(i - 1)).norm();
        double n = gap == 0 ? 0 : gap <= max_gap ? 1 : std::ceil(gap / max_gap);
        if (!(n <= limit - count))
            throw std::length_error("Too many polyline vertices");
        parts.push_back(int(n));
        count += int(n);
    }
    Coordinates result(count, coords.cols());
    Eigen::Index row = 0;
    for (Eigen::Index i = 0; i + 1 < coords.rows(); ++i) {
        const auto a = coords.row(i), b = coords.row(i + 1);
        const int n = parts[i];
        if (!n)
            continue;
        result.row(row++) = a;
        for (int j = 1; j < n; ++j)
            result.row(row++) = a + (b - a) * (double(j) / n);
    }
    result.row(row) = coords.bottomRows(1);
    return result;
}
} // namespace ns::extras
