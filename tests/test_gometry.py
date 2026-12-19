"""Optional wheel comparisons. Install via make benchmark_gometry."""

import numpy as np
import pytest
import shapely as s
import notshapely as n

g = pytest.importorskip("gometry")
square = "POLYGON ((0 0,4 0,4 4,0 4,0 0))"
hole = "POLYGON ((0 0,4 0,4 4,0 4,0 0),(1 1,1 3,3 3,3 1,1 1))"
other = "POLYGON ((2 2,5 2,5 5,2 5,2 2))"


def as_shapely(lib, obj):
    return s.from_wkb(obj.to_wkb() if lib is g else lib.to_wkb(obj))


@pytest.mark.parametrize(
    "wkt",
    [
        square,
        hole,
        "POINT EMPTY",
        "POLYGON EMPTY",
        "LINESTRING (0 0,0 0,2 0)",
        "LINESTRING (1 1,1 1)",
        "MULTIPOINT ((1 2),(2 3))",
        "MULTILINESTRING ((1 2,2 3))",
        "MULTIPOLYGON (((0 0,1 0,1 1,0 0)))",
        "GEOMETRYCOLLECTION (POINT (0 1),LINESTRING (0 0,2 0))",
    ],
)
def test_properties(wkt):
    ref = s.from_wkt(wkt)
    for lib in (n, g):
        p = lib.from_wkt(wkt)
        for key in ("is_empty", "is_valid", "area", "length"):
            assert getattr(p, key) == pytest.approx(getattr(ref, key))
        if not ref.is_empty:
            np.testing.assert_allclose(p.bounds, ref.bounds)


@pytest.mark.parametrize(
    "wkt",
    [
        "POINT (0 0)",
        "POINT (2 2)",
        "POINT (1 2)",
        "POINT (0.5 2)",
        "POINT (5 5)",
        other,
        "LINESTRING (-1 2,5 2)",
    ],
)
def test_predicates(wkt):
    for lib in (s, n, g):
        a, b = map(lib.from_wkt, [hole, wkt])
        values = [
            getattr(lib, key)(a, b)
            for key in "contains within covers intersects touches crosses overlaps disjoint distance".split()
        ]
        if lib is s:
            expected = values
        else:
            np.testing.assert_allclose(values, expected)


def test_operations():
    a, b = map(s.from_wkt, [square, other])
    for lib in (n, g):
        p, q = map(lib.from_wkt, [square, other])
        for key in ["intersection", "union", "difference", "symmetric_difference"]:
            assert as_shapely(lib, getattr(lib, key)(p, q)).equals(
                getattr(s, key)(a, b)
            )
        for key in ["convex_hull", "centroid", "envelope"]:
            result = getattr(p, key)() if lib is g else getattr(lib, key)(p)
            assert as_shapely(lib, result).equals(getattr(s, key)(a))
        assert as_shapely(lib, lib.union_all([p, q])).equals(a.union(b))


@pytest.mark.parametrize("precision", [0, 5, 6])
def test_polyline(precision):
    r = pytest.importorskip("polyline_rs")
    points = [(-120.2, 38.5), (-120.95, 40.7), (-126.453, 43.252)]
    encoded = r.encode(points, precision=precision)
    if precision == 5:
        assert encoded == "_p~iF~ps|U_ulLnnqC_mqNvxq`@"
    if precision == 0:
        assert g.from_wkt("LINESTRING (-0.5 0,1 2)").to_polyline(precision=0) == "??CA"
        assert n.from_wkt("LINESTRING (-0.5 0,1 2)").to_polyline(precision=0) == "??CA"
        assert r.encode([(-0.5, 0), (1, 2)], precision=0) == "?@CC"
    assert (
        g.from_wkt("LINESTRING (-120.2 38.5,-120.95 40.7,-126.453 43.252)").to_polyline(
            precision=precision
        )
        == encoded
    )
    np.testing.assert_allclose(
        g.from_polyline(encoded, precision=precision).coords,
        r.decode(encoded, precision=precision),
    )
    assert n.LineString(points).to_polyline(precision=precision) == encoded
    np.testing.assert_array_equal(
        n.get_coordinates(n.from_polyline(encoded, precision=precision)),
        g.from_polyline(encoded, precision=precision).coords,
    )


@pytest.mark.parametrize("precision", range(12))
def test_polyline_both_directions(precision):
    xy = np.random.default_rng(119).uniform([-180, -90], [180, 90], (512, 2))
    step = 10.0**-precision
    xy[:4] = [[-180, -90], [180, 90], [180, 90], [-0.5 * step, 0.5 * step]]
    for wkt in [
        "POINT EMPTY",
        "LINESTRING EMPTY",
        "POINT (-122.4194 37.7749)",
        "LINESTRING (0 0,0 0,0 0)",
        "LINESTRING (" + ",".join(f"{x} {y}" for x, y in xy) + ")",
    ]:
        ours, theirs = n.from_wkt(wkt), g.from_wkt(wkt)
        encoded_n = ours.to_polyline(precision=precision)
        encoded_g = theirs.to_polyline(precision=precision)
        assert encoded_n == encoded_g
        read_g = g.from_polyline(encoded_n, precision=precision)
        read_n = n.from_polyline(encoded_g, precision=precision)
        assert read_n.geom_type == read_g.geometry_type
        np.testing.assert_array_equal(n.get_coordinates(read_n), read_g.coords)
        assert read_g.to_polyline(precision=precision) == encoded_n
        assert n.to_polyline(read_n, precision=precision) == encoded_g


def test_constructive_options():
    wkt = "LINESTRING (0 0,1 0.01,2 0)"
    ref = s.from_wkt(wkt).simplify(0.1)
    for lib in (n, g):
        line = lib.from_wkt(wkt)
        simplified = (
            line.simplify(0.1, method="dp") if lib is g else lib.simplify(line, 0.1)
        )
        assert as_shapely(lib, simplified).equals(ref)
        point = lib.from_wkt("POINT (0 0)")
        disk = point.buffer(1) if lib is g else lib.buffer(point, 1)
        assert disk.area == pytest.approx(np.pi, rel=0.01)
