#pragma once
#include <editing.hpp>
#include <triangulation.hpp>
namespace ns
{
inline bool has_m(const Node &) { return false; }
inline double get_m(const Node &n) { return ordinate(n, 3); }
inline Node offset_curve(const Node &n, double d, int quad,
                         const std::string &join, double limit)
{
    if (join != "round" && join != "mitre" && join != "bevel")
        throw std::invalid_argument("Invalid join style");
    if (!std::isfinite(d) || quad < 1 || quad > 100000 || limit <= 0)
        throw std::invalid_argument("Invalid offset parameters");
    if (get_dimensions(n) == 2)
        return boundary(buffer(n, d, std::max(8, quad)));
    MultiLine lines, out;
    graph::gather(n, lines);
    for (auto &line : lines) {
        line.erase(std::unique(line.begin(), line.end(), same_xy), line.end());
        if (line.size() < 2)
            continue;
        auto &result = out.emplace_back();
        auto normal = [&](size_t i) {
            auto &a = line[i], &b = line[i + 1];
            double len = length_xy(a, b);
            return Position{(a.y - b.y) / len, (b.x - a.x) / len};
        };
        auto add = [&](auto p, auto v) {
            result.emplace_back(p.x + d * v.x, p.y + d * v.y);
        };
        add(line.front(), normal(0));
        for (size_t i = 1; i + 1 < line.size(); ++i) {
            auto p = line[i], a = normal(i - 1), b = normal(i);
            double cross = a.x * b.y - a.y * b.x, dot = a.x * b.x + a.y * b.y;
            if (dot > 1 - 1e-14) {
                add(p, a);
                continue;
            }
            if (dot > -1 + 1e-14 &&
                (d * cross > 0 ||
                 (join == "mitre" && 2 <= limit * limit * (1 + dot)))) {
                add(p,
                    Position{(a.x + b.x) / (1 + dot), (a.y + b.y) / (1 + dot)});
            } else {
                add(p, a);
                if (join == "round") {
                    double start = std::atan2(a.y, a.x),
                           sweep = std::atan2(cross, dot);
                    int count = std::max(
                        1, int(std::round(std::abs(sweep) * std::max(quad, 8) /
                                          std::acos(0.))));
                    for (int k = 1; k < count; ++k) {
                        double t = start + sweep * k / count;
                        add(p, Position{std::cos(t), std::sin(t)});
                    }
                }
                add(p, b);
            }
        }
        add(line.back(), normal(line.size() - 2));
    }
    if (out.empty())
        return make_node(Line{});
    if (out.size() == 1)
        return make_node(out.front());
    return make_node(out);
}
namespace coverage
{
inline bool area_type(const Node *p)
{
    return p && (get_type_id(*p) == 3 || get_type_id(*p) == 6);
}
inline bool interior(const Position &p, const graph::Segment &s)
{
    return !same_xy(s.a, p) && !same_xy(s.b, p) &&
           boost::geometry::covered_by(op::project(p),
                                       boost::geometry::model::segment<op::P>{
                                           op::project(s.a), op::project(s.b)});
}
inline bool narrow(const graph::Segment &a, const graph::Segment &b, double gap)
{
    if (gap <= 0)
        return false;
    auto x = a.b.x - a.a.x, y = a.b.y - a.a.y;
    double len = length_xy(a.a, a.b);
    auto project = [&](auto &p) {
        return ((p.x - a.a.x) * x + (p.y - a.a.y) * y) / len;
    };
    auto u = project(b.a), v = project(b.b);
    if (std::min(std::max(u, v), len) <= std::max(std::min(u, v), 0.))
        return false;
    auto dist = [&](auto &p) {
        return std::abs((p.x - a.a.x) * y - (p.y - a.a.y) * x) / len;
    };
    return std::max(dist(b.a), dist(b.b)) <= gap &&
           std::min(dist(b.a), dist(b.b)) > 0;
}
inline Node::Children invalid_edges(const Inputs &inputs, double gap)
{
    std::vector<std::vector<graph::Segment>> segments;
    std::vector<std::set<size_t>> bad(inputs.size());
    for (auto p : inputs) {
        MultiLine lines;
        if (area_type(p))
            graph::gather(*p, lines);
        segments.push_back(graph::segments(lines));
    }
    for (size_t i = 0; i < inputs.size(); ++i)
        if (area_type(inputs[i])) {
            for (size_t j = 0; j < i; ++j)
                if (area_type(inputs[j])) {
                    auto &a = *inputs[i];
                    auto &b = *inputs[j];
                    if (distance(a, b) > gap)
                        continue;
                    bool overlap = relate(a, b)[0] == '2';
                    for (size_t x = 0; x < segments[i].size(); ++x) {
                        auto &s = segments[i][x];
                        if (overlap && contains(b, make_node(interpolate_xy(
                                                       s.a, s.b, .5))))
                            bad[i].insert(x);
                        for (size_t y = 0; y < segments[j].size(); ++y) {
                            auto &t = segments[j][y];
                            if (x == 0 && overlap &&
                                contains(
                                    a, make_node(interpolate_xy(t.a, t.b, .5))))
                                bad[j].insert(y);
                            if (graph::edge(graph::key(s.a), graph::key(s.b)) ==
                                graph::edge(graph::key(t.a), graph::key(t.b))) {
                                if (overlap) {
                                    bad[i].insert(x);
                                    bad[j].insert(y);
                                }
                                continue;
                            }
                            auto hits = graph::hits(s, t);
                            bool conflict = hits.size() > 1 ||
                                            narrow(s, t, gap) ||
                                            narrow(t, s, gap);
                            for (auto &hit : hits) {
                                auto p = op::point(hit);
                                conflict |= interior(p, s) || interior(p, t);
                            }
                            if (conflict) {
                                bad[i].insert(x);
                                bad[j].insert(y);
                            }
                        }
                    }
                }
        }
    Node::Children result;
    for (size_t i = 0; i < inputs.size(); ++i) {
        if (!inputs[i]) {
            result.push_back(missing());
            continue;
        }
        MultiLine lines;
        for (auto k : bad[i]) {
            auto &s = segments[i][k];
            lines.push_back(Line{s.a, s.b});
        }
        result.push_back(lines.empty() ? make_node(Line{})
                                       : line_merge(make_node(lines), false));
    }
    return result;
}
inline bool valid(const Inputs &v, double gap)
{
    for (auto &n : invalid_edges(v, gap))
        if (!n.fields.is_null() && !is_empty(n))
            return false;
    return true;
}
inline Node::Children polygons(const Inputs &v)
{
    Node::Children out;
    for (auto p : v) {
        if (!area_type(p))
            throw std::invalid_argument("Expected polygons");
        out.push_back(unbox(*p));
    }
    return out;
}
inline Node::Children clean(const Inputs &v, double gap, double snapping,
                            const std::string &strategy)
{
    if (strategy != "min_index" && strategy != "longest_border" &&
        strategy != "max_area" && strategy != "min_area")
        throw std::invalid_argument("Unknown merge strategy");
    auto source = polygons(v);
    if (snapping < 0) {
        auto b = total_bounds(v);
        snapping = std::max(b[2] - b[0], b[3] - b[1]) * 1e-12;
    }
    MultiLine lines;
    for (size_t i = 0; i < source.size(); ++i) {
        for (size_t j = 0; j < i && snapping > 0; ++j)
            source[i] = snap(source[i], source[j], snapping);
        graph::gather(source[i], lines);
    }
    graph::Faces faces(graph::subdivide(lines));
    std::vector<Node::Children> groups(v.size());
    for (auto &face : faces.polygons) {
        auto point = point_on_surface(face);
        std::vector<size_t> candidates;
        for (size_t i = 0; i < v.size(); ++i)
            if (contains(source[i], point))
                candidates.push_back(i);
        bool hole = candidates.empty();
        if (hole) {
            if (gap <= 0 ||
                length(maximum_inscribed_circle(face, std::nullopt)) * 2 > gap)
                continue;
            for (size_t i = 0; i < v.size(); ++i)
                if (intersects(source[i], face))
                    candidates.push_back(i);
            if (candidates.size() < 2)
                continue;
        }
        double best = -INFINITY;
        size_t winner = candidates.front();
        for (auto i : candidates) {
            double score = 0;
            if (hole || strategy == "longest_border")
                score =
                    length(intersection(boundary(source[i]), boundary(face)));
            else if (strategy == "min_area")
                score = -area(source[i]);
            else if (strategy == "max_area")
                score = area(source[i]);
            if (score > best) {
                winner = i;
                best = score;
            }
        }
        groups[winner].push_back(face);
    }
    Node::Children out;
    for (auto &parts : groups)
        out.push_back(parts.empty() ? make_node(Poly{})
                                    : graph::combine(parts));
    // Restore shared vertices discarded by polygon union.
    for (size_t i = 0; i < out.size(); ++i)
        for (size_t j = 0; j < out.size(); ++j)
            if (i != j)
                out[i] = snap(out[i], out[j],
                              std::numeric_limits<double>::epsilon());
    return out;
}
inline Node::Children simplify_shared(const Inputs &v, double tolerance,
                                      bool exterior)
{
    auto out = polygons(v);
    if (tolerance <= 0)
        return out;
    // Delete a low-area vertex from every incident ring in the same step.
    for (;;) {
        struct Candidate
        {
            double cost = 0;
            size_t count = 0;
            std::set<graph::Key> neighbors;
        };
        std::map<graph::Key, Candidate> candidates;
        for (auto &n : out)
            std::visit(
                [&](auto &x) {
                    visit_lines(x, [&](auto &l) {
                        for (size_t i = 0; i + 1 < l.size(); ++i) {
                            auto &a = l[i ? i - 1 : l.size() - 2], &p = l[i],
                                 &b = l[i + 1];
                            auto &c = candidates[graph::key(p)];
                            ++c.count;
                            c.neighbors.insert(graph::key(a));
                            c.neighbors.insert(graph::key(b));
                            c.cost = l.size() <= 4
                                         ? INFINITY
                                         : std::max(c.cost,
                                                    double(std::abs(
                                                        mesh::turn(a, p, b))) /
                                                        2);
                        }
                    });
                },
                n.data);
        std::optional<graph::Key> target;
        double best = tolerance * tolerance;
        for (auto &[p, c] : candidates)
            if (c.neighbors.size() == 2 && (exterior || c.count > 1) &&
                c.cost < best) {
                target = p;
                best = c.cost;
            }
        if (!target)
            break;
        Node::Children trial;
        for (auto &n : out)
            trial.push_back(transform_node(n, [&](Node &g) {
                std::visit(
                    [&](auto &x) {
                        visit_lines(x, [&](auto &l) {
                            if (l.empty())
                                return;
                            l.pop_back();
                            l.erase(std::remove_if(l.begin(), l.end(),
                                                   [&](auto &p) {
                                                       return graph::key(p) ==
                                                              *target;
                                                   }),
                                    l.end());
                            l.push_back(l.front());
                        });
                    },
                    g.data);
            }));
        Inputs current;
        for (auto &n : trial)
            current.push_back(&n);
        if (!std::all_of(trial.begin(), trial.end(), ns::is_valid) ||
            !valid(current, 0))
            break;
        out.swap(trial);
    }
    return out;
}
} // namespace coverage
} // namespace ns
