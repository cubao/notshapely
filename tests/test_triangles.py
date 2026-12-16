import numpy as np
import pytest
import shapely as sh
from shapely.geometry import shape
import notshapely as ns


@pytest.mark.parametrize(
    "points",
    [
        [[0, 0], [1, 0], [2, 0]],
        [[0, 0], [0, 1], [1, 1], [1, 0]],
        np.random.default_rng(4).normal(size=(18, 2)),
    ],
)
def test_diagrams(points):
    g = ns.MultiPoint(points)
    f = ns.Feature(g)
    ref = shape(g)
    triangles = ns.delaunay_triangles(f)
    expected = sh.delaunay_triangles(ref)
    assert triangles.area == pytest.approx(expected.area)
    assert len(triangles.geoms) == len(expected.geoms)
    assert ns.delaunay_triangles(g, only_edges=True).length == pytest.approx(
        sh.delaunay_triangles(ref, only_edges=True).length
    )
    regions = ns.voronoi_polygons(f, ordered=True)
    expected = sh.voronoi_polygons(ref, ordered=True)
    assert len(regions.geoms) == len(expected.geoms)
    for region, site, want in zip(regions.geoms, g.geoms, expected.geoms):
        assert region.contains(site)
        assert region.area == pytest.approx(want.area)
    assert ns.voronoi_polygons(f, only_edges=True).length == pytest.approx(
        sh.voronoi_polygons(ref, only_edges=True).length
    )


@pytest.mark.parametrize(
    "poly",
    [
        ns.box(0, 0, 2, 4),
        ns.box(0, 0, 8, 8).difference(ns.box(2, 2, 5, 5)),
        ns.Polygon([(0, 0), (4, 0), (4, 4), (2, 1), (0, 4)]),
    ],
)
def test_constrained(poly):
    triangles = ns.constrained_delaunay_triangles(ns.Feature(poly))
    assert triangles.area == pytest.approx(poly.area)
    assert all(poly.covers(t) for t in triangles.geoms)
    assert len(triangles.geoms) == len(
        sh.constrained_delaunay_triangles(shape(poly)).geoms
    )


def test_concave():
    sites = ns.MultiPoint([[0, 0], [3, 0], [3, 3], [1.5, 1], [0, 3]])
    tight = ns.concave_hull(sites)
    assert tight.area < sites.convex_hull.area
    assert tight.covers(sites)
    assert ns.concave_hull(sites, ratio=1).equals(sites.convex_hull)
