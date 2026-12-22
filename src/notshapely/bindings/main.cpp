#include <editing.hpp>
#include <geobuf/index.hpp>
#include <linework.hpp>
#include <nanobind/nanobind.h>
#include <nanobind/ndarray.h>
#include <nanobind/stl/array.h>
#include <nanobind/stl/filesystem.h>
#include <nanobind/stl/map.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>
#include <operations.hpp>
#include <triangulation.hpp>
namespace nb = nanobind;
using namespace ns;
using namespace nb::literals;
nb::object python(const Json &j);
Json convert(nb::handle x);
template <int K = 2> nb::object wrap(Node n);

struct GeometryView
{
    nb::object owner;
    Feature *feature = nullptr;

    explicit GeometryView(nb::object owner_)
        : owner(std::move(owner_)), feature(&nb::cast<Feature &>(owner))
    {
    }
    Node &node() const { return feature->geometry(); }
    nb::object snapshot() const;
};

struct JsonPathItem
{
    std::variant<std::string, size_t> value;
};

class OJson
{
  public:
    enum class Root
    {
        Owned,
        Properties,
        Custom,
        GeometryViewCustom
    };

    OJson() = default;
    explicit OJson(Json value) : owned(std::move(value)) {}
    OJson(nb::object owner_, Root root) : owner(std::move(owner_)), root(root)
    {
    }

    Json copy() const;
    OJson child(std::variant<std::string, size_t> key) const;
    nb::object value() const;
    nb::object call() const { return value(); }
    std::vector<std::string> keys() const;
    size_t size() const;
    bool contains(const std::string &key) const;
    OJson get(const std::string &key) const;
    void set(std::variant<std::string, size_t> key, nb::handle value);
    void erase(std::variant<std::string, size_t> key);

  private:
    nb::object owner;
    Root root = Root::Owned;
    Json owned;
    std::vector<JsonPathItem> path;

    const Json &resolved() const;
    Json &mutable_value();
    const Json &root_value() const;
    bool custom_root() const
    {
        return root == Root::Custom || root == Root::GeometryViewCustom;
    }
    bool reserved(const std::string &key) const;
    void check_custom_key(const std::string &key) const;
};
Json convert(nb::handle x)
{
    if (x.is_none())
        return Json::null();
    if (nb::isinstance<OJson>(x))
        return nb::cast<const OJson &>(x).copy();
    if (nb::isinstance<GeometryView>(x))
        return nb::cast<const GeometryView &>(x).node().value();
    if (nb::isinstance<GeoJSON>(x))
        return nb::cast<const GeoJSON &>(x).node.value();
    if (nb::isinstance<nb::bool_>(x))
        return Json(nb::cast<bool>(x));
    if (nb::isinstance<nb::int_>(x)) {
        int64_t v;
        if (nb::try_cast(x, v))
            return Json(v);
        return Json(nb::cast<uint64_t>(x));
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
        for (auto [k, v] : nb::borrow<nb::dict>(x))
            j[nb::cast<std::string>(k)] = convert(v);
        return j;
    }
    if (nb::hasattr(x, "tolist"))
        return convert(x.attr("tolist")());
    if (nb::isinstance<nb::list>(x) || nb::isinstance<nb::tuple>(x)) {
        auto a = array();
        for (auto v : nb::borrow<nb::iterable>(x))
            a.push_back(convert(v));
        return a;
    }
    throw nb::type_error("Expected a GeoJSON compatible value");
}
nb::object python(const Json &j)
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
template <int K> nb::object wrap(Node n)
{
    if (n.fields.is_null())
        return nb::none();
    if (int(n.kind) == K)
        return nb::cast(Typed<K>(std::move(n)));
    if constexpr (K < 11)
        return wrap<K + 1>(std::move(n));
    throw nb::value_error("Unknown geometry");
}

namespace
{
Node &geometry_view_node(nb::handle owner)
{
    return nb::cast<GeometryView &>(owner).node();
}

const Node &custom_node(nb::handle owner, OJson::Root root)
{
    if (root == OJson::Root::GeometryViewCustom)
        return geometry_view_node(owner);
    return nb::cast<const GeoJSON &>(owner).node;
}

Json filtered_custom_properties(const Node &node)
{
    Json out;
    if (!node.fields.is_null())
        for (auto &item : node.fields.object_range())
            if (!node.reserved(item.key()))
                out[item.key()] = item.value();
    return out;
}

nb::object custom_property(const Node &node, const std::string &key)
{
    if (node.reserved(key))
        throw nb::key_error(key.c_str());
    if (node.fields.is_null() || !node.fields.contains(key))
        return nb::none();
    return python(node.fields.at(key));
}

nb::list custom_properties_list(const Node &node, nb::handle keys)
{
    nb::list out;
    for (auto key : nb::borrow<nb::iterable>(keys))
        out.append(custom_property(node, nb::cast<std::string>(key)));
    return out;
}

void set_custom_property(Node &node, const std::string &key, nb::handle value)
{
    if (node.reserved(key))
        throw nb::key_error(key.c_str());
    if (value.is_none()) {
        if (!node.fields.is_null())
            node.fields.erase(key);
        return;
    }
    if (node.fields.is_null())
        throw nb::value_error("Invalid null GeoJSON");
    node.fields[key] = convert(value);
}

void check_custom_properties(const Node &node, const Json &props)
{
    if (!props.is_object())
        return;
    for (auto &item : props.object_range())
        if (node.reserved(item.key()))
            throw nb::value_error("Reserved GeoJSON key");
}
} // namespace

const Json &OJson::root_value() const
{
    switch (root) {
    case Root::Owned:
        return owned;
    case Root::Properties:
        return nb::cast<const Feature &>(owner).properties();
    case Root::Custom:
    case Root::GeometryViewCustom:
        return custom_node(owner, root).fields;
    }
    throw nb::value_error("Invalid ojson root");
}

const Json &OJson::resolved() const
{
    const Json *current = &root_value();
    for (size_t i = 0; i < path.size(); ++i) {
        auto &item = path[i].value;
        if (auto key = std::get_if<std::string>(&item)) {
            if (custom_root() && i == 0)
                check_custom_key(*key);
            if (!current->is_object() || !current->contains(*key))
                throw nb::key_error(key->c_str());
            current = &current->at(*key);
        } else {
            auto index = std::get<size_t>(item);
            if (!current->is_array() || index >= current->size())
                throw nb::index_error();
            current = &current->at(index);
        }
    }
    return *current;
}

Json &OJson::mutable_value()
{
    Json *current = &const_cast<Json &>(root_value());
    for (size_t i = 0; i < path.size(); ++i) {
        auto &item = path[i].value;
        if (auto key = std::get_if<std::string>(&item)) {
            if (custom_root() && i == 0)
                check_custom_key(*key);
            if (!current->is_object() || !current->contains(*key))
                throw nb::key_error(key->c_str());
            current = &current->at(*key);
        } else {
            auto index = std::get<size_t>(item);
            if (!current->is_array() || index >= current->size())
                throw nb::index_error();
            current = &current->at(index);
        }
    }
    return *current;
}

bool OJson::reserved(const std::string &key) const
{
    return custom_node(owner, root).reserved(key);
}

void OJson::check_custom_key(const std::string &key) const
{
    if (custom_root() && reserved(key))
        throw nb::key_error(key.c_str());
}

Json OJson::copy() const
{
    if (custom_root() && path.empty())
        return filtered_custom_properties(custom_node(owner, root));
    return resolved();
}

OJson OJson::child(std::variant<std::string, size_t> key) const
{
    if (auto *name = std::get_if<std::string>(&key)) {
        if (custom_root() && path.empty())
            check_custom_key(*name);
        if (path.empty() && custom_root() &&
            (!root_value().is_object() || !root_value().contains(*name)))
            throw nb::key_error(name->c_str());
    }
    OJson out = *this;
    out.path.push_back({std::move(key)});
    out.resolved();
    return out;
}

nb::object OJson::value() const { return python(copy()); }

std::vector<std::string> OJson::keys() const
{
    const auto &j = resolved();
    std::vector<std::string> out;
    if (!j.is_object())
        return out;
    for (auto &item : j.object_range()) {
        if (custom_root() && path.empty() && reserved(item.key()))
            continue;
        out.emplace_back(item.key());
    }
    return out;
}

size_t OJson::size() const
{
    if (custom_root() && path.empty()) {
        size_t n = 0;
        if (!root_value().is_object())
            return 0;
        for (auto &item : root_value().object_range())
            if (!reserved(item.key()))
                ++n;
        return n;
    }
    return resolved().is_array() || resolved().is_object() ? resolved().size()
                                                           : 0;
}

bool OJson::contains(const std::string &key) const
{
    if (custom_root() && path.empty())
        check_custom_key(key);
    const auto &j = resolved();
    return j.is_object() && j.contains(key);
}

OJson OJson::get(const std::string &key) const { return child(key); }

void OJson::set(std::variant<std::string, size_t> key, nb::handle value)
{
    if (auto *name = std::get_if<std::string>(&key)) {
        if (custom_root() && path.empty())
            check_custom_key(*name);
        if (custom_root() && path.empty() && root_value().is_null())
            throw nb::value_error("Invalid null GeoJSON");
    }
    Json &parent = mutable_value();
    Json converted = convert(value);
    if (auto *name = std::get_if<std::string>(&key)) {
        if (!parent.is_object()) {
            if (parent.is_null())
                parent = Json();
            else
                throw nb::type_error("Expected an object");
        }
        parent[*name] = std::move(converted);
    } else {
        auto index = std::get<size_t>(key);
        if (!parent.is_array() || index >= parent.size())
            throw nb::index_error();
        parent[index] = std::move(converted);
    }
}

void OJson::erase(std::variant<std::string, size_t> key)
{
    if (auto *name = std::get_if<std::string>(&key)) {
        if (custom_root() && path.empty())
            check_custom_key(*name);
    }
    Json &parent = mutable_value();
    if (auto *name = std::get_if<std::string>(&key)) {
        if (!parent.is_object() || !parent.contains(*name))
            throw nb::key_error(name->c_str());
        parent.erase(*name);
    } else {
        auto index = std::get<size_t>(key);
        if (!parent.is_array() || index >= parent.size())
            throw nb::index_error();
        parent.erase(parent.array_range().begin() + index);
    }
}

nb::object GeometryView::snapshot() const
{
    return wrap(mapbox::geojson::snapshot(node()));
}

#include "arrays.hpp"
nb::bytes binary(const std::string &s) { return nb::bytes(s.data(), s.size()); }
#include "collections.hpp"
#include "coordinate_transforms.hpp"
#include "coverage.hpp"
#include "io.hpp"
#include "ragged.hpp"
#include "tree.hpp"
constexpr auto ref = nb::rv_policy::reference_internal;
template <int K> void bind_type(nb::module_ &m)
{
    using T = Typed<K>;
    nb::class_<T, std::conditional_t<(K < 10), Geometry, GeoJSON>> c(m,
                                                                     kinds[K]);
    if constexpr (K == 10) {
        c.def(
            "__init__",
            [](T *self, nb::object g, nb::object p) {
                T f;
                if (nb::isinstance<T>(g))
                    f.node = nb::cast<const T &>(g).node;
                else if (nb::isinstance<GeoJSON>(g))
                    f.geometry(nb::cast<const GeoJSON &>(g));
                else
                    f.replace("geometry", convert(g));
                if (!p.is_none())
                    f.replace("properties", convert(p));
                new (self) T(std::move(f));
            },
            "geometry"_a = nb::none(), "properties"_a = nb::none());
        c.def("geometry", [](T &s) -> nb::object {
            if (s.geometry().fields.is_null())
                return nb::none();
            return nb::cast(
                GeometryView(nb::cast(&s, nb::rv_policy::reference)));
        });
        for (auto k : {"properties", "id"})
            c.def(k, [k](T &s) {
                return s.node.fields.contains(k) ? python(s.node.fields.at(k))
                                                 : nb::none();
            });
        auto property = [](T &s, const std::string &key) -> nb::object {
            const auto &props = s.node.fields.at("properties");
            if (!props.is_object() || !props.contains(key))
                return nb::none();
            return python(props.at(key));
        };
        c.def("properties", property);
        c.def("properties", [&property](T &s, nb::list keys) {
            nb::list out;
            for (auto key : keys)
                out.append(property(s, nb::cast<std::string>(key)));
            return out;
        });
        c.def("properties", [&property](T &s, nb::tuple keys) {
            nb::list out;
            for (auto key : keys)
                out.append(property(s, nb::cast<std::string>(key)));
            return out;
        });
        c.def(
            "properties",
            [](T &s, const std::string &key, nb::handle value) -> T & {
                auto &props = s.node.fields["properties"];
                if (value.is_none()) {
                    if (props.is_object())
                        props.erase(key);
                } else {
                    if (!props.is_object())
                        props = Json();
                    props[key] = convert(value);
                }
                return s;
            },
            "key"_a, "value"_a.none(), ref);
        c.def("_properties_", [](T &s) {
            return OJson(nb::cast(&s, nb::rv_policy::reference),
                         OJson::Root::Properties);
        });
        c.def(
            "_properties_",
            [](T &s, nb::object value) -> T & {
                s.properties(convert(value));
                return s;
            },
            "value"_a, ref);
        for (auto k : {"properties", "geometry", "id"})
            c.def(
                k,
                [k](T &s, nb::object v) -> T & {
                    if (std::string_view(k) == "geometry" &&
                        nb::isinstance<GeoJSON>(v))
                        return s.geometry(nb::cast<const GeoJSON &>(v));
                    s.replace(k, convert(v));
                    return s;
                },
                ref);
    } else {
        if constexpr (K == 2)
            c.def("__init__", [](T *self, nb::args a) {
                if (a.size() == 1 && nb::isinstance<T>(a[0])) {
                    new (self) T(nb::cast<const T &>(a[0]).node);
                    return;
                }
                new (self) T(a.size() == 1 ? convert(a[0]) : convert(a));
            });
        else if constexpr (K == 7)
            c.def(
                "__init__",
                [](T *self, nb::object shell, nb::object holes) {
                    if (holes.is_none() && nb::isinstance<T>(shell)) {
                        new (self) T(nb::cast<const T &>(shell).node);
                        return;
                    }
                    if (auto node = binding::polygon_node(shell, holes)) {
                        new (self) T(std::move(*node));
                        return;
                    }
                    Json rings = array();
                    if (!shell.is_none()) {
                        Json a = batch::is_geometry_handle(shell)
                                     ? unbox(batch::node(shell))
                                           .value()
                                           .at("coordinates")
                                     : convert(shell);
                        if (!a.empty() && a.at(0).is_array() &&
                            !a.at(0).empty() && a.at(0).at(0).is_number())
                            rings.push_back(a);
                        else
                            rings = std::move(a);
                    }
                    if (!holes.is_none())
                        for (auto h : nb::borrow<nb::iterable>(holes))
                            rings.push_back(batch::is_geometry_handle(h)
                                                ? unbox(batch::node(h))
                                                      .value()
                                                      .at("coordinates")
                                                : convert(h));
                    for (auto &r : rings.array_range())
                        if (!r.empty() && r.at(0) != r.at(r.size() - 1)) {
                            Json start = r.at(0);
                            r.push_back(start);
                        }
                    new (self) T(std::move(rings));
                },
                "shell"_a = nb::none(), "holes"_a = nb::none());
        else
            c.def(
                "__init__",
                [](T *self, nb::object v) {
                    if (nb::isinstance<T>(v)) {
                        new (self) T(nb::cast<const T &>(v).node);
                        return;
                    }
                    if constexpr (K == 3 || K == 4 || K == 5) {
                        if (auto node = binding::sequence_node(v, Kind(K))) {
                            new (self) T(std::move(*node));
                            return;
                        }
                    }
                    auto a = convert(v);
                    if constexpr (K == 3 || K == 4 || K == 5 || K == 6 ||
                                  K == 8) {
                        for (auto &item : a.array_range())
                            if (item.is_object()) {
                                Json coords = item.at("coordinates");
                                item = std::move(coords);
                            }
                    }
                    if constexpr (K == 5)
                        if (!a.empty() && a.at(0) != a.at(a.size() - 1)) {
                            Json start = a.at(0);
                            a.push_back(start);
                        }
                    new (self) T(std::move(a));
                },
                "values"_a = nb::tuple());
        auto key = K == 9 ? "geometries" : K == 11 ? "features" : "coordinates";
        c.def(
            key,
            [key](T &s, nb::object v) -> T & {
                s.replace(key, convert(v));
                return s;
            },
            ref);
        if constexpr (K == 9 || K == 11) {
            c.def(key, [](T &s) {
                nb::list l;
                for (auto &v : s.children())
                    l.append(wrap(v));
                return l;
            });
            c.def("__len__", [](T &s) { return s.children().size(); });
            c.def("__getitem__", [](T &s, size_t i) {
                if (i >= s.children().size())
                    throw nb::index_error();
                return wrap(s.children()[i]);
            });
        } else
            c.def(key, [](T &s) {
                return python(s.node.value().at("coordinates"));
            });
    }
    if constexpr (K < 11)
        bind_type<K + 1>(m);
}
using DoubleArray = nb::ndarray<nb::numpy, const double, nb::c_contig>;
GeoJSON &affine(GeoJSON &s, nb::object matrix)
{
    auto data = batch::numpy().attr("ascontiguousarray")(matrix, "float64");
    auto a = nb::cast<DoubleArray>(data);
    if (a.ndim() != 2 || a.shape(0) != 4 || a.shape(1) != 4)
        throw nb::value_error("Expected a 4x4 affine matrix");
    return s.affine(
        Eigen::Map<const Eigen::Matrix<double, 4, 4, Eigen::RowMajor>>(
            a.data()));
}
GeoJSON &transform_pointwise(GeoJSON &s, nb::callable fn)
{
    auto asarray = batch::numpy().attr("asarray");
    return s.transform([&](const Eigen::Vector3d &p) -> Eigen::Vector3d {
        auto pt = asarray(nb::make_tuple(p.x(), p.y(), p.z()), "float64");
        auto result = asarray(fn(pt), "float64", "order"_a = "C");
        auto a = nb::cast<DoubleArray>(result);
        if (a.ndim() != 1 || a.shape(0) != 3)
            throw nb::value_error("Expected a vector of length 3");
        return Eigen::Map<const Eigen::Vector3d>(a.data());
    });
}
struct Decoder
{
};
nb::module_ bind_extras(nb::module_ &parent);
NB_MODULE(_core, m)
{
    auto extras = bind_extras(m);
    nb::class_<OJson> ojson(m, "ojson");
    ojson
        .def(
            "__init__",
            [](OJson *self, nb::object value) {
                new (self) OJson(convert(value));
            },
            "value"_a = nb::none())
        .def("__call__", &OJson::call)
        .def("value", &OJson::value)
        .def("copy", [](const OJson &self) { return OJson(self.copy()); })
        .def("keys", &OJson::keys)
        .def("__len__", &OJson::size)
        .def("__contains__", &OJson::contains)
        .def(
            "get",
            [](const OJson &self, const std::string &key,
               nb::object default_value) -> nb::object {
                if (!self.contains(key))
                    return default_value;
                return nb::cast(self.get(key));
            },
            "key"_a, "default"_a = nb::none())
        .def("__getitem__",
             [](const OJson &self, const std::string &key) {
                 return self.child(key);
             })
        .def("__getitem__",
             [](const OJson &self, int index) {
                 const auto &j = self.copy();
                 if (!j.is_array())
                     throw nb::type_error("Expected an array");
                 auto i = index < 0 ? int64_t(j.size()) + index : index;
                 if (i < 0 || size_t(i) >= j.size())
                     throw nb::index_error();
                 return self.child(size_t(i));
             })
        .def(
            "__setitem__",
            [](OJson &self, const std::string &key, nb::handle value) {
                self.set(key, value);
            },
            "key"_a, "value"_a.none())
        .def(
            "__setitem__",
            [](OJson &self, int index, nb::handle value) {
                const auto &j = self.copy();
                if (!j.is_array())
                    throw nb::type_error("Expected an array");
                auto i = index < 0 ? int64_t(j.size()) + index : index;
                if (i < 0 || size_t(i) >= j.size())
                    throw nb::index_error();
                self.set(size_t(i), value);
            },
            "index"_a, "value"_a.none())
        .def("__delitem__",
             [](OJson &self, const std::string &key) { self.erase(key); })
        .def("__delitem__",
             [](OJson &self, int index) {
                 const auto &j = self.copy();
                 if (!j.is_array())
                     throw nb::type_error("Expected an array");
                 auto i = index < 0 ? int64_t(j.size()) + index : index;
                 if (i < 0 || size_t(i) >= j.size())
                     throw nb::index_error();
                 self.erase(size_t(i));
             })
        .def("__repr__", [](const OJson &self) {
            return std::string("ojson(") +
                   nb::cast<std::string>(nb::repr(self.value())) + ")";
        });

    nb::class_<GeometryView> geometry_view(m, "GeometryView");
    geometry_view
        .def("copy",
             [](const GeometryView &self) {
                 return wrap(mapbox::geojson::snapshot(self.node()));
             })
        .def(
            "dump",
            [](GeometryView &self, const fs::path &path, int precision,
               bool only_xy, std::optional<int> round_z) -> GeometryView & {
                auto value = self.snapshot();
                value.attr("dump")(path, "precision"_a = precision,
                                   "only_xy"_a = only_xy,
                                   "round_z"_a = round_z);
                return self;
            },
            "path"_a, nb::kw_only(), "precision"_a = 8, "only_xy"_a = false,
            "round_z"_a = nb::none(), ref)
        .def("__getattr__",
             [](const GeometryView &self, const std::string &name) {
                 auto value = self.snapshot();
                 if (!nb::hasattr(value, name.c_str()))
                     throw nb::attribute_error(name.c_str());
                 auto attr = value.attr(name.c_str());
                 if (PyCallable_Check(attr.ptr())) {
                     auto view = self;
                     return nb::cpp_function([view, name](nb::args args,
                                                          nb::kwargs kwargs) {
                         if ((name == "coordinates" || name == "geometries" ||
                              name == "features") &&
                             nb::len(args) != 0)
                             throw nb::value_error("GeometryView is read-only");
                         auto current = view.snapshot();
                         return current.attr(name.c_str())(*args, **kwargs);
                     });
                 }
                 return nb::object(attr);
             })
        .def("__getitem__",
             [](const GeometryView &self, nb::object index) {
                 return self.snapshot().attr("__getitem__")(index);
             })
        .def("__len__",
             [](const GeometryView &self) { return nb::len(self.snapshot()); })
        .def("__bool__",
             [](const GeometryView &self) { return !is_empty(self.node()); })
        .def("__str__",
             [](const GeometryView &self) {
                 return ns::to_wkt(self.node(), -1);
             })
        .def(
            "__eq__",
            [](const GeometryView &self, nb::object other) {
                if (nb::isinstance<GeometryView>(other))
                    return nb::cast(ns::equals_identical(
                        self.node(),
                        nb::cast<const GeometryView &>(other).node()));
                if (nb::isinstance<GeoJSON>(other))
                    return nb::cast(ns::equals_identical(
                        self.node(), nb::cast<const GeoJSON &>(other).node));
                return nb::cast(false);
            },
            nb::is_operator())
        .def("custom_properties",
             [](const GeometryView &self) {
                 return python(filtered_custom_properties(self.node()));
             })
        .def(
            "custom_properties",
            [](const GeometryView &self, const std::string &key) -> nb::object {
                return custom_property(self.node(), key);
            })
        .def("custom_properties",
             [](const GeometryView &self, nb::list keys) {
                 return custom_properties_list(self.node(), keys);
             })
        .def("custom_properties",
             [](const GeometryView &self, nb::tuple keys) {
                 return custom_properties_list(self.node(), keys);
             })
        .def(
            "custom_properties",
            [](GeometryView &self, const std::string &key,
               nb::handle value) -> GeometryView & {
                set_custom_property(self.node(), key, value);
                return self;
            },
            "key"_a, "value"_a.none(), ref)
        .def(
            "custom_properties",
            [](GeometryView &self, nb::dict value) -> GeometryView & {
                GeoJSON copy;
                copy.node = self.node();
                auto props = convert(value);
                check_custom_properties(self.node(), props);
                copy.custom_properties(props);
                self.node().fields = std::move(copy.node.fields);
                return self;
            },
            "value"_a, ref)
        .def("_custom_properties_",
             [](const GeometryView &self) {
                 return OJson(nb::cast(&self, nb::rv_policy::reference),
                              OJson::Root::GeometryViewCustom);
             })
        .def(
            "_custom_properties_",
            [](GeometryView &self, nb::object value) -> GeometryView & {
                GeoJSON copy;
                copy.node = self.node();
                auto props = convert(value);
                check_custom_properties(self.node(), props);
                copy.custom_properties(props);
                self.node().fields = std::move(copy.node.fields);
                return self;
            },
            "value"_a, ref)
        .def("set_coordinates",
             [](const GeometryView &) -> void {
                 throw nb::value_error("GeometryView is read-only");
             })
        .def("transform",
             [](const GeometryView &) -> void {
                 throw nb::value_error("GeometryView is read-only");
             })
        .def("affine", [](const GeometryView &) -> void {
            throw nb::value_error("GeometryView is read-only");
        });

    nb::class_<GeoJSON> base(m, "GeoJSON");
    base.def(
            "__init__",
            [](GeoJSON *self, nb::object v) {
                GeoJSON a;
                a.assign(Node(convert(v)));
                new (self) GeoJSON(std::move(a));
            },
            "value"_a = nb::none())
        .def(
            "__init__",
            [](GeoJSON *self, const GeometryView &view) {
                GeoJSON a;
                a.node = view.node();
                new (self) GeoJSON(std::move(a));
            },
            nb::is_implicit())
        .def("from_json", &GeoJSON::from_json, ref)
        .def("to_json", &GeoJSON::to_json)
        .def(
            "from_msgpack",
            [](GeoJSON &s, nb::bytes b) -> GeoJSON & {
                return s.from_msgpack({b.c_str(), b.size()});
            },
            ref)
        .def("to_msgpack", [](GeoJSON &s) { return binary(s.to_msgpack()); })
        .def(
            "from_geobuf",
            [](GeoJSON &s, nb::bytes b) -> GeoJSON & {
                return s.from_geobuf(b.c_str(), b.size());
            },
            ref)
        .def(
            "to_geobuf",
            [](GeoJSON &s, int p, bool xy, std::optional<int> z) {
                return binary(s.to_geobuf(p, xy, z));
            },
            nb::kw_only(), "precision"_a = 8, "only_xy"_a = false,
            "round_z"_a = nb::none())
        .def("load", &GeoJSON::load, ref)
        .def("dump", &GeoJSON::dump, "path"_a, nb::kw_only(), "precision"_a = 8,
             "only_xy"_a = false, "round_z"_a = nb::none(), ref)
        .def("to_dict", [](GeoJSON &s) { return python(s.node.value()); })
        .def("copy",
             [](const GeoJSON &s) {
                 return wrap(mapbox::geojson::snapshot(s.node));
             })
        .def_prop_ro("__geo_interface__",
                     [](GeoJSON &s) { return python(s.node.value()); })
        .def("custom_properties",
             [](GeoJSON &s) { return python(s.custom_properties()); })
        .def("custom_properties",
             [](GeoJSON &s, const std::string &key) -> nb::object {
                 return custom_property(s.node, key);
             })
        .def("custom_properties",
             [](GeoJSON &s, nb::list keys) {
                 return custom_properties_list(s.node, keys);
             })
        .def("custom_properties",
             [](GeoJSON &s, nb::tuple keys) {
                 return custom_properties_list(s.node, keys);
             })
        .def(
            "custom_properties",
            [](GeoJSON &s, const std::string &key,
               nb::handle value) -> GeoJSON & {
                set_custom_property(s.node, key, value);
                return s;
            },
            "key"_a, "value"_a.none(), ref)
        .def(
            "custom_properties",
            [](GeoJSON &s, nb::dict props) -> GeoJSON & {
                auto value = convert(props);
                check_custom_properties(s.node, value);
                return s.custom_properties(value);
            },
            "value"_a, ref)
        .def("_custom_properties_",
             [](GeoJSON &s) {
                 return OJson(nb::cast(&s, nb::rv_policy::reference),
                              OJson::Root::Custom);
             })
        .def(
            "_custom_properties_",
            [](GeoJSON &s, nb::object props) -> GeoJSON & {
                auto value = convert(props);
                check_custom_properties(s.node, value);
                return s.custom_properties(value);
            },
            "value"_a, ref)
        .def("affine", affine, "T"_a, ref)
        .def("transform", transform_pointwise, "fn"_a, ref)
        .def("transform", affine, "T"_a, ref)
        .def(
            "set_coordinates",
            [](GeoJSON &s, nb::object coords) -> GeoJSON & {
                auto data =
                    batch::numpy().attr("ascontiguousarray")(coords, "float64");
                auto a = nb::cast<DoubleArray>(data);
                if (a.ndim() != 2)
                    throw nb::value_error("Expected an N x 2 or N x 3 array");
                return s.set_coordinates(a.data(), a.shape(0), a.shape(1));
            },
            "coordinates"_a, ref)
        .def("as_numpy", [](GeoJSON &s) {
            auto p = new std::vector<double>(s.as_numpy());
            nb::capsule owner(p, [](void *v) noexcept {
                delete static_cast<std::vector<double> *>(v);
            });
            return nb::ndarray<nb::numpy, const double>(
                p->data(), {p->size() / 3, size_t(3)}, owner);
        });
    nb::class_<Geometry, GeoJSON>(m, "Geometry").def(nb::init<>());
    nb::implicitly_convertible<GeometryView, GeoJSON>();
    bind_type<2>(m);
    binding::bind_coordinate_transforms(extras, base);
    binding::bind_io(m, base);
    binding::bind_collections(m);
    binding::bind_coverage(m, base);
    binding::bind_ragged(m);
    binding::bind_tree(m);
    base.def_prop_ro("coords", [](const GeoJSON &g) {
        auto &n = unbox(g.node);
        if (get_type_id(n) > 2)
            throw nb::type_error(
                "Use geoms or exterior/interiors for compound geometries");
        nb::list rows;
        visit_points(n, [&](auto &p) {
            if (n.xyz)
                rows.append(nb::make_tuple(p.x, p.y, p.z));
            else
                rows.append(nb::make_tuple(p.x, p.y));
        });
        return nb::tuple(rows);
    });
    geometry_view.def_prop_ro("coords", [](const GeometryView &g) {
        auto &n = unbox(g.node());
        if (get_type_id(n) > 2)
            throw nb::type_error(
                "Use geoms or exterior/interiors for compound geometries");
        nb::list rows;
        visit_points(n, [&](auto &p) {
            if (n.xyz)
                rows.append(nb::make_tuple(p.x, p.y, p.z));
            else
                rows.append(nb::make_tuple(p.x, p.y));
        });
        return nb::tuple(rows);
    });
    base.def_prop_ro("xy", [](const GeoJSON &g) {
        auto &n = unbox(g.node);
        if (get_type_id(n) > 2)
            throw nb::type_error("Expected point or line");
        std::vector<double> x, y;
        visit_points(n, [&](auto &p) {
            x.push_back(p.x);
            y.push_back(p.y);
        });
        auto np = batch::numpy();
        return nb::make_tuple(np.attr("array")(nb::cast(x)),
                              np.attr("array")(nb::cast(y)));
    });
    geometry_view.def_prop_ro("xy", [](const GeometryView &g) {
        auto &n = unbox(g.node());
        if (get_type_id(n) > 2)
            throw nb::type_error("Expected point or line");
        std::vector<double> x, y;
        visit_points(n, [&](auto &p) {
            x.push_back(p.x);
            y.push_back(p.y);
        });
        auto np = batch::numpy();
        return nb::make_tuple(np.attr("array")(nb::cast(x)),
                              np.attr("array")(nb::cast(y)));
    });
    base.def("__bool__", [](const GeoJSON &g) {
        if (g.node.kind == Kind::FeatureCollection)
            return !g.children().empty();
        return !is_empty(g.node);
    });
    base.def(
        "__eq__",
        [](const GeoJSON &a, const GeoJSON &b) {
            if (a.node.is_feature_like() || b.node.is_feature_like())
                return a.node.value() == b.node.value();
            return ns::equals_identical(a.node, b.node);
        },
        nb::is_operator());
    base.def("__str__", [](const GeoJSON &g) {
        if (g.node.is_feature_like() || g.node.fields.is_null())
            return g.to_json();
        return ns::to_wkt(g.node, -1);
    });
    base.def(
        "__and__",
        [](const GeoJSON &a, const GeoJSON &b) {
            return wrap(ns::intersection(a.node, b.node));
        },
        nb::is_operator());
    base.def(
        "__or__",
        [](const GeoJSON &a, const GeoJSON &b) {
            return wrap(ns::union_(a.node, b.node));
        },
        nb::is_operator());
    base.def(
        "__sub__",
        [](const GeoJSON &a, const GeoJSON &b) {
            return wrap(ns::difference(a.node, b.node));
        },
        nb::is_operator());
    base.def(
        "__xor__",
        [](const GeoJSON &a, const GeoJSON &b) {
            return wrap(ns::symmetric_difference(a.node, b.node));
        },
        nb::is_operator());
    m.def("shape", [](nb::object v) {
        if (nb::hasattr(v, "__geo_interface__"))
            v = v.attr("__geo_interface__");
        Node n(convert(v));
        return wrap(unbox(n));
    });
    m.def("mapping",
          [](const GeoJSON &g) { return python(unbox(g.node).value()); });

    m.def(
        "setup_signal_checks",
        [](int interval) {
            if (interval <= 0)
                throw nb::value_error("Expected positive interval");
            batch::signal_interval = interval;
        },
        "interval"_a = 10000);
    auto property = [&](const char *name, auto fn) {
        auto get_node = [fn](const Node &node) {
            using T = decltype(fn(node));
            if constexpr (std::is_same_v<T, Node>)
                return wrap(fn(node));
            else if constexpr (std::is_same_v<T, std::array<double, 4>>) {
                auto v = fn(node);
                return nb::make_tuple(v[0], v[1], v[2], v[3]);
            } else
                return fn(node);
        };
        auto get = [get_node](const GeoJSON &g) { return get_node(g.node); };
        auto get_view = [get_node](const GeometryView &g) {
            return get_node(g.node());
        };
        base.def_prop_ro(name, get);
        geometry_view.def_prop_ro(name, get_view);
        m.def(name, get);
        m.def(name, get_view);
        batch::unary(m, name, fn);
    };
    auto binary_op = [&](const char *name, auto fn) {
        auto call_nodes = [fn](const Node &left, const Node &right) {
            if constexpr (std::is_same_v<decltype(fn(left, right)), Node>)
                return wrap(fn(left, right));
            else
                return fn(left, right);
        };
        auto call = [call_nodes](const GeoJSON &a, const GeoJSON &b) {
            return call_nodes(a.node, b.node);
        };
        auto call_left_view = [call_nodes](const GeometryView &a,
                                           const GeoJSON &b) {
            return call_nodes(a.node(), b.node);
        };
        auto call_right_view = [call_nodes](const GeoJSON &a,
                                            const GeometryView &b) {
            return call_nodes(a.node, b.node());
        };
        auto call_both_view = [call_nodes](const GeometryView &a,
                                           const GeometryView &b) {
            return call_nodes(a.node(), b.node());
        };
        base.def(name, call);
        geometry_view.def(name, call_left_view);
        geometry_view.def(name, call_both_view);
        m.def(name, call);
        m.def(name, call_left_view);
        m.def(name, call_right_view);
        m.def(name, call_both_view);
        batch::binary_fn(m, name, fn);
    };
    property("geom_type", ns::geom_type);
    property("has_z", ns::has_z);
    property("boundary", ns::boundary);
    property("is_simple", ns::is_simple);
    property("is_closed", ns::is_closed);
    property("is_ccw", ns::is_ccw);
    property("is_ring", ns::is_ring);
    base.def_prop_ro("x", [](const GeoJSON &g) { return ns::get_x(g.node); });
    base.def_prop_ro("y", [](const GeoJSON &g) { return ns::get_y(g.node); });
    base.def_prop_ro("z", [](const GeoJSON &g) { return ns::get_z(g.node); });
    geometry_view.def_prop_ro(
        "x", [](const GeometryView &g) { return ns::get_x(g.node()); });
    geometry_view.def_prop_ro(
        "y", [](const GeometryView &g) { return ns::get_y(g.node()); });
    geometry_view.def_prop_ro(
        "z", [](const GeometryView &g) { return ns::get_z(g.node()); });
    base.def_prop_ro("exterior", [](const GeoJSON &g) {
        return wrap(ns::get_exterior_ring(g.node));
    });
    base.def_prop_ro("interiors", [](const GeoJSON &g) {
        nb::list l;
        for (int i = 0; i < ns::get_num_interior_rings(g.node); ++i)
            l.append(wrap(ns::get_interior_ring(g.node, i)));
        return nb::tuple(l);
    });
    base.def_prop_ro("geoms", [](const GeoJSON &g) {
        nb::list l;
        for (int i = 0; i < ns::get_num_geometries(g.node); ++i)
            l.append(wrap(ns::get_geometry(g.node, i)));
        return nb::tuple(l);
    });
    geometry_view.def_prop_ro("exterior", [](const GeometryView &g) {
        return wrap(ns::get_exterior_ring(g.node()));
    });
    geometry_view.def_prop_ro("interiors", [](const GeometryView &g) {
        nb::list l;
        for (int i = 0; i < ns::get_num_interior_rings(g.node()); ++i)
            l.append(wrap(ns::get_interior_ring(g.node(), i)));
        return nb::tuple(l);
    });
    geometry_view.def_prop_ro("geoms", [](const GeometryView &g) {
        nb::list l;
        for (int i = 0; i < ns::get_num_geometries(g.node()); ++i)
            l.append(wrap(ns::get_geometry(g.node(), i)));
        return nb::tuple(l);
    });
    auto indexed = [&](const char *name, auto fn) {
        m.def(name,
              [fn](const GeoJSON &g, int i) { return wrap(fn(g.node, i)); });
    };
    indexed("get_geometry", ns::get_geometry);
    indexed("get_point", ns::get_point);
    indexed("get_interior_ring", ns::get_interior_ring);
    m.def(
        "box",
        [](double a, double b, double c, double d, bool ccw) {
            return wrap(ns::box(a, b, c, d, ccw));
        },
        "xmin"_a, "ymin"_a, "xmax"_a, "ymax"_a, "ccw"_a = true);
    base.def("reverse",
             [](const GeoJSON &g) { return wrap(ns::reverse(g.node)); });
    geometry_view.def("reverse", [](const GeometryView &g) {
        return wrap(ns::reverse(g.node()));
    });
    m.def(
        "force_3d",
        [](const GeoJSON &g, double z) {
            return wrap(ns::force_3d(g.node, z));
        },
        "geometry"_a, "z"_a = 0.);
    m.def(
        "orient_polygons",
        [](const GeoJSON &g, bool cw) {
            return wrap(ns::orient_polygons(g.node, cw));
        },
        "geometry"_a, "exterior_cw"_a = false);
    batch::unary(m, "get_type_id", ns::get_type_id);
    batch::unary(m, "get_dimensions", ns::get_dimensions);
    batch::unary(m, "get_coordinate_dimension", ns::get_coordinate_dimension);
    batch::unary(m, "get_num_geometries", ns::get_num_geometries);
    batch::unary(m, "get_num_points", ns::get_num_points);
    batch::unary(m, "get_num_coordinates", ns::get_num_coordinates);
    batch::unary(m, "get_num_interior_rings", ns::get_num_interior_rings);
    batch::unary(m, "get_exterior_ring", ns::get_exterior_ring);
    batch::unary(m, "get_x", ns::get_x);
    batch::unary(m, "get_y", ns::get_y);
    batch::unary(m, "get_z", ns::get_z);
    batch::unary(m, "reverse", ns::reverse);
    batch::unary(m, "force_2d", ns::force_2d);
    batch::unary(m, "extract_unique_points", ns::extract_unique_points);
    property("area", ns::area);
    property("length", ns::length);
    property("bounds", ns::bounds);
    property("centroid", ns::centroid);
    property("convex_hull", ns::convex_hull);
    property("envelope", ns::envelope);
    property("is_empty", ns::is_empty);
    property("is_valid", ns::is_valid);
    binary_op("distance", ns::distance);
    auto intersects = [](const Node &a, const Node &b) {
        return ns::intersects(a, b);
    };
    auto intersects_call = [intersects](const Node &left, const Node &right) {
        return intersects(left, right);
    };
    auto intersects_geo = [intersects_call](const GeoJSON &a,
                                            const GeoJSON &b) {
        return intersects_call(a.node, b.node);
    };
    auto intersects_left_view = [intersects_call](const GeometryView &a,
                                                  const GeoJSON &b) {
        return intersects_call(a.node(), b.node);
    };
    auto intersects_right_view = [intersects_call](const GeoJSON &a,
                                                   const GeometryView &b) {
        return intersects_call(a.node, b.node());
    };
    auto intersects_both_view = [intersects_call](const GeometryView &a,
                                                  const GeometryView &b) {
        return intersects_call(a.node(), b.node());
    };
    base.def("intersects", intersects_geo);
    geometry_view.def("intersects", intersects_left_view);
    geometry_view.def("intersects", intersects_both_view);
    m.def("intersects", intersects_geo);
    m.def("intersects", intersects_left_view);
    m.def("intersects", intersects_right_view);
    m.def("intersects", intersects_both_view);
    batch::intersects_fn(m, "intersects", intersects);
    binary_op("disjoint", ns::disjoint);
    auto contains = [](const Node &a, const Node &b) {
        return ns::contains(a, b);
    };
    auto contains_call = [contains](const Node &left, const Node &right) {
        return contains(left, right);
    };
    auto contains_geo = [contains_call](const GeoJSON &a, const GeoJSON &b) {
        return contains_call(a.node, b.node);
    };
    auto contains_left_view = [contains_call](const GeometryView &a,
                                              const GeoJSON &b) {
        return contains_call(a.node(), b.node);
    };
    auto contains_right_view = [contains_call](const GeoJSON &a,
                                               const GeometryView &b) {
        return contains_call(a.node, b.node());
    };
    auto contains_both_view = [contains_call](const GeometryView &a,
                                              const GeometryView &b) {
        return contains_call(a.node(), b.node());
    };
    base.def("contains", contains_geo);
    geometry_view.def("contains", contains_left_view);
    geometry_view.def("contains", contains_both_view);
    m.def("contains", contains_geo);
    m.def("contains", contains_left_view);
    m.def("contains", contains_right_view);
    m.def("contains", contains_both_view);
    batch::contains_fn(m, "contains", contains);
    binary_op("within", ns::within);
    binary_op("covers", ns::covers);
    binary_op("covered_by", ns::covered_by);
    binary_op("equals", ns::equals);
    binary_op("intersection", ns::intersection);
    binary_op("union", ns::union_);
    binary_op("difference", ns::difference);
    binary_op("symmetric_difference", ns::symmetric_difference);

    property("minimum_clearance", ns::minimum_clearance);
    property("minimum_rotated_rectangle", ns::minimum_rotated_rectangle);
    property("oriented_envelope", ns::minimum_rotated_rectangle);
    batch::unary(m, "minimum_width", ns::minimum_width);
    batch::unary(m, "minimum_clearance_line", ns::minimum_clearance_line);
    batch::unary(m, "minimum_bounding_radius", ns::minimum_bounding_radius);
    batch::unary(m, "minimum_bounding_circle", ns::minimum_bounding_circle);
    batch::unary(m, "is_valid_reason", ns::is_valid_reason);
    binary_op("shortest_line", ns::shortest_line);
    m.def(
        "line_merge",
        [](nb::object g, bool directed) {
            return batch::map_geometry(
                g, [&](const Node &n) { return ns::line_merge(n, directed); });
        },
        "line"_a.none(), "directed"_a = false);

    batch::unary(m, "get_precision", ns::get_precision);
    batch::unary(m, "normalize", ns::normalize);
    base.def("normalize",
             [](const GeoJSON &g) { return wrap(ns::normalize(g.node)); });
    m.def(
        "set_precision",
        [](const GeoJSON &g, double d, std::string mode) {
            return wrap(ns::set_precision(g.node, d, mode));
        },
        "geometry"_a, "grid_size"_a, "mode"_a = "valid_output");
    m.def(
        "snap",
        [](const GeoJSON &g, const GeoJSON &r, double d) {
            return wrap(ns::snap(g.node, r.node, d));
        },
        "geometry"_a, "reference"_a, "tolerance"_a);
    m.def(
        "maximum_inscribed_circle",
        [](const GeoJSON &g, std::optional<double> d) {
            return wrap(ns::maximum_inscribed_circle(g.node, d));
        },
        "geometry"_a, "tolerance"_a = nb::none());
    batch::unary(m, "constrained_delaunay_triangles",
                 ns::constrained_delaunay_triangles);
    m.def(
        "delaunay_triangles",
        [](const GeoJSON &g, double t, bool edges) {
            return wrap(ns::delaunay_triangles(g.node, t, edges));
        },
        "geometry"_a, "tolerance"_a = 0., "only_edges"_a = false);
    m.def(
        "concave_hull",
        [](const GeoJSON &g, double r, bool holes) {
            return wrap(ns::concave_hull(g.node, r, holes));
        },
        "geometry"_a, "ratio"_a = 0., "allow_holes"_a = false);
    m.def(
        "voronoi_polygons",
        [](const GeoJSON &g, double t, nb::object e, bool edges, bool ordered) {
            return wrap(ns::voronoi_polygons(
                g.node, t, e.is_none() ? nullptr : &batch::node(e), edges,
                ordered));
        },
        "geometry"_a, "tolerance"_a = 0., "extend_to"_a = nb::none(),
        "only_edges"_a = false, "ordered"_a = false);
    binary_op("split", ns::split);
    binary_op("shared_paths", ns::shared_paths);
    batch::unary(m, "node", ns::node);
    batch::unary(m, "make_valid", ns::make_valid);
    batch::unary(m, "build_area", ns::build_area);
    m.def("polygonize", [](nb::object x) {
        return wrap(ns::polygonize(binding::InputArray(x).values));
    });
    m.def("polygonize_full", [](nb::object x) {
        auto v = ns::polygonize_full(binding::InputArray(x).values);
        return nb::make_tuple(wrap(v[0]), wrap(v[1]), wrap(v[2]), wrap(v[3]));
    });
    binary_op("relate", ns::relate);
    binary_op("touches", ns::touches);
    binary_op("crosses", ns::crosses);
    binary_op("overlaps", ns::overlaps);
    binary_op("contains_properly", ns::contains_properly);
    binary_op("equals_identical", ns::equals_identical);
    binary_op("hausdorff_distance", ns::hausdorff_distance);
    binary_op("frechet_distance", ns::frechet_distance);
    auto mask = [](const GeoJSON &a, const GeoJSON &b, const std::string &pat) {
        return ns::matches(ns::relate(a.node, b.node), pat);
    };
    base.def("relate_pattern", mask);
    m.def("relate_pattern", mask);
    auto within_distance = [](const GeoJSON &a, const GeoJSON &b, double d) {
        return ns::dwithin(a.node, b.node, d);
    };
    base.def("dwithin", within_distance, "other"_a, "distance"_a);
    m.def("dwithin", within_distance, "a"_a, "b"_a, "distance"_a);
    m.def(
        "dwithin",
        [](nb::object a, nb::object b, nb::object distance) {
            return batch::threshold(a, b, distance, ns::dwithin);
        },
        "a"_a.none(), "b"_a.none(), "distance"_a);
    auto exact = [](const GeoJSON &a, const GeoJSON &b, double tol, bool norm) {
        if (norm)
            return ns::exact(ns::normalize(a.node), ns::normalize(b.node), tol);
        return ns::exact(a.node, b.node, tol);
    };
    base.def("equals_exact", exact, "other"_a, "tolerance"_a = 0.,
             "normalize"_a = false);
    m.def("equals_exact", exact, "a"_a, "b"_a, "tolerance"_a = 0.,
          "normalize"_a = false);
    m.def(
        "equals_exact",
        [](nb::object a, nb::object b, nb::object tolerance, bool normalize) {
            return batch::threshold(
                a, b, tolerance,
                [normalize](const Node &x, const Node &y, double t) {
                    return normalize ? ns::exact(ns::normalize(x),
                                                 ns::normalize(y), t)
                                     : ns::exact(x, y, t);
                });
        },
        "a"_a.none(), "b"_a.none(), "tolerance"_a = 0., "normalize"_a = false);
    auto enums = nb::module_::import_("enum").attr("IntEnum");
    m.attr("BufferCapStyle") =
        enums("BufferCapStyle",
              nb::module_::import_("builtins")
                  .attr("dict")("round"_a = 1, "flat"_a = 2, "square"_a = 3));
    m.attr("BufferJoinStyle") =
        enums("BufferJoinStyle",
              nb::module_::import_("builtins")
                  .attr("dict")("round"_a = 1, "mitre"_a = 2, "bevel"_a = 3));
    auto buf = [](nb::object obj, nb::object dist, int q, nb::object cap,
                  nb::object join, double limit, bool single) {
        auto style = [](nb::handle v, bool end) {
            if (!nb::isinstance<nb::str>(v))
                return nb::cast<int>(v);
            auto s = nb::cast<std::string>(v);
            if (s == "round")
                return 1;
            if (s == (end ? "flat" : "mitre"))
                return 2;
            if (s == (end ? "square" : "bevel"))
                return 3;
            throw nb::value_error("Unknown buffer style");
        };
        int c = style(cap, true), j = style(join, false);
        return batch::parameter(obj, dist, [&](const Node &n, double d) {
            return ns::buffer(n, d, q, c, j, limit, single);
        });
    };
    m.def("buffer", buf, "geometry"_a.none(), "distance"_a, "quad_segs"_a = 8,
          "cap_style"_a = "round", "join_style"_a = "round",
          "mitre_limit"_a = 5., "single_sided"_a = false);
    base.def("buffer", buf, "distance"_a, "quad_segs"_a = 16,
             "cap_style"_a = "round", "join_style"_a = "round",
             "mitre_limit"_a = 5., "single_sided"_a = false);
    auto interp = [](const GeoJSON &a, double d, bool norm) {
        return wrap(ns::line_interpolate_point(a.node, d, norm));
    };
    auto interp_batch = [](nb::object a, nb::object d, bool norm,
                           nb::object out) {
        auto points =
            batch::parameter(a, d, [&](const Node &line, double dist) {
                return ns::line_interpolate_point(line, dist, norm);
            });
        return batch::write_output(std::move(points), out);
    };
    auto locate = [](const GeoJSON &a, const GeoJSON &b, bool norm) {
        return ns::line_locate_point(a.node, b.node, norm);
    };
    auto locate_batch = [](nb::object a, nb::object b, bool norm,
                           nb::object out) {
        auto distances =
            batch::binary_apply(a, b, [&](const Node &line, const Node &point) {
                return ns::line_locate_point(line, point, norm);
            });
        return batch::write_output(std::move(distances), out);
    };
    m.def("line_interpolate_point", interp, "line"_a, "distance"_a,
          "normalized"_a = false);
    m.def("line_interpolate_point", interp_batch, "line"_a.none(), "distance"_a,
          "normalized"_a = false, nb::kw_only(), "out"_a = nb::none());
    m.def("line_locate_point", locate, "line"_a, "other"_a,
          "normalized"_a = false);
    m.def("line_locate_point", locate_batch, "line"_a.none(), "other"_a.none(),
          "normalized"_a = false, nb::kw_only(), "out"_a = nb::none());
    for (auto k : {"interpolate", "line_interpolate_point"}) {
        base.def(k, interp, "distance"_a, "normalized"_a = false);
        base.def(k, interp_batch, "distance"_a, "normalized"_a = false,
                 nb::kw_only(), "out"_a = nb::none());
    }
    for (auto k : {"project", "line_locate_point"}) {
        base.def(k, locate, "other"_a, "normalized"_a = false);
        base.def(k, locate_batch, "other"_a.none(), "normalized"_a = false,
                 nb::kw_only(), "out"_a = nb::none());
    }
    auto densify = [](nb::object a, nb::object d) {
        return batch::parameter(a, d, ns::segmentize);
    };
    base.def("segmentize", densify, "max_segment_length"_a);
    m.def("segmentize", densify, "geometry"_a.none(), "max_segment_length"_a);
    auto simp = [](nb::object a, nb::object t, bool preserve) {
        return batch::parameter(a, t, [&](const Node &n, double tol) {
            return ns::simplify(n, tol, preserve);
        });
    };
    base.def("simplify", simp, "tolerance"_a, "preserve_topology"_a = true);
    m.def("simplify", simp, "geometry"_a.none(), "tolerance"_a,
          "preserve_topology"_a = true);
    m.def(
        "remove_repeated_points",
        [](nb::object g, nb::object t) {
            return batch::parameter(g, t, ns::remove_repeated_points);
        },
        "geometry"_a.none(), "tolerance"_a = 0.);
    batch::unary(m, "point_on_surface", ns::point_on_surface);
    for (auto k : {"representative_point", "point_on_surface"})
        base.def(k, [](const GeoJSON &g) {
            return wrap(ns::point_on_surface(g.node));
        });
    for (bool inclusive : {false, true})
        m.def(
            inclusive ? "intersects_xy" : "contains_xy",
            [inclusive](const GeoJSON &g, nb::object x,
                        nb::object y) -> nb::object {
                auto q = polygon_query(g.node);
                auto test = [&](double a, double b) {
                    if (q)
                        return q->test(a, b, inclusive);
                    if (!std::isfinite(a) || !std::isfinite(b))
                        return false;
                    auto pt = ns::make_node(Position{a, b});
                    return inclusive ? ns::intersects(g.node, pt)
                                     : ns::contains(g.node, pt);
                };
                double a, b;
                if (!y.is_none() && nb::try_cast(x, a) && nb::try_cast(y, b))
                    return nb::cast(test(a, b));
                auto np = batch::numpy();
                nb::object xs, ys;
                if (y.is_none()) {
                    auto pts = np.attr("asarray")(x, "float64");
                    if (nb::cast<int>(pts.attr("ndim")) < 1 ||
                        nb::cast<int>(
                            pts.attr("shape").attr("__getitem__")(-1)) != 2)
                        throw nb::value_error("Expected (..., 2) coordinates");
                    xs = pts[nb::make_tuple(nb::ellipsis(), 0)];
                    ys = pts[nb::make_tuple(nb::ellipsis(), 1)];
                } else {
                    auto pair = np.attr("broadcast_arrays")(x, y);
                    xs = pair[0];
                    ys = pair[1];
                }
                using Values =
                    nb::ndarray<nb::numpy, const double, nb::c_contig>;
                auto xx = nb::cast<Values>(
                    np.attr("ascontiguousarray")(xs, "float64"));
                auto yy = nb::cast<Values>(
                    np.attr("ascontiguousarray")(ys, "float64"));
                if (nb::cast<int>(xs.attr("ndim")) == 0)
                    return nb::cast(test(xx.data()[0], yy.data()[0]));
                auto result = np.attr("empty")(xs.attr("shape"), "bool");
                auto dst = nb::cast<nb::ndarray<nb::numpy, bool, nb::c_contig>>(
                    result);
                for (size_t k = 0; k < dst.size(); ++k)
                    dst.data()[k] = test(xx.data()[k], yy.data()[k]);
                return result;
            },
            "geom"_a, "x"_a, "y"_a = nb::none());
    nb::class_<Encoder>(m, "Encoder")
        .def(nb::init<uint32_t, bool, std::optional<int>>(), nb::kw_only(),
             "max_precision"_a = 1000000, "only_xy"_a = false,
             "round_z"_a = nb::none())
        .def("encode",
             [](Encoder &e, const GeoJSON &s) { return binary(e.encode(s)); })
        .def("encode",
             [](Encoder &e, nb::dict data) {
                 return binary(e.encode(GeoJSON().assign(Node(convert(data)))));
             })
        .def("max_precision",
             [](const Encoder &e) {
                 return static_cast<uint32_t>(std::pow(10, e.precision));
             })
        .def("only_xy", [](const Encoder &e) { return e.only_xy; })
        .def("round_z", [](const Encoder &e) { return e.round_z; });
    auto decode = [](Decoder &, nb::bytes b) {
        return wrap(Codec().decode(b.c_str(), b.size()));
    };
    nb::class_<Decoder>(m, "Decoder")
        .def(nb::init<>())
        .def("decode", decode)
        .def("decode_to_geojson", decode);
    using I = GeobufIndex;
    nb::class_<I>(m, "GeobufIndex")
        .def(nb::init<>())
        .def_static("indexing", &I::indexing)
        .def_static(
            "indexing",
            [](nb::bytes b) {
                return binary(I::indexing_bytes(b.c_str(), b.size()));
            },
            "data"_a)
        .def_static(
            "indexing_bytes",
            [](nb::bytes b) {
                return binary(I::indexing_bytes(b.c_str(), b.size()));
            },
            "data"_a)
        .def(
            "init",
            [](I &i, nb::bytes idx, nb::bytes data) {
                return i.init({idx.c_str(), idx.size()},
                              {data.c_str(), data.size()});
            },
            "index"_a, "data"_a)
        .def("init",
             [](I &i, nb::bytes b) { return i.init({b.c_str(), b.size()}); })
        .def("mmap_init", nb::overload_cast<const fs::path &>(&I::mmap_init))
        .def("mmap_init", nb::overload_cast<const fs::path &, const fs::path &>(
                              &I::mmap_init))
        .def("decode_feature", &I::decode_feature)
        .def("decode_features", &I::decode_features)
        .def("decode_feature_of_id", &I::decode_feature_of_id)
        .def("query",
             [](const I &index, std::array<double, 2> lo,
                std::array<double, 2> hi) {
                 nb::typed<nb::set, uint32_t> hits;
                 index.visit(lo, hi, [&](uint32_t id) { hits.add(id); });
                 return hits;
             })
        .def_ro("ids", &I::ids)
        .def_ro("offsets", &I::offsets)
        .def_ro("num_features", &I::num_features)
        .def_ro("header_size", &I::header_size);
}
