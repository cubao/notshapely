#pragma once
#include <aggregate.hpp>

namespace ns
{
// Work on an owned tree. The callback sees one point, line or ring and
// returns an indexed sequence that can have a different number of rows.
template <class F> void transform_sequences(Node &n, bool z, F &fn)
{
    n.cache.reset();
    if (auto children = std::get_if<Node::Children>(&n.data)) {
        for (auto &child : *children)
            transform_sequences(child, z, fn);
        return;
    }
    if (n.kind == Kind::Null)
        return;
    bool has_z = false;
    auto point = [&](Position &p) {
        auto rows = fn(&p, 1, n.xyz);
        if (rows.size() != 1)
            throw std::invalid_argument(
                "Point must retain a single coordinate");
        p = read_position(rows(0), z, has_z);
    };
    auto line = [&](auto &part) {
        if (part.empty())
            return;
        auto rows = fn(part.data(), part.size(), n.xyz);
        if (rows.size() == 1)
            throw std::invalid_argument(
                "Expected zero or at least two coordinates");
        part.resize(rows.size());
        for (size_t i = 0; i < part.size(); ++i)
            part[i] = read_position(rows(i), z, has_z);
        if constexpr (std::is_same_v<std::decay_t<decltype(part)>, Ring>)
            finish_ring(part);
    };
    auto polygon = [&](Poly &poly) {
        for (auto &ring : poly)
            line(ring);
        if (!poly.empty() && poly.front().empty()) {
            for (const auto &hole : poly)
                if (!hole.empty())
                    throw std::invalid_argument(
                        "Empty shell with nonempty holes");
            poly.clear();
        }
    };
    std::visit(
        [&](auto &value) {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, Position>)
                point(value);
            else if constexpr (std::is_same_v<T, MultiPt>)
                for (auto &p : value)
                    point(p);
            else if constexpr (std::is_same_v<T, Poly>)
                polygon(value);
            else if constexpr (std::is_same_v<T, MultiPoly>)
                for (auto &part : value)
                    polygon(part);
            else
                visit_lines(value, line);
        },
        n.data);
    n.xyz = has_z || (z && get_num_coordinates(n) == 0);
}
} // namespace ns
