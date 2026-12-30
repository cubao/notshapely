#pragma once
#include "buffers.hpp"
// Use numpy for shape broadcasting; kernels always operate on native nodes.
namespace batch
{
inline bool is_geometry_handle(nb::handle x)
{
    return nb::isinstance<GeoJSON>(x) || nb::isinstance<GeometryView>(x);
}
inline size_t signal_interval = 10000;
inline void signal_check(size_t i)
{
    if (i % signal_interval == 0 && PyErr_CheckSignals() != 0)
        throw nb::python_error();
}
inline nb::object numpy() { return nb::module_::import_("numpy"); }
// Allocate the final NumPy buffer once, without boxing every C++ element.
template <class T, class U>
nb::object numeric_array(const std::vector<U> &values, const char *dtype)
{
    auto out = numpy().attr("empty")(values.size(), dtype);
    auto dst = nb::cast<nb::ndarray<nb::numpy, T, nb::c_contig>>(out);
    std::copy(values.begin(), values.end(), dst.data());
    return out;
}
inline nb::object index_array(const std::vector<size_t> &values)
{
    return numeric_array<intptr_t>(values, "intp");
}
inline nb::object objects(nb::handle x)
{
    auto np = numpy();
    if (is_geometry_handle(x) || x.is_none()) {
        auto out = np.attr("empty")(nb::tuple(), "object");
        out[nb::tuple()] = x;
        return out;
    }
    if (nb::isinstance<nb::list>(x) || nb::isinstance<nb::tuple>(x)) {
        bool vector = true;
        for (auto v : nb::borrow<nb::iterable>(x))
            if (!v.is_none() && !is_geometry_handle(v)) {
                vector = false;
                break;
            }
        if (vector) {
            auto a = np.attr("empty")(nb::len(x), "object");
            size_t i = 0;
            for (auto v : nb::borrow<nb::iterable>(x))
                a[i++] = v;
            return a;
        }
        nb::list rows;
        for (auto item : nb::borrow<nb::iterable>(x))
            rows.append(objects(item));
        if (nb::len(rows))
            return np.attr("stack")(rows);
    }
    return np.attr("asarray")(x, "object");
}
inline const Node &node(nb::handle x)
{
    if (nb::isinstance<GeometryView>(x))
        return nb::cast<const GeometryView &>(x).node();
    return nb::cast<const GeoJSON &>(x).node;
}
template <class T> nb::object result(T x)
{
    if constexpr (std::is_same_v<T, Node>)
        return wrap(std::move(x));
    else if constexpr (std::is_same_v<T, std::array<double, 4>>)
        return nb::make_tuple(x[0], x[1], x[2], x[3]);
    else
        return nb::cast(x);
}
template <class T> T missing_value(const std::string &name)
{
    if constexpr (std::is_same_v<T, bool>)
        return false;
    else if constexpr (std::is_same_v<T, std::array<double, 4>>)
        return {NAN, NAN, NAN, NAN};
    else if constexpr (std::is_integral_v<T>)
        return name.find("get_num_") == 0 ? 0 : -1;
    else
        return std::numeric_limits<T>::quiet_NaN();
}
template <class T> nb::object absent(const std::string &name)
{
    if constexpr (std::is_arithmetic_v<T> ||
                  std::is_same_v<T, std::array<double, 4>>)
        return result(missing_value<T>(name));
    return nb::none();
}
template <class T, class F> nb::object apply(nb::object a, F fn)
{
    auto np = numpy();
    nb::object dims = a.attr("shape");
    if (nb::len(dims) == 0)
        return fn(0);
    const char *dtype =
        std::is_same_v<T, bool>                                     ? "bool"
        : std::is_integral_v<T>                                     ? "int32"
        : std::is_same_v<T, Node> || std::is_same_v<T, std::string> ? "object"
                                                                    : "float64";
    auto size = nb::cast<size_t>(a.attr("size"));
    if constexpr (std::is_same_v<T, std::array<double, 4>>) {
        auto out = np.attr("empty")(nb::make_tuple(size, 4), dtype);
        for (size_t i = 0; i < size; i++) {
            signal_check(i);
            out[i] = fn(i);
        }
        return out.attr("reshape")(dims + nb::make_tuple(4));
    } else {
        auto out = np.attr("empty")(size, dtype);
        for (size_t i = 0; i < size; i++) {
            signal_check(i);
            out[i] = fn(i);
        }
        return out.attr("reshape")(dims);
    }
}
struct Operand
{
    std::optional<ObjectBuffer> storage;
    nb::handle point_type = nb::type<ns::Point>();
    nb::handle line_type = nb::type<ns::LineString>();
    nb::handle owner;
    const Node *fixed = nullptr;
    PyObject *previous = nullptr;
    const Node *cached = nullptr;
    explicit Operand(nb::handle obj)
    {
        if (is_geometry_handle(obj))
            owner = obj;
        else
            storage.emplace(obj);
        reset();
    }
    // A Python signal handler can replace a geometry or clear its cache.
    void reset()
    {
        previous = nullptr;
        cached = nullptr;
        if (owner.is_valid())
            fixed = &node(owner);
    }
    const Node *resolve(nb::handle v) const
    {
        if (!v.is_valid() || v.is_none())
            return nullptr;
        // Bypass conversions only for exact, initialized native types.
        if (v.type().is(point_type) && nb::inst_ready(v))
            return &nb::inst_ptr<ns::Point>(v)->node;
        if (v.type().is(line_type) && nb::inst_ready(v))
            return &nb::inst_ptr<ns::LineString>(v)->node;
        return &node(v);
    }
    nb::handle item(size_t i) const
    {
        return owner.is_valid() ? owner : nb::handle(storage->get(i));
    }
    // Python object allocation and user conversions can replace a live view.
    // Use a fresh lookup for those loops and cache only in native chunks.
    const Node *read_uncached(size_t i) const { return resolve(item(i)); }
    const Node *get(size_t i)
    {
        if (fixed)
            return fixed;
        auto raw = storage->get(i);
        if (raw != previous) {
            cached = resolve(raw);
            previous = raw;
        }
        return cached;
    }
    bool repeats(size_t i, size_t size) const
    {
        return i + 1 < size && storage->get(i + 1) == previous;
    }
};
template <class T> nb::object new_geometry(nb::handle type, Node &&value)
{
    auto obj = nb::inst_alloc(type);
    new (nb::inst_ptr<T>(obj)) T(std::move(value));
    nb::inst_mark_ready(obj);
    return obj;
}
// Materialize independent Python values directly in a fresh object array.
// This also avoids building a second C++ snapshot for STRtree.geometries.
template <class F> nb::object geometry_array(nb::handle np, size_t count, F get)
{
    auto out = np.attr("empty")(count, "object");
    ObjectBuffer result(out, true);
    auto point = nb::type<ns::Point>();
    auto line = nb::type<ns::LineString>();
    for (size_t i = 0; i < count; ++i) {
        signal_check(i);
        Node value = get(i);
        if (value.kind == Kind::Point && !value.fields.is_null())
            result.set(i, new_geometry<ns::Point>(point, std::move(value)));
        else if (value.kind == Kind::LineString && !value.fields.is_null())
            result.set(i, new_geometry<ns::LineString>(line, std::move(value)));
        else
            result.set(i, wrap(std::move(value)));
    }
    return out;
}

template <class F> nb::object geometry_apply(nb::handle layout, F fn)
{
    nb::object dims = layout.attr("shape");
    if (!nb::len(dims))
        return wrap(fn(0));
    auto result =
        geometry_array(numpy(), nb::cast<size_t>(layout.attr("size")), fn);
    return nb::len(dims) == 1 ? result : result.attr("reshape")(dims);
}

template <class F> nb::object map_geometry(nb::handle x, F fn)
{
    if (x.is_none())
        return nb::none();
    if (is_geometry_handle(x))
        return wrap(fn(node(x)));
    auto a = objects(x);
    Operand values(a);
    return geometry_apply(a, [&](size_t i) {
        auto p = values.read_uncached(i);
        return p ? fn(*p) : missing();
    });
}

// Python callbacks can invalidate borrowed pointers to prepared geometry.
// Run a contiguous chunk without entering Python, then reacquire any caches.
template <class F> void chunks(size_t count, F fn)
{
    for (size_t begin = 0; begin < count;) {
        if (PyErr_CheckSignals() != 0)
            throw nb::python_error();
        size_t end = begin + std::min(count - begin, signal_interval);
        fn(begin, end);
        begin = end;
    }
}
template <class F> nb::object booleans(nb::handle shape, F fn)
{
    if (!nb::len(shape)) {
        bool value;
        fn(0, 1, &value);
        return nb::cast(value);
    }
    auto out = numpy().attr("empty")(shape, "bool");
    auto dst = nb::cast<nb::ndarray<nb::numpy, bool, nb::c_contig>>(out);
    chunks(dst.size(),
           [&](size_t begin, size_t end) { fn(begin, end, dst.data()); });
    return out;
}

// Unary and binary numeric kernels write into the final array.
template <class T, class F, class... Args>
nb::object numeric_apply(nb::handle layout, F fn, Args &...inputs)
{
    constexpr bool bounds = std::is_same_v<T, std::array<double, 4>>;
    using Scalar = std::conditional_t<bounds, double, T>;
    const char *dtype = std::is_same_v<T, bool>  ? "bool"
                        : std::is_same_v<T, int> ? "int32"
                                                 : "float64";
    nb::object dims = layout.attr("shape");
    if (!nb::len(dims)) {
        (inputs.reset(), ...);
        return result(fn(0));
    }
    if constexpr (bounds)
        dims = dims + nb::make_tuple(4);
    auto out = numpy().attr("empty")(dims, dtype);
    auto dst = nb::cast<nb::ndarray<nb::numpy, Scalar, nb::c_contig>>(out);
    size_t count = dst.size() / (bounds ? 4 : 1);
    chunks(count, [&](size_t begin, size_t end) {
        (inputs.reset(), ...);
        for (size_t i = begin; i < end; ++i) {
            if constexpr (bounds) {
                auto box = fn(i);
                std::copy(box.begin(), box.end(), dst.data() + i * 4);
            } else
                dst.data()[i] = fn(i);
        }
    });
    return out;
}
template <class F> void unary(nb::module_ &m, const char *name, F f)
{
    m.def(
        name,
        [f, key = std::string(name)](nb::object x) {
            using T = decltype(f(std::declval<const Node &>()));
            if constexpr (std::is_same_v<T, Node>)
                return map_geometry(x, f);
            if (x.is_none())
                return absent<T>(key);
            if (is_geometry_handle(x))
                return result(f(node(x)));
            auto a = objects(x);
            if constexpr (std::is_same_v<T, int> || std::is_same_v<T, double> ||
                          std::is_same_v<T, bool> ||
                          std::is_same_v<T, std::array<double, 4>>) {
                if (nb::cast<int>(a.attr("ndim")) > 0) {
                    Operand values(a);
                    auto missing = missing_value<T>(key);
                    return numeric_apply<T>(
                        a,
                        [&](size_t i) {
                            auto p = values.get(i);
                            return p ? f(*p) : missing;
                        },
                        values);
                }
            }
            auto flat = a.attr("ravel")();
            return apply<T>(a, [&](size_t i) {
                nb::object v = flat[i];
                return v.is_none() ? absent<T>(key) : result(f(node(v)));
            });
        },
        "geometry"_a.none());
}
inline bool scalar_limit(nb::handle limit, double &value)
{
    return (nb::isinstance<nb::float_>(limit) ||
            nb::isinstance<nb::int_>(limit)) &&
           nb::try_cast(limit, value);
}
// Broadcast a numeric parameter against geometries. Avoid expanding a
// fixed geometry or a scalar parameter into an array of repeated values.
template <class F> nb::object parameter(nb::handle x, nb::handle value, F fn)
{
    double scalar;
    if (scalar_limit(value, scalar))
        return map_geometry(x, [&](const Node &n) { return fn(n, scalar); });

    auto np = numpy();
    bool fixed = is_geometry_handle(x);
    auto a = fixed ? nb::borrow<nb::object>(x) : objects(x);
    auto t = np.attr("asarray")(value, "float64");
    if (!fixed) {
        auto pair = np.attr("broadcast_arrays")(a, t);
        a = pair[0];
        t = pair[1];
    }
    Operand values(a);
    DoubleBuffer data(t);
    return geometry_apply(t, [&](size_t i) {
        auto p = values.read_uncached(i);
        return p ? fn(*p, data.get(i)) : missing();
    });
}

// Keep scalar operands outside NumPy. Only two array operands need
// broadcasting, and the returned views retain the original strides.
struct BinaryLayout
{
    nb::object a, b;
    bool fixed_left;
    BinaryLayout(nb::object x, nb::object y)
    {
        fixed_left = is_geometry_handle(x);
        bool fixed_right = is_geometry_handle(y);
        a = fixed_left ? x : objects(x);
        b = fixed_right ? y : objects(y);
        if (!fixed_left && !fixed_right) {
            auto pair = numpy().attr("broadcast_arrays")(a, b);
            a = pair[0];
            b = pair[1];
        }
    }
    const nb::object &layout() const { return fixed_left ? b : a; }
};

template <class F> nb::object binary_apply(nb::object x, nb::object y, F fn)
{
    using T = decltype(fn(std::declval<const Node &>(),
                          std::declval<const Node &>()));
    if (is_geometry_handle(x) && is_geometry_handle(y))
        return result(fn(node(x), node(y)));
    BinaryLayout pair(x, y);
    auto &layout = pair.layout();
    Operand lhs(pair.a), rhs(pair.b);
    if constexpr (std::is_same_v<T, Node>) {
        return geometry_apply(layout, [&](size_t i) {
            auto p = lhs.read_uncached(i), q = rhs.read_uncached(i);
            return p && q ? fn(*p, *q) : missing();
        });
    } else if constexpr (std::is_same_v<T, bool> || std::is_same_v<T, double>) {
        auto at = [&](size_t i) {
            auto p = lhs.get(i), q = rhs.get(i);
            return p && q ? fn(*p, *q) : std::numeric_limits<T>::quiet_NaN();
        };
        return numeric_apply<T>(layout, at, lhs, rhs);
    } else {
        return apply<T>(layout, [&](size_t i) {
            auto p = lhs.read_uncached(i), q = rhs.read_uncached(i);
            return p && q ? result(fn(*p, *q)) : nb::none();
        });
    }
}
template <class F>
nb::object threshold(nb::object x, nb::object y, nb::object limit, F fn)
{
    double scalar;
    if (scalar_limit(limit, scalar))
        return binary_apply(x, y, [&](const Node &a, const Node &b) {
            return fn(a, b, scalar);
        });
    auto np = numpy();
    bool left = is_geometry_handle(x), right = is_geometry_handle(y);
    // Convert numeric limits at their original shape. Expanding a row of
    // integers or float32 values before casting can create a full matrix.
    auto limits = np.attr("asarray")(limit);
    auto kind = nb::cast<std::string>(limits.attr("dtype").attr("kind"));
    bool numeric = kind == "f" || kind == "i" || kind == "u" || kind == "b";
    limits = np.attr("asarray")(limits, numeric ? "float64" : "object");
    auto triple = np.attr("broadcast_arrays")(objects(x), objects(y), limits);
    nb::object a = triple[0], b = triple[1], t = triple[2];
    Operand lhs(left ? x : a), rhs(right ? y : b);
    if (numeric) {
        DoubleBuffer data(t);
        auto test = [&](size_t i) {
            auto p = lhs.get(i), q = rhs.get(i);
            return p && q && fn(*p, *q, data.get(i));
        };
        return numeric_apply<bool>(a, test, lhs, rhs);
    }
    // Custom __float__ methods may edit either input. Skip missing pairs,
    // hold the parameter alive through conversion, then resolve both nodes.
    ObjectBuffer data(t);
    return numeric_apply<bool>(a, [&](size_t i) {
        if (lhs.item(i).is_none() || rhs.item(i).is_none())
            return false;
        auto value = nb::borrow<nb::object>(data.get(i));
        double distance = PyFloat_AsDouble(value.ptr());
        if (distance == -1 && PyErr_Occurred())
            throw nb::python_error();
        auto p = lhs.read_uncached(i), q = rhs.read_uncached(i);
        return p && q && fn(*p, *q, distance);
    });
}
// The core only needs to know if a polygon is reused. One-slot lookahead
// avoids scanning the entire run, including at the start of a broadcast row.
template <class F>
nb::object point_predicate_apply(nb::object x, nb::object y, F fn,
                                 bool inclusive, bool reverse)
{
    if (is_geometry_handle(x) && is_geometry_handle(y))
        return result(fn(node(x), node(y)));
    BinaryLayout pair(x, y);
    Operand area(reverse ? pair.b : pair.a), point(reverse ? pair.a : pair.b);
    auto count = nb::cast<size_t>(pair.layout().attr("size"));
    return booleans(
        pair.layout().attr("shape"), [&](size_t begin, size_t end, bool *out) {
            area.reset();
            point.reset();
            mapbox::geojson::PointPredicateCache predicate;
            auto test = [&](size_t i, const Node *p, bool reused) {
                auto q = point.get(i);
                if (!p || !q)
                    return false;
                if (auto fast = predicate.test(*p, *q, reused, inclusive))
                    return *fast;
                return reverse ? fn(*q, *p) : fn(*p, *q);
            };
            if (auto fixed = area.fixed) {
                for (size_t i = begin; i < end; ++i)
                    out[i] = test(i, fixed, count > 1);
            } else {
                for (size_t i = begin; i < end; ++i) {
                    auto p = area.get(i);
                    out[i] = test(i, p, area.repeats(i, count));
                }
            }
        });
}
template <class F> void binary_fn(nb::module_ &m, const char *name, F f)
{
    m.def(
        name, [f](nb::object x, nb::object y) { return binary_apply(x, y, f); },
        "a"_a.none(), "b"_a.none());
}

// Copy only after calculation so an output view can alias either input.
inline nb::object write_output(nb::object value, nb::object out)
{
    if (out.is_none())
        return value;
    numpy().attr("copyto")(out, value);
    return out;
}
template <class F>
void point_predicate_fn(nb::module_ &m, const char *name, F f, bool inclusive,
                        bool reverse = false)
{
    m.def(
        name,
        [f, inclusive, reverse](nb::object x, nb::object y) {
            return point_predicate_apply(x, y, f, inclusive, reverse);
        },
        "a"_a.none(), "b"_a.none());
}
} // namespace batch
