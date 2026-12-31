#pragma once
#include <accessors.hpp>
#include <boost/core/bit.hpp>
#include <charconv>
#include <cstring>
#include <fast_float/fast_float.h>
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
        using Format = fast_float::chars_format;
        constexpr auto format =
            Format::general | Format::allow_leading_plus | Format::no_infnan;
        double v;
        auto result =
            fast_float::from_chars(in.data(), in.data() + in.size(), v, format);
        if (result.ec != std::errc{})
            throw std::invalid_argument("Invalid WKT number");
        in.remove_prefix(result.ptr - in.data());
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
        if (!take('(')) {
            // The writer emits EMPTY for an empty line, polygon or ring
            // nested in a sequence. Keep that member in its original slot.
            if (word() == "EMPTY")
                return v;
            throw std::invalid_argument("Expected WKT sequence or EMPTY");
        }
        do {
            if constexpr (std::is_same_v<typename T::value_type, Position>)
                v.push_back(position(z));
            else
                v.push_back(sequence<typename T::value_type>(z));
        } while (take(','));
        require(')');
        if constexpr (std::is_same_v<T, Poly>) {
            if (v.front().empty()) {
                for (auto &ring : v)
                    if (!ring.empty())
                        throw std::invalid_argument("Hole without a shell");
                v.clear();
            }
        }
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
template <class T> T swap_wkb(T value)
{
    if constexpr (std::is_same_v<T, double>)
        return boost::core::bit_cast<double>(
            boost::core::byteswap(boost::core::bit_cast<uint64_t>(value)));
    else
        return boost::core::byteswap(value);
}
inline Position load_pos(const char *src, bool z)
{
    Position p;
    if (z)
        std::memcpy(&p, src, sizeof(Position));
    else
        std::memcpy(static_cast<void *>(&p), src, 2 * sizeof(double));
    return p;
}
inline Position swapped(const Position &p, bool z)
{
    return {swap_wkb(p.x), swap_wkb(p.y), z ? swap_wkb(p.z) : 0};
}
inline void store_pos(char *dst, const Position &p, bool z)
{
    if (z)
        std::memcpy(dst, &p, sizeof(Position));
    else
        std::memcpy(dst, &p, 2 * sizeof(double));
}
struct WkbReader
{
    std::string_view buf;
    template <class T> T get(bool le)
    {
        if (buf.size() < sizeof(T))
            throw std::invalid_argument("Truncated WKB");
        T value;
        std::memcpy(&value, buf.data(), sizeof(T));
        buf.remove_prefix(sizeof(T));
        return le == little_endian() ? value : swap_wkb(value);
    }
    Position pos(bool le, bool z)
    {
        size_t width = z ? sizeof(Position) : 2 * sizeof(double);
        if (buf.size() < width)
            throw std::invalid_argument("Truncated WKB point");
        auto p = load_pos(buf.data(), z);
        buf.remove_prefix(width);
        return le == little_endian() ? p : swapped(p, z);
    }
    uint32_t read_count(bool le, size_t minimum, const char *message)
    {
        auto count = get<uint32_t>(le);
        // Check before reserving storage. Division also works on wasm32.
        if (count > buf.size() / minimum)
            throw std::invalid_argument(message);
        return count;
    }
    uint32_t member_count(bool le, uint32_t code)
    {
        // Each member starts with an order byte and a type. Even an empty
        // Point needs XY, and any other geometry needs at least a count.
        size_t body = code == 1 ? 2 * sizeof(double) : sizeof(uint32_t);
        return read_count(le, 1 + sizeof(uint32_t) + body,
                          "Truncated WKB members");
    }
    template <class T> T sequence(bool le, bool z)
    {
        T v;
        if constexpr (std::is_same_v<typename T::value_type, Position>) {
            size_t width = (z ? 3 : 2) * sizeof(double);
            auto count = read_count(le, width, "Truncated WKB coordinates");
            if (count) {
                v.resize(count);
                auto src = buf.data();
                if (le != little_endian()) {
                    for (auto &p : v) {
                        p = swapped(load_pos(src, z), z);
                        src += width;
                    }
                } else if (z)
                    std::memcpy(v.data(), src, count * width);
                else
                    for (auto &p : v) {
                        std::memcpy(static_cast<void *>(&p), src,
                                    2 * sizeof(double));
                        src += 2 * sizeof(double);
                    }
                buf.remove_prefix(count * width);
            }
        } else {
            auto count =
                read_count(le, sizeof(uint32_t), "Truncated WKB rings");
            v.reserve(count);
            while (count--)
                v.push_back(sequence<typename T::value_type>(le, z));
        }
        return v;
    }
    struct Header
    {
        uint32_t code;
        bool le, z;
        int srid;
    };
    Header header()
    {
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
        return {code, le, z, srid};
    }
    // Multi-geometries have a WKB header per member. Read each directly
    // into the typed Mapbox container, respecting its own order and dimension.
    template <class T> T multi(bool le, uint32_t code)
    {
        auto count = member_count(le, code);
        T out;
        out.reserve(count);
        while (count--) {
            auto h = header();
            if (h.code != code)
                throw std::invalid_argument("Unexpected multi-geometry member");
            if constexpr (std::is_same_v<T, MultiPt>) {
                auto p = pos(h.le, h.z);
                if (std::isnan(p.x) && std::isnan(p.y))
                    throw std::invalid_argument("Empty MultiPoint member");
                out.push_back(p);
            } else
                out.push_back(sequence<typename T::value_type>(h.le, h.z));
        }
        return out;
    }
    Node read(int depth = 0)
    {
        if (depth > 100)
            throw std::invalid_argument("WKB nesting too deep");
        auto [code, le, z, srid] = header();
        auto n = empty(code < 3 ? code - 1 : code);
        if (code == 1) {
            auto p = pos(le, z);
            if (!std::isnan(p.x) || !std::isnan(p.y))
                n.data = p;
        } else if (code == 2)
            n.data = sequence<Line>(le, z);
        else if (code == 3)
            n.data = sequence<Poly>(le, z);
        else if (code == 4)
            n.data = multi<MultiPt>(le, 1);
        else if (code == 5)
            n.data = multi<MultiLine>(le, 2);
        else if (code == 6)
            n.data = multi<MultiPoly>(le, 3);
        else {
            auto &children = std::get<Node::Children>(n.data);
            auto count = member_count(le, code);
            children.reserve(count);
            while (count--)
                children.push_back(read(depth + 1));
        }
        n.srid = srid;
        n.xyz = z;
        return n;
    }
};
// The size pass visits headers and coordinate counts only. Run the same
// layout a second time directly into the caller's final string or byte buffer.
class WkbWriter
{
    bool le;
    int dim;
    bool iso;
    char *data = nullptr;
    size_t offset = 0, capacity = SIZE_MAX;

    char *take(size_t count)
    {
        if (count > capacity - offset)
            throw std::length_error("WKB buffer too small");
        auto dst = data ? data + offset : nullptr;
        offset += count;
        return dst;
    }
    template <class T> void put(T value)
    {
        if (auto dst = take(sizeof(T))) {
            if (le != little_endian())
                value = swap_wkb(value);
            std::memcpy(dst, &value, sizeof(T));
        }
    }
    uint32_t type_code(uint32_t code, bool z, int srid) const
    {
        return code + (z ? (iso ? 1000u : 0x80000000u) : 0) +
               (srid ? 0x20000000u : 0);
    }
    void header(uint32_t code, bool z, int srid)
    {
        put(uint8_t(le));
        put(type_code(code, z, srid));
        if (srid)
            put(uint32_t(srid));
    }
    void pos(const Position &p, bool z)
    {
        put(p.x);
        put(p.y);
        if (z)
            put(p.z);
    }
    void count(size_t size)
    {
        if (size > UINT32_MAX)
            throw std::length_error("Too many WKB elements");
        put(uint32_t(size));
    }
    template <class T> void sequence(const T &v, bool z)
    {
        count(v.size());
        if constexpr (std::is_same_v<typename T::value_type, Position>) {
            if (v.empty())
                return;
            size_t width = (z ? 3 : 2) * sizeof(double);
            auto dst = take(v.size() * width);
            if (!dst)
                return;
            if (le != little_endian()) {
                for (auto &p : v) {
                    store_pos(dst, swapped(p, z), z);
                    dst += width;
                }
            } else if (z)
                std::memcpy(dst, v.data(), v.size() * width);
            else {
                constexpr size_t xy = 2 * sizeof(double);
                for (auto &p : v) {
                    std::memcpy(dst, &p, xy);
                    dst += xy;
                }
            }
        } else
            for (auto &part : v)
                sequence(part, z);
    }
    void multipoint(const MultiPt &v, bool z)
    {
        count(v.size());
        // Every member has a five-byte Point header and the same dimension.
        size_t stride = 5 + (z ? 3 : 2) * sizeof(double);
        if (v.size() > SIZE_MAX / stride)
            throw std::length_error("WKB too large");
        auto dst = take(v.size() * stride);
        if (!dst)
            return;
        auto code = type_code(1, z, 0);
        auto write_points = [&](auto convert) {
            for (auto &p : v) {
                dst[0] = char(le);
                std::memcpy(dst + 1, &code, sizeof(code));
                store_pos(dst + 5, convert(p), z);
                dst += stride;
            }
        };
        if (le == little_endian())
            write_points(
                [](const Position &p) -> const Position & { return p; });
        else {
            code = swap_wkb(code);
            write_points([&](const Position &p) { return swapped(p, z); });
        }
    }
    void write(const Node &n, bool srid)
    {
        int id = get_type_id(n);
        if (id < 0)
            throw std::invalid_argument("Missing geometry");
        bool z = dim == 3 && has_z(n);
        header(id < 2 ? id + 1 : id, z, srid ? n.srid : 0);
        std::visit(
            [&](const auto &v) {
                using T = std::decay_t<decltype(v)>;
                if constexpr (std::is_same_v<T, std::monostate>)
                    pos({NAN, NAN, NAN}, z);
                else if constexpr (std::is_same_v<T, Position>)
                    pos(v, z);
                else if constexpr (std::is_same_v<T, Node::Children>) {
                    count(v.size());
                    for (auto &child : v)
                        write(child, false);
                } else if constexpr (std::is_same_v<T, MultiPt>)
                    multipoint(v, z);
                else if constexpr (std::is_same_v<T, MultiLine> ||
                                   std::is_same_v<T, MultiPoly>) {
                    count(v.size());
                    for (auto &part : v) {
                        header(id - 3, z, 0);
                        sequence(part, z);
                    }
                } else
                    sequence(v, z);
            },
            n.data);
    }

    WkbWriter(int dim, int order, bool srid, bool iso)
        : le(order < 0 ? little_endian() : order == 1), dim(dim), iso(iso)
    {
        if (dim < 2 || dim > 3 || order < -1 || order > 1 || (srid && iso))
            throw std::invalid_argument("Invalid WKB options");
    }

  public:
    template <class Allocate>
    static void encode(const Node &n, int dim, int order, bool srid, bool iso,
                       Allocate allocate)
    {
        WkbWriter writer(dim, order, srid, iso);
        auto &g = unbox(n);
        writer.write(g, srid);
        writer.capacity = writer.offset;
        writer.offset = 0;
        writer.data = allocate(writer.capacity);
        writer.write(g, srid);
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
    std::string result;
    io::WkbWriter::encode(n, dim, order, srid, iso, [&](size_t size) {
        result.resize(size);
        return result.data();
    });
    return result;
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
