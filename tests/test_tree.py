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


def test_tree_geometries_independent_arrays():
    p = Point(1, 2)
    inputs = [None, p, Point(), p, ns.Feature(p, {"id": 3}), box(0, 0, 1, 1)]
    tree = STRtree(inputs)
    assert len(tree) == 4
    a = tree.geometries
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
