#include <extras/cubao/densify_polyline.hpp>
#include <extras/hulls.hpp>
#include <nanobind/eigen/dense.h>
#include <nanobind/nanobind.h>
#include <nanobind/stl/array.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/vector.h>

namespace nb = nanobind;
using namespace nb::literals;
namespace
{
using namespace ns::extras;
using Array =
    nb::ndarray<nb::numpy, const double, nb::c_contig, nb::device::cpu>;
using Writable = nb::ndarray<nb::numpy, double, nb::shape<-1, 3>, nb::c_contig,
                             nb::device::cpu>;

Array as_array(nb::handle value)
{
    Array a;
    if (nb::try_cast(value, a, false) &&
        uintptr_t(a.data()) % alignof(double) == 0)
        return a;
    return nb::cast<Array>(
        nb::module_::import_("numpy").attr("require")(value, "float64", "CA"));
}

Eigen::Vector3d anchor(nb::handle obj)
{
    auto a = as_array(obj);
    if (a.ndim() != 1 || a.size() != 3)
        throw nb::value_error(
            "Expected a longitude, latitude, altitude vector");
    return Eigen::Map<const Eigen::Vector3d>(a.data());
}

Eigen::Matrix4d matrix(nb::handle obj)
{
    auto a = as_array(obj);
    if (a.ndim() != 2 || a.shape(0) != 4 || a.shape(1) != 4)
        throw nb::value_error("Expected a 4 by 4 transform matrix");
    return Eigen::Map<const Eigen::Matrix<double, 4, 4, Eigen::RowMajor>>(
        a.data());
}

template <class F> RowVectors xyz(nb::handle obj, F fn)
{
    auto a = as_array(obj);
    if (a.ndim() != 2 || a.shape(1) != 3)
        throw nb::value_error("Expected an N by 3 coordinate array");
    nb::gil_scoped_release release;
    return fn(Eigen::Map<const RowVectors>(a.data(), a.shape(0), 3));
}

hull::Points points(nb::handle input, bool wgs84)
{
    auto a = as_array(input);
    if (a.ndim() == 1 && !a.size())
        return {};
    if (a.ndim() != 2)
        throw nb::value_error("Expected a two-dimensional point array");
    nb::gil_scoped_release release;
    return hull::read_points(a.data(), a.shape(0), a.shape(1), wgs84);
}

Eigen::VectorXi indexes(const hull::Indexes &ids)
{
    return Eigen::Map<const Eigen::VectorXi>(ids.data(), ids.size());
}

nb::object rows(nb::object input, const hull::Indexes &ids)
{
    if (nb::isinstance<nb::list>(input) || nb::isinstance<nb::tuple>(input)) {
        nb::list result;
        for (int i : ids)
            result.append(input[i]);
        return result;
    }
    return input[nb::cast(indexes(ids))];
}

void bind_hulls(nb::module_ &m)
{
    auto convex = [](nb::handle input, bool colinear, bool order) {
        auto p = points(input, false);
        nb::gil_scoped_release release;
        return hull::convex_hull_indexes(p, colinear, order);
    };
    auto concave = [](nb::handle input, double c, double threshold,
                      std::optional<hull::Indexes> seed, bool wgs84) {
        auto p = points(input, wgs84);
        nb::gil_scoped_release release;
        return hull::concave_hull_indexes(p, c, threshold, std::move(seed));
    };
    auto bind = [&](const char *convex_name, const char *concave_name,
                    auto output) {
        m.def(
            convex_name,
            [=](nb::object input, bool colinear, bool order) {
                return output(input, convex(input, colinear, order));
            },
            "points"_a, nb::kw_only(), "include_colinear"_a = false,
            "order_only"_a = false);
        m.def(
            concave_name,
            [=](nb::object input, double c, double threshold,
                std::optional<hull::Indexes> seed, bool wgs84) {
                return output(input, concave(input, c, threshold,
                                             std::move(seed), wgs84));
            },
            "points"_a, nb::kw_only(), "concavity"_a = 2.,
            "length_threshold"_a = 0., "convex_hull_indexes"_a = nb::none(),
            "is_wgs84"_a = false);
    };
    bind("convex_hull", "concave_hull", rows);
    bind("convex_hull_indexes", "concave_hull_indexes",
         [](nb::handle, const hull::Indexes &ids) { return indexes(ids); });
    m.def("orientation", &hull::orientation, "prev"_a, "curr"_a, "next"_a);
    using XY = hull::XY;
    m.def(
        "clockwise",
        [](const XY &a, const XY &b, const XY &c, bool colinear) {
            int turn = hull::orientation(a, b, c);
            return turn < 0 || (colinear && turn == 0);
        },
        "prev"_a, "curr"_a, "next"_a, nb::kw_only(),
        "include_colinear"_a = false);
    m.def(
        "colinear",
        [](const XY &a, const XY &b, const XY &c) {
            return hull::orientation(a, b, c) == 0;
        },
        "prev"_a, "curr"_a, "next"_a);
    m.def(
        "wgs84_to_east_north",
        [](nb::object input) {
            auto p = points(input, true);
            Eigen::Matrix<double, Eigen::Dynamic, 2, Eigen::RowMajor> result(
                p.size(), 2);
            for (size_t i = 0; i < p.size(); ++i)
                result.row(i) << p[i][0], p[i][1];
            return result;
        },
        "wgs84"_a);
}
} // namespace

void bind_array_extras(nb::module_ &m)
{
    using namespace ns::extras;
    bind_hulls(m);
    m.def(
        "densify_polyline",
        [](nb::object input, double gap) {
            auto a = as_array(input);
            if (a.ndim() != 2)
                throw nb::value_error("Expected an N by 2 or N by 3 polyline");
            nb::gil_scoped_release release;
            return densify_polyline(
                Eigen::Map<const Coordinates>(a.data(), a.shape(0), a.shape(1)),
                gap);
        },
        "polyline"_a, "max_gap"_a);
    m.def("lla2ecef", nb::overload_cast<double, double, double>(&lla2ecef),
          "lon"_a, "lat"_a, "alt"_a);
    m.def("ecef2lla", nb::overload_cast<double, double, double>(&ecef2lla),
          "x"_a, "y"_a, "z"_a);
    m.def(
        "lla2ecef",
        [](nb::object x) {
            return xyz(x, [](const auto &v) { return lla2ecef(v); });
        },
        "llas"_a);
    m.def(
        "ecef2lla",
        [](nb::object x) {
            return xyz(x, [](const auto &v) { return ecef2lla(v); });
        },
        "ecefs"_a);
    auto to_enu = [&](const char *name, const char *arg, auto fn, bool cheap) {
        m.def(
            name,
            [fn](nb::object x, nb::object origin, bool use_cheap) {
                std::optional<Eigen::Vector3d> base;
                if (!origin.is_none())
                    base = anchor(origin);
                return xyz(
                    x, [&](const auto &v) { return fn(v, base, use_cheap); });
            },
            nb::arg(arg), nb::kw_only(), "anchor_lla"_a = nb::none(),
            "cheap_ruler"_a = cheap);
    };
    to_enu("lla2enu", "llas", lla2enu, true);
    to_enu("ecef2enu", "ecefs", ecef2enu, false);
    auto from_enu = [&](const char *name, auto fn, bool cheap) {
        m.def(
            name,
            [fn](nb::object x, nb::object origin, bool use_cheap) {
                auto base = anchor(origin);
                return xyz(
                    x, [&](const auto &v) { return fn(v, base, use_cheap); });
            },
            "enus"_a, nb::kw_only(), "anchor_lla"_a, "cheap_ruler"_a = cheap);
    };
    from_enu("enu2lla", enu2lla, true);
    from_enu("enu2ecef", enu2ecef, false);
    m.def("cheap_ruler_k", &cheap_ruler_k, "latitude"_a);
    m.def("R_ecef_enu", &R_ecef_enu, "lon"_a, "lat"_a);
    m.def("T_ecef_enu", nb::overload_cast<double, double, double>(&T_ecef_enu),
          "lon"_a, "lat"_a, "alt"_a);
    m.def(
        "T_ecef_enu", [](nb::object v) { return T_ecef_enu(anchor(v)); },
        "lla"_a);
    m.def(
        "apply_transform",
        [](nb::object t, nb::object coords) {
            auto T = matrix(t);
            return xyz(coords,
                       [&](const auto &v) { return apply_transform(T, v); });
        },
        "T"_a, "coords"_a);
    m.def(
        "apply_transform_inplace",
        [](nb::object t, Writable a, int batch_size) {
            if (uintptr_t(a.data()) % alignof(double))
                throw nb::value_error("Expected aligned float64 coordinates");
            auto T = matrix(t);
            Eigen::Map<RowVectors> coords(a.data(), a.shape(0), 3);
            apply_transform_inplace(T, coords, batch_size);
        },
        "T"_a, "coords"_a.noconvert(), nb::kw_only(), "batch_size"_a = 1000);
}
