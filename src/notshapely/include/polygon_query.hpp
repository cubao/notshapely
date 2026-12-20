#pragma once
#include <boost/geometry/geometries/point_xy.hpp>
#include <boost/geometry/strategy/cartesian/side_robust.hpp>
#include <mapbox/geojson.hpp>
namespace mapbox::geojson
{
// Ray crossings as in cubao/point_in_polygon.hpp, with an explicit boundary
// result. Store owned edges: snapshots may outlive the source geometry.
class PolygonQuery
{
    using XY = boost::geometry::model::d2::point_xy<double>;
    using Side = boost::geometry::strategy::side::side_robust<
        double, boost::geometry::strategy::side::fp_equals_policy>;
    struct Edge
    {
        XY low, high;
    };
    struct Ring
    {
        double xmin = INFINITY, xmax = -INFINITY, ymin = INFINITY,
               ymax = -INFINITY;
        bool box = false;
        std::vector<std::vector<Edge>> buckets;
        std::vector<Edge> spanning;
        size_t bucket(double y) const
        {
            if (buckets.size() == 1)
                return 0;
            return std::min(
                buckets.size() - 1,
                size_t(((y - ymin) / (ymax - ymin)) * buckets.size()));
        }
        explicit Ring(const g::linear_ring<double> &r)
        {
            for (auto &p : r) {
                if (!std::isfinite(p.x) || !std::isfinite(p.y))
                    throw std::invalid_argument("Expected finite XY");
                xmin = std::min(xmin, p.x);
                xmax = std::max(xmax, p.x);
                ymin = std::min(ymin, p.y);
                ymax = std::max(ymax, p.y);
            }
            box = rectangle(r);
            if (box)
                return;
            size_t count = 1;
            if (r.size() > 32 && ymax > ymin && std::isfinite(ymax - ymin))
                count = std::min<size_t>(1024, r.size() / 8);
            buckets.resize(count);
            for (size_t i = 0; i < r.size(); ++i) {
                auto &a = r[i], &b = r[(i + 1) % r.size()];
                if (a.x == b.x && a.y == b.y)
                    continue;
                Edge e{{a.x, a.y}, {b.x, b.y}};
                if (a.y > b.y)
                    std::swap(e.low, e.high);
                size_t first = bucket(e.low.y()), last = bucket(e.high.y());
                // Bound replication even for highly oscillating boundaries.
                if (last - first > 8)
                    spanning.push_back(e);
                else
                    for (size_t k = first; k <= last; ++k)
                        buckets[k].push_back(e);
            }
        }
        // -1 outside, 0 boundary, 1 inside. Count the lower endpoint only.
        int locate(const XY &p) const
        {
            double x = p.x(), y = p.y();
            if (x < xmin || x > xmax || y < ymin || y > ymax)
                return -1;
            if (box)
                return x == xmin || x == xmax || y == ymin || y == ymax ? 0 : 1;
            bool odd = false;
            auto scan = [&](const auto &edges) {
                for (auto &e : edges) {
                    if (y < e.low.y() || y > e.high.y())
                        continue;
                    if (x > std::max(e.low.x(), e.high.x()))
                        continue;
                    if (x < std::min(e.low.x(), e.high.x())) {
                        odd ^= y < e.high.y();
                        continue;
                    }
                    int side = Side::apply(e.low, e.high, p);
                    if (!side)
                        return true;
                    if (side > 0 && y < e.high.y())
                        odd = !odd;
                }
                return false;
            };
            if (scan(buckets[bucket(y)]) || scan(spanning))
                return 0;
            return odd ? 1 : -1;
        }
    };
    std::vector<std::vector<Ring>> polys;
    void add(const g::polygon<double> &v)
    {
        if (v.empty())
            return;
        auto &r = polys.emplace_back();
        r.reserve(v.size());
        for (auto &l : v)
            r.emplace_back(l);
    }

  public:
    // Four alternating axis-aligned edges, no zero-length sides.
    static bool rectangle(const g::linear_ring<double> &r)
    {
        if (r.size() != 5)
            return false;
        if (r.front().x != r.back().x || r.front().y != r.back().y)
            return false;
        bool vertical = r[0].x == r[1].x;
        for (size_t i = 0; i < 4; ++i) {
            auto &a = r[i], &b = r[i + 1];
            if (!std::isfinite(a.x) || !std::isfinite(a.y) ||
                (a.x == b.x) != vertical || (a.y == b.y) == vertical)
                return false;
            vertical = !vertical;
        }
        return true;
    }

    explicit PolygonQuery(const Node &v)
    {
        if (auto p = std::get_if<g::polygon<double>>(&v.data))
            add(*p);
        else
            for (auto &poly : std::get<g::multi_polygon<double>>(v.data))
                add(poly);
    }
    bool test(double x, double y, bool inclusive) const
    {
        if (!std::isfinite(x) || !std::isfinite(y))
            return false;
        XY p{x, y};
        for (auto &poly : polys) {
            int state = poly[0].locate(p);
            for (size_t i = 1; state > 0 && i < poly.size(); ++i)
                state = -poly[i].locate(p);
            if (state > 0 || (inclusive && state == 0))
                return true;
        }
        return false;
    }
};
} // namespace mapbox::geojson
