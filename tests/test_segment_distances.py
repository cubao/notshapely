"""Line-to-segment distances and mixed-geometry nearest-neighbor ties."""

import numpy as np
import pytest
import shapely as sh

import notshapely as ns


def segment(x, y, offset=0, reverse=False):
    points = [(x + offset, y + offset), (x + 2 + offset, y + 3 + offset)]
    if reverse:
        points.reverse()
    return "LINESTRING (" + ", ".join(f"{a} {b}" for a, b in points) + ")"


@pytest.mark.parametrize("offset", [0, 10**6, 10**12])
@pytest.mark.parametrize("reverse", [False, True])
def test_parallel_segment_ties_survive_translation(offset, reverse):
    wkt = segment(11, -1, offset, reverse)
    target = segment(12, 0, offset, not reverse)
    sites = [
        target,
        f"POINT ({12 + offset} {1 + offset})",
        segment(11, -1, offset + 20),
    ]
    left, right = ns.from_wkt(wkt), sh.from_wkt(wkt)
    actual, expected = ns.from_wkt(sites), sh.from_wkt(sites)
    radius = left.distance(actual[1])
    assert radius == pytest.approx(right.distance(expected[1]))
    assert left.distance(actual[0]) == actual[0].distance(left) == radius
    assert ns.distance(actual[0], ns.Feature(left)) == radius
    assert ns.dwithin(left, actual[0], radius)
    assert not ns.dwithin(left, actual[0], np.nextafter(radius, 0))
    tree, oracle = ns.STRtree(actual), sh.STRtree(expected)
    hits, distances = tree.query_nearest(left, return_distance=True)
    ids, ref = oracle.query_nearest(right, return_distance=True)
    np.testing.assert_array_equal(hits, np.sort(ids))
    np.testing.assert_array_equal(hits, [0, 1])
    np.testing.assert_array_equal(distances, [radius, radius])
    np.testing.assert_allclose(distances, ref[np.argsort(ids)])
    np.testing.assert_array_equal(tree.query(left, "dwithin", radius), hits)


@pytest.mark.parametrize(
    "target",
    [
        "LINESTRING (0 0, 0 0)",
        "LINESTRING (1 1, 2 2)",
        "LINESTRING (3 3, 4 4)",
        "LINESTRING (4 4, 5 5)",
        "LINESTRING (-2 1, 2 1)",
        "LINESTRING (1 3, 3 1)",
        "LINESTRING (0 1, 2 4)",
        "LINESTRING (5 3, 6 2, 7 2, 8 3)",
        "LINESTRING Z (0 0 8, 3 3 12)",
        "LINESTRING EMPTY",
    ],
)
def test_segment_distance_contacts_and_empty(target):
    wkts = ["LINESTRING (0 0, 3 3)", target]
    a, b = ns.from_wkt(wkts)
    p, q = sh.from_wkt(wkts)
    expected = sh.distance(p, q)
    np.testing.assert_allclose([a.distance(b), b.distance(a)], expected, atol=1e-14)


@pytest.mark.parametrize("exponent", [-600, 0, 600])
def test_segment_distance_extreme_scales(exponent):
    scale = 2.0**exponent
    inputs = np.array(
        [
            [[0, 0], [2, 3]],
            [[1, 1], [3, 4]],
            [[0, 3], [2, 0]],
            [[3, 0], [3, 0]],
        ],
        dtype=float,
    )
    a, parallel, crossing, singleton = ns.linestrings(inputs * scale)
    assert a.distance(parallel) / scale == pytest.approx(1 / np.sqrt(13))
    assert not a.intersects(parallel)
    assert a.intersects(crossing) and a.distance(crossing) == 0
    assert a.distance(singleton) / scale == pytest.approx(9 / np.sqrt(13))


@pytest.mark.parametrize("size", [17, 128, 4097])
def test_segment_against_cached_path(size):
    path = "LINESTRING (" + ", ".join(f"{i} {i % 7}" for i in range(size)) + ")"
    probes = [
        "LINESTRING (2 1, 2 5)",
        f"LINESTRING ({size // 2} 11, {size // 2 + 7} 9)",
        f"LINESTRING ({size + 1} 0, {size + 2} 1)",
        "LINESTRING (-2 -1, -2 3)",
    ]
    line, ref = ns.from_wkt(path), sh.from_wkt(path)
    items, others = ns.from_wkt(probes), sh.from_wkt(probes)
    expected = sh.distance(ref, others)
    for _ in range(3):
        np.testing.assert_allclose(ns.distance(items, line), expected, atol=1e-14)
        np.testing.assert_allclose(ns.distance(line, items), expected, atol=1e-14)
    line.set_coordinates(line.as_numpy() + [0.0, 30.0, 0.0])
    shifted = sh.transform(ref, lambda xy: xy + [0.0, 30.0])
    np.testing.assert_allclose(ns.distance(items, line), sh.distance(others, shifted))


@pytest.mark.parametrize("scale", [1e-9, 1.0, 1e9])
@pytest.mark.parametrize("size", [2, 3, 7])
def test_small_coordinate_intersections_and_index(scale, size):
    rng = np.random.default_rng(52521)

    def make_wkt(count, vertices):
        xy = rng.normal(size=(count, vertices, 2)) * scale
        return sh.to_wkt(sh.linestrings(xy), rounding_precision=-1)

    rows, probes = make_wkt(512, 2), make_wkt(512, size)
    segments, paths = ns.from_wkt(rows), ns.from_wkt(probes)
    lines, reference = sh.from_wkt(rows), sh.from_wkt(probes)
    expected = sh.intersects(lines, reference)
    np.testing.assert_array_equal(ns.intersects(segments, paths), expected)
    np.testing.assert_array_equal(ns.intersects(paths, segments), expected)
    np.testing.assert_array_equal(ns.distance(paths, segments) == 0, expected)
    np.testing.assert_allclose(
        ns.distance(paths, segments),
        sh.distance(reference, lines),
        atol=scale * 1e-13,
        rtol=1e-12,
    )

    tree = ns.STRtree(ns.linestrings(ns.get_coordinates(segments).reshape(-1, 2, 2)))
    oracle = sh.STRtree(lines)
    pairs = oracle.query(reference[:8], "intersects")
    expected = pairs[:, np.lexsort(pairs[::-1])]
    np.testing.assert_array_equal(tree.query(paths[:8], "intersects"), expected)
    np.testing.assert_array_equal(tree.query(paths[:8], "dwithin", 0), expected)


@pytest.mark.parametrize("vertical", [False, True])
@pytest.mark.parametrize("reverse", [False, True])
@pytest.mark.parametrize("width", [49, 98, 196])
def test_axis_aligned_distance_ties(vertical, reverse, width):
    def xy(x, y):
        return f"{y} {x}" if vertical else f"{x} {y}"

    ends = [xy(0, 1), xy(width, 1)]
    if reverse:
        ends.reverse()
    probe, point, edge = ns.from_wkt(
        [
            f"LINESTRING ({xy(0, 0)}, {xy(1, 0)})",
            f"POINT ({xy(0, 1)})",
            f"LINESTRING ({', '.join(ends)})",
        ]
    )
    assert probe.distance(edge) == edge.distance(probe) == probe.distance(point) == 1
    assert not ns.dwithin(probe, edge, np.nextafter(1.0, 0))
    tree = ns.STRtree([point, edge])
    ids, distances = tree.query_nearest(probe, return_distance=True)
    np.testing.assert_equal(ids, [0, 1])
    np.testing.assert_equal(distances, [1, 1])
    np.testing.assert_equal(tree.query(probe, "dwithin", 1), ids)


@pytest.mark.parametrize("reverse", [False, True])
@pytest.mark.parametrize("power", [27, 35, 46])
def test_finite_distance_when_rounded_products_cancel(power, reverse):
    # The two products in the determinant round to the same double.
    # Their exact integer difference is one.
    n = 1 << power
    segment = ["0 0", f"{n} {n - 1}"]
    if reverse:
        segment.reverse()
    first = f"{n - 1} {n - 2}"
    texts = [
        f"LINESTRING ({', '.join(segment)})",
        f"LINESTRING ({first}, {n - 1} 0)",
        f"POINT ({first})",
    ]
    line, edge, point = ns.from_wkt(texts)
    expected = 1 / np.hypot(n, n - 1)
    for other in (point, edge):
        assert not ns.intersects(line, other)
        assert not ns.intersects(other, line)
        assert line.distance(other) == pytest.approx(expected, rel=1e-14, abs=0)
        assert other.distance(line) == line.distance(other)
        assert not ns.dwithin(line, other, 0)
    assert not line.contains(point) and not line.covers(point)
    assert not ns.intersects_xy(line, n - 1, n - 2)
    tree = ns.STRtree([point, edge])
    np.testing.assert_equal(tree.query_nearest(line), [0, 1])
    assert not tree.query(line, "dwithin", 0).size


@pytest.mark.parametrize(
    "text",
    [
        "LINESTRING (0 0, 4 2)",
        "LINESTRING Z (0 0 8, 4 2 9, 0 0 7)",
        "LINESTRING (0 0, 4 2, 6 0, 4 2)",
        "LINESTRING (0 0, 0 0)",
        "LINESTRING EMPTY",
    ],
)
def test_point_on_line_endpoints_and_neighbors(text):
    shapes = [
        "POINT (0 0)",
        "POINT (4 2)",
        "POINT (2 1)",
        "POINT (2 1.0000000000000002)",
    ]
    line, points = ns.from_wkt(text), ns.from_wkt(shapes)
    other, reference = sh.from_wkt(text), sh.from_wkt(shapes)
    for name in ["contains", "covers", "disjoint", "intersects"]:
        actual = getattr(ns, name)(line, points)
        expected = getattr(sh, name)(other, reference)
        np.testing.assert_array_equal(actual, expected)
    xy = ns.get_coordinates(points)
    np.testing.assert_equal(ns.contains_xy(line, xy), sh.contains(other, reference))
    np.testing.assert_equal(ns.intersects_xy(line, xy), sh.intersects(other, reference))


def test_diagonal_point_tied_with_polygon_corner():
    text = "LINESTRING (-5 -3, -3 0)"
    sites = ["POINT (-2 -1)", "POLYGON ((-2 -5, 1 -5, 1 -1, -2 -1, -2 -5))"]
    line, targets = ns.from_wkt(text), ns.from_wkt(sites)
    ref, other = sh.from_wkt(text), sh.from_wkt(sites)
    distances = ns.distance(line, targets)
    np.testing.assert_allclose(distances, sh.distance(ref, other))
    assert distances[0] == distances[1]
    np.testing.assert_equal(ns.STRtree(targets).query_nearest(line), [0, 1])


@pytest.mark.parametrize("exponent", [-600, 0, 600])
@pytest.mark.parametrize("reverse", [False, True])
def test_scaled_projection_preserves_midpoint_and_adjacent_points(exponent, reverse):
    scale = 2.0**exponent
    ends = [(0, 0), (7 * scale, scale)]
    line = ns.LineString(ends[::-1] if reverse else ends)
    x, y = 3.5 * scale, 0.5 * scale
    heights = np.array([np.nextafter(y, 0), y, np.nextafter(y, np.inf)])
    points = ns.points(np.full(3, x), heights)
    expected = [False, True, False]
    np.testing.assert_array_equal(ns.intersects(line, points), expected)
    np.testing.assert_array_equal(ns.contains(line, points), expected)
    np.testing.assert_array_equal(ns.dwithin(points, line, 0), expected)
    np.testing.assert_allclose(
        ns.distance(points, line),
        np.abs(heights - y) * 7 / np.sqrt(50),
        rtol=1e-14,
        atol=0,
    )
    np.testing.assert_equal(ns.STRtree(points).query_nearest(line), [1])
