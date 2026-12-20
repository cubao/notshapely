"""Optional XY comparisons with fast-crossing 0.2.1 and both planar libraries."""

import numpy as np
import pytest
import shapely as s

import notshapely as n

fc = pytest.importorskip("fast_crossing", minversion="0.2.1")
g = pytest.importorskip("gometry")


def index(lines):
    result = fc.FastCrossing()
    for i, wkt in enumerate(lines):
        result.add_polyline(s.get_coordinates(s.from_wkt(wkt)), index=i)
    result.finish()
    return result


def geometries(lib, lines):
    items = [lib.from_wkt(wkt) for wkt in lines]
    cls = g.SpatialIndex if lib is g else lib.STRtree
    return items, cls(items)


def parts(lib, obj):
    if lib is g:
        obj = s.from_wkb(obj.to_wkb())
    elif lib is n:
        obj = s.from_wkb(n.to_wkb(obj))
    return sorted(s.get_parts(obj), key=lambda p: p.bounds)


def check_coords(lib, piece, expected):
    # gometry can reverse a clipped part. Only compare the geometric trace
    # there. Check source direction as well on the other two implementations.
    coords = np.asarray(piece.coords)
    if lib is g and not np.allclose(coords[0], expected[0], atol=1e-12):
        coords = coords[::-1]
    np.testing.assert_allclose(coords, expected, atol=1e-12)


@pytest.mark.parametrize(
    "window",
    [
        "POLYGON ((0 0,4 0,4 4,0 4,0 0))",
        "POLYGON ((-1 2,2 -1,5 2,2 5,-1 2))",
        "POLYGON ((0 0,4 0,4 4,3 4,3 1,1 1,1 4,0 4,0 0))",
    ],
)
def test_segment_candidates_intersections_and_clips(window):
    lines = [
        "LINESTRING (-3 2.5,7 2.5)",  # crosses with both ends outside
        "LINESTRING (-5 0.5,0.5 8)",  # overlapping boxes only
        "LINESTRING (1.75 0.25,2.25 0.75)",
        "LINESTRING (8 7,9 8)",
    ]
    field = index(lines)
    poly = s.from_wkt(window)
    ring = s.get_coordinates(poly)
    lo, hi = np.reshape(poly.bounds, (2, 2))
    boxes = [i for i, j in field.within(min=lo, max=hi)]
    hits = [i for i, j in field.within(polygon=ring)]
    assert boxes == [0, 1, 2]
    assert hits == [0, 2]
    clipped = fc.crop(field, ring)
    assert sorted(clipped) == hits
    for lib in (n, s, g):
        items, tree = geometries(lib, lines)
        p = lib.from_wkt(window)
        ids = tree.candidates(p) if lib is g else tree.query(p)
        np.testing.assert_array_equal(np.sort(ids), boxes)
        ids = tree.query(p, predicate="intersects")
        np.testing.assert_array_equal(np.sort(ids), hits)
        for i in hits:
            pieces = parts(lib, lib.intersection(items[i], p))
            expected = list(clipped[i].values())
            assert len(pieces) == len(expected)
            for piece, coords in zip(pieces, expected):
                check_coords(lib, piece, coords[:, :2])


@pytest.mark.parametrize("k", [0, 1, 2, 3, 6, None])
def test_projection_across_disjoint_runs(k):
    # The first line leaves the search box, then returns closer to the probe.
    lines = [
        "LINESTRING (-5 2,0 2,5 2,5 11,7 11,7 0,3 0,-4 0)",
        "LINESTRING (-5 1,5 1)",
        "LINESTRING (-5 -1,5 -1)",
        "LINESTRING (1.8 1.8,2.5 3)",
        "LINESTRING (10 10,12 12)",
    ]
    field = index(lines)
    hits = field.query((0, 0, 0), 2, k=k)
    assert [p.polyline_index for p in hits] == [0, 1, 2][:k]
    if hits:
        assert hits[0].segment_index == 6
        assert hits[0].offset == pytest.approx(39)
    for lib in (n, s, g):
        items, tree = geometries(lib, lines)
        point = lib.from_wkt("POINT (0 0)")
        ids = tree.query(point, predicate="dwithin", distance=2)
        assert sorted(ids) == [0, 1, 2]
        ranked = sorted((lib.distance(items[i], point), i) for i in ids)
        for (d, i), hit in zip(ranked[:k], hits):
            assert i == hit.polyline_index
            assert d == pytest.approx(hit.distance)
            line = items[i]
            if lib is g:
                offset = line.line_locate(point)
                foot = line.line_interpolate(offset)
            else:
                offset = lib.line_locate_point(line, point)
                foot = lib.line_interpolate_point(line, offset)
            assert offset == pytest.approx(hit.offset)
            np.testing.assert_allclose([foot.x, foot.y], hit.position[:2], atol=1e-12)


def test_crop_offsets_preserve_visits_and_final_duplicate():
    wkt = "LINESTRING (-5 0,5 0,5 3,-5 3,-5 6,0 6,0 6)"
    window = "POLYGON ((-2 -1,2 -1,2 7,-2 7,-2 -1))"
    ring = s.get_coordinates(s.from_wkt(window))
    field = index([wkt])
    labels = fc.crop_labels(field, ring)[0]
    assert list(fc.crop(field, ring)[0]) == labels
    assert labels[-1][3:5] == (5, 1)
    spans = [(a, b) for _, _, a, _, _, b in labels]
    np.testing.assert_allclose(spans, [(3, 7), (16, 20), (29, 31)], atol=1e-12)
    for lib in (n, s, g):
        line, poly = map(lib.from_wkt, (wkt, window))
        pieces = parts(lib, lib.intersection(line, poly))
        assert len(pieces) == len(spans)
        interpolate = line.line_interpolate if lib is g else line.interpolate
        for piece, (a, b) in zip(pieces, spans):
            start, end = interpolate(a), interpolate(b)
            check_coords(lib, piece, [[start.x, start.y], [end.x, end.y]])


def test_field_slice_local_and_source_offsets():
    route = fc.Polyline([[0, 0], [10, 0], [0, 0]], attributes={"t": [0, 20, 50]})
    visit = fc.PolylineSlice(route, (12, 18))
    field = fc.PolylineField([visit])
    (hit,) = field.nearest([6, 1], 1, k=1)
    assert hit.item is visit
    assert hit.offset == 2 and visit.to_source_offset(hit.offset) == 14
    assert visit.attribute_at("t", hit.offset) == 32
    ring = [[4, -1], [7, -1], [7, 1], [4, 1], [4, -1]]
    (label,) = field.crops(ring, no_geom=True)
    (chunk,) = field.crops(ring)
    assert label.geometry is None and label.offset_range == chunk.offset_range == (1, 4)
    for lib in (n, s, g):
        line = lib.from_wkt("LINESTRING (8 0,2 0)")
        point = lib.from_wkt("POINT (6 1)")
        offset = line.line_locate(point) if lib is g else line.project(point)
        assert offset == hit.offset
        (piece,) = parts(
            lib,
            lib.intersection(line, lib.from_wkt("POLYGON ((4 -1,7 -1,7 1,4 1,4 -1))")),
        )
        check_coords(lib, piece, chunk.geometry[:, :2])


@pytest.mark.parametrize(
    "query,visits",
    [
        ("LINESTRING (-3 0,1 0,-2 0)", [3, 5]),
        ("LINESTRING (-3 0,0 0,1 0)", [3]),
    ],
)
def test_route_visits_and_set_intersection(query, visits):
    wkt = "LINESTRING (0 -2,0 2)"
    line = s.get_coordinates(s.from_wkt(wkt))
    crossing = fc.PolylineField([line])
    path = s.get_coordinates(s.from_wkt(query))
    for no_geom in (True, False):
        hits = crossing.intersections(path, no_geom=no_geom)
        assert [hit.query_offset for hit in hits] == visits
        for hit in hits:
            assert hit.item is line and hit.offset == 2
            if no_geom:
                assert hit.geometry is None
            else:
                np.testing.assert_array_equal(hit.geometry, (0, 0, 0))
    # Geometry overlay returns a set of XY locations, independent of visits.
    for lib in (n, s, g):
        a, b = map(lib.from_wkt, (wkt, query))
        for result in (lib.intersection(a, b), lib.intersection(b, a)):
            assert isinstance(result, lib.Point)
            assert (result.x, result.y) == (0, 0)
