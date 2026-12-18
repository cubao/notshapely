#pragma once
#include <accessors.hpp>
#include <cstring>
#include <iomanip>
#include <sstream>
namespace ns
{
inline int get_srid(const Node &n) { return unbox(n).srid; }
inline Node set_srid(const Node &n, int id)
{
    auto out = unbox(n);
    out.srid = id;
    return out;
}
namespace io
{
inline constexpr const char *names[] = {
    "Point",      "LineString",      "LinearRing",   "Polygon",
    "MultiPoint", "MultiLineString", "MultiPolygon", "GeometryCollection"};
inline std::string upper(std::string str)
{
    for (auto &c : str)
        c = std::toupper(static_cast<unsigned char>(c));
    return str;
}
inline Node empty(int id)
{
    if (id == 7)
        return op::collection();
    Json j;
    j["type"] = names[id];
    j["coordinates"] = array();
    return Node(std::move(j));
}
inline Node group(int id, std::vector<Node> members)
{
    if (id == 7) {
        auto n = op::collection();
        n.data = std::move(members);
        return n;
    }
    auto n = empty(id);
    for (auto &v : members) {
        if (get_type_id(v) != (id == 6 ? 3 : id - 4))
            throw std::invalid_argument("Unexpected multi-geometry member");
        n.xyz |= v.xyz;
        if (id == 4) {
            if (!std::holds_alternative<Position>(v.data))
                throw std::invalid_argument("Empty MultiPoint member");
            std::get<MultiPt>(n.data).push_back(std::get<Position>(v.data));
        }
        if (id == 5)
            std::get<MultiLine>(n.data).push_back(
                std::move(std::get<Line>(v.data)));
        if (id == 6)
            std::get<MultiPoly>(n.data).push_back(
                std::move(std::get<Poly>(v.data)));
    }
    return n;
}
struct WktReader
{
    std::istringstream in;
    explicit WktReader(const std::string &s) : in(s)
    {
        in.imbue(std::locale::classic());
    }
    bool take(char c)
    {
        in >> std::ws;
        if (in.peek() != c)
            return false;
        in.get();
        return true;
    }
    void require(char c)
    {
        if (!take(c))
            throw std::invalid_argument("Unexpected WKT punctuation");
    }
    std::string word()
    {
        std::string w;
        in >> std::ws;
        while (std::isalpha(in.peek()))
            w.push_back(char(in.get()));
        return upper(w);
    }
    Position position(bool &z)
    {
        Position p;
        if (!(in >> p.x >> p.y))
            throw std::invalid_argument("Invalid XY");
        in >> std::ws;
        if (in.peek() != ',' && in.peek() != ')') {
            if (!(in >> p.z))
                throw std::invalid_argument("Invalid Z");
            z = true;
        } else if (z)
            throw std::invalid_argument("Missing Z");
        return p;
    }
    template <class T> T sequence(bool &z)
    {
        T v;
        require('(');
        do {
            if constexpr (std::is_same_v<typename T::value_type, Position>)
                v.push_back(position(z));
            else
                v.push_back(sequence<typename T::value_type>(z));
        } while (take(','));
        require(')');
        return v;
    }
    Node read(int depth = 0)
    {
        if (depth > 100)
            throw std::invalid_argument("WKT nesting too deep");
        auto name = word();
        int id = 0;
        while (id < 8 && upper(names[id]) != name)
            ++id;
        if (id == 8)
            throw std::invalid_argument("Unexpected WKT geometry");
        auto flag = word();
        bool z = flag == "Z";
        if (z)
            flag = word();
        if (flag == "EMPTY") {
            auto n = empty(id);
            n.xyz = z && id < 4;
            return n;
        }
        if (!flag.empty())
            throw std::invalid_argument("Expected XY or XYZ");
        auto n = empty(id);
        if (id == 0) {
            require('(');
            n.data = position(z);
            require(')');
        }
        if (id == 1)
            n.data = sequence<Line>(z);
        if (id == 2)
            n.data = sequence<Ring>(z);
        if (id == 3)
            n.data = sequence<Poly>(z);
        if (id == 4) {
            MultiPt pts;
            require('(');
            do {
                bool nested = take('(');
                pts.push_back(position(z));
                if (nested)
                    require(')');
            } while (take(','));
            require(')');
            n.data = std::move(pts);
        }
        if (id == 5)
            n.data = sequence<MultiLine>(z);
        if (id == 6)
            n.data = sequence<MultiPoly>(z);
        if (id == 7) {
            require('(');
            do {
                std::get<Node::Children>(n.data).push_back(read(depth + 1));
            } while (take(','));
            require(')');
        }
        n.xyz = z;
        return n;
    }
};
struct WktWriter
{
    int precision;
    bool trim;
    int dim;
    bool old;
    std::string number(double v) const
    {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        if (precision < 0)
            out << std::setprecision(17) << v;
        else
            out << std::fixed << std::setprecision(precision) << v;
        auto s = out.str();
        if (trim && precision > 0 && s.find('.') != std::string::npos) {
            while (s.back() == '0')
                s.pop_back();
            if (s.back() == '.')
                s.pop_back();
        }
        return s == "-0" ? "0" : s;
    }
    template <class T> std::string part(const T &v, bool z) const
    {
        if constexpr (std::is_same_v<T, Position>)
            return number(v.x) + " " + number(v.y) +
                   (z ? " " + number(v.z) : "");
        else if constexpr (std::is_same_v<T, Node>)
            return write(v);
        else if constexpr (std::is_same_v<T, std::monostate>)
            return "EMPTY";
        else {
            if (v.empty())
                return "EMPTY";
            std::string s = "(";
            for (auto &x : v) {
                if (s.size() > 1)
                    s += ", ";
                if constexpr (std::is_same_v<T, MultiPt>)
                    s += "(" + part(x, z) + ")";
                else
                    s += part(x, z);
            }
            return s + ")";
        }
    }
    std::string write(const Node &n) const
    {
        bool z = dim == 3 && has_z(n);
        std::string s = upper(geom_type(n)) + (z && !old ? " Z " : " ");
        if (auto p = std::get_if<Position>(&n.data))
            return s + "(" + part(*p, z) + ")";
        return s + std::visit([&](auto &v) { return part(v, z); }, n.data);
    }
};
inline unsigned hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    throw std::invalid_argument("Invalid WKB hex");
}
inline std::string unhex(const std::string &s)
{
    if (s.size() % 2)
        throw std::invalid_argument("Invalid WKB hex length");
    std::string bytes;
    for (size_t i = 0; i < s.size(); i += 2)
        bytes += char(16 * hex_digit(s[i]) + hex_digit(s[i + 1]));
    return bytes;
}
inline std::string hex(const std::string &s)
{
    constexpr auto h = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        out += h[c >> 4];
        out += h[c & 15];
    }
    return out;
}
struct WkbReader
{
    std::string_view buf;
    template <class T> T get(bool le)
    {
        if (buf.size() < sizeof(T))
            throw std::invalid_argument("Truncated WKB");
        uint64_t bits = 0;
        for (size_t k = 0; k < sizeof(T); ++k)
            bits |= uint64_t(static_cast<unsigned char>(buf[k]))
                    << (8 * (le ? k : sizeof(T) - 1 - k));
        buf.remove_prefix(sizeof(T));
        if constexpr (std::is_same_v<T, double>) {
            double v;
            std::memcpy(&v, &bits, 8);
            return v;
        } else
            return static_cast<T>(bits);
    }
    Position pos(bool le, bool z)
    {
        double x = get<double>(le), y = get<double>(le);
        return {x, y, z ? get<double>(le) : 0};
    }
    template <class T> T sequence(bool le, bool z)
    {
        T v;
        auto count = get<uint32_t>(le);
        while (count--) {
            if constexpr (std::is_same_v<typename T::value_type, Position>)
                v.push_back(pos(le, z));
            else
                v.push_back(sequence<typename T::value_type>(le, z));
        }
        return v;
    }
    Node read(int depth = 0)
    {
        if (depth > 100)
            throw std::invalid_argument("WKB nesting too deep");
        auto order = get<uint8_t>(true);
        if (order > 1)
            throw std::invalid_argument("Bad WKB byte order");
        bool le = order;
        auto code = get<uint32_t>(le);
        bool z = code & 0x80000000u;
        int srid = code & 0x20000000u ? int(get<uint32_t>(le)) : 0;
        code &= 0x5fffffffu;
        if (code >= 1000 && code < 2000) {
            z = true;
            code -= 1000;
        }
        if (code < 1 || code > 7)
            throw std::invalid_argument("Unsupported WKB type");
        auto n = empty(code < 3 ? code - 1 : code);
        if (code == 1) {
            auto p = pos(le, z);
            if (!std::isnan(p.x) || !std::isnan(p.y))
                n.data = p;
        } else if (code == 2)
            n.data = sequence<Line>(le, z);
        else if (code == 3)
            n.data = sequence<Poly>(le, z);
        else {
            std::vector<Node> children;
            auto count = get<uint32_t>(le);
            while (count--)
                children.push_back(read(depth + 1));
            n = group(code, std::move(children));
        }
        n.srid = srid;
        n.xyz = z;
        return n;
    }
};
struct WkbWriter
{
    bool le;
    int dim;
    bool iso;
    std::string data;
    template <class T> void put(T value)
    {
        const uint16_t one = 1;
        if (le == (*reinterpret_cast<const unsigned char *>(&one) != 0)) {
            data.append(reinterpret_cast<const char *>(&value), sizeof(T));
            return;
        }
        uint64_t bits = 0;
        if constexpr (std::is_same_v<T, double>)
            std::memcpy(&bits, &value, 8);
        else
            bits = static_cast<uint64_t>(value);
        for (size_t i = 0; i < sizeof(T); ++i)
            data += char(bits >> (8 * (le ? i : sizeof(T) - 1 - i)));
    }
    void pos(const Position &p, bool z)
    {
        put(p.x);
        put(p.y);
        if (z)
            put(p.z);
    }
    template <class T> void sequence(const T &v, bool z)
    {
        put(uint32_t(v.size()));
        for (auto &p : v) {
            if constexpr (std::is_same_v<typename T::value_type, Position>)
                pos(p, z);
            else
                sequence(p, z);
        }
    }
    void write(const Node &n, bool srid)
    {
        int id = get_type_id(n);
        if (id < 0)
            throw std::invalid_argument("Missing geometry");
        bool z = dim == 3 && has_z(n);
        srid = srid && n.srid;
        put(uint8_t(le));
        uint32_t code = id < 2 ? id + 1 : id;
        put(uint32_t(code + (z ? (iso ? 1000u : 0x80000000u) : 0) +
                     (srid ? 0x20000000u : 0)));
        if (srid)
            put(uint32_t(n.srid));
        if (id == 0) {
            if (auto p = std::get_if<Position>(&n.data))
                pos(*p, z);
            else
                pos({NAN, NAN, NAN}, z);
        } else if (id == 1)
            sequence(std::get<Line>(n.data), z);
        else if (id == 2)
            sequence(std::get<Ring>(n.data), z);
        else if (id == 3)
            sequence(std::get<Poly>(n.data), z);
        else {
            int count = get_num_geometries(n);
            put(uint32_t(count));
            for (int i = 0; i < count; ++i)
                write(get_geometry(n, i), false);
        }
    }
};
} // namespace io
inline Node from_wkt(const std::string &s)
{
    io::WktReader reader(s);
    auto n = reader.read();
    reader.in >> std::ws;
    if (!reader.in.eof())
        throw std::invalid_argument("Trailing WKT data");
    return n;
}
inline std::string to_wkt(const Node &n, int precision = 6, bool trim = true,
                          int dim = 3, bool old = false)
{
    if (precision < -1 || precision > 100 || dim < 2 || dim > 3)
        throw std::invalid_argument("Invalid WKT options");
    return io::WktWriter{precision, trim, dim, old}.write(unbox(n));
}
inline Node from_wkb(std::string_view s)
{
    io::WkbReader reader{s};
    auto n = reader.read();
    if (!reader.buf.empty())
        throw std::invalid_argument("Trailing WKB data");
    return n;
}
inline std::string to_wkb(const Node &n, int dim = 3, int order = -1,
                          bool srid = false, bool iso = false)
{
    if (dim < 2 || dim > 3 || order < -1 || order > 1 || (srid && iso))
        throw std::invalid_argument("Invalid WKB options");
    uint16_t one = 1;
    io::WkbWriter w{order < 0 ? *reinterpret_cast<unsigned char *>(&one) != 0
                              : order == 1,
                    dim,
                    iso,
                    {}};
    w.data.reserve(16 + 8 * dim * get_num_coordinates(n));
    w.write(unbox(n), srid);
    return std::move(w.data);
}
inline Node from_geojson(const std::string &s)
{
    Node n(Json::parse(s));
    if (n.kind == Kind::FeatureCollection) {
        auto c = op::collection();
        auto &v = std::get<Node::Children>(c.data);
        for (auto &f : std::get<Node::Children>(n.data))
            if (!unbox(f).fields.is_null())
                v.push_back(unbox(f));
        return c;
    }
    return unbox(n);
}
inline std::string to_geojson(const Node &n)
{
    auto j = unbox(n).value();
    if (unbox(n).kind == Kind::LinearRing)
        j["type"] = "LineString";
    return j.to_string();
}
} // namespace ns
