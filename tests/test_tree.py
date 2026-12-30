import numpy as np
import pytest
import shapely as sh

import notshapely as ns
from notshapely.geometry import Point, box, shape, mapping
from notshapely.strtree import STRtree


def test_tree():
    items = [Point(0, 0), Point(), None, Point(1, 1), Point(2, 2)]
    tree = STRtree(items)
    assert len(tree) == 3
    assert tree.geometries[2] is None
    items[0].coordinates([99, 99])
    np.testing.assert_equal(tree.query(box(0, 0, 1, 1)), [0, 3])
    np.testing.assert_equal(
        tree.query(
            [ns.Feature(box(-1, -1, 0.5, 0.5)), Point(1, 1)], predicate="intersects"
        ),
        [[0, 1], [0, 3]],
    )
    np.testing.assert_equal(tree.query(Point(1, 1), "dwithin", 1.5), [0, 3, 4])
    assert tree.nearest(Point(1.4, 1.4)) == 3
    np.testing.assert_equal(tree.nearest([Point(0, 0), Point(2, 2)]), [0, 4])
    idx, d = tree.query_nearest(Point(1, 1), exclusive=True, return_distance=True)
    np.testing.assert_equal(idx, [0, 4])
    np.testing.assert_allclose(d, [2**0.5] * 2)
    assert tree.query_nearest(Point(9, 9), max_distance=0.1).size == 0
    assert STRtree([]).nearest(Point(0, 0)) is None
    with pytest.raises(ValueError):
        tree.nearest(None)


def test_tree_random():
    rng = np.random.default_rng(4)
    points = rng.normal(size=(200, 2))
    query = rng.normal(size=(30, 2))
    tree = ns.STRtree(ns.points(points))
    oracle = sh.STRtree(sh.points(points))
    np.testing.assert_equal(
        tree.nearest(ns.points(query)), oracle.nearest(sh.points(query))
    )
    a, b = tree.query(ns.points(query), predicate="dwithin", distance=0.3)
    c, d = oracle.query(sh.points(query), predicate="dwithin", distance=0.3)
    assert set(zip(a, b)) == set(zip(c, d))


def test_operators():
    p = Point(1, 2, 3)
    assert p.coords[0] == (1, 2, 3)
    assert str(p) == "POINT Z (1 2 3)"
    assert shape(mapping(p)) == p
    assert shape(sh.Point(1, 2)).equals(p)
    assert not Point()
    a, b = box(0, 0, 2, 2), box(1, 0, 3, 2)
    assert (a & b).area == 2
    assert (a | b).area == 6
    assert (a - b).area == 2
    assert (a ^ b).area == 4
    assert a.equals_exact(a.reverse(), normalize=True)


@pytest.mark.parametrize("predicate", [None, "intersects", "covers", "contains"])
def test_tree_order_and_rectangle_boundaries(predicate):
    # More than 256 hits, gaps across machine words, duplicates and edge points.
    xy = np.random.default_rng(7).integers(0, 9, size=(601, 2))
    items = list(ns.points(xy))
    items[31] = ns.Feature(items[31])
    items[64] = None
    items[511] = ns.Point()
    tree = ns.STRtree(items)
    for wkt in [
        "POLYGON ((0 0,8 0,8 8,0 8,0 0))",
        "POLYGON ((8 8,8 0,0 0,0 8,8 8))",
        "POLYGON ((0 0,8 0,8 8,0 8,0 0),(2 2,2 5,5 5,5 2,2 2))",
        "POLYGON ((0 0,8 0,6 8,2 8,0 0))",
        "POLYGON ((4 0,8 4,4 8,0 4,4 0))",
    ]:
        query = ns.Feature(ns.from_wkt(wkt))
        ref = sh.from_wkt(wkt)
        mask = getattr(sh, predicate or "intersects")(
            ref if predicate else ref.envelope, sh.points(xy)
        )
        mask[[64, 511]] = False
        expected = np.flatnonzero(mask)
        ids = tree.query(query, predicate)
        assert ids.dtype == np.intp
        np.testing.assert_array_equal(ids, expected)
        pairs = tree.query([None, query, ns.Point(), query], predicate)
        assert pairs.dtype == np.intp and pairs.flags.c_contiguous
        np.testing.assert_array_equal(
            pairs, [np.repeat([1, 3], len(ids)), np.tile(expected, 2)]
        )
        ids[:] = -1
        np.testing.assert_array_equal(tree.query(query, predicate), expected)


def test_tree_mixed_and_empty_results():
    tree = ns.STRtree([Point(0, 0), ns.LineString([[0, 4], [4, 0]])])
    query = box(0, 0, 1, 1)
    np.testing.assert_array_equal(tree.query(query), [0, 1])
    for predicate in ("intersects", "covers"):
        np.testing.assert_array_equal(tree.query(query, predicate), [0])
    for empty in [[], [None], [Point()]]:
        idx, dist = tree.query_nearest(empty, return_distance=True)
        assert idx.shape == (2, 0) and idx.dtype == np.intp
        assert dist.shape == (0,) and dist.dtype == np.float64
        assert tree.query(empty).shape == (2, 0)
    q = ns.points(np.array([[[0, 1], [0, 4]], [[4, 0], [0, 0]]]))
    result = tree.nearest(q[:, ::-1])
    np.testing.assert_array_equal(result, [[1, 0], [0, 1]])
    assert result.dtype == np.intp


@pytest.mark.parametrize("interval", [1, 4, 10000])
def test_tree_geometries_independent_arrays(interval):
    p = Point(1, 2)
    inputs = [None, p, Point(), p, ns.Feature(p, {"id": 3}), box(0, 0, 1, 1)]
    tree = STRtree(inputs)
    assert len(tree) == 4
    ns.setup_signal_checks(interval)
    try:
        a = tree.geometries
    finally:
        ns.setup_signal_checks()
    assert a.dtype == object and a.shape == (len(inputs),)
    assert a.flags.writeable and a.flags.c_contiguous
    assert a[0] is None and type(a[2]) is Point and a[2].is_empty
    assert type(a[4]) is ns.Feature and type(a[5]) is ns.Polygon
    a[1].coordinates([7, 8])
    a[4].properties({"id": 9})
    assert a[3].coordinates() == [1, 2]
    a[:] = None
    b = tree.geometries
    assert b[1].coordinates() == b[3].coordinates() == [1, 2]
    assert b[4].properties() == {"id": 3}
    np.testing.assert_array_equal(tree.query(p), [1, 3, 4])
    assert STRtree([]).geometries.shape == (0,)


@pytest.mark.parametrize("capacity", [2, 3, 10, 64, 1024])
@pytest.mark.parametrize("size", [255, 256, 1027])
def test_point_blocks_boundaries_and_nearest(capacity, size):
    # Coincident XY with independent Z, partial final blocks and word boundaries.
    xy = np.random.default_rng(23).integers(-7, 8, size=(size, 2))
    xyz = np.column_stack([xy, np.arange(size)])
    points = ns.points(xyz)
    tree = ns.STRtree(points, node_capacity=capacity)
    oracle = sh.STRtree(sh.points(xyz), node_capacity=capacity)
    assert len(tree) == size
    points[0].coordinates([100, 200, 300])
    for text in [
        "POINT (0 0)",
        "LINESTRING (-8 1,8 1)",
        "POLYGON ((-7 -7,7 -7,7 7,-7 7,-7 -7))",
        "POLYGON ((-6 -6,6 -6,6 6,-6 6,-6 -6),(-2 -2,-2 2,2 2,2 -2,-2 -2))",
        "POLYGON ((-7 0,0 -7,7 0,0 7,-7 0))",
    ]:
        p, ref = ns.from_wkt(text), sh.from_wkt(text)
        for pred in [None, "intersects", "contains", "covers", "touches", "dwithin"]:
            d = 2.0 if pred == "dwithin" else None
            expected = oracle.query(ref, predicate=pred, distance=d)
            np.testing.assert_array_equal(tree.query(p, pred, d), np.sort(expected))
        for exclusive in [False, True]:
            opts = dict(exclusive=exclusive, return_distance=True)
            ids, distances = tree.query_nearest(p, **opts)
            expected, d = oracle.query_nearest(ref, **opts)
            np.testing.assert_array_equal(ids, np.sort(expected))
            np.testing.assert_allclose(distances, d[np.argsort(expected)])
            one, dist = tree.query_nearest(p, all_matches=False, **opts)
            assert len(one) == 1 and one[0] in ids
            np.testing.assert_allclose(dist, distances[:1])
    snapshot = tree.geometries
    np.testing.assert_array_equal(ns.get_coordinates(snapshot, include_z=True), xyz)
    snapshot[0].coordinates([-100, -200, -300])
    np.testing.assert_array_equal(
        ns.get_coordinates(tree.geometries, include_z=True), xyz
    )


@pytest.mark.parametrize("shape", ["same", "vertical", "horizontal", "clustered"])
def test_point_blocks_degenerate_extents(shape):
    xy = np.zeros((2049, 2))
    if shape == "vertical":
        xy[:, 1] = np.arange(len(xy))
    elif shape == "horizontal":
        xy[:, 0] = np.arange(len(xy))
    elif shape == "clustered":
        xy[1:-1] = np.random.default_rng(42).normal(size=(2047, 2))
        xy[-1] = (1e12, 1e12)  # Most Hilbert keys coincide.
    a, b = ns.STRtree(ns.points(xy)), sh.STRtree(sh.points(xy))
    for text in ["POINT (0 0)", "POINT (1.3 0.2)", "POINT (5 5)"]:
        p, ref = ns.from_wkt(text), sh.from_wkt(text)
        for limit in [None, 0.1, 5]:
            opts = dict(max_distance=limit, return_distance=True)
            ids, d = a.query_nearest(p, **opts)
            expected, dist = b.query_nearest(ref, **opts)
            np.testing.assert_array_equal(ids, np.sort(expected))
            np.testing.assert_allclose(d, dist[np.argsort(expected)])
        expected = b.query(ref, predicate="dwithin", distance=1)
        np.testing.assert_array_equal(a.query(p, "dwithin", 1), np.sort(expected))


def test_point_tree_snapshot_metadata():
    items = ns.points(np.zeros((300, 2)))
    items[256] = ns.set_srid(ns.from_wkt("POINT Z (1 2 3)"), 4326)
    items[257] = ns.from_geojson('{"type":"Point","coordinates":[2,3],"tag":4}')
    items[258] = ns.Feature(ns.Point(3, 4), {"marker": True})
    tree = ns.STRtree(items)
    values = tree.geometries
    assert ns.get_srid(values[256]) == 4326 and values[256].z == 3
    assert values[257].custom_properties() == {"tag": 4}
    assert values[258].properties() == {"marker": True}
    np.testing.assert_array_equal(
        tree.query(ns.Point(0, 0)),
        np.flatnonzero((np.arange(300) < 256) | (np.arange(300) > 258)),
    )


@pytest.mark.parametrize("size", [127, 256, 2049])
def test_nearest_ties_across_blocks(size):
    # Squared box distance followed by sqrt can round above hypot by one ULP.
    xy = np.full((size, 2), 0.5)
    text = "POINT (0.16281810591285029 0.2758932593464871)"
    p, ref = ns.from_wkt(text), sh.from_wkt(text)
    tree = ns.STRtree(ns.points(xy), node_capacity=7)
    oracle = sh.STRtree(sh.points(xy), node_capacity=7)
    ids, distances = tree.query_nearest(p, return_distance=True)
    expected, d = oracle.query_nearest(ref, return_distance=True)
    np.testing.assert_array_equal(ids, np.sort(expected))
    np.testing.assert_allclose(distances, d)
    np.testing.assert_array_equal(tree.query_nearest(p, max_distance=distances[0]), ids)


@pytest.mark.parametrize("scale", [1e-300, 1e-155, 1.0, 1e155, 1e300])
def test_point_block_cutoff_preserves_ties_at_extreme_scales(scale):
    # The squared bounds can overflow or underflow at these scales.
    # Four groups on the axes share an exactly representable distance.
    axes = np.array([[1, 0], [0, 1], [-1, 0], [0, -1]], dtype=float)
    xy = np.tile(axes, (257, 1)) * scale
    xy[::3] *= 2
    expected = np.flatnonzero(np.hypot(*xy.T) == scale)
    tree = ns.STRtree(ns.points(xy), node_capacity=5)
    q = ns.Point(0, 0)
    ids, distances = tree.query_nearest(q, max_distance=scale, return_distance=True)
    np.testing.assert_array_equal(ids, expected)
    np.testing.assert_array_equal(distances, np.full(len(ids), scale))
    assert tree.nearest(q) in expected
    limit = np.nextafter(scale, 0)
    assert not tree.query_nearest(q, max_distance=limit).size


def test_point_block_nearest_mixed_probes_and_cutoff():
    rng = np.random.default_rng(617)
    xy = rng.normal(size=(2051, 2))
    texts = [f"POINT ({x:.17g} {y:.17g})" for x, y in xy]
    queries = [
        "POINT (0.12 0.34)",
        "LINESTRING (1 -2, 0 2, -2 1)",
        "POLYGON ((0 0,1 0,1 1,0 1,0 0),(0.2 0.2,0.2 0.8,0.8 0.8,0.8 0.2,0.2 0.2))",
        "POINT (50 50)",
    ]
    ours = ns.STRtree(ns.from_wkt(texts))
    ref = sh.STRtree(sh.from_wkt(texts))
    options = dict(max_distance=0.25, return_distance=True)
    ids, distances = ours.query_nearest(ns.from_wkt(queries), **options)
    expected, ds = ref.query_nearest(sh.from_wkt(queries), **options)
    order = np.lexsort(expected[::-1])
    np.testing.assert_array_equal(ids, expected[:, order])
    np.testing.assert_allclose(distances, ds[order], atol=1e-14)


def test_point_blocks_refinement_and_invalid_predicate():
    xy = np.random.default_rng(44).random((4099, 2)) * 1e-4
    xy[::2] += 1
    xy[-1] = 1e10
    a, b = ns.STRtree(ns.points(xy)), sh.STRtree(sh.points(xy))
    for text in [
        "POLYGON ((2 2,3 2,3 3,2 2))",
        "POLYGON ((0 0,0.0001 0,0.0001 0.0001,0 0))",
        "POLYGON ((0 0,2 0,2 2,0 2,0 0))",
    ]:
        p, ref = ns.from_wkt(text), sh.from_wkt(text)
        expected = b.query(ref, predicate="intersects")
        np.testing.assert_array_equal(a.query(p, "intersects"), np.sort(expected))
        with pytest.raises(ValueError, match="predicate"):
            a.query(p, "invalid")
    with pytest.raises(ValueError, match="predicate"):
        a.query(ns.Point(), "invalid")


@pytest.mark.parametrize("capacity", [2, 10, 64])
def test_block_radius_boundary_and_broadcast(capacity):
    # Interior leaves, corners on the circle, exterior points inside the
    # bounding square, and points one float to either side of the circle.
    xy = np.tile(
        [
            (3, 4),
            (-4, 3),
            (0, 5),
            (-5, 0),
            (4, 4),
            (0, 0),
            (1, -2),
            (np.nextafter(5.0, 0), 0),
            (np.nextafter(5.0, 6), 0),
        ],
        (100, 1),
    )
    np.random.default_rng(49).shuffle(xy)
    tree = ns.STRtree(ns.points(xy), capacity)
    ref = sh.STRtree(sh.points(xy), capacity)
    text = "POINT (0 0)"
    a, b = ns.from_wkt(text), sh.from_wkt(text)
    for distance in [0, 5, 5.0, np.float32(5), np.array(5.0), 9.0]:
        ids = tree.query(a, "dwithin", distance)
        expected = ref.query(b, "dwithin", float(distance))
        np.testing.assert_array_equal(ids, np.sort(expected))
    for distance in [np.nextafter(5.0, 0), np.nextafter(5.0, 6), np.inf, -1, np.nan]:
        ids = tree.query(a, "dwithin", distance)
        expected = np.flatnonzero(np.hypot(*xy.T) <= distance)
        np.testing.assert_array_equal(ids, expected)
    pairs = tree.query([a, None, a], "dwithin", [0, 2, 5])
    expected = ref.query([b, None, b], "dwithin", [0, 2, 5])
    np.testing.assert_array_equal(pairs, expected[:, np.lexsort(expected[::-1])])
    with pytest.raises(ValueError):
        tree.query(a, "dwithin", [5.0])


@pytest.mark.parametrize("capacity,size", [(2, 256), (10, 1027), (64, 1027)])
def test_segment_blocks_queries_and_snapshot(capacity, size):
    # Runs share XY endpoints with distinct heights. Each new row of the grid
    # leaves a gap that must never be treated as a connecting segment.
    texts = []
    for i in range(size):
        y, x = divmod(i, 37)
        texts.append(f"LINESTRING Z ({x} {y} {i}, {x + 1} {y} {-i})")
    texts[10] = "LINESTRING Z (11 0 2, 10 0 3)"
    lines, refs = ns.from_wkt(texts), sh.from_wkt(texts)
    tree = ns.STRtree(lines, node_capacity=capacity)
    oracle = sh.STRtree(refs, node_capacity=capacity)
    assert len(tree) == size
    lines[0].coordinates([[90, 90, 90], [91, 91, 91]])
    for text in [
        "POINT (11 0)",
        "POINT (14.5 0.5)",
        "LINESTRING (10 0, 11 0)",
        "POLYGON ((0 0,40 0,40 30,0 30,0 0))",
        "POLYGON ((0 0,21 0,21 6,0 6,0 0),(1 1,1 4,18 4,18 1,1 1))",
        "POLYGON ((5 5,13 -3,20 5,12 2,5 5))",
    ]:
        q, ref = ns.Feature(ns.from_wkt(text)), sh.from_wkt(text)
        for pred in [None, "intersects", "covers", "contains", "touches", "dwithin"]:
            d = 0.5 if pred == "dwithin" else None
            expected = oracle.query(ref, predicate=pred, distance=d)
            np.testing.assert_array_equal(tree.query(q, pred, d), np.sort(expected))
        for exclusive in [False, True]:
            opts = dict(return_distance=True, exclusive=exclusive)
            expected, distances = oracle.query_nearest(ref, **opts)
            ids, actual = tree.query_nearest(q, **opts)
            np.testing.assert_array_equal(ids, np.sort(expected))
            np.testing.assert_allclose(actual, distances[np.argsort(expected)])
    snapshot = tree.geometries
    snapshot[0].coordinates([[10, 10], [11, 11]])
    np.testing.assert_array_equal(
        ns.get_coordinates(tree.geometries, include_z=True),
        sh.get_coordinates(refs, include_z=True),
    )


def test_segment_blocks_disconnected_and_mixed():
    lines = ns.linestrings(np.array([[[i, 0], [i, 1]] for i in range(300)]))
    lines[260] = ns.LineString([[260, 1], [260, 1]])
    tree = ns.STRtree(lines)
    np.testing.assert_array_equal(tree.query(Point(259.5, 0.5)), [])
    np.testing.assert_array_equal(tree.query(Point(260, 1), "dwithin", 0), [260])
    np.testing.assert_array_equal(tree.query_nearest(Point(259.5, 1)), [259, 260])
    lines[272] = ns.set_srid(lines[272], 4326)
    lines[273] = ns.Feature(lines[273], {"id": 7})
    lines[274] = None
    mixed = ns.STRtree(lines)
    assert len(mixed) == 299
    values = mixed.geometries
    assert ns.get_srid(values[272]) == 4326
    assert values[273].properties() == {"id": 7}
    assert values[274] is None


@pytest.mark.parametrize("long_edges", [False, True])
def test_segment_tree_moving_windows_and_nearest(long_edges):
    rng = np.random.default_rng(532)
    starts = rng.uniform(-40, 40, (73, 1, 2))
    coords = starts + rng.uniform(-0.25, 0.25, (73, 30, 2)).cumsum(axis=1)
    if long_edges:
        coords[:, 1::2, 0] += 25
    xy = np.stack((coords[:, :-1], coords[:, 1:]), axis=2).reshape(-1, 2, 2)
    texts = [
        f"LINESTRING ({x:.17g} {y:.17g}, {u:.17g} {v:.17g})" for (x, y), (u, v) in xy
    ]
    ours, ref = ns.STRtree(ns.from_wkt(texts)), sh.STRtree(sh.from_wkt(texts))
    centers = rng.uniform(-35, 35, (25, 2))
    ring = np.array([[-6, 2], [1, 5], [6, -2], [-1, -5], [-6, 2]])
    windows = sh.to_wkt(sh.polygons(centers[:, None] + ring), rounding_precision=-1)
    a, b = ns.from_wkt(windows), sh.from_wkt(windows)
    for predicate in (None, "intersects", "covers"):
        expected = ref.query(b, predicate)
        order = np.lexsort(expected[::-1])
        np.testing.assert_array_equal(ours.query(a, predicate), expected[:, order])
    probes = sh.to_wkt(sh.points(centers), rounding_precision=-1)
    ids, distances = ours.query_nearest(ns.from_wkt(probes), return_distance=True)
    expected, ds = ref.query_nearest(sh.from_wkt(probes), return_distance=True)
    order = np.lexsort(expected[::-1])
    np.testing.assert_array_equal(ids, expected[:, order])
    np.testing.assert_allclose(distances, ds[order], atol=1e-13)


@pytest.mark.parametrize("capacity", [4, 10, 32])
def test_point_blocks_cover_rectangular_shell_and_holes(capacity):
    # Groups exactly on an edge obey the opposite inclusion rule for holes.
    grid = (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, np.nextafter(1.0, 0))
    points = [f"POINT ({x:.17g} {y:.17g})" for y in grid for x in grid] * 32
    tree = ns.STRtree(ns.from_wkt(points), capacity)
    oracle = sh.STRtree(sh.from_wkt(points), capacity)
    for text in [
        "POLYGON ((0 0,10 0,10 10,0 10,0 0))",
        "POLYGON ((0 0,10 0,0 10,0 0))",
        "POLYGON ((0 0,10 0,10 10,6 10,6 3,4 3,4 10,0 10,0 0))",
        "POLYGON ((0 0,10 0,10 10,0 10,0 0),"
        "(1 1,1 4,4 4,4 1,1 1),(6 6,6 9,9 9,9 6,6 6))",
        "POLYGON ((0 0,10 0,10 10,0 10,0 0),(2 2,5 7,8 2,2 2))",
    ]:
        g, ref = ns.from_wkt(text), sh.from_wkt(text)
        for predicate in ("contains", "intersects", "covers"):
            ids = tree.query(g, predicate)
            np.testing.assert_array_equal(ids, np.sort(oracle.query(ref, predicate)))


@pytest.mark.parametrize("probes", [None, [], [None], [None, None]])
def test_predicate_validation_without_live_probes(probes):
    for library in (ns, sh):
        tree = library.STRtree([library.from_wkt("POINT (0 0)")])
        with pytest.raises(ValueError):
            tree.query(probes, "not_a_predicate")


@pytest.mark.parametrize("size", [32, 1024])
def test_batch_tree_mixed_selectivity_and_strides(size):
    sites = [f"POINT ({i % 32} {i // 32})" for i in range(size)]
    probes = ["POINT (2 0)", None, "POINT (0 0)", "POINT EMPTY", "POINT (35 7)"]
    # Alternate sparse, empty and dense rows. Use negative strides for
    # both operands to check output positions after broadcasting.
    queries = (probes + probes[::-1]) * 3
    radii = np.tile([0, 2, 100, 0, 1, 5, 8, 0.5, 3, 0], 3)[::-1]

    def check(lib):
        tree = lib.STRtree(lib.from_wkt(sites))
        items = lib.from_wkt(queries)[::-1]
        return [
            tree.query(items, predicate="dwithin", distance=d)
            for d in [radii, 100.0, np.array([2.0])]
        ]

    ns.setup_signal_checks(4)
    try:
        for actual, reference in zip(check(ns), check(sh)):
            assert actual.dtype == np.intp
            np.testing.assert_array_equal(
                actual, reference[:, np.lexsort(reference[::-1])]
            )
    finally:
        ns.setup_signal_checks()


@pytest.mark.parametrize("limit", [None, float("inf"), float("nan"), 1.25, 2.0])
@pytest.mark.parametrize("size", [12, 1024])
def test_nearest_ties_exclusions_and_missing_rows(limit, size):
    sites = [f"POINT ({i} 0)" for i in range(size)]
    queries = ["POINT (0 0)", "POINT (3.5 0)", None, "POINT EMPTY", "POINT (-2 0)"]

    def check(lib):
        tree = lib.STRtree(lib.from_wkt(sites))
        probes = lib.from_wkt(queries)[::-1]
        return tree.query_nearest(
            probes, max_distance=limit, exclusive=True, return_distance=True
        )

    (actual, distances), (expected, ref) = check(ns), check(sh)
    order = np.lexsort(expected[::-1])
    np.testing.assert_array_equal(actual, expected[:, order])
    np.testing.assert_allclose(distances, ref[order])


def test_batch_nearest_retains_input_shape():
    sites = ns.from_wkt(["POINT (0 0)", "POINT (8 0)"])
    tree = ns.STRtree(sites)
    probes = np.broadcast_to(sites, (3, 2))[::-1, ::-1]
    hits = tree.nearest(probes)
    assert hits.shape == probes.shape and hits.dtype == np.intp
    np.testing.assert_array_equal(hits, [[1, 0]] * 3)
    assert np.isscalar(tree.nearest(sites[:1].reshape(())))
    assert tree.nearest(probes[:0]).shape == (0, 2)


@pytest.mark.parametrize("sign", [-1, 1])
@pytest.mark.parametrize("vertical", [False, True])
@pytest.mark.parametrize(
    "kind,size",
    [
        ("point", 1),
        ("line", 1),
        ("mixed", 2),
        ("point", 512),
        ("line", 512),
    ],
)
def test_dwithin_keeps_candidates_at_a_rounded_radius(sign, vertical, kind, size):
    # 1.1 - 0.1 rounds to 1, but 1.1 - 1 rounds above 0.1.
    def xy(x, y):
        return (y, sign * x) if vertical else (sign * x, y)

    def edge(x):
        return ns.LineString([xy(x, -0.25), xy(x, 0.25)])

    def point(x):
        return ns.Point(*xy(x, 0))

    if kind == "mixed":
        sites = [point(0.1), edge(0.1)]
    else:
        make = point if kind == "point" else edge
        sites = [make(0.1)] + [make(i + 4) for i in range(size - 1)]

    tree = ns.STRtree(sites)
    for probe in (point(1.1), edge(1.1)):
        assert probe.distance(sites[0]) == 1
        for radius in (np.nextafter(1.0, 0), 1.0, np.nextafter(1.0, np.inf)):
            expected = np.flatnonzero(ns.dwithin(probe, sites, radius))
            np.testing.assert_array_equal(
                tree.query(probe, "dwithin", radius), expected
            )
        pairs = tree.query([probe, probe], "dwithin", [np.nextafter(1.0, 0), 1.0])
        ids = np.flatnonzero(ns.dwithin(probe, sites, 1.0))
        np.testing.assert_array_equal(pairs, [np.ones_like(ids), ids])
