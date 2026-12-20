// Adapted from cubao/headers include/cubao/crs_transform.hpp.
#pragma once
#include <Eigen/Core>
#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace ns::extras
{
namespace internal
{
constexpr double rad = 3.14159265358979323846 / 180;
constexpr double a = 6378137.0;
constexpr double flattening = 1.0 / 298.257223563;
constexpr double e2 = flattening * (2 - flattening);

// https://github.com/planet36/ecef-geodetic/blob/main/ecef-to-geodetic-funcs.hpp#L3649-L3735
inline void ecef_to_geodetic(const double x, const double y, const double z,
                             double &lon_rad, double &lat_rad, double &ht)
{
    const auto w2 = x * x + y * y;
    const auto w = std::sqrt(w2);
    const auto z2 = z * z;
    lon_rad = std::atan2(y, x);

    constexpr auto a1 = a * e2;
    constexpr auto a2 = a1 * a1;
    constexpr auto a3 = a1 * e2 / 2;
    constexpr auto a4 = 2.5 * a2;
    constexpr auto a5 = a1 + a3;

    const auto r2 = w2 + z2;
    if (r2 == 0)
        throw std::invalid_argument(
            "Earth center has no unique geodetic coordinates");
    const auto r = std::sqrt(r2);

    const auto s2 = z2 / r2;
    const auto c2 = w2 / r2;
    auto u = a2 / r;
    auto v = a3 - a4 / r;

    double s;
    double c;
    double ss;

    // cos(45 deg)^2 == 0.5
    if (c2 > 0.5) // Equatorial
    {
        s = (z / r) * (1 + c2 * (a1 + u + s2 * v) / r);
        lat_rad = std::asin(s);
        ss = s * s;
        c = std::sqrt(1 - ss);
    } else // Polar
    {
        c = (w / r) * (1 - s2 * (a5 - u - c2 * v) / r);
        lat_rad = std::acos(c);
        ss = 1 - c * c;
        s = std::sqrt(ss);

        if (z < 0) {
            lat_rad = -lat_rad;
            s = -s;
        }
    }

    const auto d2 = 1 - e2 * ss;
    const auto Rn = a / std::sqrt(d2);
    const auto Rm = (1 - e2) * Rn / d2;
    const auto rf = (1 - e2) * Rn;
    u = w - Rn * c;
    v = z - rf * s;
    const auto f = c * u + s * v;
    const auto m = c * v - s * u;
    const auto p = m / (Rm + f);

    lat_rad += p;

    ht = f + m * p / 2;
}

inline void geodetic_to_ecef(const double lon_rad, const double lat_rad,
                             const double ht, //
                             double &x, double &y, double &z)
{
    double coslat = std::cos(lat_rad);
    double sinlat = std::sin(lat_rad);
    double coslong = std::cos(lon_rad);
    double sinlong = std::sin(lon_rad);
    double N = a / (std::sqrt(1 - e2 * sinlat * sinlat));
    double NH = N + ht;
    x = NH * coslat * coslong;
    y = NH * coslat * sinlong;
    z = ((1 - e2) * N + ht) * sinlat;
}
} // namespace internal

// note that:
//  lla: lon, lat, alt, in degrees

inline double to_degrees(double r) { return (1.0 / internal::rad) * r; }
inline double to_radians(double d) { return internal::rad * d; }

inline Eigen::Vector3d ecef2lla(double x, double y, double z)
{
    double lon_rad, lat_rad, ht;
    internal::ecef_to_geodetic(x, y, z, lon_rad, lat_rad, ht);
    return {to_degrees(lon_rad), to_degrees(lat_rad), ht};
}
inline Eigen::Vector3d lla2ecef(double lon, double lat, double alt)
{
    Eigen::Vector3d xyz;
    internal::geodetic_to_ecef(to_radians(lon), to_radians(lat), alt, //
                               xyz[0], xyz[1], xyz[2]);
    return xyz;
}

using RowVectors = Eigen::Matrix<double, Eigen::Dynamic, 3, Eigen::RowMajor>;
inline RowVectors ecef2lla(const Eigen::Ref<const RowVectors> &ecefs)
{
    const auto N = ecefs.rows();
    if (!N) {
        return RowVectors(0, 3);
    }
    RowVectors ret = ecefs;
    for (Eigen::Index i = 0; i < N; ++i) {
        internal::ecef_to_geodetic(ret(i, 0), ret(i, 1), ret(i, 2), //
                                   ret(i, 0), ret(i, 1), ret(i, 2));
    }
    ret.col(0) *= (1.0 / internal::rad);
    ret.col(1) *= (1.0 / internal::rad);
    return ret;
}
inline RowVectors lla2ecef(const Eigen::Ref<const RowVectors> &llas)
{
    const auto N = llas.rows();
    if (!N) {
        return RowVectors(0, 3);
    }
    RowVectors ret = llas;
    ret.col(0) *= internal::rad;
    ret.col(1) *= internal::rad;
    for (Eigen::Index i = 0; i < N; ++i) {
        internal::geodetic_to_ecef(ret(i, 0), ret(i, 1), ret(i, 2), //
                                   ret(i, 0), ret(i, 1), ret(i, 2));
    }
    return ret;
}

inline Eigen::Matrix3d R_ecef_enu(double lon, double lat)
{
    lon *= internal::rad;
    lat *= internal::rad;
    const double sl = std::sin(lon), cl = std::cos(lon);
    const double sp = std::sin(lat), cp = std::cos(lat);
    // The columns are the local east, north and up axes in ECEF.
    Eigen::Matrix3d R;
    R << -sl, -sp * cl, cp * cl, cl, -sp * sl, cp * sl, 0, cp, sp;
    return R;
}

// T_ecef_enu: Transform ecef <-- enu
inline Eigen::Matrix4d T_ecef_enu(double lon, double lat, double alt)
{
    Eigen::Matrix4d T;
    T.setIdentity();
    T.topLeftCorner(3, 3) = R_ecef_enu(lon, lat);
    T.topRightCorner(3, 1) = lla2ecef(lon, lat, alt);
    return T;
}
inline Eigen::Matrix4d T_ecef_enu(const Eigen::Vector3d &lla)
{
    return T_ecef_enu(lla[0], lla[1], lla[2]);
}

inline RowVectors apply_transform(const Eigen::Matrix4d &T,
                                  const Eigen::Ref<const RowVectors> &points)
{
    return ((T.topLeftCorner<3, 3>() * points.transpose()).colwise() +
            T.topRightCorner<3, 1>())
        .transpose();
}

inline void apply_transform_inplace(const Eigen::Matrix4d &T,
                                    Eigen::Ref<RowVectors> points,
                                    int batch_size = 1000)
{
    if (batch_size <= 0)
        throw std::invalid_argument("batch_size must be positive");
    Eigen::Index R = points.rows(), r = 0;
    while (r < R) {
        batch_size = std::min<Eigen::Index>(batch_size, R - r);
        points.middleRows(r, batch_size) =
            apply_transform(T, points.middleRows(r, batch_size));
        r += batch_size;
    }
}

inline Eigen::Vector3d cheap_ruler_k(double latitude)
{
    // based on https://github.com/mapbox/cheap-ruler-cpp
    if (!(std::abs(latitude) < 90))
        throw std::invalid_argument(
            "Latitude must be strictly between -90 and 90");
    const double c = std::cos(latitude * internal::rad);
    const double w2 = 1 / (1 - internal::e2 * (1 - c * c));
    const double scale = internal::a * internal::rad * std::sqrt(w2);
    return {scale * c, scale * w2 * (1 - internal::e2), 1};
}

inline RowVectors to_local_frame(const Eigen::Ref<const RowVectors> &ecef,
                                 const Eigen::Vector3d &anchor)
{
    const auto T = T_ecef_enu(anchor);
    return (ecef.rowwise() - T.topRightCorner<3, 1>().transpose()) *
           T.topLeftCorner<3, 3>();
}

inline RowVectors lla2enu(const Eigen::Ref<const RowVectors> &llas,
                          std::optional<Eigen::Vector3d> anchor_lla = {},
                          bool cheap_ruler = true)
{
    if (!llas.rows()) {
        return RowVectors(0, 3);
    }
    if (!anchor_lla) {
        anchor_lla = llas.row(0);
    }
    if (!cheap_ruler) {
        return to_local_frame(lla2ecef(llas), *anchor_lla);
    }
    auto k = cheap_ruler_k((*anchor_lla)[1]);
    RowVectors enus = llas;
    for (int i = 0; i < 3; ++i) {
        enus.col(i).array() -= (*anchor_lla)[i];
        enus.col(i).array() *= k[i];
    }
    return enus;
}
inline RowVectors enu2lla(const Eigen::Ref<const RowVectors> &enus,
                          const Eigen::Vector3d &anchor_lla,
                          bool cheap_ruler = true)
{
    if (!enus.rows()) {
        return RowVectors(0, 3);
    }
    if (!cheap_ruler) {
        return ecef2lla(apply_transform(T_ecef_enu(anchor_lla), enus));
    }
    auto k = cheap_ruler_k(anchor_lla[1]);
    RowVectors llas = enus;
    for (int i = 0; i < 3; ++i) {
        llas.col(i).array() /= k[i];
        llas.col(i).array() += anchor_lla[i];
    }
    return llas;
}

inline RowVectors enu2ecef(const Eigen::Ref<const RowVectors> &enus,
                           const Eigen::Vector3d &anchor_lla,
                           bool cheap_ruler = false)
{
    if (!enus.rows()) {
        return RowVectors(0, 3);
    }
    if (cheap_ruler) {
        return lla2ecef(enu2lla(enus, anchor_lla, cheap_ruler));
    }
    return apply_transform(T_ecef_enu(anchor_lla), enus);
}
inline RowVectors ecef2enu(const Eigen::Ref<const RowVectors> &ecef,
                           std::optional<Eigen::Vector3d> anchor_lla = {},
                           bool cheap_ruler = false)
{
    if (!ecef.rows()) {
        return RowVectors(0, 3);
    }
    if (!anchor_lla) {
        anchor_lla = ecef2lla(ecef(0, 0), ecef(0, 1), ecef(0, 2));
    }
    if (cheap_ruler) {
        return lla2enu(ecef2lla(ecef), anchor_lla, cheap_ruler);
    }
    return to_local_frame(ecef, *anchor_lla);
}

} // namespace ns::extras
