#pragma once
#include <aggregate.hpp>
namespace ns
{
// Offsets run from the innermost coordinate sequences to the outermost
// geometries. Repeated offsets preserve empty members at any depth.
struct Ragged
{
    int id;
    bool z;
    std::vector<Position> points;
    std::vector<std::vector<size_t>> offsets;
    static int levels(int type)
    {
        constexpr int depth[] = {0, 1, -1, 2, 1, 2, 3};
        if (type < 0 || type >= 7 || depth[type] < 0)
            throw std::invalid_argument("Unsupported ragged geometry type");
        return depth[type];
    }
    explicit Ragged(int type, bool xyz)
        : id(type), z(xyz), offsets(levels(type), std::vector<size_t>{0})
    {
    }

  private:
    void finish(int level)
    {
        offsets[level - 1].push_back(
            level == 1 ? points.size() : offsets[level - 2].size() - 1);
    }
    template <class T> void append(const T &value, int level, bool xyz)
    {
        if constexpr (std::is_same_v<T, Position>)
            points.emplace_back(value.x, value.y, xyz ? value.z : NAN);
        else if constexpr (!std::is_same_v<T, std::monostate> &&
                           !std::is_same_v<T, Node::Children>) {
            for (const auto &part : value)
                append(part, level - 1, xyz);
            finish(level);
        }
    }
    template <class T, class Read>
    void read(T &value, int level, size_t i, const Read &position) const
    {
        const auto &idx = offsets[level - 1];
        auto first = idx[i], last = idx[i + 1];
        value.reserve(last - first);
        for (size_t j = first; j < last; ++j) {
            if constexpr (std::is_same_v<typename T::value_type, Position>)
                value.push_back(position(j));
            else
                read(value.emplace_back(), level - 1, j, position);
        }
        if constexpr (std::is_same_v<T, Ring>) {
            if (!value.empty()) {
                if (!same_xy(value.front(), value.back()))
                    value.push_back(value.front());
                if (value.size() < 4 || !same_xy(value.front(), value.back()))
                    throw std::invalid_argument("Invalid polygon ring");
            }
        }
    }
    template <class Read> Node geometry(size_t i, const Read &get) const
    {
        auto n = io::empty(id);
        auto position = [&](size_t j) {
            auto p = get(j);
            if (z && !std::isnan(p.z))
                n.xyz = true;
            else
                p.z = 0;
            return p;
        };
        if (id == 0) {
            auto p = position(i);
            if (std::isnan(p.x) && std::isnan(p.y))
                n.xyz = false;
            else
                n.data = p;
        } else
            std::visit(
                [&](auto &v) {
                    using T = std::decay_t<decltype(v)>;
                    if constexpr (!std::is_same_v<T, std::monostate> &&
                                  !std::is_same_v<T, Position> &&
                                  !std::is_same_v<T, Node::Children>)
                        read(v, levels(id), i, position);
                },
                n.data);
        return n;
    }

  public:
    static Ragged encode(const Inputs &v, std::optional<bool> include_z)
    {
        int type = -1;
        bool z = false;
        size_t count = 0;
        for (auto p : v)
            if (p) {
                int k = get_type_id(*p);
                if (k < 0)
                    continue;
                auto &g = unbox(*p);
                auto rows = get_num_coordinates(g);
                count += rows;
                z |= rows && g.xyz;
                if (type < 0)
                    type = k;
                if (type != k) {
                    int a = std::min(type, k), b = std::max(type, k);
                    if (!((a == 0 && b == 4) || (a == 1 && b == 5) ||
                          (a == 3 && b == 6)))
                        throw std::invalid_argument(
                            "Incompatible geometry types");
                    type = b;
                }
            }
        Ragged out(type, include_z.value_or(z));
        out.points.reserve(type == 0 ? v.size() : count);
        if (!out.offsets.empty())
            out.offsets.back().reserve(v.size() + 1);
        for (auto p : v) {
            auto g = p ? &unbox(*p) : nullptr;
            if (!g || std::holds_alternative<std::monostate>(g->data)) {
                if (type == 0)
                    out.points.emplace_back(NAN, NAN, NAN);
                else
                    out.finish(levels(type));
                continue;
            }
            int k = get_type_id(*g);
            std::visit(
                [&](const auto &value) {
                    out.append(value, levels(k), out.z && g->xyz);
                },
                g->data);
            // A singular geometry contributes one part to its multi type.
            if (k != type)
                out.finish(levels(type));
        }
        return out;
    }

    // Validate all levels before allocating output. A slice of the outer
    // offsets can refer to a subrange of the original coordinate buffers.
    // Read only referenced rows, whether the caller supplies a native
    // point vector or an interleaved coordinate buffer.
    template <class Read, class Output>
    auto decode(size_t size, Read read_point, Output output) const
    {
        if (offsets.size() != size_t(levels(id)))
            throw std::invalid_argument("Wrong number of offset arrays");
        for (const auto &idx : offsets) {
            if (idx.empty() || idx.back() > size ||
                !std::is_sorted(idx.begin(), idx.end()))
                throw std::invalid_argument("Invalid offsets");
            size = idx.size() - 1;
        }
        return output(size, [this, size, read_point](size_t i) {
            if (i >= size)
                throw std::out_of_range("Ragged geometry index");
            return geometry(i, read_point);
        });
    }
    std::vector<Node> decode() const
    {
        return decode(
            points.size(), [this](size_t i) { return points[i]; },
            [](size_t size, auto get) {
                std::vector<Node> out;
                out.reserve(size);
                for (size_t i = 0; i < size; ++i)
                    out.push_back(get(i));
                return out;
            });
    }
};
template <class F> Node transform_sequences(const Node &input, F fn, bool z)
{
    return transform_node(input, [&](Node &n) {
        auto apply = [&](auto &line) {
            std::vector<Position> pts(line.begin(), line.end());
            auto result = fn(pts, n.xyz);
            line.assign(result.begin(), result.end());
        };
        if (auto p = std::get_if<Position>(&n.data)) {
            auto pts = fn(std::vector<Position>{*p}, n.xyz);
            if (pts.size() != 1)
                throw std::invalid_argument(
                    "Point must retain a single coordinate");
            *p = pts[0];
        } else if (auto multi = std::get_if<MultiPt>(&n.data)) {
            for (auto &p : *multi) {
                auto pts = fn(std::vector<Position>{p}, n.xyz);
                if (pts.size() != 1)
                    throw std::invalid_argument("Expected one coordinate");
                p = pts.front();
            }
        } else
            std::visit([&](auto &v) { visit_lines(v, apply); }, n.data);
        n.xyz = z && n.xyz;
    });
}
} // namespace ns
