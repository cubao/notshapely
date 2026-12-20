import numpy as np
import pytest
import shapely as sh
from shapely.geometry import shape
import notshapely as ns


@pytest.mark.parametrize(
    "g",
    [
        ns.Point(1, 2, 3),
        ns.MultiPoint([[1, 1], [0, 0]]),
        ns.LineString([[0, 0], [2, 3]]),
        ns.MultiLineString([[[0, 0], [2, 3]]]),
        ns.Polygon(
            [(0, 0), (4, 0), (4, 4), (0, 4)], [[(1, 1), (2, 1), (2, 2), (1, 2)]]
        ),
        ns.MultiPolygon([ns.box(0, 0, 1, 1)]),
        ns.GeometryCollection([ns.Point(0, 0), ns.Point(1, 1)]),
    ],
)
def test_metadata(g):
    ref = shape(g)
    f = ns.Feature(g)
    for k in "get_type_id get_dimensions get_coordinate_dimension get_num_geometries get_num_points get_num_interior_rings get_num_coordinates get_x get_y get_z has_z is_closed is_ccw is_ring is_simple".split():
        np.testing.assert_equal(getattr(ns, k)(f), getattr(sh, k)(ref), err_msg=k)
    for k in "reverse boundary force_2d force_3d extract_unique_points".split():
        a, b = getattr(ns, k)(f), getattr(sh, k)(ref)
        if b is None:
            assert a is None
        else:
            assert shape(a).equals(b), k
    assert ns.get_geometry(f, -1).geom_type == sh.get_geometry(ref, -1).geom_type
    assert ns.get_geometry(f, 100) is None


def test_rings():
    p = ns.Polygon([(0, 0), (4, 0), (4, 4), (0, 4)], [[(1, 1), (2, 1), (2, 2), (1, 2)]])
    assert p.exterior.is_ccw
    assert p.interiors[0].is_ccw
    assert not ns.orient_polygons(p).interiors[0].is_ccw
    assert ns.get_point(p.exterior, -1).x == 0
    assert p.area == 15
    assert p.reverse().area == 15
    assert not p.reverse().exterior.is_ccw


def test_batch():
    a = ns.box(0, 0, 1, 1)
    b = ns.Point(0.5, 0.5)
    np.testing.assert_equal(ns.area([a, b, None]), [1.0, 0.0, np.nan])
    np.testing.assert_equal(
        ns.contains([[a], [b]], [b, a, None]),
        [[True, True, False], [True, False, False]],
    )
    assert ns.bounds([a, b]).shape == (2, 4)
    assert ns.centroid([a, b])[0].equals(b)
    assert ns.union(a, [a, b])[1].equals(a)
    assert ns.area([]).shape == (0,)
    assert ns.get_type_id(None) == -1


def test_numeric_broadcast():
    pts = ns.points(np.arange(12), np.zeros(12))
    origin = ns.Point(0, 0)
    np.testing.assert_equal(ns.distance(origin, pts[::-2]), np.arange(12)[::-2])
    np.testing.assert_equal(
        ns.distance(pts[:3, None], pts[None, :2]), [[0.0, 1.0], [1.0, 0.0], [2.0, 1.0]]
    )
    assert np.isnan(ns.distance(origin, None))
    assert not ns.contains(None, origin)
    np.testing.assert_equal(ns.intersects(pts[:2], [None, pts[1]]), [False, True])
    with pytest.raises((TypeError, RuntimeError)):
        ns.distance(origin, [1, 2])


@pytest.mark.parametrize(
    "name",
    [
        "area",
        "length",
        "bounds",
        "is_empty",
        "is_valid",
        "has_z",
        "get_x",
        "get_type_id",
        "get_num_geometries",
    ],
)
def test_numpy_numeric_results(name):
    data = [
        "POINT Z (1 2 3)",
        "LINESTRING (1 2, 4 6)",
        "POLYGON ((0 0, 0 2, 2 2, 2 0, 0 0))",
        "POINT (4 5)" if name == "get_x" else "POINT EMPTY",
        "GEOMETRYCOLLECTION EMPTY",
        None,
    ]

    def objects(lib):
        out = np.empty(len(data), dtype=object)
        for i, wkt in enumerate(data):
            out[i] = lib.from_wkt(wkt) if wkt else None
        out.flags.writeable = False
        return out.reshape(2, 3)[:, ::-1].T

    a, ref = objects(ns), objects(sh)
    for x, y in [(a, ref), (a[:0], ref[:0])]:
        result, expected = getattr(ns, name)(x), getattr(sh, name)(y)
        np.testing.assert_equal(result, expected)
        assert result.dtype == expected.dtype


def test_object_array_references():
    # Use non-contiguous views and then discard the original arrays.
    a = ns.points(np.arange(24).reshape(3, 4, 2))[:, ::-1]
    a[1, 2] = None
    a.setflags(write=False)
    tree = ns.STRtree(a)
    expected = ns.get_coordinates(a)
    for _ in range(3):
        np.testing.assert_equal(
            ns.distance(a, a), np.where(ns.is_missing(a), np.nan, 0)
        )
    del a
    np.testing.assert_equal(ns.get_coordinates(tree.geometries), expected)
    # A failure partway through construction must release the partial array.
    with pytest.raises(ValueError):
        ns.points(np.array([[1.0, 2.0], [np.nan, 0.0]]))
    for lib, error in [(ns, ValueError), (sh, sh.errors.GEOSException)]:
        with pytest.raises(error, match="empty Point"):
            lib.get_x([lib.from_wkt("POINT (1 2)"), lib.from_wkt("POINT EMPTY")])


@pytest.mark.parametrize("size", [31, 32, 33, 34, 35, 257])
def test_bounds_chunks(size):
    coords = np.random.default_rng(size).normal(size=(size, 2))
    coords[0, 0] = -10
    coords[size // 3, 1] = 11
    coords[size // 2, 0] = 12
    coords[-1, 1] = -13
    pairs = ",".join(f"{x} {y}" for x, y in coords)
    for text in [
        f"LINESTRING ({pairs})",
        f"MULTIPOINT ({pairs})",
        f"GEOMETRYCOLLECTION (POINT (-14 7), LINESTRING ({pairs}), POINT EMPTY)",
    ]:
        a, b = ns.from_wkt(text), sh.from_wkt(text)
        np.testing.assert_array_equal(a.bounds, b.bounds)
        np.testing.assert_array_equal(ns.bounds(ns.Feature(a)), b.bounds)
    a = ns.LineString(coords)
    before = a.bounds
    assert a.coordinates((coords + 1).tolist()).bounds == tuple(v + 1 for v in before)


def test_bounds_preserve_first_signed_zero():
    xy = np.zeros((131, 2))
    xy[:, 1] = -0.0
    xy[0] = [-0.0, 0.0]
    np.testing.assert_array_equal(
        np.signbit(ns.LineString(xy).bounds), [True, False] * 2
    )
