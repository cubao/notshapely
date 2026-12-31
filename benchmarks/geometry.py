"""Run with make benchmark. Setup and cache invalidation are untimed."""

import csv
import statistics
import sys
import timeit
from importlib.metadata import version

import numpy as np
import shapely as sh

import notshapely as ns


def measure(fn, number=500, setup=lambda: None):
    runs = timeit.Timer(fn, setup=setup).repeat(7, number)
    return statistics.median(runs) * 1e6 / number


def record(name, size, value, lib=ns):
    writer.writerow([name, size, lib.__name__, round(value, 4)])


def run(vertices):
    angles = np.arange(vertices) * 2 * np.pi / vertices
    ring = np.column_stack([np.cos(angles), np.sin(angles)])
    ring = np.vstack([ring, ring[0]])
    p = ns.Polygon([ring])
    f = ns.Feature(p)
    q = ns.Point(0.2, 0.1)
    ref = sh.Polygon(ring)
    ref_q = sh.Point(0.2, 0.1)
    assert abs(p.area - ref.area) < 1e-9
    assert f.contains(q) == ref.contains(ref_q)
    # Same iteration overhead for cold and warm passes; keep objects alive.
    batch = []

    def reset():
        batch[:] = [ns.Polygon([ring]) for _ in range(64)]

    def areas():
        for item in batch:
            _ = item.area

    cold = measure(areas, 1, reset) / 64
    warm = measure(areas, 1) / 64
    record("area.cold", vertices, cold)
    record("area.warm", vertices, warm)
    for name, fn, oracle in [
        ("area", lambda: p.area, lambda: ref.area),
        ("length", lambda: p.length, lambda: ref.length),
        ("bounds", lambda: p.bounds, lambda: ref.bounds),
        ("centroid", lambda: p.centroid, lambda: ref.centroid),
        ("contains", lambda: p.contains(q), lambda: ref.contains(ref_q)),
        (
            "feature.contains",
            lambda: ns.contains(f, q),
            lambda: sh.contains(ref, ref_q),
        ),
        ("distance", lambda: p.distance(q), lambda: ref.distance(ref_q)),
    ]:
        record(name, vertices, measure(fn))
        record(name, vertices, measure(oracle), sh)


def compare_constructors(size):
    angles = np.arange(size) * (2 * np.pi / size)
    xy = np.column_stack([np.cos(angles), np.sin(angles)])
    for name in ("LineString", "LinearRing", "MultiPoint", "Polygon"):
        expected = sh.get_coordinates(getattr(sh, name)(xy))
        for lib in [ns, sh]:
            make = getattr(lib, name)
            np.testing.assert_array_equal(lib.get_coordinates(make(xy)), expected)
            record(name + ".array", size, measure(lambda: make(xy), 40), lib)


def compare_segments():
    size = 4096
    rng = np.random.default_rng(77)
    start = rng.normal(size=(size, 1, 2))
    tips = start + rng.uniform(-0.1, 0.1, (size, 1, 2))
    xy = np.concatenate([start, tips], axis=1)
    a = sh.to_wkt(sh.linestrings(xy), rounding_precision=-1)
    b = sh.to_wkt(sh.linestrings(xy + 0.2), rounding_precision=-1)
    x = np.arange(size)
    path = sh.to_wkt(
        sh.LineString(np.column_stack([x, np.sin(x / 12)])), rounding_precision=-1
    )
    probe = "LINESTRING (2391 4, 2445 8)"
    pairs = sh.distance(sh.from_wkt(a), sh.from_wkt(b))
    expected = sh.distance(sh.from_wkt(path), sh.from_wkt(probe))
    for lib in (ns, sh):
        left, right = lib.from_wkt(a), lib.from_wkt(b)
        line, edge = lib.from_wkt(path), lib.from_wkt(probe)
        np.testing.assert_allclose(lib.distance(left, right), pairs)
        np.testing.assert_allclose(line.distance(edge), expected)
        record(
            "segment.pairs", size, measure(lambda: lib.distance(left, right), 10), lib
        )
        record("segment.path", size, measure(lambda: line.distance(edge), 100), lib)


def compare_numeric_getters():
    # Distinct points expose dispatch costs even when the answer is zero.
    size = 16_384
    x = np.arange(size)
    texts = [f"POINT ({i} {-2 * i})" for i in range(size)]
    boxes = np.column_stack([x, -2 * x, x, -2 * x])[::-1]
    polygons = ["POLYGON EMPTY", "POLYGON ((0 0, 3 0, 3 3, 0 0))"] * 32
    empty = np.broadcast_to((np.arange(64) % 2 == 0)[:, None], (64, 256))
    for lib in (ns, sh):
        points = lib.from_wkt(texts)
        repeated = np.broadcast_to(lib.from_wkt(polygons)[:, None], empty.shape)
        for name, fn, values, expected in [
            ("area.points", lib.area, points, np.zeros(size)),
            ("length.points", lib.length, points, np.zeros(size)),
            ("bounds.reversed", lib.bounds, points[::-1], boxes),
            ("is_empty.broadcast", lib.is_empty, repeated, empty),
        ]:
            actual = fn(values)
            assert actual.shape == expected.shape
            np.testing.assert_array_equal(actual, expected)
            record(name, values.size, measure(lambda: fn(values), 20), lib)


def compare_batch():
    rng = np.random.default_rng(42)
    sites = rng.normal(size=(1024, 2))
    query = rng.normal(size=(128, 2))
    site_wkt = sh.to_wkt(sh.points(sites), rounding_precision=-1)
    query_wkt = sh.to_wkt(sh.points(query), rounding_precision=-1)
    left, right = ns.from_wkt(site_wkt), sh.from_wkt(site_wkt)
    a, b = ns.from_wkt(query_wkt), sh.from_wkt(query_wkt)
    payload = np.broadcast_to(sh.to_wkb(right)[::-1], (4, len(right)))
    for lib, items in [(ns, left), (sh, right)]:
        decoded = lib.from_wkb(payload)
        assert lib.equals(decoded, items[::-1]).all()
        assert (lib.get_num_coordinates(decoded) == 1).all()
        record(
            "from_wkb.broadcast",
            payload.size,
            measure(lambda: lib.from_wkb(payload), 10),
            lib,
        )
        record(
            "get_num_coordinates.batch",
            decoded.size,
            measure(lambda: lib.get_num_coordinates(decoded), 20),
            lib,
        )
        mixed = items.copy()
        mixed[::4] = None
        mixed[1::4] = 42
        layout = np.broadcast_to(mixed[::-1], (16, len(items)))
        expected = np.broadcast_to((np.arange(len(items)) % 4 != 1)[::-1], layout.shape)
        np.testing.assert_array_equal(lib.is_valid_input(layout), expected)
        record(
            "is_valid_input.broadcast",
            layout.size,
            measure(lambda: lib.is_valid_input(layout), 20),
            lib,
        )
        repeated = np.broadcast_to(items[:1], items.shape)
        assert lib.equals(lib.intersection_all(repeated), items[0])
        record(
            "intersection_all.repeated",
            len(items),
            measure(lambda: lib.intersection_all(repeated), 20),
            lib,
        )
        sparse = np.empty((len(items), 1), dtype=object)
        sparse[0, 0] = items[0]
        columns = np.broadcast_to(sparse[::-1], (len(items), 64))
        assert lib.equals(lib.union_all(columns, axis=0), items[0]).all()
        record(
            "union_all.axis",
            columns.size,
            measure(lambda: lib.union_all(columns, axis=0), 10),
            lib,
        )
    index, oracle = ns.STRtree(left), sh.STRtree(right)
    radii = np.linspace(0.02, 0.25, len(query))[::-1]
    pairs = oracle.query(b, "dwithin", radii)
    np.testing.assert_array_equal(
        index.query(a, "dwithin", radii), pairs[:, np.lexsort(pairs[::-1])]
    )
    ids, distances = index.query_nearest(a, return_distance=True)
    expected, reference = oracle.query_nearest(b, return_distance=True)
    np.testing.assert_array_equal(ids, expected)
    np.testing.assert_allclose(distances, reference)
    line, ref = ns.LineString(sites), sh.LineString(sites)
    feature = ns.Feature(line)
    data, wkb = feature.to_geobuf(), ref.wkb
    assert feature.from_geobuf(data).as_numpy().shape == (1024, 3)
    np.testing.assert_array_equal(index.nearest(a), oracle.nearest(b))
    np.testing.assert_allclose(ns.distance(left, a[0]), sh.distance(right, b[0]))
    for name, fn, other in [
        (
            "distance.batch",
            lambda: ns.distance(left, a[0]),
            lambda: sh.distance(right, b[0]),
        ),
        (
            "coords.batch",
            lambda: ns.get_coordinates(left),
            lambda: sh.get_coordinates(right),
        ),
        ("nearest.128", lambda: index.nearest(a), lambda: oracle.nearest(b)),
        (
            "tree.dwithin.128",
            lambda: index.query(a, "dwithin", radii),
            lambda: oracle.query(b, "dwithin", radii),
        ),
        (
            "tree.query_nearest.128",
            lambda: index.query_nearest(a, return_distance=True),
            lambda: oracle.query_nearest(b, return_distance=True),
        ),
        ("from_wkb", lambda: ns.from_wkb(wkb), lambda: sh.from_wkb(wkb)),
        ("to_wkb", lambda: ns.to_wkb(line), lambda: sh.to_wkb(ref)),
        ("buffer", lambda: ns.buffer(a[0], 1), lambda: sh.buffer(b[0], 1)),
        (
            "line_locate_point",
            lambda: ns.line_locate_point(line, a[0]),
            lambda: sh.line_locate_point(ref, b[0]),
        ),
    ]:
        record(name, len(sites), measure(fn, 20))
        record(name, len(sites), measure(other, 20), sh)
    record("from_geobuf", len(sites), measure(lambda: feature.from_geobuf(data), 50))


def linear_arrays(size):
    x = np.arange(size, dtype=float)
    path = sh.to_wkt(
        sh.LineString(np.column_stack([x, np.sin(x / 20)])), rounding_precision=-1
    )
    distances = np.linspace(0, size - 1, 128)
    queries = sh.to_wkt(
        sh.points(distances, np.cos(distances / 20)), rounding_precision=-1
    )
    line, ref = ns.from_wkt(path), sh.from_wkt(path)
    points, targets = ns.from_wkt(queries), sh.from_wkt(queries)
    scalar_only = version("notshapely") in {"0.4.1", "0.5.0"}
    for name, values, other, dtype in [
        ("line_locate_point", points, targets, float),
        ("line_interpolate_point", distances, distances, object),
    ]:
        fn, oracle = getattr(ns, name), getattr(sh, name)

        def batch():
            if scalar_only:
                return np.fromiter((fn(line, v) for v in values), dtype, len(values))
            return fn(line, values)

        actual, expected = batch(), oracle(ref, other)
        if dtype is object:
            actual = ns.get_coordinates(actual)
            expected = sh.get_coordinates(expected)
        np.testing.assert_allclose(actual, expected, atol=1e-10)
        record(name + ".128", size, measure(batch, 5))
        record(name + ".128", size, measure(lambda: oracle(ref, other), 5), sh)


def polygon_distances(size):
    # Twice as many outer edges as hole edges. Use separate WKT decoders
    # and include inside, boundary, hole, and exterior probes in one batch.
    def ring(count, scale):
        t = np.arange(count) * (2 * np.pi / count)
        r = scale * (1 + 0.15 * np.sin(5 * t))
        return np.column_stack((r * np.cos(t), r * np.sin(t)))

    text = sh.to_wkt(
        sh.Polygon(ring(size, 1), [ring(size // 2, 0.3)]), rounding_precision=-1
    )
    probes = np.random.default_rng(53).uniform(-1.3, 1.3, (128, 2))
    probes[:4] = [[0.5, 0], [1, 0], [0.1, 0.05], [1.2, 0.3]]
    points = sh.to_wkt(sh.points(probes), rounding_precision=-1)
    expected = sh.distance(sh.from_wkt(text), sh.from_wkt(points))
    for lib in [ns, sh]:
        polygon = lib.from_wkt(text)
        pts = lib.from_wkt(points)
        wkb = polygon.wkb
        np.testing.assert_allclose(lib.distance(polygon, pts), expected, atol=1e-13)
        np.testing.assert_array_equal(lib.dwithin(polygon, pts, 0.03), expected <= 0.03)

        def reset():
            nonlocal polygon
            polygon = lib.from_wkb(wkb)

        for label, i in [("inside", 0), ("hole", 2), ("outside", 3)]:
            point = pts[i]

            def distance():
                return polygon.distance(point)

            name = f"polygon.distance.{label}"
            record(name + ".first", size, measure(distance, 1, reset), lib)
            record(name, size, measure(distance, max(8, 50000 // size)), lib)
        for label, fn in [
            ("distance", lambda: lib.distance(polygon, pts)),
            ("dwithin", lambda: lib.dwithin(polygon, pts, 0.03)),
        ]:
            fn()
            record(f"polygon.{label}.128", size, measure(fn, max(1, 1024 // size)), lib)


def compare_ragged():
    # The same input texts feed both readers. Time only the array interface.
    cases = {
        "line": [
            "LINESTRING Z (" + ", ".join(f"{x} {y} {x + y}" for x in range(32)) + ")"
            for y in range(128)
        ],
        "multipolygon": [
            f"MULTIPOLYGON ((({x} 0, {x + 3} 0, {x} 3, {x} 0)), "
            f"(({x} 5, {x + 3} 5, {x} 8, {x} 5)))"
            for x in range(512)
        ],
    }
    for name, texts in cases.items():
        expected = sh.to_ragged_array(sh.from_wkt(texts))
        for lib in (ns, sh):
            items = lib.from_wkt(texts)
            data = lib.to_ragged_array(items)
            assert data[0] == expected[0] and len(data[2]) == len(expected[2])
            np.testing.assert_array_equal(data[1], expected[1])
            for actual, wanted in zip(data[2], expected[2]):
                np.testing.assert_array_equal(actual, wanted)
            assert lib.equals_identical(items, lib.from_ragged_array(*data)).all()
            size = len(data[1])
            record(
                f"ragged.{name}.encode",
                size,
                measure(lambda: lib.to_ragged_array(items), 10),
                lib,
            )
            record(
                f"ragged.{name}.decode",
                size,
                measure(lambda: lib.from_ragged_array(*data), 10),
                lib,
            )


def compare_frames():
    xyz = np.random.default_rng(42).normal(size=(64, 64, 3))
    positions = xyz.reshape(-1, 3)

    def build():
        return ns.FeatureCollection(
            [ns.Feature(ns.LineString(line), {"line": i}) for i, line in enumerate(xyz)]
        )

    fc = build()

    def encode(obj):
        return obj.to_geobuf(precision=3, only_xy=True)

    def reuse():
        return encode(fc.set_coordinates(positions))

    def rebuild():
        return encode(build())

    assert reuse() == rebuild()
    view = ns.Feature(ns.LineString(positions)).geometry()
    np.testing.assert_array_equal(view.as_numpy(), positions)
    np.testing.assert_array_equal(fc.as_numpy(), positions)
    lines = ns.linestrings(xyz)

    def indexed():
        return ns.get_coordinates(lines, include_z=True, return_index=True)

    coords, ids = indexed()
    np.testing.assert_array_equal(coords, positions)
    np.testing.assert_array_equal(ids, np.repeat(np.arange(64), 64))
    record("as_numpy.collection", len(positions), measure(fc.as_numpy, 100))
    record("as_numpy.view", len(positions), measure(lambda: view.as_numpy(), 100))
    record("coords.indexed", len(positions), measure(indexed, 100))
    record(
        "set_coordinates",
        len(positions),
        measure(lambda: fc.set_coordinates(positions), 100),
    )
    record("update + encode", len(positions), measure(reuse, 20))
    record("rebuild + encode", len(positions), measure(rebuild, 10))


if __name__ == "__main__":
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["operation", "size", "library", "median_us"])
    for size in (64, 1024, 4096):
        run(size)
    for size in (128, 4096, 65536):
        polygon_distances(size)
    for size in (8, 4096):
        compare_constructors(size)
    linear_arrays(1024)
    compare_numeric_getters()
    compare_batch()
    compare_segments()
    compare_frames()
    compare_ragged()
