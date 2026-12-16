#pragma once
// Use numpy for shape broadcasting; kernels always operate on native nodes.
namespace batch
{
inline size_t signal_interval = 10000;
inline void signal_check(size_t i)
{
    if (i % signal_interval == 0 && PyErr_CheckSignals() != 0)
        throw nb::python_error();
}
inline nb::object numpy() { return nb::module_::import_("numpy"); }
inline nb::object objects(nb::handle x)
{
    auto np = numpy();
    if (nb::isinstance<GeoJSON>(x) || x.is_none()) {
        auto out = np.attr("empty")(nb::tuple(), "object");
        out[nb::tuple()] = x;
        return out;
    }
    if (nb::isinstance<nb::list>(x) || nb::isinstance<nb::tuple>(x)) {
        bool vector = true;
        for (auto v : nb::borrow<nb::iterable>(x))
            if (!v.is_none() && !nb::isinstance<GeoJSON>(v)) {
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
template <class T> nb::object absent(const std::string &name)
{
    if constexpr (std::is_same_v<T, bool>)
        return nb::cast(false);
    if constexpr (std::is_same_v<T, std::array<double, 4>>)
        return nb::make_tuple(NAN, NAN, NAN, NAN);
    if constexpr (std::is_integral_v<T>)
        return nb::cast(name.find("get_num_") == 0 ? 0 : -1);
    if constexpr (std::is_floating_point_v<T>)
        return nb::cast(double(NAN));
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
template <class F> void unary(nb::module_ &m, const char *name, F f)
{
    m.def(
        name,
        [f, key = std::string(name)](nb::object x) {
            using T = decltype(f(std::declval<const Node &>()));
            if (x.is_none())
                return absent<T>(key);
            if (nb::isinstance<GeoJSON>(x))
                return result(f(node(x)));
            auto a = objects(x);
            auto flat = a.attr("ravel")();
            return apply<T>(a, [&](size_t i) {
                nb::object v = flat[i];
                return v.is_none() ? absent<T>(key) : result(f(node(v)));
            });
        },
        "geometry"_a.none());
}
// Keep the flattened list alive while borrowing its geometry references.
// A scalar operand is unboxed once instead of expanding it to N Python objects.
struct Operand
{
    nb::object storage;
    const Node *fixed = nullptr;
    explicit Operand(nb::object obj)
    {
        if (nb::isinstance<GeoJSON>(obj))
            fixed = &node(obj);
        else
            storage = obj.attr("ravel")().attr("tolist")();
    }
    const Node *get(size_t i) const
    {
        if (fixed)
            return fixed;
        nb::handle v(PyList_GetItem(storage.ptr(), i));
        if (!v.is_valid())
            throw nb::python_error();
        return v.is_none() ? nullptr : &node(v);
    }
};
template <class F>
nb::object threshold(nb::object x, nb::object y, nb::object limit, F fn)
{
    auto triple =
        numpy().attr("broadcast_arrays")(objects(x), objects(y), limit);
    nb::object a = triple[0], b = triple[1], t = triple[2];
    Operand lhs(a), rhs(b);
    auto limits = t.attr("ravel")();
    return apply<bool>(a, [&](size_t i) {
        auto p = lhs.get(i), q = rhs.get(i);
        return nb::cast(p && q && fn(*p, *q, nb::cast<double>(limits[i])));
    });
}
template <class F> void binary_fn(nb::module_ &m, const char *name, F f)
{
    m.def(
        name,
        [f, key = std::string(name)](nb::object x, nb::object y) {
            using T = decltype(f(std::declval<const Node &>(),
                                 std::declval<const Node &>()));
            bool left = nb::isinstance<GeoJSON>(x),
                 right = nb::isinstance<GeoJSON>(y);
            auto a = left ? x : objects(x);
            auto b = right ? y : objects(y);
            if (!left && !right) {
                auto pair = numpy().attr("broadcast_arrays")(a, b);
                a = pair[0];
                b = pair[1];
            }
            if (left && right)
                return result(f(node(x), node(y)));
            auto &layout = left ? b : a;
            if constexpr (std::is_same_v<T, bool> ||
                          std::is_same_v<T, double>) {
                if (nb::cast<int>(layout.attr("ndim")) > 0) {
                    Operand lhs(a), rhs(b);
                    auto out = numpy().attr("empty")(
                        layout.attr("shape"),
                        std::is_same_v<T, bool> ? "bool" : "float64");
                    auto dst =
                        nb::cast<nb::ndarray<nb::numpy, T, nb::c_contig>>(out);
                    auto size = dst.size();
                    for (size_t i = 0; i < size; ++i) {
                        signal_check(i);
                        auto p = lhs.get(i), q = rhs.get(i);
                        dst.data()[i] =
                            p && q ? f(*p, *q)
                                   : std::numeric_limits<T>::quiet_NaN();
                    }
                    return out;
                }
            }
            if (left || right) {
                auto pair =
                    numpy().attr("broadcast_arrays")(objects(x), objects(y));
                a = pair[0];
                b = pair[1];
            }
            auto af = a.attr("ravel")(), bf = b.attr("ravel")();
            return apply<T>(a, [&](size_t i) {
                nb::object u = af[i], v = bf[i];
                return u.is_none() || v.is_none() ? absent<T>(key)
                                                  : result(f(node(u), node(v)));
            });
        },
        "a"_a.none(), "b"_a.none());
}
} // namespace batch
