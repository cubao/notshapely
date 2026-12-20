"""Exercise both the direct scan and the reusable line block index."""

import numpy as np
import pytest
import shapely as s

import notshapely as n


WINDOW = "POLYGON ((0 0,4 0,4 4,0 4,0 0))"


@pytest.mark.parametrize(
    "line",
    [
        "LINESTRING (-1 0,0 0)",
        "LINESTRING (-1 1,1 -1)",
        "LINESTRING (4 1,4 2)",
        "LINESTRING (-1 2,0 2,-1 1)",
        "LINESTRING (-2 0,0 0,-2 2,3 2)",
        "LINESTRING (-1 1,1 -1,2 1,3 -1,4 0,5 0)",
        "LINESTRING (-1 1,1 -1,2 -2,5 1)",
        "LINESTRING (2 2,2 2)",
        "LINESTRING (0 0,0 0)",
        "LINESTRING (-3 2,1 2,1 2,3 2,5 2)",
        "LINESTRING (-2 0,-1 2)",
        "LINESTRING EMPTY",
    ],
)
def test_window_contacts(line):
    a, b = map(n.from_wkt, (line, WINDOW))
    p, q = map(s.from_wkt, (line, WINDOW))
    expected = s.intersection(p, q)
    for left, right in [(a, b), (b, a), (n.Feature(a), b)]:
        assert n.intersects(left, right) == s.intersects(p, q)
        actual = s.from_wkb(n.intersection(left, right).wkb)
        assert actual.geom_type == expected.geom_type
        assert actual.equals(expected)
    if expected.geom_type == "Point":
        assert n.clip_by_rect(a, 0, 0, 4, 4).is_empty


def route(size):
    x = np.linspace(-100, 100, size)
    y = 24 * np.sin(x / 8) + np.cos(x / 2)
    return s.to_wkt(s.LineString(np.column_stack((x, y))), rounding_precision=-1)


@pytest.mark.parametrize("size", [127, 128, 129, 144, 145, 259, 2049])
@pytest.mark.parametrize(
    "window",
    [
        "POLYGON ((-74 -4,74 -4,74 4,-74 4,-74 -4))",
        "POLYGON ((-56 0,0 -11,64 0,0 11,-56 0))",
        "POLYGON ((-84 -6,71 -6,71 3,1 1,-26 5,-84 5,-84 -6))",
        "POLYGON ((-50 -12,50 -12,50 12,-50 12,-50 -12),(-12 -7,-12 7,12 7,12 -7,-12 -7))",
        "POLYGON ((-6 19,6 19,6 24,-6 24,-6 19))",
    ],
)
def test_multiple_visits(size, window):
    wkt = route(size)
    line, poly = map(n.from_wkt, (wkt, window))
    ref, window_ref = map(s.from_wkt, (wkt, window))
    expected = s.intersection(ref, window_ref)
    for _ in range(3):
        assert n.intersects(line, poly) == s.intersects(ref, window_ref)
        actual = s.from_wkb(n.intersection(poly, line).wkb)
        assert actual.is_empty == expected.is_empty
        if not expected.is_empty:
            assert actual.length == pytest.approx(expected.length, abs=1e-9)
            assert s.hausdorff_distance(actual, expected) < 1e-9
            assert actual.geom_type == expected.geom_type
            assert s.get_num_geometries(actual) == s.get_num_geometries(expected)
    feature = n.Feature(line)
    tree = n.STRtree([None, feature, line])
    # Even for a miss the full envelopes overlap.
    np.testing.assert_array_equal(tree.query(poly), [1, 2])
    ids = [] if expected.is_empty else [1, 2]
    np.testing.assert_array_equal(tree.query(poly, "intersects"), ids)
    feature.geometry(n.LineString([[1000, 1000], [1000, 1001]]))
    line.coordinates([[-500, 0], [-500, 1]])
    assert not n.intersects(feature, poly) and not n.intersects(line, poly)
    np.testing.assert_array_equal(tree.query(poly, "intersects"), ids)


@pytest.mark.parametrize("size", [2, 127, 128, 129, 145, 801, 4097])
def test_line_distances_and_radius(size):
    text = route(size)
    line = n.from_wkt(text)
    ref = s.from_wkt(text)
    tree = n.STRtree([line, None, n.Feature(line)])
    for probe in [
        "POINT (1 2)",
        "POINT (0 0)",
        "POINT (12 24)",
        "POINT (98 -1)",
        "POINT (-125 0)",
    ]:
        p = n.from_wkt(probe)
        q = s.from_wkt(probe)
        expected = s.distance(ref, q)
        distance = n.distance(line, p)
        assert distance == pytest.approx(expected, abs=1e-12)
        assert n.distance(p, line) == distance
        assert line.project(p) == pytest.approx(ref.project(q), abs=1e-10)
        np.testing.assert_array_equal(tree.query(p, "dwithin", distance), [0, 2])
        assert not tree.query(p, "dwithin", np.nextafter(distance, -np.inf)).size
        ids, d = tree.query_nearest(p, return_distance=True)
        np.testing.assert_array_equal(ids, [0, 2])
        np.testing.assert_allclose(d, expected, atol=1e-12)
    n.destroy_prepared(line)
    assert line.distance(p) == distance


@pytest.mark.parametrize("count", [512, 513, 514, 1025])
def test_separate_block_runs_and_tied_offsets(count):
    # The segment nearest the origin occurs twice, in opposite directions.
    # Numerous off-window segments separate the visits. A connector between
    # candidate blocks would cross the middle of the clipping box.
    xy = np.array(
        [(-8, -1), (8, -1)]
        + [(12, i + 10) for i in range(count - 4)]
        + [(8, 1), (-8, 1)]
    )
    text = s.to_wkt(s.LineString(xy))
    win = "POLYGON ((-2 -2,2 -2,2 2,-2 2,-2 -2))"
    probe = "POINT (0 0)"
    line, window, p = map(n.from_wkt, (text, win, probe))
    ref, box, q = map(s.from_wkt, (text, win, probe))
    expected = ref.intersection(box)
    for _ in range(3):
        assert line.distance(p) == ref.distance(q) == 1
        assert line.project(p) == ref.project(q) == 8
        parts = s.from_wkb(line.intersection(window).wkb)
        assert parts.equals_exact(expected, tolerance=1e-12)
        assert len(parts.geoms) == 2
    assert (
        not n.STRtree([line])
        .query(n.box(-0.25, -0.25, 0.25, 0.25), predicate="intersects")
        .size
    )


def test_repeated_crossings_produce_one_point_per_location():
    one = "LINESTRING (0 -3,0 3)"
    other = "LINESTRING (-3 0,1 0,-2 0,-2 2,2 2,-1 2)"
    a, b = map(n.from_wkt, (one, other))
    left, right = map(s.from_wkt, (one, other))
    for result in (a.intersection(b), b.intersection(a)):
        points = s.from_wkb(result.wkb)
        assert points.equals(left.intersection(right))
        assert len(points.geoms) == 2


@pytest.mark.parametrize(
    "segment,probe,radius",
    [
        ("LINESTRING (-4 -4,2 4)", "POINT (1 1)", 1.0),
        ("LINESTRING (4 2,-4 -4)", "POINT (1 1)", 1.0),
        ("LINESTRING (-2 -4,2 4)", "POINT (0.000001 0.000002)", 0.0),
        ("LINESTRING (2 4,0 0)", "POINT (0.000001 0.000002)", 0.0),
        ("LINESTRING (0 0,0 0)", "POINT (3 4)", 5.0),
    ],
)
def test_dwithin_includes_points_at_exact_radius(segment, probe, radius):
    line, p = map(n.from_wkt, (segment, probe))
    ref, q = map(s.from_wkt, (segment, probe))
    assert line.distance(p) == ref.distance(q) == radius
    assert n.dwithin(line, p, radius) and s.dwithin(ref, q, radius)
    tree = n.STRtree([line])
    np.testing.assert_array_equal(tree.query(p, "dwithin", radius), [0])
    assert not tree.query(p, "dwithin", np.nextafter(radius, -np.inf)).size


@pytest.mark.parametrize("scale", [1e-12, 1, 1e12])
def test_segment_window_orientation_and_tangencies(scale):
    # Boundary contacts, one representable step outside, and random pairs.
    rng = np.random.default_rng(714)
    xy = rng.uniform(-12, 12, (512, 2, 2)) * scale
    xy[:5] = (
        np.array(
            [
                [[10, 0], [5, 8]],
                [[10, 0], [5, 8]],
                [[-10, 0], [0, 10]],
                [[-1, 1], [1, -1]],
                [[-1, 1], [1, -1]],
            ]
        )
        * scale
    )
    xy[1, 0, 0] = np.nextafter(xy[1, 0, 0], np.inf)
    xy[4, 0, 1] = np.nextafter(xy[4, 0, 1], 0)

    def coords(points):
        return ", ".join(f"{x:.17g} {y:.17g}" for x, y in points)

    lines = [f"LINESTRING ({coords(pair)})" for pair in xy]
    segments, expected = n.from_wkt(lines), s.from_wkt(lines)
    tree = n.STRtree(segments)
    for ring in [
        [[0, 0], [4, 0], [4, 4], [0, 4]],
        [[-10, 0], [0, 10], [10, 0], [0, -10]],
        [[0, 0], [4, 4], [7, 4], [9, 2], [9, 8], [0, 7]],
    ]:
        for vertices in [ring, ring[::-1]]:
            xy_ring = np.array([*vertices, vertices[0]]) * scale
            text = f"POLYGON (({coords(xy_ring)}))"
            window, ref = n.from_wkt(text), s.from_wkt(text)
            mask = s.intersects(ref, expected)
            np.testing.assert_array_equal(n.intersects(segments, window), mask)
            np.testing.assert_array_equal(n.intersects(window, segments), mask)
            np.testing.assert_array_equal(
                tree.query(window, "intersects"), np.flatnonzero(mask)
            )


def test_segment_just_outside_diamond():
    # The end point lies outside the first edge by less than one ULP.
    # Compare exact rational orientations of the stored double coordinates.
    from fractions import Fraction

    ring = np.array([[-10, 0], [0, 10], [10, 0], [0, -10], [-10, 0]]) + 1e-15
    segment = np.array([[-12, 8], [-5, 5]]) + 1e-15
    x, y = map(Fraction, ring[0])
    u, v = map(Fraction, ring[1])
    for endpoint in segment:
        a, b = map(Fraction, endpoint)
        assert (u - x) * (b - y) > (v - y) * (a - x)
    window = n.Polygon(ring)
    line = n.LineString(segment)
    assert not window.intersects(line)
    assert not window.intersects(line.reverse())
