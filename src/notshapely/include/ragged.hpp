#pragma once
#include <aggregate.hpp>
namespace ns
{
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
    void append(int level, const Json &v)
    {
        if (level == 0) {
            if (v.empty()) {
                points.emplace_back(NAN, NAN, NAN);
                return;
            }
            points.emplace_back(v.at(0).as<double>(), v.at(1).as<double>(),
                                z && v.size() == 3 ? v.at(2).as<double>()
                                                   : NAN);
            return;
        }
        for (auto &child : v.array_range())
            append(level - 1, child);
        offsets[level - 1].push_back(
            level == 1 ? points.size() : offsets[level - 2].size() - 1);
    }
    static Ragged encode(const Inputs &v, std::optional<bool> include_z)
    {
        int type = -1;
        bool z = false;
        for (auto p : v)
            if (p) {
                int k = get_type_id(*p);
                if (k < 0)
                    continue;
                z |= has_z(*p);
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
        for (auto p : v) {
            Json coords = array();
            if (p && get_type_id(*p) >= 0) {
                auto value = unbox(*p).value();
                if (get_type_id(*p) == type)
                    coords = std::move(value.at("coordinates"));
                else if (!is_empty(*p))
                    coords.push_back(std::move(value.at("coordinates")));
            }
            out.append(levels(type), coords);
        }
        return out;
    }
    Json slice(int level, size_t i) const
    {
        Json a = array();
        if (!level) {
            auto &p = points.at(i);
            if (id == 0 && std::isnan(p.x) && std::isnan(p.y))
                return a;
            a.push_back(p.x);
            a.push_back(p.y);
            if (z && !std::isnan(p.z))
                a.push_back(p.z);
            return a;
        }
        auto &idx = offsets[level - 1];
        for (size_t k = idx[i]; k < idx[i + 1]; ++k)
            a.push_back(slice(level - 1, k));
        return a;
    }
    std::vector<Node> decode() const
    {
        size_t size = points.size();
        if (offsets.size() != size_t(levels(id)))
            throw std::invalid_argument("Wrong number of offset arrays");
        for (auto &idx : offsets) {
            if (idx.empty() || idx.front() != 0 || idx.back() != size ||
                !std::is_sorted(idx.begin(), idx.end()))
                throw std::invalid_argument("Invalid offsets");
            size = idx.size() - 1;
        }
        std::vector<Node> out;
        out.reserve(size);
        for (size_t i = 0; i < size; ++i)
            out.push_back(create(id, slice(levels(id), i)));
        return out;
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
