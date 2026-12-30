#pragma once
#include <limits>
#include <line_index.hpp>

namespace ns
{
using Position = mapbox::geojson::Point;
// Prefix lengths, per-segment projection and total length must use the
// same rounding. Scale via hypot if squaring the deltas would lose range.
inline double segment_length(const mapbox::geojson::Point &a,
                             const mapbox::geojson::Point &b)
{
    double dx = b.x - a.x, dy = b.y - a.y;
    double square = dx * dx + dy * dy;
    return std::isnormal(square) ? std::sqrt(square) : std::hypot(dx, dy);
}

namespace op
{
using namespace mapbox::geojson::planar;
using LineString = mapbox::geometry::line_string<double>;

// Use the same cross product for projection, distance and the inclusive
// radius check. Constructing and subtracting a rounded foot can turn a
// collinear hit into a small nonzero distance.
struct SegmentProjection
{
    double length, fraction, distance;
};
inline SegmentProjection segment_projection(const Position &p,
                                            const Position &a,
                                            const Position &b, double best)
{
    double len = segment_length(a, b);
    double dx = b.x - a.x, dy = b.y - a.y;
    double x = p.x - a.x, y = p.y - a.y;
    double square = dx * dx + dy * dy;
    bool scaled = !std::isnormal(square);
    if (scaled && len) {
        dx /= len;
        dy /= len;
        square = len;
    }
    // Distance to the supporting line bounds distance to the segment.
    // Allow for cancellation in the cross product near a collinear edge.
    double lhs = x * dy, rhs = y * dx;
    double cross = std::abs(lhs - rhs);
    constexpr double eps = 8 * std::numeric_limits<double>::epsilon();
    if (!scaled && cross > best * len + eps * (std::abs(lhs) + std::abs(rhs)))
        return {len, 0, INFINITY};
    // Independently rounded products keep retraced segments comparable.
    double dot = x * dx + y * dy;
    double t, d;
    if (dot <= 0 || !len) {
        t = 0;
        d = segment_length(p, a);
    } else if (dot >= square) {
        t = 1;
        d = segment_length(p, b);
    } else {
        t = dot / square;
        d = scaled ? cross : (cross / square) * len;
    }
    return {len, t, d};
}

// Box and segment distances may round a tie in opposite directions.
// Projection must visit all ties, even at zero, to find the earliest offset.
inline double pruning_limit(double best)
{
    return std::nextafter(best * best, INFINITY) *
           (1 + 4 * std::numeric_limits<double>::epsilon());
}
// A point and a segment use the same traversal and pruning rule. Only
// the distance to an individual edge and the query bounds differ.
template <class F>
inline double path_minimum(const Box &bounds, const std::vector<Position> &line,
                           const LineBlocks *tree, F measure)
{
    double best = INFINITY;
    auto scan = [&](size_t first, size_t last) {
        for (size_t i = first; i < last && best != 0; ++i) {
            best = std::min(best, measure(line[i], line[i + 1], best));
        }
    };
    if (tree && !tree->empty()) {
        tree->nearest(bounds, [&](size_t first) {
            scan(first, std::min(first + block_size, line.size() - 1));
            return best == 0 ? 0. : pruning_limit(best);
        });
    } else
        scan(0, line.size() - 1);
    return best;
}

inline double path_distance(const Position &p,
                            const std::vector<Position> &line,
                            const LineBlocks *tree)
{
    auto xy = project(p);
    return path_minimum({xy, xy}, line, tree,
                        [&](const Position &a, const Position &b, double best) {
                            return segment_projection(p, a, b, best).distance;
                        });
}

inline bool segment_box_overlaps(const Position &a, const Position &b,
                                 const Box &box)
{
    auto x = box.min_corner().x(), y = box.min_corner().y();
    auto u = box.max_corner().x(), w = box.max_corner().y();
    return !((a.x < x && b.x < x) || (a.x > u && b.x > u) ||
             (a.y < y && b.y < y) || (a.y > w && b.y > w));
}

// A segment is a common probe in both direct distances and STRtree. Keep
// the original endpoints so parallel edges and points use the same XY math.
struct SegmentQuery
{
    const Position &a, &b;
    Box box;
    SegmentQuery(const Position &a, const Position &b)
        : a(a), b(b), box({std::min(a.x, b.x), std::min(a.y, b.y)},
                          {std::max(a.x, b.x), std::max(a.y, b.y)})
    {
    }
    bool intersects(const Position &c, const Position &d) const
    {
        if (!segment_box_overlaps(c, d, box))
            return false;
        auto crosses = [](const P &a, const P &b, const P &c, const P &d) {
            return RobustSide::apply(a, b, c) * RobustSide::apply(a, b, d) <=
                       0 &&
                   RobustSide::apply(c, d, a) * RobustSide::apply(c, d, b) <= 0;
        };
        // A power-of-two rescaling keeps orientation products in range
        // without introducing a tolerance that could merge distinct lines.
        double span = std::max({std::abs(a.x - b.x), std::abs(a.y - b.y),
                                std::abs(c.x - d.x), std::abs(c.y - d.y)});
        if (span && !std::isnormal(span * span)) {
            int shift = std::isfinite(span) ? -std::ilogb(span) : -1024;
            auto scaled = [shift](const Position &p) {
                return P{std::scalbn(p.x, shift), std::scalbn(p.y, shift)};
            };
            return crosses(scaled(a), scaled(b), scaled(c), scaled(d));
        }
        return crosses(project(a), project(b), project(c), project(d));
    }
    double distance(const Position &c, const Position &d) const
    {
        if (intersects(c, d))
            return 0;
        // For disjoint segments a closest pair contains an endpoint.
        double best = segment_projection(c, a, b, INFINITY).distance;
        best = std::min(best, segment_projection(d, a, b, best).distance);
        best = std::min(best, segment_projection(a, c, d, best).distance);
        return std::min(best, segment_projection(b, c, d, best).distance);
    }
    double distance(const LineString &line, const LineBlocks *tree) const
    {
        if (line.size() == 2)
            return distance(line.front(), line.back());
        return path_minimum(
            box, line, tree,
            [&](const Position &c, const Position &d, double best) {
                Box window{
                    {box.min_corner().x() - best, box.min_corner().y() - best},
                    {box.max_corner().x() + best, box.max_corner().y() + best}};
                if (!segment_box_overlaps(c, d, window))
                    return best;
                return distance(c, d);
            });
    }
};
} // namespace op
} // namespace ns
