#pragma once
#include <boost/config.hpp>
#include <line_index.hpp>
#include <mapbox/geojson.hpp>
#include <numeric>
#include <optional>
namespace mapbox::geojson
{
// Ray crossings as in cubao/point_in_polygon.hpp, with an explicit boundary
// result. Store owned edges: snapshots may outlive the source geometry.
class PolygonQuery
{
    using XY = planar::P;
    using Side = planar::RobustSide;
    struct Edge
    {
        XY low, high;
        Edge() = default;
        Edge(const Point &a, const Point &b) : low(a.x, a.y), high(b.x, b.y)
        {
            if (a.y > b.y)
                std::swap(low, high);
        }
        // Count the lower endpoint only. Return true on the boundary.
        BOOST_FORCEINLINE bool cross(const XY &p, bool &odd) const
        {
            auto x = p.x(), y = p.y();
            if (y < low.y() || y > high.y() || x > std::max(low.x(), high.x()))
                return false;
            if (x < std::min(low.x(), high.x())) {
                odd ^= y < high.y();
                return false;
            }
            int side = Side::apply(low, high, p);
            if (side > 0 && y < high.y())
                odd = !odd;
            return !side;
        }
    };
    using Source = g::linear_ring<double>;
    struct Ring
    {
        double xmin = INFINITY, xmax = -INFINITY, ymin = INFINITY,
               ymax = -INFINITY;
        double scale = 0;
        bool box = false;
        // One contiguous range per Y stripe, then the edges spanning many
        // stripes. Boundary distance needs a separate, lazy XY index.
        std::vector<size_t> offsets;
        std::vector<Edge> edges;
        mutable std::unique_ptr<planar::LineBlocks> blocks;
        size_t bucket(double y) const
        {
            return std::min(offsets.size() - 2, size_t((y - ymin) * scale));
        }
        explicit Ring(const Source &r)
        {
            std::array<double, 4> bounds{xmin, ymin, xmax, ymax};
            planar::expand_path<true>(bounds, r);
            xmin = bounds[0];
            ymin = bounds[1];
            xmax = bounds[2];
            ymax = bounds[3];
            box = rectangle(r);
        }
        void prepare(const Source &r)
        {
            if (box || r.empty())
                return;
            offsets.clear();
            edges.clear();
            // Prefix sums avoid allocating and growing a vector per stripe.
            // Store an edge spanning more than nine stripes just once.
            if (r.size() > 32 && ymax > ymin && std::isfinite(ymax - ymin)) {
                auto count = std::min<size_t>(8192, r.size() / 4);
                scale = count / (ymax - ymin);
                if (std::isfinite(scale))
                    offsets.resize(1 + count);
            }
            auto visit = [&](auto fn) {
                auto prev = offsets.empty() ? 0 : bucket(r.back().y);
                auto a = &r.back();
                for (auto &b : r) {
                    if (a->x != b.x || a->y != b.y) {
                        auto next = offsets.empty() ? 0 : bucket(b.y);
                        fn(*a, b, std::min(prev, next), std::max(prev, next));
                        prev = next;
                    }
                    a = &b;
                }
            };
            if (offsets.empty())
                edges.reserve(r.size());
            else {
                size_t spanning = 0;
                visit([&](auto &, auto &, size_t first, size_t last) {
                    if (last - first > 8)
                        ++spanning;
                    else
                        for (size_t k = first; k <= last; ++k)
                            ++offsets[k];
                });
                std::partial_sum(offsets.begin(), offsets.end(),
                                 offsets.begin());
                edges.reserve(offsets.back() + spanning);
                edges.resize(offsets.back());
            }
            visit([&](auto &a, auto &b, size_t first, size_t last) {
                Edge e(a, b);
                if (offsets.empty() || last - first > 8)
                    edges.push_back(e);
                else
                    for (size_t k = first; k <= last; ++k)
                        edges[--offsets[k]] = e;
            });
        }
        const planar::LineBlocks *index(const Source &line) const
        {
            if (!blocks && line.size() >= planar::line_index_threshold)
                blocks = std::make_unique<planar::LineBlocks>(line);
            return blocks && !blocks->empty() ? blocks.get() : nullptr;
        }
        // For distance alone the same XY index handles ray casting and
        // nearest edges. Only materialize Y stripes for repeated predicates.
        int locate_path(const XY &p, const Source &r) const
        {
            bool odd = false;
            auto cross = [&](const Point &a, const Point &b) {
                return (a.x != b.x || a.y != b.y) && Edge(a, b).cross(p, odd);
            };
            if (cross(r.back(), r.front()))
                return 0;
            auto scan = [&](size_t begin, size_t end) {
                for (auto i = begin; i < end; ++i)
                    if (cross(r[i], r[i + 1]))
                        return true;
                return false;
            };
            if (auto t = index(r)) {
                if (t->visit({p, {xmax, p.y()}}, [&](size_t i) {
                        return scan(
                            i, std::min(i + planar::block_size, r.size() - 1));
                    }))
                    return 0;
            } else if (scan(0, r.size() - 1))
                return 0;
            return odd ? 1 : -1;
        }
        // -1 outside, 0 boundary, 1 inside. Inline both locate calls so
        // a point predicate with a null source drops the path scan entirely.
        BOOST_FORCEINLINE int locate(const XY &p, const Source *source) const
        {
            double x = p.x(), y = p.y();
            if (x < xmin || x > xmax || y < ymin || y > ymax)
                return -1;
            if (box)
                return x == xmin || x == xmax || y == ymin || y == ymax ? 0 : 1;
            if (source)
                return locate_path(p, *source);
            bool odd = false;
            auto scan = [&](size_t first, size_t end) {
                for (size_t i = first; i < end; ++i)
                    if (edges[i].cross(p, odd))
                        return true;
                return false;
            };
            if (!offsets.empty()) {
                auto i = bucket(y);
                if (scan(offsets[i], offsets[i + 1]))
                    return 0;
            }
            if (scan(offsets.empty() ? 0 : offsets.back(), edges.size()))
                return 0;
            return odd ? 1 : -1;
        }
    };
    bool prepared = false;
    std::vector<std::vector<Ring>> polys;
    void add(const g::polygon<double> &v)
    {
        auto &r = polys.emplace_back();
        if (v.empty() || v.front().empty())
            return;
        r.reserve(v.size());
        for (auto &l : v)
            r.emplace_back(l);
    }

    // Outside a shell the nearest boundary is its exterior. Inside a hole
    // it is that hole's ring. Return its position along with the location.
    static BOOST_FORCEINLINE std::pair<int, size_t>
    locate(const std::vector<Ring> &poly, const XY &p,
           const g::polygon<double> *src)
    {
        int state = poly.front().locate(p, src ? &src->front() : nullptr);
        if (state > 0)
            for (size_t i = 1; i < poly.size(); ++i) {
                int hole = poly[i].locate(p, src ? &(*src)[i] : nullptr);
                if (hole >= 0)
                    return {-hole, i};
            }
        return {state, 0};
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

    explicit PolygonQuery(const Node &v, bool stripes = true)
    {
        if (auto p = std::get_if<g::polygon<double>>(&v.data))
            add(*p);
        else
            for (auto &poly : std::get<g::multi_polygon<double>>(v.data))
                add(poly);
        if (stripes)
            prepare(v);
    }
    bool point_queries_ready() const { return prepared; }
    void prepare(const Node &v)
    {
        if (prepared)
            return;
        auto single = std::get_if<g::polygon<double>>(&v.data);
        for (size_t i = 0; i < polys.size(); ++i) {
            auto &src = single ? *single
                               : std::get<g::multi_polygon<double>>(v.data)[i];
            for (size_t j = 0; j < polys[i].size(); ++j)
                polys[i][j].prepare(src[j]);
        }
        prepared = true;
    }
    bool test(double x, double y, bool inclusive) const
    {
        if (!prepared)
            throw std::logic_error("Prepare polygon before point queries");
        if (!std::isfinite(x) || !std::isfinite(y))
            return false;
        XY p{x, y};
        for (auto &poly : polys) {
            if (poly.empty())
                continue;
            int state = locate(poly, p, nullptr).first;
            if (state > 0 || (inclusive && state == 0))
                return true;
        }
        return false;
    }
    // One-shot callers can skip the Y-stripe build. Reuse the same robust
    // location rules while walking the source rings directly.
    bool test(const Node &v, double x, double y, bool inclusive) const
    {
        if (prepared)
            return test(x, y, inclusive);
        if (!std::isfinite(x) || !std::isfinite(y))
            return false;
        auto single = std::get_if<g::polygon<double>>(&v.data);
        auto multi = std::get_if<g::multi_polygon<double>>(&v.data);
        if (!single && !multi)
            return false;
        XY p{x, y};
        for (size_t i = 0; i < polys.size(); ++i) {
            auto &poly = polys[i];
            if (poly.empty())
                continue;
            auto &source = single ? *single : (*multi)[i];
            int state = locate(poly, p, &source).first;
            if (state > 0 || (inclusive && state == 0))
                return true;
        }
        return false;
    }
    // A whole tree leaf can be accepted or rejected when its rectangle
    // avoids the boundary. Return no decision for mixed or costly leaves.
    std::optional<bool> classify(const planar::Box &block, bool inclusive) const
    {
        if (!prepared || polys.size() != 1 || polys.front().empty())
            return {};
        auto &lo = block.min_corner(), &hi = block.max_corner();
        auto inside = [&](const Ring &r, bool closed) -> std::optional<bool> {
            if (lo.x() > r.xmax || hi.x() < r.xmin || lo.y() > r.ymax ||
                hi.y() < r.ymin)
                return false;
            if (r.box) {
                if (closed ? lo.x() >= r.xmin && hi.x() <= r.xmax &&
                                 lo.y() >= r.ymin && hi.y() <= r.ymax
                           : lo.x() > r.xmin && hi.x() < r.xmax &&
                                 lo.y() > r.ymin && hi.y() < r.ymax)
                    return true;
                return {};
            }
            if (!r.offsets.empty() || r.edges.size() > 32)
                return {};
            // Count crossings at the lower left corner. This parity holds
            // throughout the leaf only if no edge intersects it.
            bool odd = false;
            for (auto &e : r.edges) {
                if (e.low.y() > hi.y() || e.high.y() < lo.y() ||
                    std::max(e.low.x(), e.high.x()) < lo.x())
                    continue;
                if (std::min(e.low.x(), e.high.x()) <= hi.x() &&
                    planar::straddles(block, e.low, e.high))
                    return {};
                if (e.cross(lo, odd))
                    return {};
            }
            return odd;
        };
        auto &poly = polys.front();
        auto shell = inside(poly.front(), inclusive);
        if (!shell || !*shell)
            return shell;
        for (size_t i = 1; i < poly.size(); ++i) {
            // Contact with a hole reverses the shell's boundary rule.
            auto hole = inside(poly[i], !inclusive);
            if (!hole)
                return {};
            if (*hole)
                return false;
        }
        return true;
    }
    template <class F>
    double distance(const Node &v, const Point &point, F boundary) const
    {
        auto single = std::get_if<g::polygon<double>>(&v.data);
        XY p{point.x, point.y};
        bool found = false;
        double best = INFINITY;
        for (size_t i = 0; i < polys.size(); ++i) {
            auto &poly = polys[i];
            if (poly.empty())
                continue;
            found = true;
            auto &shell = poly.front();
            if (best < INFINITY &&
                (point.x < shell.xmin - best || point.x > shell.xmax + best ||
                 point.y < shell.ymin - best || point.y > shell.ymax + best))
                continue;
            auto &src = single ? *single
                               : std::get<g::multi_polygon<double>>(v.data)[i];
            auto [state, j] = locate(poly, p, prepared ? nullptr : &src);
            if (state >= 0)
                return 0;
            auto &ring = poly[j];
            auto &line = src[j];
            best = std::min(best, boundary(line, ring.index(line)));
        }
        return found ? best : NAN;
    }
};
} // namespace mapbox::geojson
