// Adapted from cubao/concave_hull and mapbox/concaveman (see
// docs/dependencies.md).
#pragma once
#include <algorithm>
#include <array>
#include <boost/geometry/geometries/point_xy.hpp>
#include <boost/geometry/strategy/cartesian/side_robust.hpp>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace ns::extras::hull
{
using XY = std::array<double, 2>;
using Points = std::vector<XY>;
using Indexes = std::vector<int>;

inline int orientation(const XY &a, const XY &b, const XY &c)
{
    namespace bg = boost::geometry;
    using P = bg::model::d2::point_xy<double>;
    using Side =
        bg::strategy::side::side_robust<double,
                                        bg::strategy::side::fp_equals_policy>;
    return Side::apply(P(a[0], a[1]), P(b[0], b[1]), P(c[0], c[1]));
}

inline double squared_distance(const XY &a, const XY &b)
{
    const double dx = a[0] - b[0], dy = a[1] - b[1];
    return dx * dx + dy * dy;
}

// Polar ordering used by the Graham scan in cubao/concave_hull.
inline Indexes polar_order(const Points &p, bool include_colinear)
{
    const auto origin =
        *std::min_element(p.begin(), p.end(), [](auto &a, auto &b) {
            return a[1] == b[1] ? a[0] < b[0] : a[1] < b[1];
        });
    Indexes ids(p.size());
    std::iota(ids.begin(), ids.end(), 0);
    std::stable_sort(ids.begin(), ids.end(), [&](int i, int j) {
        int turn = orientation(origin, p[i], p[j]);
        return turn ? turn < 0
                    : squared_distance(origin, p[i]) <
                          squared_distance(origin, p[j]);
    });
    if (include_colinear) {
        auto first = ids.end() - 1;
        while (first != ids.begin() && p[first[-1]] != origin &&
               !orientation(origin, p[first[-1]], p[ids.back()]))
            --first;
        std::reverse(first, ids.end());
    }
    return ids;
}

inline Indexes convex_hull_indexes(const Points &p,
                                   bool include_colinear = false,
                                   bool order_only = false)
{
    if (p.empty())
        return {};
    if (order_only)
        return polar_order(p, include_colinear);

    // Cull points strictly inside the quadrilateral of XY extrema.
    auto extrema = std::minmax_element(p.begin(), p.end());
    auto left = extrema.first, right = extrema.second;
    auto [bottom, top] =
        std::minmax_element(p.begin(), p.end(), [](auto &a, auto &b) {
            return a[1] == b[1] ? a[0] < b[0] : a[1] < b[1];
        });
    Indexes ids;
    ids.reserve(p.size());
    for (size_t i = 0; i < p.size(); ++i) {
        const auto &v = p[i];
        if (orientation(*left, *bottom, v) <= 0 ||
            orientation(*bottom, *right, v) <= 0 ||
            orientation(*right, *top, v) <= 0 ||
            orientation(*top, *left, v) <= 0)
            ids.push_back(int(i));
    }
    std::sort(ids.begin(), ids.end(),
              [&](int i, int j) { return p[i] == p[j] ? i < j : p[i] < p[j]; });
    ids.erase(std::unique(ids.begin(), ids.end(),
                          [&](int i, int j) { return p[i] == p[j]; }),
              ids.end());
    if (ids.size() < 3)
        return ids;
    if (include_colinear && std::all_of(ids.begin(), ids.end(), [&](int i) {
            return !orientation(*left, *right, p[i]);
        }))
        return ids;

    // Monotone chains, clockwise from the lexicographically first point.
    Indexes result;
    auto chain = [&](auto begin, auto end) {
        auto start = result.size();
        for (auto it = begin; it != end; ++it) {
            while (result.size() >= start + 2) {
                int turn = orientation(p[result[result.size() - 2]],
                                       p[result.back()], p[*it]);
                if (turn < 0 || (include_colinear && turn == 0))
                    break;
                result.pop_back();
            }
            result.push_back(*it);
        }
        result.pop_back();
    };
    chain(ids.begin(), ids.end());
    chain(ids.rbegin(), ids.rend());
    return result;
}
} // namespace ns::extras::hull
