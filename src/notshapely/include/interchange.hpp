#pragma once
#include <accessors.hpp>
#include <charconv>
#include <cstring>
#include <iomanip>
#include <sstream>
#ifdef __APPLE__
#include <xlocale.h>
#endif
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
    switch (id) {
    case 0:
        return op::output(Kind::Point);
    case 1:
        return make_node(Line{});
    case 2:
        return make_node(Ring{});
    case 3:
        return make_node(Poly{});
    case 4:
        return make_node(MultiPt{});
    case 5:
        return make_node(MultiLine{});
    case 6:
        return make_node(MultiPoly{});
    case 7:
        return op::collection();
    default:
        throw std::invalid_argument("Invalid geometry type");
    }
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
#ifdef __APPLE__
// Wheels targeting older macOS releases cannot link floating-point charconv.
// Keep decimal punctuation independent of the process locale there, too.
inline locale_t wkt_locale()
{
    static const std::unique_ptr<std::remove_pointer_t<locale_t>,
                                 decltype(&freelocale)>
        locale(newlocale(LC_NUMERIC_MASK, "C", nullptr), &freelocale);
    if (!locale)
        throw std::runtime_error("Cannot create WKT number locale");
    return locale.get();
}
#endif
struct WktReader
{
    std::string_view in;
    // Every remaining suffix ends at the original string's NUL terminator.
    explicit WktReader(const std::string &s) : in(s) {}
    static bool space(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
    void skip()
    {
        while (!in.empty() && space(in.front()))
            in.remove_prefix(1);
    }
    bool take(char c)
    {
        skip();
        if (in.empty() || in.front() != c)
            return false;
        in.remove_prefix(1);
        return true;
    }
    void require(char c)
    {
        if (!take(c))
            throw std::invalid_argument("Unexpected WKT punctuation");
    }
    std::string word()
    {
        skip();
        size_t k = 0;
        while (k < in.size() && std::isalpha(static_cast<unsigned char>(in[k])))
            ++k;
        std::string w(in.substr(0, k));
        in.remove_prefix(k);
        return upper(std::move(w));
    }
    double number()
    {
        skip();
        if (!in.empty() && in.front() == '+') {
            in.remove_prefix(1);
            if (in.empty() ||
                (in.front() != '.' && (in.front() < '0' || in.front() > '9')))
                throw std::invalid_argument("Invalid WKT sign");
        }
        double v;
        // The floating charconv overloads arrived later than C++17 on libc++.
#if JSONCONS_HAS_STD_FROM_CHARS ||                                             \
    _LIBCPP_AVAILABILITY_HAS_FROM_CHARS_FLOATING_POINT
        auto result = std::from_chars(in.data(), in.data() + in.size(), v);
        if (result.ec != std::errc{})
            throw std::invalid_argument("Invalid WKT number");
        in.remove_prefix(result.ptr - in.data());
#elif defined(__APPLE__)
        // strtod_l also recognizes hexadecimal literals, unlike decimal WKT.
        auto digits = in.substr(!in.empty() && in.front() == '-');
        if (digits.size() > 1 && digits.front() == '0' &&
            (digits[1] == 'x' || digits[1] == 'X'))
            throw std::invalid_argument("Invalid WKT number");
        char *end = nullptr;
        v = strtod_l(in.data(), &end, wkt_locale());
        if (end == in.data())
            throw std::invalid_argument("Invalid WKT number");
        in.remove_prefix(end - in.data());
#else
        size_t k = 0;
        while (k < in.size() && !space(in[k]) && in[k] != ',' && in[k] != ')')
            ++k;
        std::istringstream stream{std::string(in.substr(0, k))};
        stream.imbue(std::locale::classic());
        if (!(stream >> v) || !stream.eof())
            throw std::invalid_argument("Invalid WKT number");
        in.remove_prefix(k);
#endif
        if (!std::isfinite(v) || (!in.empty() && !space(in.front()) &&
                                  in.front() != ',' && in.front() != ')'))
            throw std::invalid_argument("Invalid WKT number");
        return v;
    }
    Position position(bool &z)
    {
        Position p;
        p.x = number();
        p.y = number();
        skip();
        if (!in.empty() && in.front() != ',' && in.front() != ')') {
            p.z = number();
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
    void number(std::string &out, double v) const
    {
#if JSONCONS_HAS_STD_FROM_CHARS ||                                             \
    _LIBCPP_AVAILABILITY_HAS_TO_CHARS_FLOATING_POINT
        // Sign, at most 309 integer digits, decimal point and <= 100 decimals.
        char buf[416];
        auto result = precision < 0
                          ? std::to_chars(buf, buf + sizeof(buf), v,
                                          std::chars_format::general, 17)
                          : std::to_chars(buf, buf + sizeof(buf), v,
                                          std::chars_format::fixed, precision);
        if (result.ec != std::errc{})
            throw std::invalid_argument("Cannot format WKT number");
        std::string_view text(buf, result.ptr - buf);
#elif defined(__APPLE__)
        char buf[416];
        int size = precision < 0
                       ? snprintf_l(buf, sizeof(buf), wkt_locale(), "%.17g", v)
                       : snprintf_l(buf, sizeof(buf), wkt_locale(), "%.*f",
                                    precision, v);
        if (size < 0 || size_t(size) >= sizeof(buf))
            throw std::invalid_argument("Cannot format WKT number");
        std::string_view text(buf, size);
#else
        std::ostringstream stream;
        stream.imbue(std::locale::classic());
        if (precision < 0)
            stream << std::setprecision(17) << v;
        else
            stream << std::fixed << std::setprecision(precision) << v;
        auto buf = stream.str();
        std::string_view text(buf);
#endif
        if (trim && precision > 0) {
            while (text.back() == '0')
                text.remove_suffix(1);
            if (text.back() == '.')
                text.remove_suffix(1);
        }
        out += text == "-0" ? "0" : text;
    }
    template <class T> void part(std::string &out, const T &v, bool z) const
    {
        if constexpr (std::is_same_v<T, Position>) {
            number(out, v.x);
            out += ' ';
            number(out, v.y);
            if (z) {
                out += ' ';
                number(out, v.z);
            }
        } else if constexpr (std::is_same_v<T, Node>)
            geometry(out, v);
        else if constexpr (std::is_same_v<T, std::monostate>)
            out += "EMPTY";
        else if (v.empty())
            out += "EMPTY";
        else {
            out += '(';
            for (size_t i = 0; i < v.size(); ++i) {
                if (i)
                    out += ", ";
                if constexpr (std::is_same_v<T, MultiPt>)
                    out += '(';
                part(out, v[i], z);
                if constexpr (std::is_same_v<T, MultiPt>)
                    out += ')';
            }
            out += ')';
        }
    }
    void geometry(std::string &out, const Node &n) const
    {
        bool z = dim == 3 && has_z(n);
        out += upper(geom_type(n));
        out += z && !old ? " Z " : " ";
        if (auto p = std::get_if<Position>(&n.data)) {
            out += '(';
            part(out, *p, z);
            out += ')';
        } else
            std::visit([&](auto &v) { part(out, v, z); }, n.data);
    }
    std::string write(const Node &n) const
    {
        std::string out;
        out.reserve(32 + 24 * get_num_coordinates(n));
        geometry(out, n);
        return out;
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
    bytes.reserve(s.size() / 2);
    for (size_t i = 0; i < s.size(); i += 2)
        bytes += char(16 * hex_digit(s[i]) + hex_digit(s[i + 1]));
    return bytes;
}
inline std::string hex(const std::string &s)
{
    constexpr auto h = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
        out += h[c >> 4];
        out += h[c & 15];
    }
    return out;
}
inline bool little_endian()
{
    const uint16_t one = 1;
    return *reinterpret_cast<const unsigned char *>(&one) != 0;
}
// WKB has no alignment guarantee. Copy native-endian doubles as bytes; the
// Mapbox position stores XYZ consecutively even when the wire format is XY.
static_assert(sizeof(double) == 8 && std::is_trivially_copyable_v<Position> &&
              std::is_standard_layout_v<Position> &&
              sizeof(Position) == 3 * sizeof(double));
struct WkbReader
{
    std::string_view buf;
    template <class T> T get(bool le)
    {
        if (buf.size() < sizeof(T))
            throw std::invalid_argument("Truncated WKB");
        if (le == little_endian()) {
            T value;
            std::memcpy(&value, buf.data(), sizeof(T));
            buf.remove_prefix(sizeof(T));
            return value;
        }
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
        if constexpr (std::is_same_v<typename T::value_type, Position>) {
            size_t width = (z ? 3 : 2) * sizeof(double);
            if (count > buf.size() / width)
                throw std::invalid_argument("Truncated WKB coordinates");
            if (count && le == little_endian()) {
                v.resize(count);
                if (z)
                    std::memcpy(v.data(), buf.data(), count * width);
                else
                    for (size_t i = 0; i < count; ++i)
                        std::memcpy(static_cast<void *>(&v[i]),
                                    buf.data() + i * width, 2 * sizeof(double));
                buf.remove_prefix(count * width);
                return v;
            }
            v.reserve(count);
        }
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
        if (le == little_endian()) {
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
        if (v.size() > UINT32_MAX)
            throw std::length_error("Too many WKB coordinates");
        put(uint32_t(v.size()));
        if constexpr (std::is_same_v<typename T::value_type, Position>) {
            if (le == little_endian() && !v.empty()) {
                if (z)
                    data.append(reinterpret_cast<const char *>(v.data()),
                                v.size() * sizeof(Position));
                else {
                    constexpr size_t width = 2 * sizeof(double);
                    auto offset = data.size();
                    data.resize(offset + v.size() * width);
                    for (size_t i = 0; i < v.size(); ++i)
                        std::memcpy(data.data() + offset + i * width, &v[i],
                                    width);
                }
                return;
            }
        }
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
    reader.skip();
    if (!reader.in.empty())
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
    io::WkbWriter w{order < 0 ? io::little_endian() : order == 1, dim, iso, {}};
    w.data.reserve(16 +
                   (dim == 3 && has_z(n) ? 24 : 16) * get_num_coordinates(n));
    w.write(unbox(n), srid);
    return std::move(w.data);
}
inline Node from_geojson(const std::string &s)
{
    auto n = json_input::parse(s);
    if (n.kind == Kind::FeatureCollection) {
        auto c = op::collection();
        auto &v = std::get<Node::Children>(c.data);
        for (auto &f : std::get<Node::Children>(n.data)) {
            auto &g = std::get<Node::Children>(f.data).at(0);
            if (!g.fields.is_null())
                v.push_back(std::move(g));
        }
        return c;
    }
    if (n.kind == Kind::Feature)
        return std::move(std::get<Node::Children>(n.data).at(0));
    return n;
}
inline std::string to_geojson(const Node &n)
{
    return geometry_json(unbox(n), true);
}
} // namespace ns
