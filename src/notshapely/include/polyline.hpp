#pragma once
#include <accessors.hpp>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace ns
{
namespace polyline
{
inline double factor(int precision)
{
    constexpr double powers[] = {1,   1e1, 1e2, 1e3, 1e4,  1e5,
                                 1e6, 1e7, 1e8, 1e9, 1e10, 1e11};
    if (precision < 0 || precision >= int(std::size(powers)))
        throw std::invalid_argument(
            "Polyline precision must be between 0 and 11");
    return powers[precision];
}

// Return the new cursor so each group can be written using a local pointer.
inline char *write_delta(char *out, double value, double scale, int64_t &prev)
{
    const double scaled = value * scale;
    if (!(scaled >= -0x1p63 && scaled < 0x1p63))
        throw std::invalid_argument("Polyline coordinate outside int64 range");
    // Match Google's tie rule (towards positive infinity). Adding 0.5 before
    // flooring can round a value immediately below the tie to the wrong side.
    const double lower = std::floor(scaled);
    const int64_t current = int64_t(lower) + (scaled - lower >= .5);
    int64_t delta;
#if defined(__GNUC__) || defined(__clang__)
    if (__builtin_sub_overflow(current, prev, &delta))
        throw std::invalid_argument("Polyline delta overflow");
#else
    if ((prev > 0 && current < INT64_MIN + prev) ||
        (prev < 0 && current > INT64_MAX + prev))
        throw std::invalid_argument("Polyline delta overflow");
    delta = current - prev;
#endif
    prev = current;
    uint64_t bits = (uint64_t(delta) << 1) ^ (delta < 0 ? UINT64_MAX : 0);
    while (bits >= 1024) {
        *out++ = char(63 + 32 + (bits & 31));
        bits >>= 5;
    }
    // Finish the last one or two groups without a hard-to-predict
    // branch on short route deltas. For one group overwrite the prefix.
    *out = char(63 + 32 + (bits & 31));
    out += (bits >= 32);
    *out++ = char(63 + (bits >= 32 ? bits >> 5 : bits));
    return out;
}

inline void append(char *&out, double value, double scale, int64_t &prev)
{
    out = write_delta(out, value, scale, prev);
}

inline double read(const char *&pos, const char *end, double scale,
                   int64_t &prev)
{
    auto next = [&] {
        if (pos == end)
            throw std::invalid_argument("Truncated polyline coordinate");
        const unsigned digit = static_cast<unsigned char>(*pos++) - 63u;
        if (digit >= 64)
            throw std::invalid_argument("Invalid polyline character");
        return digit;
    };
    unsigned digit = next();
    uint64_t bits = digit & 31;
    unsigned shift = 0;
    while (digit >= 32) {
        digit = next();
        shift += 5;
        // A 13th group has room for four bits and no continuation flag.
        if (digit == 0 || (shift == 60 && digit >= 16))
            throw std::invalid_argument("Overlong polyline value");
        bits |= uint64_t(digit & 31) << shift;
    }
    const int64_t magnitude = int64_t(bits >> 1);
    const int64_t delta = bits & 1 ? -magnitude - 1 : magnitude;
    if ((delta > 0 && prev > INT64_MAX - delta) ||
        (delta < 0 && prev < INT64_MIN - delta))
        throw std::invalid_argument("Polyline coordinate overflow");
    prev += delta;
    return double(prev) / scale;
}
} // namespace polyline

// Polyline transmits Y then X. A supplied Z precision adds a third delta
// after each XY pair. The stream itself has no precision or dimension tag.
inline std::string to_polyline(const Node &input, int precision = 5,
                               std::optional<int> z_precision = {})
{
    const auto &g = unbox(input);
    const double scale = polyline::factor(precision);
    const double z_scale = z_precision ? polyline::factor(*z_precision) : 0;
    if (g.kind != Kind::Point && g.kind != Kind::LineString)
        throw std::invalid_argument(
            "Expected Point or LineString for polyline");
    if (is_empty(g))
        return {};
    if (z_precision && !g.xyz)
        throw std::invalid_argument(
            "Polyline z_precision requires XYZ coordinates");

    int64_t x = 0, y = 0, z = 0;
    std::string out;
    // Stage complete points so the output string need not grow a byte at a
    // time. A signed 64-bit delta needs at most 13 groups of five bits.
    char buffer[1024];
    char *next = buffer;
    auto flush = [&] {
        out.append(buffer, size_t(next - buffer));
        next = buffer;
    };
    auto encode = [&](const Position &p) {
        if (std::end(buffer) - next < 3 * 13)
            flush();
        polyline::append(next, p.y, scale, y);
        polyline::append(next, p.x, scale, x);
        if (z_precision)
            polyline::append(next, p.z, z_scale, z);
    };
    if (auto point = std::get_if<Position>(&g.data))
        encode(*point);
    else {
        const auto &line = std::get<Line>(g.data);
        out.reserve(line.size() * (z_precision ? 6 : 4));
        for (const auto &p : line)
            encode(p);
    }
    flush();
    return out;
}

inline Node from_polyline(std::string_view data, int precision = 5,
                          std::optional<int> z_precision = {})
{
    const double scale = polyline::factor(precision);
    const double z_scale = z_precision ? polyline::factor(*z_precision) : 0;
    int64_t x = 0, y = 0, z = 0;
    if (data.empty())
        return make_node(Line{}, z_precision.has_value());
    const char *pos = data.data(), *end = pos + data.size();
    auto decode = [&] {
        Position p;
        p.y = polyline::read(pos, end, scale, y);
        p.x = polyline::read(pos, end, scale, x);
        if (z_precision)
            p.z = polyline::read(pos, end, z_scale, z);
        return p;
    };
    auto first = decode();
    if (pos == end)
        return make_node(first, z_precision.has_value());
    auto out = op::output(Kind::LineString);
    out.xyz = z_precision.has_value();
    auto &line = out.data.emplace<Line>();
    line.reserve(1 + size_t(end - pos) / (out.xyz ? 3 : 2));
    line.push_back(first);
    while (pos != end)
        line.push_back(decode());
    return out;
}
} // namespace ns
