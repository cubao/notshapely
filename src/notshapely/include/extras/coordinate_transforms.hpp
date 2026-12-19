#pragma once
#include <cmath>
#include <coordinates.hpp>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace ns::extras
{
using Coordinate = mapbox::geojson::Point;
namespace detail
{
constexpr double pi = 3.14159265358979323846;
constexpr double rad = pi / 180;

inline Coordinate finite_point(Coordinate p)
{
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
        throw std::invalid_argument("Expected finite coordinates");
    return p;
}

inline void check_latitude(double latitude)
{
    if (!(std::abs(latitude) < 90))
        throw std::invalid_argument(
            "Latitude must be strictly between -90 and 90");
}

// Local linearization of the WGS84 ellipsoid at one shared anchor.
struct LocalFrame
{
    Coordinate origin;
    double east, north;
    explicit LocalFrame(Coordinate anchor) : origin(finite_point(anchor))
    {
        check_latitude(origin.y);
        constexpr double flattening = 1 / 298.257223563;
        constexpr double e2 = flattening * (2 - flattening);
        const double c = std::cos(origin.y * rad);
        const double w2 = 1 / (1 - e2 * (1 - c * c));
        const double scale = 6378137 * rad * std::sqrt(w2);
        east = scale * c;
        north = scale * w2 * (1 - e2);
    }
};

// All frequencies of a GCJ-02 axis are multiples of pi/60. Reuse a
// sine/cosine pair instead of reducing a separate phase for each term.
struct Angle
{
    double s, c;
    Angle operator+(Angle b) const
    {
        return {s * b.c + c * b.s, c * b.c - s * b.s};
    }
    Angle twice() const { return *this + *this; }
    Angle triple() const { return twice() + *this; }
};

struct Harmonics
{
    Angle div30, div12, div3, full;
    explicit Harmonics(double t)
    {
        const double phase = t * (3 * rad);
        const Angle base{std::sin(phase), std::cos(phase)};
        div30 = base.twice();
        div12 = div30.twice() + base;
        div3 = div12.twice().twice();
        full = div3.triple();
    }
    double wave(double amplitude) const
    {
        return (40 * (full.s + 2 * div3.s) +
                amplitude * (div12.s + 2 * div30.s)) /
               3;
    }
    double slope(double amplitude) const
    {
        return (pi / 3) * (40 * (full.c + (2.0 / 3) * div3.c) +
                           amplitude * (div12.c / 12 + div30.c / 15));
    }
};

struct Jacobian
{
    double xx, xy, yx, yy;
};

// The GCJ-02 approximation uses a different ellipsoid from the local frame.
// Compute the displacement without subtracting two nearly equal positions.
inline Coordinate gcj_offset(double lon, double lat, Jacobian *jac = nullptr)
{
    check_latitude(lat);
    constexpr double a = 6378245;
    constexpr double e2 = 0.00669342162296594323;
    const double x = lon - 105, y = lat - 35;
    const double root = std::sqrt(std::abs(x));
    const Harmonics hx(x), hy(y);
    const auto twice = hx.full.twice();
    const auto six = twice.triple();
    const double shared = (40.0 / 3) * (twice.s + six.s);
    const double east =
        300 + x + 2 * y + (x * (x + y) + root) / 10 + shared + hx.wave(300);
    const double north = -100 + 2 * x + 3 * y +
                         (y * (2 * y + x) + 2 * root) / 10 + shared +
                         hy.wave(320);
    const double phi = lat * rad;
    const double sine = std::sin(phi), cosine = std::cos(phi);
    const double w = 1 - e2 * sine * sine;
    const double degrees = std::sqrt(w) / (a * rad);
    const double kx = degrees / cosine, ky = degrees * w / (1 - e2);
    const Coordinate delta{east * kx, north * ky};
    if (jac) {
        // Differentiate the forward map, including the latitude-dependent
        // conversion from metres to degrees. The cosines are already available.
        const double dr = x == 0 ? 0 : root / (2 * x);
        const double ds = (80 * pi / 3) * (twice.c + 3 * six.c);
        const double dw = -rad * e2 * sine * cosine / w;
        jac->xx = 1 + kx * (1 + (2 * x + y + dr) / 10 + ds + hx.slope(300));
        jac->xy = kx * (2 + x / 10) + delta.x * (dw + rad * sine / cosine);
        jac->yx = ky * (2 + (y + 2 * dr) / 10 + ds);
        jac->yy =
            1 + ky * (3 + (4 * y + x) / 10 + hy.slope(320)) + 3 * dw * delta.y;
    }
    return delta;
}

// The derivative of sqrt(abs(lon - 105)) is singular at 105. Newton steps
// can also overshoot near a pole. If needed, bracket longitude while solving
// the much less sensitive latitude equation at each candidate.
inline Coordinate inverse_bracketed(Coordinate target)
{
    auto evaluate = [&](double lon) {
        Coordinate candidate{lon, target.y, target.z};
        for (int i = 0; i < 10; ++i) {
            const auto offset = gcj_offset(lon, candidate.y);
            const double lat = target.y - offset.y;
            if (std::abs(lat - candidate.y) <= 1e-12)
                return std::make_pair(candidate, (lon - target.x) + offset.x);
            candidate.y = lat;
        }
        throw std::invalid_argument("GCJ-02 inverse did not converge");
    };
    double radius = 1;
    for (int i = 0; i < 10; ++i, radius *= 2) {
        double lo = target.x - radius, hi = target.x + radius;
        if (evaluate(lo).second > 0 || evaluate(hi).second < 0)
            continue;
        for (int j = 0; j < 64; ++j) {
            const double mid = lo + (hi - lo) / 2;
            if (lo == mid || mid == hi)
                break;
            const auto [p, residual] = evaluate(mid);
            if (std::abs(residual) <= 1e-12)
                return p;
            (residual < 0 ? lo : hi) = mid;
        }
        break;
    }
    throw std::invalid_argument("GCJ-02 inverse did not converge");
}
} // namespace detail

// Each call creates a fresh operation. Without an explicit origin, the first
// actual coordinate fixes the frame for every part of the input.
inline auto lla2enu_cheap(std::optional<Coordinate> anchor = {})
{
    std::optional<detail::LocalFrame> frame;
    if (anchor)
        frame.emplace(*anchor);
    return [frame](Coordinate p) mutable {
        if (!frame)
            frame.emplace(p);
        return detail::finite_point({(p.x - frame->origin.x) * frame->east,
                                     (p.y - frame->origin.y) * frame->north,
                                     p.z - frame->origin.z});
    };
}

inline auto enu2lla_cheap(Coordinate anchor)
{
    return [frame = detail::LocalFrame(anchor)](Coordinate p) {
        return detail::finite_point({frame.origin.x + p.x / frame.east,
                                     frame.origin.y + p.y / frame.north,
                                     frame.origin.z + p.z});
    };
}

inline Coordinate wgs84_to_gcj02(Coordinate p)
{
    const auto delta = detail::gcj_offset(p.x, p.y);
    return detail::finite_point({p.x + delta.x, p.y + delta.y, p.z});
}

inline Coordinate gcj02_to_wgs84(Coordinate target)
{
    // Solve guess + offset(guess) = target with a two-dimensional Newton step.
    // Check the forward residual before accepting a candidate.
    auto guess = detail::finite_point(target);
    for (int i = 0; i < 10; ++i) {
        detail::Jacobian j;
        const auto delta = detail::gcj_offset(guess.x, guess.y, &j);
        const double dx = (guess.x + delta.x) - target.x;
        const double dy = (guess.y + delta.y) - target.y;
        if (std::abs(dx) <= 3e-14 && std::abs(dy) <= 3e-14)
            return guess;
        const double det = j.xx * j.yy - j.xy * j.yx;
        if (std::abs(det) < 1e-12)
            break;
        guess.x -= (j.yy * dx - j.xy * dy) / det;
        guess.y -= (j.xx * dy - j.yx * dx) / det;
        if (!(std::abs(guess.y) < 90))
            break;
        // Try the cusp itself before selecting a neighbouring root.
        if (i == 1 && std::abs(guess.x - 105) < 1e-7)
            guess.x = 105;
    }
    return detail::inverse_bracketed(target);
}

// The caller owns this scratch buffer. An error may leave it partially filled.
template <class Op>
void convert_coordinates(double *data, size_t count, size_t dim, Op op)
{
    if (dim != 2 && dim != 3)
        throw std::invalid_argument("Expected XY or XYZ coordinates");
    for (size_t i = 0; i < count; ++i, data += dim) {
        auto p = op(Coordinate(data[0], data[1], dim == 3 ? data[2] : 0));
        data[0] = p.x;
        data[1] = p.y;
        if (dim == 3)
            data[2] = p.z;
    }
}

template <class Op> void convert_coordinates(Node &n, Op op)
{
    // Finish all fallible work before replacing any cached coordinates.
    // Preserve the XY/XYZ flag of each leaf in mixed collections.
    std::vector<Coordinate> points;
    points.reserve(get_num_coordinates(n));
    visit_points(n, [&](const Coordinate &p) { points.push_back(op(p)); });
    auto pos = points.begin();
    auto read = [&] { return *pos++; };
    update_coordinates(n, CoordinateMode::Preserve, read);
}
} // namespace ns::extras
