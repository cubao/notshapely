#pragma once
#include <cmath>
#include <mapbox/geojson.hpp>
#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>
#include <stdexcept>

// Plain Python values and ordered JSON. A module may supply conversions for
// its own objects without registering them in other extensions.
namespace binding
{
namespace nb = nanobind;
using mapbox::geojson::Json;

inline Json from_python(nb::handle x, Json (*extra)(nb::handle) = nullptr,
                        size_t depth = 0)
{
    // Match the jsoncons reader limit and stop circular Python containers.
    if (depth > 1024)
        throw nb::value_error("JSON nested too deeply");
    if (x.is_none())
        return Json::null();
    if (nb::isinstance<nb::bool_>(x))
        return Json(nb::cast<bool>(x));
    if (nb::isinstance<nb::int_>(x)) {
        int64_t v;
        if (nb::try_cast(x, v))
            return Json(v);
        uint64_t u;
        if (nb::try_cast(x, u))
            return Json(u);
        throw std::overflow_error("JSON integer outside int64/uint64 range");
    }
    if (nb::isinstance<nb::float_>(x)) {
        auto v = nb::cast<double>(x);
        if (!std::isfinite(v))
            throw nb::value_error("Non-finite value");
        return Json(v);
    }
    if (nb::isinstance<nb::str>(x))
        return Json(nb::cast<std::string>(x));
    if (nb::isinstance<nb::dict>(x)) {
        Json j;
        for (auto [k, v] : nb::borrow<nb::dict>(x)) {
            if (!nb::isinstance<nb::str>(k))
                throw nb::type_error("Expected a string key");
            j[nb::cast<std::string>(k)] = from_python(v, extra, depth + 1);
        }
        return j;
    }
    if (nb::isinstance<nb::list>(x) || nb::isinstance<nb::tuple>(x)) {
        Json a(jsoncons::json_array_arg);
        for (auto v : nb::borrow<nb::iterable>(x))
            a.push_back(from_python(v, extra, depth + 1));
        return a;
    }
    if (extra)
        return extra(x);
    throw nb::type_error("Expected a JSON value");
}

inline nb::object python(const Json &j)
{
    if (j.is_null())
        return nb::none();
    if (j.is_object()) {
        nb::dict d;
        for (auto &p : j.object_range())
            d[nb::cast(std::string(p.key()))] = python(p.value());
        return d;
    }
    if (j.is_array()) {
        nb::list a;
        for (auto &v : j.array_range())
            a.append(python(v));
        return a;
    }
    if (j.is_string())
        return nb::cast(j.as<std::string>());
    if (j.is_bool())
        return nb::cast(j.as<bool>());
    if (j.is_double())
        return nb::cast(j.as<double>());
    if (j.is_uint64())
        return nb::cast(j.as<uint64_t>());
    return nb::cast(j.as<int64_t>());
}
} // namespace binding
