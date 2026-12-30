#pragma once

// A handle owns its root (a JSON value or a Python owner), never a pointer
// into an ordered object or array. Resolve paths again after every edit.
class OJson
{
    using Key = std::variant<std::string, size_t>;
    nb::object owner;
    std::shared_ptr<Json> owned;
    bool custom = false;
    std::vector<Key> path;

    Node &owner_node() const
    {
        if (nb::isinstance<GeometryView>(owner))
            return nb::cast<GeometryView &>(owner).node();
        return nb::cast<GeoJSON &>(owner).node;
    }
    bool custom_root() const { return custom && path.empty(); }
    void check_key(const std::string &key) const
    {
        if (custom_root() && owner_node().reserved(key))
            throw nb::key_error(key.c_str());
    }
    Json *root() const
    {
        if (owned)
            return owned.get();
        auto &fields = owner_node().fields;
        if (custom)
            return &fields;
        return fields.contains("properties") ? &fields.at("properties")
                                             : nullptr;
    }
    Json *resolve() const
    {
        auto *current = root();
        for (size_t i = 0; i < path.size(); ++i) {
            if (auto key = std::get_if<std::string>(&path[i])) {
                // The geometry kind may have changed since child() was called.
                if ((custom && i == 0 && owner_node().reserved(*key)) ||
                    !current || !current->is_object() ||
                    !current->contains(*key))
                    throw nb::key_error(key->c_str());
                current = &current->at(*key);
            } else {
                auto index = std::get<size_t>(path[i]);
                if (!current || !current->is_array() ||
                    index >= current->size())
                    throw nb::index_error();
                current = &current->at(index);
            }
        }
        return current;
    }
    const Json &resolved() const
    {
        // A missing properties member reads as null without inserting a field.
        static const Json absent = Json::null();
        auto *p = resolve();
        return p ? *p : absent;
    }

  public:
    explicit OJson(Json value) : owned(std::make_shared<Json>(std::move(value)))
    {
    }
    OJson(nb::object owner, bool custom)
        : owner(std::move(owner)), custom(custom)
    {
    }

    Json copy() const
    {
        if (custom_root())
            return owner_node().custom_properties();
        return resolved();
    }
    nb::object value() const
    {
        return custom_root() ? python(owner_node().custom_properties())
                             : python(resolved());
    }
    size_t index(int i) const
    {
        const auto &j = resolved();
        if (!j.is_array())
            throw nb::type_error("Expected an array");
        auto k = i < 0 ? int64_t(j.size()) + i : i;
        if (k < 0 || size_t(k) >= j.size())
            throw nb::index_error();
        return size_t(k);
    }
    OJson child(Key key) const
    {
        OJson out = *this;
        out.path.push_back(std::move(key));
        out.resolve();
        return out;
    }
    std::vector<std::string> keys() const
    {
        const auto &j = resolved();
        std::vector<std::string> out;
        if (j.is_object())
            for (auto &item : j.object_range())
                if (!custom_root() || !owner_node().reserved(item.key()))
                    out.emplace_back(item.key());
        return out;
    }
    size_t size() const
    {
        const auto &j = resolved();
        if (!custom_root())
            return j.is_array() || j.is_object() ? j.size() : 0;
        size_t n = 0;
        if (j.is_object())
            for (auto &item : j.object_range())
                n += !owner_node().reserved(item.key());
        return n;
    }
    bool contains(const std::string &key) const
    {
        check_key(key);
        const auto &j = resolved();
        return j.is_object() && j.contains(key);
    }
    void set(Key key, nb::handle value)
    {
        // Conversion can call Python (e.g. tolist) and replace the parent.
        Json converted = convert(value);
        if (auto name = std::get_if<std::string>(&key)) {
            check_key(*name);
            auto *parent =
                custom_root() ? &owner_node().writable_fields() : resolve();
            if (!parent) {
                owner_node().fields["properties"] = Json();
                parent = root();
            }
            if (parent->is_null())
                *parent = Json();
            if (!parent->is_object())
                throw nb::type_error("Expected an object");
            (*parent)[*name] = std::move(converted);
        } else {
            auto i = std::get<size_t>(key);
            auto *parent = resolve();
            if (!parent || !parent->is_array() || i >= parent->size())
                throw nb::index_error();
            parent->at(i) = std::move(converted);
        }
    }
    void erase(Key key)
    {
        auto *parent = resolve();
        if (auto name = std::get_if<std::string>(&key)) {
            check_key(*name);
            if (!parent || !parent->is_object() || !parent->contains(*name))
                throw nb::key_error(name->c_str());
            parent->erase(*name);
        } else {
            auto i = std::get<size_t>(key);
            if (!parent || !parent->is_array() || i >= parent->size())
                throw nb::index_error();
            parent->erase(parent->array_range().begin() + i);
        }
    }
};

namespace binding
{
inline void bind_ojson(nb::module_ &m)
{
    nb::class_<OJson>(m, "ojson")
        .def(
            "__init__",
            [](OJson *self, nb::object value) {
                new (self) OJson(convert(value));
            },
            "value"_a = nb::none())
        .def("__call__", &OJson::value)
        .def("value", &OJson::value)
        .def("copy", [](const OJson &self) { return OJson(self.copy()); })
        .def("keys", &OJson::keys)
        .def("__len__", &OJson::size)
        .def("__contains__", &OJson::contains)
        .def(
            "get",
            [](const OJson &self, const std::string &key,
               nb::object default_value) -> nb::object {
                return self.contains(key) ? nb::cast(self.child(key))
                                          : default_value;
            },
            "key"_a, "default"_a = nb::none())
        .def("__getitem__",
             [](const OJson &self, const std::string &key) {
                 return self.child(key);
             })
        .def("__getitem__",
             [](const OJson &self, int i) { return self.child(self.index(i)); })
        .def(
            "__setitem__",
            [](OJson &self, const std::string &key, nb::handle value) {
                self.set(key, value);
            },
            "key"_a, "value"_a.none())
        .def(
            "__setitem__",
            [](OJson &self, int i, nb::handle value) {
                self.set(self.index(i), value);
            },
            "index"_a, "value"_a.none())
        .def("__delitem__",
             [](OJson &self, const std::string &key) { self.erase(key); })
        .def("__delitem__",
             [](OJson &self, int i) { self.erase(self.index(i)); })
        .def("__repr__", [](const OJson &self) {
            return std::string("ojson(") +
                   nb::cast<std::string>(nb::repr(self.value())) + ")";
        });
}

inline Node &property_node(GeoJSON &s) { return s.node; }
inline Node &property_node(GeometryView &s) { return s.node(); }

template <class T, class... Args>
void bind_properties(nb::class_<T, Args...> &c)
{
    constexpr auto ref = nb::rv_policy::reference_internal;
    constexpr bool custom = !std::is_same_v<T, Feature>;
    constexpr auto name = custom ? "custom_properties" : "properties";
    constexpr auto raw = custom ? "_custom_properties_" : "_properties_";
    auto handle = [](T &s) {
        return OJson(nb::cast(&s, nb::rv_policy::reference), custom);
    };
    auto get = [](T &s, const std::string &key) -> nb::object {
        auto &n = property_node(s);
        if (custom && n.reserved(key))
            throw nb::key_error(key.c_str());
        if (!custom && !n.fields.contains("properties"))
            return nb::none();
        const auto &props = custom ? n.fields : n.fields.at("properties");
        if (!props.is_object() || !props.contains(key))
            return nb::none();
        return python(props.at(key));
    };
    auto many = [get](T &s, nb::handle keys) {
        nb::list out;
        for (auto key : nb::borrow<nb::iterable>(keys))
            out.append(get(s, nb::cast<std::string>(key)));
        return out;
    };
    auto replace = [](T &s, nb::object value) -> T & {
        auto props = convert(value);
        if constexpr (custom)
            property_node(s).set_custom_properties(props, true);
        else
            s.properties(std::move(props));
        return s;
    };
    c.def(name, [handle](T &s) { return handle(s).value(); })
        .def(name, get)
        .def(name, [many](T &s, nb::list keys) { return many(s, keys); })
        .def(name, [many](T &s, nb::tuple keys) { return many(s, keys); })
        .def(
            name,
            [handle](T &s, const std::string &key, nb::handle value) -> T & {
                auto props = handle(s);
                if (!value.is_none())
                    props.set(key, value);
                else if (props.contains(key))
                    props.erase(key);
                return s;
            },
            "key"_a, "value"_a.none(), ref)
        .def(raw, handle)
        .def(raw, replace, "value"_a, ref);
    if constexpr (custom)
        c.def(
            name,
            [replace](T &s, nb::dict value) -> T & {
                return replace(s, value);
            },
            "value"_a, ref);
    else
        c.def(name, replace, ref);
}
} // namespace binding
