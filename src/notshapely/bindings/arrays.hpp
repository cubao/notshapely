#pragma once
#include <cstring>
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
// NumPy object arrays export PyObject* slots as PEP 3118 format O. Keep
// the exporter alive for the whole traversal, including temporary ravel copies.
// memcpy also permits unaligned slots.
class ObjectBuffer
{
    Py_buffer view{};
    char *slot(size_t i) const
    {
        return static_cast<char *>(view.buf) + i * sizeof(PyObject *);
    }

  public:
    explicit ObjectBuffer(nb::handle flat, bool writable = false)
    {
        int flags = PyBUF_C_CONTIGUOUS | PyBUF_FORMAT;
        if (writable)
            flags |= PyBUF_WRITABLE;
        if (PyObject_GetBuffer(flat.ptr(), &view, flags) < 0)
            throw nb::python_error();
        if (view.itemsize != sizeof(PyObject *) || !view.format ||
            std::string_view(view.format) != "O") {
            PyBuffer_Release(&view);
            throw nb::type_error("Expected an object array");
        }
    }
    ObjectBuffer(const ObjectBuffer &) = delete;
    ObjectBuffer &operator=(const ObjectBuffer &) = delete;
    ~ObjectBuffer() { PyBuffer_Release(&view); }
    PyObject *get(size_t i) const
    {
        PyObject *p;
        std::memcpy(&p, slot(i), sizeof(p));
        return p;
    }
    // Only used on a new object array, whose slots initially contain None.
    void set(size_t i, nb::object value)
    {
        auto old = get(i);
        auto p = value.release().ptr();
        std::memcpy(slot(i), &p, sizeof(p));
        Py_XDECREF(old);
    }
};
struct Operand
{
    std::optional<ObjectBuffer> storage;
    nb::handle point_type = nb::type<ns::Point>();
    nb::handle line_type = nb::type<ns::LineString>();
    const Node *fixed = nullptr;
    explicit Operand(nb::handle obj)
    {
        if (is_geometry_handle(obj))
            fixed = &node(obj);
        else
            storage.emplace(obj.attr("ravel")());
    }
    const Node *get(size_t i) const
    {
        if (fixed)
            return fixed;
        nb::handle v(storage->get(i));
        if (!v.is_valid() || v.is_none())
            return nullptr;
        // Bypass conversions only for exact, initialized native types.
        if (v.type().is(point_type) && nb::inst_ready(v))
            return &nb::inst_ptr<ns::Point>(v)->node;
        if (v.type().is(line_type) && nb::inst_ready(v))
            return &nb::inst_ptr<ns::LineString>(v)->node;
        return &node(v);
    }
    PyObject *raw(size_t i) const { return fixed ? nullptr : storage->get(i); }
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
        auto p = values.get(i);
        return p ? fn(*p) : missing();
    });
}

// Unary and binary numeric kernels write into the final array.
template <class T, class F> nb::object numeric_apply(nb::handle layout, F fn)
{
    constexpr bool bounds = std::is_same_v<T, std::array<double, 4>>;
    using Scalar = std::conditional_t<bounds, double, T>;
    const char *dtype = std::is_same_v<T, bool>  ? "bool"
                        : std::is_same_v<T, int> ? "int32"
                                                 : "float64";
    nb::object dims = layout.attr("shape");
    if constexpr (bounds)
        dims = dims + nb::make_tuple(4);
    auto out = numpy().attr("empty")(dims, dtype);
    auto dst = nb::cast<nb::ndarray<nb::numpy, Scalar, nb::c_contig>>(out);
    size_t count = dst.size() / (bounds ? 4 : 1);
    for (size_t i = 0; i < count; ++i) {
        signal_check(i);
        if constexpr (bounds) {
            auto box = fn(i);
            std::copy(box.begin(), box.end(), dst.data() + i * 4);
        } else
            dst.data()[i] = fn(i);
    }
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
                    return numeric_apply<T>(a, [&](size_t i) {
                        auto p = values.get(i);
                        return p ? f(*p) : missing;
                    });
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
template <class F>
nb::object threshold(nb::object x, nb::object y, nb::object limit, F fn)
{
    auto np = numpy();
    bool left = is_geometry_handle(x), right = is_geometry_handle(y);
    auto triple = np.attr("broadcast_arrays")(objects(x), objects(y), limit);
    nb::object a = triple[0], b = triple[1], t = triple[2];
    Operand lhs(left ? x : a), rhs(right ? y : b);
    // Read scalar or contiguous limits without boxing them for every pair.
    // Keep lazy conversion for unusual dtypes and missing operands.
    auto apply_limit = [&](auto at) {
        auto test = [&](size_t i) {
            auto p = lhs.get(i), q = rhs.get(i);
            return p && q && fn(*p, *q, at(i));
        };
        if (!nb::cast<int>(a.attr("ndim")))
            return nb::cast(test(0));
        return numeric_apply<bool>(a, test);
    };
    double scalar;
    if (scalar_limit(limit, scalar))
        return apply_limit([&](size_t) { return scalar; });
    nb::ndarray<nb::numpy, const double, nb::c_contig> data;
    if (nb::try_cast(t, data, false) &&
        reinterpret_cast<uintptr_t>(data.data()) % alignof(double) == 0)
        return apply_limit([&](size_t i) { return data.data()[i]; });
    auto limits = t.attr("ravel")();
    return apply_limit([&](size_t i) { return nb::cast<double>(limits[i]); });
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
    using Numbers =
        nb::ndarray<nb::numpy, const double, nb::c_contig, nb::device::cpu>;
    Numbers data;
    if (!nb::try_cast(t, data, false) ||
        uintptr_t(data.data()) % alignof(double))
        data = nb::cast<Numbers>(np.attr("require")(t, "float64", "CA"));
    return geometry_apply(t, [&](size_t i) {
        auto p = values.get(i);
        return p ? fn(*p, data.data()[i]) : missing();
    });
}

template <class F> nb::object binary_apply(nb::object x, nb::object y, F fn)
{
    using T = decltype(fn(std::declval<const Node &>(),
                          std::declval<const Node &>()));
    bool left = is_geometry_handle(x), right = is_geometry_handle(y);
    if (left && right)
        return result(fn(node(x), node(y)));
    auto a = left ? x : objects(x);
    auto b = right ? y : objects(y);
    if (!left && !right) {
        auto pair = numpy().attr("broadcast_arrays")(a, b);
        a = pair[0];
        b = pair[1];
    }
    auto &layout = left ? b : a;
    Operand lhs(a), rhs(b);
    if constexpr (std::is_same_v<T, Node>) {
        return geometry_apply(layout, [&](size_t i) {
            auto p = lhs.get(i), q = rhs.get(i);
            return p && q ? fn(*p, *q) : missing();
        });
    } else if constexpr (std::is_same_v<T, bool> || std::is_same_v<T, double>) {
        auto at = [&](size_t i) {
            auto p = lhs.get(i), q = rhs.get(i);
            return p && q ? fn(*p, *q) : std::numeric_limits<T>::quiet_NaN();
        };
        if (!nb::cast<int>(layout.attr("ndim")))
            return nb::cast(at(0));
        return numeric_apply<T>(layout, at);
    } else {
        return apply<T>(layout, [&](size_t i) {
            auto p = lhs.get(i), q = rhs.get(i);
            return p && q ? result(fn(*p, *q)) : nb::none();
        });
    }
}
// Point predicates have a common hot shape: a polygon array is paired with a
// point array, often with the same polygon repeated for many points. Keep the
// prepared polygon query from the previous item and avoid rebuilding the
// generic inclusion dispatch for those pairs. All other pairs use the exact
// existing kernel, so the public semantics remain unchanged.
template <class F>
nb::object point_predicate_apply(nb::object x, nb::object y, F fn,
                                 bool inclusive)
{
    if (x.is_none() || y.is_none())
        return binary_apply(x, y, fn);
    bool left = is_geometry_handle(x), right = is_geometry_handle(y);
    if (left && right)
        return result(fn(node(x), node(y)));
    auto a = left ? x : objects(x);
    auto b = right ? y : objects(y);
    if (!left && !right) {
        auto pair = numpy().attr("broadcast_arrays")(a, b);
        a = pair[0];
        b = pair[1];
    }
    auto &layout = left ? b : a;
    Operand lhs(a), rhs(b);
    PyObject *last_left_raw = nullptr, *last_right_raw = nullptr;
    const Node *last_left = nullptr, *last_right = nullptr;
    bool have_left = false, have_right = false;
    mapbox::geojson::PointPredicateCache predicate;
    const mapbox::geojson::PolygonQuery *query = nullptr;
    bool stripes = true;
    size_t count = nb::cast<size_t>(layout.attr("size"));
    return numeric_apply<bool>(layout, [&](size_t i) {
        auto left_raw = lhs.raw(i), right_raw = rhs.raw(i);
        bool new_left = !have_left || left_raw != last_left_raw;
        bool new_right = !have_right || right_raw != last_right_raw;
        auto p = !left_raw && lhs.fixed
                     ? lhs.fixed
                     : (have_left && left_raw == last_left_raw ? last_left
                                                               : lhs.get(i));
        auto q = !right_raw && rhs.fixed
                     ? rhs.fixed
                     : (have_right && right_raw == last_right_raw ? last_right
                                                                  : rhs.get(i));
        if (new_left) {
            last_left_raw = left_raw;
            last_left = p;
            have_left = true;
        }
        if (new_right) {
            last_right_raw = right_raw;
            last_right = q;
            have_right = true;
        }
        if (!p || !q)
            return false;
        if (new_left) {
            stripes = true;
            if (left_raw) {
                size_t run = 1;
                while (i + run < count && lhs.raw(i + run) == left_raw)
                    ++run;
                stripes = run >= 2;
            } else
                stripes = count >= 2;
            query = predicate.prepare(*p, stripes);
        }
        auto &point_node = mapbox::geojson::unbox(*q);
        auto point = std::get_if<mapbox::geojson::Point>(&point_node.data);
        if (point && query) {
            if (query->point_queries_ready())
                return query->test(point->x, point->y, inclusive);
            return query->test(*predicate.source(), point->x, point->y,
                               inclusive);
        }
        return fn(*p, *q);
    });
}
template <class F> nb::object contains_apply(nb::object x, nb::object y, F fn)
{
    return point_predicate_apply(x, y, fn, false);
}
template <class F> nb::object intersects_apply(nb::object x, nb::object y, F fn)
{
    return point_predicate_apply(x, y, fn, true);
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
template <class F> void contains_fn(nb::module_ &m, const char *name, F f)
{
    m.def(
        name,
        [f](nb::object x, nb::object y) { return contains_apply(x, y, f); },
        "a"_a.none(), "b"_a.none());
}
template <class F> void intersects_fn(nb::module_ &m, const char *name, F f)
{
    m.def(
        name,
        [f](nb::object x, nb::object y) { return intersects_apply(x, y, f); },
        "a"_a.none(), "b"_a.none());
}
} // namespace batch
