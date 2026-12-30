#pragma once
#include <analysis.hpp>
#include <interchange.hpp>
namespace ns
{
using Inputs = std::vector<const Node *>;
inline std::array<double, 4> total_bounds(const Inputs &inputs)
{
    std::array<double, 4> b = {NAN, NAN, NAN, NAN};
    for (auto p : inputs)
        if (p) {
            auto v = bounds(*p);
            for (int j = 0; j < 4; ++j)
                b[j] = j < 2 ? std::fmin(b[j], v[j]) : std::fmax(b[j], v[j]);
        }
    return b;
}
inline size_t count_coordinates(const Inputs &inputs)
{
    size_t count = 0;
    for (auto p : inputs)
        if (p) {
            auto rows = get_num_coordinates(*p);
            if (rows > SIZE_MAX - count)
                throw std::length_error("Too many coordinates");
            count += rows;
        }
    return count;
}
// The source provides borrowed nodes in input order. They must remain
// valid until the row is complete. No dense array of pointers is needed.
template <class F> inline Node reduce(size_t count, SetOp op, F at)
{
    // Reuse prepared projections without retaining a new cache on every
    // source geometry. Both projections live through the current overlay.
    op::Shape first, second;
    auto project = [](const Node &v, op::Shape &scratch) -> op::OverlayInput {
        if (v.cache && v.cache->geom)
            return {v, *v.cache->geom};
        scratch.clear();
        mapbox::geojson::planar::append(scratch, v);
        return {v, scratch};
    };
    auto combine = [&](const Node &a, const Node &b) {
        auto x = project(a, first);
        auto y = &a == &b ? x : project(b, second);
        return overlay_projected(x, y, op);
    };

    // Keep one completed subtree per set bit in the number of pairs.
    // Combining equal-sized neighbors preserves the original pairwise
    // evaluation order without copying every input into a temporary node.
    std::vector<Node> stack;
    const Node *left = nullptr;
    size_t pairs = 0;
    for (size_t i = 0; i < count; ++i) {
        auto p = at(i);
        if (!p)
            continue;
        if (!left) {
            left = &unbox(*p);
            continue;
        }
        auto value = combine(*left, unbox(*p));
        left = nullptr;
        for (size_t n = ++pairs; (n & 1) == 0; n >>= 1) {
            value = combine(stack.back(), value);
            stack.pop_back();
        }
        stack.push_back(std::move(value));
    }
    if (stack.empty())
        return left ? *left : op::collection();

    // An odd final input belongs to the smallest remaining subtree.
    // Fold right to left so rounding and vertex order stay reproducible.
    auto result = std::move(stack.back());
    stack.pop_back();
    if (left)
        result = combine(result, *left);
    while (!stack.empty()) {
        result = combine(stack.back(), result);
        stack.pop_back();
    }
    return result;
}
inline Node reduce(const Inputs &inputs, SetOp op)
{
    return reduce(inputs.size(), op, [&](size_t i) { return inputs[i]; });
}
inline Node union_all(const Inputs &v) { return reduce(v, SetOp::unite); }
inline Node intersection_all(const Inputs &v)
{
    return reduce(v, SetOp::intersection);
}
inline Node symmetric_difference_all(const Inputs &v)
{
    return reduce(v, SetOp::symmetric);
}
inline Node clip_by_rect(const Node &n, double x0, double y0, double x1,
                         double y1)
{
    if (x0 >= x1 || y0 >= y1)
        throw std::invalid_argument("Invalid clipping rectangle");
    auto out = intersection(n, box(x0, y0, x1, y1));
    if (is_empty(out) || get_dimensions(out) < get_dimensions(n))
        return op::collection();
    return out;
}
inline bool is_prepared(const Node &n)
{
    auto &v = unbox(n);
    return v.cache && v.cache->prepared;
}
inline void prepare(const Node &n)
{
    auto &v = unbox(n);
    shape(v);
    polygon_query(v);
    v.cache->prepared = true;
}
inline void destroy_prepared(const Node &n)
{
    auto &v = unbox(n);
    if (v.cache)
        *v.cache = GeometryCache{};
}
inline Node set_coordinates(const Node &n, const std::vector<Position> &points,
                            size_t &offset, bool z)
{
    Node result = n;
    auto read = [&]() { return points.at(offset++); };
    update_coordinates(result, assignment_mode(n, z), read);
    return result;
}
inline std::vector<Node> components(const Node &input, int mode, bool include_z)
{
    auto &n = unbox(input);
    std::vector<Node> out;
    if (mode == 0) {
        for (int i = 0; i < get_num_geometries(n); ++i)
            out.push_back(get_geometry(n, i));
    } else if (mode == 1) {
        if (auto rings = std::get_if<Poly>(&n.data))
            for (auto &r : *rings)
                out.push_back(make_node(r, n.xyz));
    } else {
        if (get_type_id(n) != 1 && get_type_id(n) != 2)
            throw std::invalid_argument("Expected LineString or LinearRing");
        linear_parts(n, [&](auto &line, bool z) {
            for (size_t i = 1; i < line.size(); ++i) {
                auto v = make_node(Line{line[i - 1], line[i]}, z);
                out.push_back(include_z ? std::move(v) : force_2d(v));
            }
        });
    }
    return out;
}
// NumPy pads XY rows with NaN in the Z column. Mapbox stores one dimension
// per leaf, so only a supplied height promotes a nonempty leaf to XYZ.
inline Position read_position(Position p, bool z, bool &has_z)
{
    if (z && !std::isnan(p.z))
        has_z = true;
    else
        p.z = 0;
    return p;
}
// A reconstructed ring can omit the closing row. Compare XY only, since
// the heights at the two ends need not match.
inline void finish_ring(Ring &ring)
{
    if (ring.empty())
        return;
    if (!same_xy(ring.front(), ring.back()))
        ring.push_back(ring.front());
    if (ring.size() < 4 || !same_xy(ring.front(), ring.back()))
        throw std::invalid_argument("Invalid polygon ring");
}
// Read a contiguous XY or XYZ array into owned Mapbox storage. Closing
// rings compares all ordinates, as in the JSON constructors below.
inline void read_positions(std::vector<Position> &line, const double *data,
                           size_t count, size_t dim, bool ring)
{
    if (dim != 2 && dim != 3)
        throw std::invalid_argument("Expected XY or XYZ");
    if (ring)
        line.reserve(count + 1);
    line.resize(count);
    bool finite = true;
    if (dim == 2) {
        for (size_t i = 0; i < count; ++i) {
            auto x = data[2 * i], y = data[2 * i + 1];
            finite &= std::isfinite(x) && std::isfinite(y);
            line[i] = Position{x, y};
        }
    } else {
        for (size_t i = 0; i < count; ++i) {
            auto x = data[3 * i], y = data[3 * i + 1], z = data[3 * i + 2];
            finite &= std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
            line[i] = Position{x, y, z};
        }
    }
    if (!finite)
        throw std::invalid_argument("Non-finite value");
    if (ring && count && line.front() != line.back())
        line.push_back(line.front());
}

inline void append_ring(Node &node, const double *data, size_t count,
                        size_t dim)
{
    auto &ring = std::get<Poly>(node.data).emplace_back();
    read_positions(ring, data, count, dim, true);
    node.xyz |= dim == 3 && count;
}

inline Node create_sequence(Kind kind, const double *data, size_t count,
                            size_t dim)
{
    auto node = op::output(kind);
    node.xyz = dim == 3 && count;
    switch (kind) {
    case Kind::LineString:
        read_positions(node.data.emplace<Line>(), data, count, dim, false);
        break;
    case Kind::LinearRing:
        read_positions(node.data.emplace<Ring>(), data, count, dim, true);
        break;
    case Kind::MultiPoint:
        read_positions(node.data.emplace<MultiPt>(), data, count, dim, false);
        break;
    case Kind::Polygon:
        node.data.emplace<Poly>();
        if (count)
            append_ring(node, data, count, dim);
        break;
    default:
        throw std::invalid_argument("Expected a single coordinate sequence");
    }
    return node;
}
inline Node create(int id, Json a)
{
    if (id == 7) {
        Json obj;
        obj["type"] = "GeometryCollection";
        obj["geometries"] = std::move(a);
        return Node(std::move(obj));
    }
    if (id == 2 && !a.empty() && a[0] != a[a.size() - 1]) {
        Json start = a[0];
        a.push_back(start);
    }
    if (id == 3 && !a.empty() && a[0].is_array() && !a[0].empty() &&
        a[0][0].is_number()) {
        Json shell = array();
        shell.push_back(std::move(a));
        a = std::move(shell);
    }
    if (id == 3)
        for (auto &r : a.array_range())
            if (!r.empty() && r[0] != r[r.size() - 1]) {
                Json start = r[0];
                r.push_back(start);
            }
    Json j;
    j["type"] = io::names[id];
    j["coordinates"] = std::move(a);
    return Node(std::move(j));
}
} // namespace ns
