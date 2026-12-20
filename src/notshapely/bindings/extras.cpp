#include <extras/spatial.hpp>
#include <nanobind/nanobind.h>
#include <nanobind/ndarray.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/pair.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>
#include <numeric>
#include <unordered_map>
namespace nb = nanobind;
using namespace nb::literals;
namespace
{
using namespace ns::extras;
constexpr auto ref = nb::rv_policy::reference_internal;
Box box(double a, double b, double c, double d)
{
    Box v{a, b, c, d, 0};
    validate(v);
    return v;
}
Box parse(nb::handle obj)
{
    // Plain sequences cannot have geometry attributes. Subclasses can.
    bool plain = PyList_CheckExact(obj.ptr()) || PyTuple_CheckExact(obj.ptr());
    if (!plain && nb::hasattr(obj, "bounds"))
        return parse(obj.attr("bounds"));
    if (nb::isinstance<nb::dict>(obj)) {
        auto d = nb::borrow<nb::dict>(obj);
        auto get = [&](const char *camel, const char *snake) {
            return nb::cast<double>(d[d.contains(camel) ? camel : snake]);
        };
        return box(get("minX", "min_x"), get("minY", "min_y"),
                   get("maxX", "max_x"), get("maxY", "max_y"));
    }
    if (!plain && nb::hasattr(obj, "minX"))
        return box(nb::cast<double>(obj.attr("minX")),
                   nb::cast<double>(obj.attr("minY")),
                   nb::cast<double>(obj.attr("maxX")),
                   nb::cast<double>(obj.attr("maxY")));
    auto a = nb::borrow<nb::object>(obj);
    auto n = nb::len(obj);
    if (n != 2 && n != 4)
        throw nb::value_error("Expected (x,y) or (min_x,min_y,max_x,max_y)");
    auto x = nb::cast<double>(a[0]), y = nb::cast<double>(a[1]);
    return n == 2 ? box(x, y, x, y)
                  : box(x, y, nb::cast<double>(a[2]), nb::cast<double>(a[3]));
}
nb::tuple bounds(Box b)
{
    return nb::make_tuple(b.minX, b.minY, b.maxX, b.maxY);
}
std::vector<Box> boxes(nb::iterable rows)
{
    std::vector<Box> out;
    nb::ndarray<nb::numpy, const double, nb::ndim<2>, nb::device::cpu> a;
    // Array subclasses may mask coordinates or override iteration.
    if (PyObject_CheckBuffer(rows.ptr()) &&
        rows.type().is(nb::module_::import_("numpy").attr("ndarray")) &&
        nb::try_cast(rows, a, false) && (a.shape(1) == 2 || a.shape(1) == 4) &&
        reinterpret_cast<uintptr_t>(a.data()) % alignof(double) == 0) {
        out.reserve(a.shape(0));
        auto v = a.view();
        for (size_t i = 0; i < a.shape(0); ++i) {
            double x = v(i, 0), y = v(i, 1);
            out.push_back({x, y, a.shape(1) == 2 ? x : v(i, 2),
                           a.shape(1) == 2 ? y : v(i, 3), 0});
        }
        return out;
    }
    if (PyList_CheckExact(rows.ptr()) || PyTuple_CheckExact(rows.ptr()))
        out.reserve(nb::len(rows));
    for (auto row : rows)
        out.push_back(parse(row));
    return out;
}
using IndexArray = nb::ndarray<nb::numpy, intptr_t, nb::ndim<1>, nb::c_contig>;
IndexArray indices(std::vector<intptr_t> values)
{
    using Buffer = std::vector<intptr_t>;
    auto data = std::make_unique<Buffer>(std::move(values));
    nb::capsule owner(
        data.get(), [](void *p) noexcept { delete static_cast<Buffer *>(p); });
    auto *v = data.release();
    return IndexArray(v->data(), {v->size()}, owner);
}
Filter filter(nb::object f, bool detailed)
{
    if (f.is_none())
        return {};
    if (detailed) {
        auto inspect = nb::module_::import_("inspect");
        try {
            auto sig = inspect.attr("signature")(f);
            sig.attr("bind")(0, 0., 0., 0., 0.);
        } catch (nb::python_error &e) {
            if (!e.matches(PyExc_TypeError) && !e.matches(PyExc_ValueError))
                throw;
            detailed = false;
        }
    }
    return [f, detailed](const Box &b) {
        auto ok = detailed ? f(b.offset, b.minX, b.minY, b.maxX, b.maxY)
                           : f(b.offset);
        int result = PyObject_IsTrue(ok.ptr());
        if (result < 0)
            throw nb::python_error();
        return result != 0;
    };
}
struct Dynamic
{
    RBush tree;
    std::unordered_map<Id, nb::object> values;
    explicit Dynamic(int size) : tree(size) {}
    Dynamic &insert(nb::object item)
    {
        auto id = tree.insert(parse(item));
        values.emplace(id, std::move(item));
        return *this;
    }
    Dynamic &load(nb::iterable rows)
    {
        std::vector<Box> b;
        std::vector<nb::object> objs;
        if (PyList_CheckExact(rows.ptr()) || PyTuple_CheckExact(rows.ptr())) {
            b.reserve(nb::len(rows));
            objs.reserve(nb::len(rows));
        }
        for (auto row : rows) {
            b.push_back(parse(row));
            objs.push_back(nb::borrow<nb::object>(row));
        }
        values.reserve(values.size() + objs.size());
        auto id = tree.load(b);
        for (auto &v : objs)
            values.emplace(id++, std::move(v));
        return *this;
    }
    nb::list items(const std::vector<Id> &ids) const
    {
        nb::list out;
        for (auto id : ids)
            out.append(values.at(id));
        return out;
    }
    nb::list all() const
    {
        nb::list out;
        for (auto &kv : tree.entries())
            out.append(values.at(kv.first));
        return out;
    }
    Dynamic &remove(nb::object value, nb::object eq)
    {
        if (value.is_none())
            return *this;
        auto query = parse(value);
        for (auto id : tree.search(query)) {
            auto it = values.find(id);
            if (it == values.end())
                continue;
            auto current = it->second;
            bool match = current.is(value);
            if (!eq.is_none())
                match = nb::cast<bool>(eq(value, current));
            else if (!match &&
                     (nb::isinstance<nb::tuple>(value) ||
                      nb::isinstance<nb::list>(value)) &&
                     (nb::isinstance<nb::tuple>(current) ||
                      nb::isinstance<nb::list>(current)))
                match = value.equal(current);
            if (match) {
                tree.remove(id);
                values.erase(id);
                break;
            }
        }
        return *this;
    }
    Dynamic &clear()
    {
        tree.clear();
        values.clear();
        return *this;
    }
    // RBush JSON nodes group children by height and store their aggregate
    // bounds.
    nb::dict to_json() const
    {
        struct Entry
        {
            Box b;
            nb::object obj;
        };
        std::vector<Entry> layer;
        for (auto &[id, b] : tree.entries())
            layer.push_back({b, values.at(id)});
        for (int height = 1;; ++height) {
            std::vector<Entry> next;
            for (size_t i = 0; i < layer.size() || i == 0;
                 i += tree.node_size()) {
                auto bounds = Box::create();
                nb::list children;
                for (auto j = i;
                     j < std::min(layer.size(), i + tree.node_size()); ++j) {
                    bounds.expand(layer[j].b);
                    children.append(layer[j].obj);
                }
                nb::dict d;
                d["children"] = children;
                d["leaf"] = height == 1;
                d["height"] = height;
                if (!layer.empty()) {
                    d["minX"] = bounds.minX;
                    d["minY"] = bounds.minY;
                    d["maxX"] = bounds.maxX;
                    d["maxY"] = bounds.maxY;
                } else
                    for (auto name : {"minX", "minY", "maxX", "maxY"})
                        d[name] = nb::none();
                if (layer.size() <= tree.node_size())
                    return d;
                next.push_back({bounds, d});
            }
            layer = std::move(next);
        }
    }
    Dynamic &from_json(nb::object data)
    {
        if (nb::isinstance<nb::str>(data))
            data = nb::module_::import_("json").attr("loads")(data);
        nb::list rows;
        auto collect = [&](auto &&self, nb::handle obj, int depth) -> void {
            if (depth > 64 || !nb::isinstance<nb::dict>(obj))
                throw nb::value_error("Invalid RBush node");
            auto node = nb::borrow<nb::dict>(obj);
            bool leaf = nb::cast<bool>(node["leaf"]);
            auto children = nb::cast<nb::list>(node["children"]);
            for (auto child : children)
                if (leaf)
                    rows.append(child);
                else
                    self(self, child, depth + 1);
        };
        collect(collect, data, 0);
        Dynamic next(tree.node_size());
        next.load(nb::borrow<nb::iterable>(rows));
        *this = std::move(next);
        return *this;
    }
};
} // namespace
void bind_array_extras(nb::module_ &m);
nb::module_ bind_extras(nb::module_ &parent)
{
    auto m = parent.def_submodule(
        "extras",
        "Spatial indexes, hulls, polylines and coordinate transformations.");
    bind_array_extras(m);
    using namespace ns::extras;
    auto f = nb::class_<Flatbush>(m, "Flatbush");
    f.def(nb::init<size_t, int>(), "num_items"_a, "node_size"_a = 16)
        .def("__len__", &Flatbush::count)
        .def_prop_ro("num_items", &Flatbush::capacity)
        .def_prop_ro("node_size", &Flatbush::node_size)
        .def_prop_ro("bounds",
                     [](const Flatbush &t) { return bounds(t.extent()); })
        .def(
            "add",
            [](Flatbush &t, double x, double y, std::optional<double> u,
               std::optional<double> v) {
                return t.add(box(x, y, u.value_or(x), v.value_or(y)));
            },
            "min_x"_a, "min_y"_a, "max_x"_a = nb::none(),
            "max_y"_a = nb::none())
        .def("add", [](Flatbush &t, nb::object v) { return t.add(parse(v)); })
        .def("add_all",
             [](Flatbush &t, nb::iterable rows) {
                 auto items = boxes(rows);
                 auto first = t.count();
                 t.add_all(std::move(items));
                 std::vector<Id> ids(t.count() - first);
                 std::iota(ids.begin(), ids.end(), Id(first));
                 return ids;
             })
        .def_static(
            "load",
            [](nb::iterable rows, int size) {
                auto b = boxes(rows);
                Flatbush t(b.size(), size);
                t.add_all(std::move(b));
                t.finish();
                return t;
            },
            "items"_a, "node_size"_a = 16)
        .def("finish", &Flatbush::finish, ref)
        .def("trim", &Flatbush::trim, ref)
        .def(
            "search_batch",
            [](const Flatbush &t, nb::iterable windows) {
                auto queries = boxes(windows);
                // Only finished trees are immutable across a GIL release.
                if (!t.finished())
                    throw std::logic_error("Call finish() first");
                Flatbush::Matches hits;
                {
                    nb::gil_scoped_release release;
                    hits = t.search_batch(queries);
                }
                return std::make_pair(indices(std::move(hits.ids)),
                                      indices(std::move(hits.offsets)));
            },
            "windows"_a,
            "Return (ids, offsets) as NumPy arrays. Window i matches "
            "ids[offsets[i]:offsets[i+1]] in search order.")
        .def(
            "neighbors",
            [](const Flatbush &t, double x, double y, std::optional<size_t> k,
               double d, nb::object fn) {
                return t.neighbors(x, y, k.value_or(SIZE_MAX), d,
                                   filter(fn, false));
            },
            "x"_a, "y"_a, "max_results"_a = nb::none(),
            "max_distance"_a = INFINITY, "filter_fn"_a = nb::none());
    auto bytes = [](const Flatbush &t) {
        nb::bytes out;
        t.write([&](size_t size) {
            if (size > PY_SSIZE_T_MAX)
                throw std::length_error("Flatbush data too large for Python");
            out = nb::bytes(nullptr, size);
            return PyBytes_AsString(out.ptr());
        });
        return out;
    };
    f.def_prop_ro("data", bytes)
        .def("to_bytes", bytes)
        .def_static(
            "from_bytes",
            [](nb::bytes b, size_t off) {
                return Flatbush::from_bytes({b.c_str(), b.size()}, off);
            },
            "data"_a, "byte_offset"_a = 0);
    auto r = nb::class_<Dynamic>(m, "RBush");
    r.def(nb::init<int>(), "max_entries"_a = 9)
        .def("__len__", [](const Dynamic &t) { return t.tree.count(); })
        .def_prop_ro("max_entries",
                     [](const Dynamic &t) { return t.tree.node_size(); })
        .def("insert", &Dynamic::insert, ref)
        .def("load", &Dynamic::load, ref)
        .def("remove", &Dynamic::remove, "item"_a, "equals"_a = nb::none(), ref)
        .def("clear", &Dynamic::clear, ref)
        .def("all", &Dynamic::all)
        .def("to_json", &Dynamic::to_json)
        .def("from_json", &Dynamic::from_json, ref)
        .def(
            "neighbors",
            [](const Dynamic &t, double x, double y, std::optional<size_t> k,
               double d) {
                return t.items(t.tree.neighbors(x, y, k.value_or(SIZE_MAX), d));
            },
            "x"_a, "y"_a, "max_results"_a = nb::none(),
            "max_distance"_a = INFINITY);
    for (bool hit : {false, true}) {
        auto name = hit ? "collides" : "search";
        auto fq = [hit](const Flatbush &t, Box b, nb::object fn) {
            auto pred = filter(fn, true);
            return hit ? nb::cast(t.collides(b, pred))
                       : nb::cast(t.search(b, pred));
        };
        f.def(
            name,
            [fq](const Flatbush &t, double a, double b, double c, double d,
                 nb::object fn) { return fq(t, box(a, b, c, d), fn); },
            "min_x"_a, "min_y"_a, "max_x"_a, "max_y"_a,
            "filter_fn"_a = nb::none());
        f.def(
            name,
            [fq](const Flatbush &t, nb::object v, nb::object fn) {
                return fq(t, parse(v), fn);
            },
            "bbox"_a, "filter_fn"_a = nb::none());
        auto rq = [hit](const Dynamic &t, Box b) -> nb::object {
            if (hit)
                return nb::cast(t.tree.collides(b));
            return t.items(t.tree.search(b));
        };
        r.def(
            name,
            [rq](const Dynamic &t, nb::object v) { return rq(t, parse(v)); },
            "bbox"_a);
        r.def(name, [rq](const Dynamic &t, double a, double b, double c,
                         double d) { return rq(t, box(a, b, c, d)); });
    }
    return m;
}
