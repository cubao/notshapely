import numpy as np
import pytest
import shapely as sh
from shapely.geometry import shape
import notshapely as ns

shapes = [
    ns.Point(0, 0),
    ns.Point(0.5, 0.5),
    ns.LineString([(-1, 0.5), (2, 0.5)]),
    ns.LineString([(0, 0), (1, 1)]),
    ns.box(0, 0, 1, 1),
    ns.box(1, 0, 2, 1),
    ns.Point(),
]


@pytest.mark.parametrize("a", shapes)
@pytest.mark.parametrize("b", shapes)
def test_relation(a, b):
    f = ns.Feature(a)
    for k in [
        "relate",
        "touches",
        "overlaps",
        "crosses",
        "contains_properly",
        "equals_identical",
    ]:
        assert getattr(ns, k)(f, b) == getattr(sh, k)(shape(a), shape(b)), k
    assert ns.relate_pattern(f, b, "T********") == sh.relate_pattern(
        shape(a), shape(b), "T********"
    )
    assert ns.dwithin(a, b, 0.5) == sh.dwithin(shape(a), shape(b), 0.5)


@pytest.mark.parametrize("a", shapes)
@pytest.mark.parametrize("d", [-0.1, 0.25])
def test_buffer(a, d):
    result = ns.buffer(ns.Feature(a), d)
    oracle = sh.buffer(shape(a), d)
    assert result.area == pytest.approx(oracle.area, abs=1e-6)
    assert a.buffer(d).area == pytest.approx(shape(a).buffer(d).area, abs=1e-6)


def test_linear():
    line = ns.LineString([(0, 0, 0), (3, 4, 5), (9, 4, 8)])
    p = ns.Point(4, 6)
    for d in [-100, -0.35, 0, 0.2, 1, 4, 100]:
        for norm in [True, False]:
            expected = shape(line).interpolate(d, normalized=norm)
            np.testing.assert_allclose(
                line.interpolate(d, norm).as_numpy(), expected.coords
            )
            assert ns.line_locate_point(ns.Feature(line), p, norm) == pytest.approx(
                shape(line).project(shape(p), normalized=norm)
            )
    assert line.segmentize(1).length == pytest.approx(line.length)
    assert ns.get_num_points(line.segmentize(1)) == 12
    assert line.simplify(5).coordinates() == [[0, 0, 0], [9, 4, 8]]
    other = ns.LineString([(0, 0), (1, 2), (2, 2)])
    for k in ["hausdorff_distance", "frechet_distance"]:
        assert getattr(ns, k)(line, other) == pytest.approx(
            getattr(sh, k)(shape(line), shape(other))
        )
    assert ns.remove_repeated_points(
        ns.LineString([(0, 0), (0, 0), (1, 2)])
    ).coordinates() == [[0, 0], [1, 2]]


def test_simplify_uses_xyz_distance():
    line = ns.LineString([(0, 0, 0), (1, 0, 10), (2, 0, 0)])
    assert line.simplify(1, preserve_topology=False).coordinates() == [
        [0, 0, 0],
        [1, 0, 10],
        [2, 0, 0],
    ]

    flat = ns.LineString([(0, 0, 0), (1, 0, 0.5), (2, 0, 0)])
    assert flat.simplify(1, preserve_topology=False).coordinates() == [
        [0, 0, 0],
        [2, 0, 0],
    ]


def test_surface():
    p = ns.box(0, 0, 4, 4).difference(ns.box(1, 1, 3, 3))
    assert p.contains(p.representative_point())
    assert not ns.contains_xy(p, 0, 1)
    assert ns.intersects_xy(p, 0, 1)


@pytest.mark.parametrize("cap", ["round", "flat", "square"])
@pytest.mark.parametrize("join", ["round", "mitre", "bevel"])
def test_buffer_styles(cap, join):
    g = ns.LineString([(0, 0), (3, 0), (3, 4)])
    a = ns.buffer(g, 0.5, cap_style=cap, join_style=join)
    b = sh.buffer(shape(g), 0.5, cap_style=cap, join_style=join)
    assert a.area == pytest.approx(b.area, abs=1e-6)
    assert g.buffer(
        0.5,
        quad_segs=8,
        cap_style=ns.BufferCapStyle[cap],
        join_style=ns.BufferJoinStyle[join],
    ).area == pytest.approx(b.area, abs=1e-6)


def test_broadcast_buffer():
    line = ns.LineString([(0, 0), (2, 0)])
    out = ns.buffer(line, [1.0, -1.0], single_sided=True)
    assert out[0].bounds == (0, 0, 2, 1)
    assert out[1].bounds == (0, -1, 2, 0)
    assert ns.buffer(ns.Point(0, 0), 1, cap_style="square").area == 4
    assert ns.buffer(ns.Point(0, 0), 1, cap_style="flat").is_empty


@pytest.mark.parametrize("size", [127, 128, 129, 1025])
@pytest.mark.parametrize("kind", ["LINESTRING", "LINEARRING"])
def test_long_linear_reference(size, kind):
    coords = np.random.default_rng(127).normal(size=(size, 2)).cumsum(axis=0)
    coords[16:19] = coords[15]
    if kind == "LINEARRING":
        coords[-1] = coords[0]
    text = kind + " (" + ", ".join(f"{x} {y}" for x, y in coords) + ")"
    line, ref = ns.from_wkt(text), sh.from_wkt(text)
    feature = ns.Feature(line)
    points = ["POINT (1 2)", "POINT (-5 0)", "POINT (100 -200)"]
    for norm in [False, True]:
        # Compare the first scan and later indexed searches to the same oracle.
        for point in points * 2:
            q, expected = ns.from_wkt(point), sh.from_wkt(point)
            assert feature.project(q, norm) == pytest.approx(
                ref.project(expected, normalized=norm), abs=1e-10
            )
        for d in [-5000, -1, -0.25, 0, 0.15, 0.5, 1, 1.5, ref.length / 2, 5000]:
            result = ns.line_interpolate_point(feature, d, normalized=norm)
            np.testing.assert_allclose(
                result.as_numpy()[:, :2],
                ref.interpolate(d, normalized=norm).coords,
                atol=1e-10,
            )
    assert not ns.is_prepared(feature)
    ns.destroy_prepared(feature)
    assert feature.interpolate(0.5, True).distance(line.interpolate(0.5, True)) < 1e-10


def test_line_index_repeated_vertices_ties_and_setters():
    # The return path is one unit above the probe, the outward path one below.
    coords = [(x, 0) for x in range(151)] + [(x, 2) for x in range(150, -1, -1)]
    text = "LINESTRING (" + ", ".join(f"{x} {y}" for x, y in coords) + ")"
    f, ref = ns.Feature(ns.from_wkt(text)), sh.from_wkt(text)
    old = f.geometry()
    q = ns.Point(125, 1)
    for _ in range(3):
        assert f.project(q) == old.project(q) == ref.project(sh.Point(125, 1)) == 125
        np.testing.assert_array_equal(f.interpolate(125).as_numpy(), [[125, 0, 0]])
    f.set_coordinates(np.asarray(coords) + [100, 0])
    for _ in range(3):
        assert f.project(q) == 25
        assert f.interpolate(125).x == 225
        assert old.project(q) == 25
    with pytest.raises((TypeError, ValueError)):
        old.coordinates([[0, 1], [2, 1]])
    assert f.project(q) == 25
    zero = "LINESTRING (" + ",".join(["3 4"] * 200) + ")"
    for m in [ns, sh]:
        line = m.from_wkt(zero)
        for _ in range(2):
            assert line.project(m.Point(1, 1), normalized=True) == 0
            assert line.interpolate(0.5, normalized=True).x == 3
    empty = ns.from_wkt("LINESTRING EMPTY")
    assert empty.interpolate(2).is_empty and np.isnan(empty.project(q))


def test_indexed_interpolation_keeps_z():
    coords = [(i, 0, i * 2) for i in range(180)]
    text = "LINESTRING Z (" + ", ".join(f"{x} {y} {z}" for x, y, z in coords) + ")"
    line, ref = ns.from_wkt(text), sh.from_wkt(text)
    for d in [0, 16, 16.25, -1, 500]:
        np.testing.assert_allclose(
            line.interpolate(d).as_numpy(), ref.interpolate(d).coords
        )


def test_projection_overlapping_blocks_and_components():
    # All 16-segment boxes overlap. Revisiting the same point must not move
    # the projection onto a later lap when the cache is populated.
    lap = ["0 0", "10 0", "10 10", "0 10"]
    path = "LINESTRING (" + ",".join(lap * 100 + ["0 0"]) + ")"
    multi = "MULTILINESTRING ((0 0, 1 0), (100 0, 101 0))"
    for text in [path, multi]:
        line, oracle = ns.from_wkt(text), sh.from_wkt(text)
        for query in ["POINT (5 5)", "POINT (9 1)", "POINT (100.25 0)"] * 2:
            p, ref = ns.from_wkt(query), sh.from_wkt(query)
            assert line.project(p) == pytest.approx(oracle.project(ref))
            assert line.project(p, True) == pytest.approx(
                oracle.project(ref, normalized=True)
            )
        np.testing.assert_allclose(
            line.interpolate(1.5).as_numpy()[:, :2], oracle.interpolate(1.5).coords
        )


@pytest.mark.parametrize("scale", [1e-200, 1e200])
@pytest.mark.parametrize("size", [2, 129])
def test_projection_outside_squared_range(scale, size):
    # Squaring the segment length underflows or overflows, but the length,
    # normalized offset and interpolated position are all representable.
    line = ns.LineString([(i * scale, 0.0) for i in range(size)])
    x = (size - 1) * scale * 0.375
    probe = ns.Point(x, scale * 0.625)
    for _ in range(3):
        assert line.project(probe, normalized=True) == pytest.approx(0.375)
    assert line.interpolate(0.375, normalized=True).x / x == pytest.approx(1)


def test_projection_revisiting_segments():
    rng = np.random.default_rng(8433)
    # Reversals, zero-length steps and crossings on an integer grid.
    xy = np.round(rng.normal(size=(540, 2)).cumsum(axis=0))
    text = "LINESTRING (" + ",".join(f"{x} {y}" for x, y in xy) + ")"
    line, ref = ns.from_wkt(text), sh.from_wkt(text)
    for x, y in rng.normal(size=(32, 2)) * 4:
        wkt = f"POINT ({x} {y})"
        q, target = ns.from_wkt(wkt), sh.from_wkt(wkt)
        cold = ns.from_wkt(text).project(q)
        assert line.project(q) == pytest.approx(cold, abs=1e-12)
        # An exact tie can select a different visit to the same point.
        assert (
            ref.interpolate(cold).distance(ref.interpolate(ref.project(target))) < 1e-10
        )


@pytest.mark.parametrize("size", [127, 128, 129, 144, 145, 146])
def test_projection_block_extrema(size):
    # Both ends of each 16-segment block can be the only extremum. Check
    # initial scan, index construction and repeated queries on the same line.
    xy = np.column_stack((np.arange(size), np.zeros(size)))
    xy[::32, 1] = 100
    xy[16::32, 1] = -100
    xy[-1, 1] = 150
    text = "LINESTRING (" + ",".join(f"{x} {y}" for x, y in xy) + ")"
    line, ref = ns.from_wkt(text), sh.from_wkt(text)
    for query in [
        "POINT (16 -101)",
        "POINT (32 101)",
        f"POINT ({size - 1} 151)",
        "POINT (79.5 -54.2)",
    ] * 2:
        p, q = ns.from_wkt(query), sh.from_wkt(query)
        assert line.project(p) == pytest.approx(ref.project(q))
        assert line.project(p, True) == pytest.approx(ref.project(q, normalized=True))
