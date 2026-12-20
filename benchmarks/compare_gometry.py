"""Run make benchmark_gometry. Output CSV on stdout, peak RSS on stderr."""

import csv
import resource
import sys
from statistics import median
from timeit import Timer

import gometry as g
import numpy as np
import notshapely as n
import polyline_rs as r
import shapely as s


def measure(label, size, lib, fn, setup=None):
    timer = Timer(fn, setup or (lambda: None))
    count = (
        1 if setup else max(1, min(5000, int(0.002 / max(timer.timeit(3) / 3, 1e-9))))
    )
    times = [x * 1e6 / count for x in timer.repeat(7, count)]
    mid = median(times)
    writer.writerow(
        [
            label,
            size,
            lib.__name__,
            count,
            round(mid, 4),
            round(min(times), 4),
            round(max(times), 4),
            round(1e6 / mid, 2),
        ]
    )


def scalar(lib, size):
    t = np.arange(size) * 2 * np.pi / size
    xy = np.column_stack([np.cos(t), np.sin(t)])
    data = s.Polygon(xy).wkb
    p = lib.from_wkb(data)
    for name, expected in [
        ("area", size * np.sin(2 * np.pi / size) / 2),
        ("length", 2 * size * np.sin(np.pi / size)),
        ("bounds", (-1, -1, 1, 1)),
    ]:

        def fn(name=name):
            return getattr(p, name)

        np.testing.assert_allclose(fn(), expected)
        measure(name, size, lib, fn)

    def reset():
        nonlocal p
        p = lib.from_wkb(data)

    for field in ("area", "length", "bounds"):
        measure(field + ".first", size, lib, lambda: getattr(p, field), reset)
    for key, wkt in [
        ("inside", "0 0"),
        ("edge", "1 0"),
        ("outside", "2 2"),
        ("corner", "0.9 0.9"),
    ]:
        q = lib.from_wkt(f"POINT ({wkt})")

        def contains():
            return lib.contains(p, q)

        assert contains() == (key == "inside")
        measure("contains." + key, size, lib, contains)
    measure("from_wkb", size, lib, lambda: lib.from_wkb(data))
    for fmt in ["wkb", "wkt", "geojson"]:
        encode = (
            getattr(p, "to_" + fmt)
            if lib is g
            else lambda fmt=fmt: getattr(lib, "to_" + fmt)(p)
        )
        payload = encode()

        def decode():
            return getattr(lib, "from_" + fmt)(
                payload, **({"crs": None} if lib is g and fmt == "geojson" else {})
            )

        np.testing.assert_allclose(decode().area, p.area, atol=1e-5)
        measure("to_" + fmt, size, lib, encode)
        if fmt != "wkb":
            measure("from_" + fmt, size, lib, decode)


def shared_text(lib, size):
    # Reuse identical text across implementations regardless of output defaults.
    t = np.arange(size) * 2 * np.pi / size
    polygon = s.Polygon(np.column_stack([np.cos(t), np.sin(t)]))
    wkt = s.to_wkt(polygon, rounding_precision=15)
    geojson = s.to_geojson(polygon)
    options = {"crs": None} if lib is g else {}

    def read_wkt():
        return lib.from_wkt(wkt)

    def read_geojson():
        return lib.from_geojson(geojson, **options)

    for name, read in [("from_wkt", read_wkt), ("from_geojson", read_geojson)]:
        np.testing.assert_allclose(read().area, polygon.area, rtol=1e-12)
        measure("shared." + name, size, lib, read)
    if lib is n:
        # A leading foreign member selects the ordered JSON DOM reader.
        ordered = '{"tag":0.125,' + geojson[1:]

        def read_ordered():
            return n.GeoJSON().from_json(ordered)

        obj = read_ordered()
        assert obj.custom_properties()["tag"] == 0.125
        np.testing.assert_allclose(obj.area, polygon.area, rtol=1e-12)
        measure("ordered.from_json", size, n, read_ordered)


def line(lib, size):
    pts = [(i * 0.001, 0.0) for i in range(size)]
    data = s.LineString(pts).wkb

    def reset():
        nonlocal obj
        obj = lib.from_wkb(data)

    obj = None
    reset()
    d = (size - 1) * 0.0008
    q = lib.from_wkt(f"POINT ({d} 1)")

    def locate():
        return obj.line_locate(q) if lib is g else lib.line_locate_point(obj, q)

    def interp():
        return (
            obj.line_interpolate(d) if lib is g else lib.line_interpolate_point(obj, d)
        )

    np.testing.assert_allclose([locate(), interp().x], [d, d])
    for label, fn in [("locate", locate), ("interpolate", interp)]:
        measure(label + ".first", size, lib, fn, reset)
        if label == "locate":
            measure("locate.second", size, lib, fn, lambda: (reset(), locate()))
        measure(label, size, lib, fn)
    if lib is g or (lib is n and hasattr(n, "from_polyline")):
        payload = r.encode(pts)
        assert obj.to_polyline() == payload
        result = lib.from_polyline(payload)
        np.testing.assert_allclose(
            result.coords if lib is g else n.get_coordinates(result), pts, atol=1e-10
        )
        measure("encode", size, lib, obj.to_polyline)
        measure("decode", size, lib, lambda: lib.from_polyline(payload))
        if lib is g:
            np.testing.assert_allclose(r.decode(payload), pts, atol=1e-10)
            measure("encode", size, r, lambda: r.encode(pts))
            measure("decode", size, r, lambda: r.decode(payload))


def route(lib, size):
    # Older notshapely baselines and Shapely have no polyline codec.
    if not hasattr(lib, "from_polyline"):
        return
    steps = np.random.default_rng(42).integers(-100, 101, size=(size, 3))
    xyz = steps.cumsum(axis=0) / np.array([1e6, 1e6, 100])
    xy = xyz[:, :2]
    line = lib.from_wkb(s.LineString(xy).wkb)
    payload = line.to_polyline(precision=6)
    assert payload == r.encode(xy.tolist(), precision=6)
    decoded = lib.from_polyline(payload, precision=6)
    np.testing.assert_array_equal(
        decoded.coords if lib is g else n.get_coordinates(decoded), xy
    )
    measure("route.encode", size, lib, lambda: line.to_polyline(precision=6))
    measure("route.decode", size, lib, lambda: lib.from_polyline(payload, precision=6))
    if size == 65536:
        # Exercise the one-group case and the two/three-group transition
        # separately from the mixed one/two-group trajectory above.
        for name, step in [("short", 8), ("jumps", 1024)]:
            rng = np.random.default_rng(45)
            coords = rng.integers(-step, step + 1, size=(size, 2)).cumsum(0) / 1e6
            path = lib.from_wkb(s.LineString(coords).wkb)
            assert path.to_polyline(precision=6) == r.encode(
                coords.tolist(), precision=6
            )
            measure(
                "route.encode." + name,
                size,
                lib,
                lambda: path.to_polyline(precision=6),
            )
    if lib is g:
        points = xy.tolist()
        # polyline-rs multiplies by 1e-6 instead of dividing by 1e6.
        np.testing.assert_array_max_ulp(r.decode(payload, precision=6), xy, maxulp=1)
        measure("route.encode", size, r, lambda: r.encode(points, precision=6))
        measure("route.decode", size, r, lambda: r.decode(payload, precision=6))
    else:
        line3 = n.from_wkb(s.LineString(xyz).wkb)
        opts = dict(precision=6, z_precision=2)
        encoded = line3.to_polyline(**opts)
        np.testing.assert_array_equal(n.from_polyline(encoded, **opts).as_numpy(), xyz)
        measure("route.encode_xyz", size, n, lambda: line3.to_polyline(**opts))
        measure("route.decode_xyz", size, n, lambda: n.from_polyline(encoded, **opts))


def batch(lib, size):
    xy = np.random.default_rng(42).random((size, 2))
    q = lib.from_wkt("POINT (0 0)")
    a = lib.points(xy)

    def dist():
        return lib.distance(a, q)

    expected = np.linalg.norm(xy, axis=1)
    np.testing.assert_allclose(dist(), expected)
    measure("points", size, lib, lambda: lib.points(xy))
    measure("distance", size, lib, dist)
    measure("points+distance", size, lib, lambda: lib.distance(lib.points(xy), q))
    for field, expected_values in [
        ("bounds", np.column_stack([xy, xy])),
        ("is_empty", np.zeros(size, dtype=bool)),
    ]:

        def values(field=field):
            return getattr(a, field) if lib is g else getattr(lib, field)(a)

        np.testing.assert_array_equal(values(), expected_values)
        measure("points." + field, size, lib, values)
    if size <= 10000:

        def loop():
            return [lib.distance(x, q) for x in a]

        np.testing.assert_allclose(loop(), expected)
        measure("loop", size, lib, loop)
    if size < 1000:
        return
    for label, limit in [
        ("scalar", 0.9),
        ("array", np.linspace(0, 1, size)),
    ]:

        def within():
            return lib.dwithin(a, q, limit)

        np.testing.assert_array_equal(within(), expected <= limit)
        measure("dwithin." + label, size, lib, within)
    cls = g.SpatialIndex if lib is g else lib.STRtree
    tree = cls(a)
    measure("build", size, lib, lambda: cls(a))
    assert np.asarray(tree.nearest(q)).item() == expected.argmin()
    measure("nearest", size, lib, lambda: tree.nearest(q))
    for end in [0.01, 0.1, 0.9]:
        box = lib.from_wkt(f"POLYGON ((0 0,{end} 0,{end} {end},0 {end},0 0))")
        for exact in [False, True]:

            def query():
                if lib is g:
                    return tree.query(box) if exact else tree.candidates(box)
                return (
                    tree.query(box, predicate="intersects")
                    if exact
                    else tree.query(box)
                )

            np.testing.assert_array_equal(
                np.sort(query()), np.flatnonzero((xy <= end).all(axis=1))
            )
            measure(f"{'query' if exact else 'bbox'}.{end}", size, lib, query)

    # Uniform query points, independent of the indexed points. Verify all
    # results against a brute force scan outside the measured region.
    probes = np.random.default_rng(43).random((128, 2))
    queries = lib.points(probes)

    def nearest_batch():
        return tree.nearest(queries)

    ids = np.asarray(nearest_batch()).reshape(-1)
    expected_ids = [np.argmin(np.square(xy - p).sum(axis=1)) for p in probes]
    np.testing.assert_array_equal(ids, expected_ids)
    measure("nearest.128", size, lib, nearest_batch)

    # Scale the cutoff with the expected point spacing. Some probes should
    # have no neighbor within range at every measured size.
    cutoff = 0.45 / np.sqrt(size)

    def bounded():
        if lib is g:
            return tree.nearest(
                queries, max_distance=cutoff, ties=True, return_distance=True
            )
        return tree.query_nearest(queries, max_distance=cutoff, return_distance=True)

    pairs, ds = bounded()
    if lib is g:
        pairs = pairs.to_pairs()
    distances = np.hypot(*(xy[expected_ids] - probes).T)
    keep = np.flatnonzero(distances <= cutoff)
    assert 0 < len(keep) < len(probes)
    np.testing.assert_array_equal(pairs, [keep, ids[keep]])
    np.testing.assert_allclose(ds, distances[keep])
    measure("nearest.bounded.128", size, lib, bounded)

    for label, radius in [("query.dwithin.small", 0.01), ("query.dwithin", 0.9)]:

        def radial():
            return tree.query(q, predicate="dwithin", distance=radius)

        np.testing.assert_array_equal(
            np.sort(radial()), np.flatnonzero(expected <= radius)
        )
        measure(label, size, lib, radial)
    x, y = xy.T
    unit = ((xy > 0) & (xy < 1)).all(axis=1)
    for label, text, inside in [
        (
            "hole",
            "POLYGON ((0 0,1 0,1 1,0 1,0 0),(0.2 0.2,0.2 0.8,0.8 0.8,0.8 0.2,0.2 0.2))",
            unit & ~((xy >= 0.2) & (xy <= 0.8)).all(axis=1),
        ),
        ("triangle", "POLYGON ((0 0,1 0,0 1,0 0))", unit & (x + y < 1)),
        (
            "concave",
            "POLYGON ((0 0,1 0,1 1,0.6 1,0.6 0.3,0.4 0.3,0.4 1,0 1,0 0))",
            unit & ((x < 0.4) | (x > 0.6) | (y < 0.3)),
        ),
    ]:
        polygon = lib.from_wkt(text)

        def contains():
            return tree.query(polygon, predicate="contains")

        np.testing.assert_array_equal(np.sort(contains()), np.flatnonzero(inside))
        measure("query." + label, size, lib, contains)

    if size == 100000:
        # A fresh polygon outside the index should require bounds only.
        theta = np.arange(65536) * (2 * np.pi / 65536)
        data = s.Polygon(np.column_stack([4 + np.cos(theta), np.sin(theta)])).wkb
        outside = None

        def reset():
            nonlocal outside
            outside = lib.from_wkb(data)

        def disjoint():
            return tree.query(outside, predicate="intersects")

        reset()
        assert len(disjoint()) == 0
        measure("query.disjoint.first", size, lib, disjoint, reset)

        # Request a separate container in input order. Only notshapely also
        # needs to provide independent, mutable geometry objects.
        def snapshot():
            if lib is g:
                return list(tree.values())
            if lib is s:
                return tree.geometries.copy()
            return tree.geometries

        items = snapshot()
        assert len(items) == len(xy)
        np.testing.assert_array_equal([(p.x, p.y) for p in items], xy)
        del items
        measure("tree.geometries", size, lib, snapshot)


def clustered(lib, size):
    # A remote outlier and four tight clusters exercise low-resolution
    # spatial sort keys. Query inside a cluster, not in the empty space.
    rng = np.random.default_rng(44)
    xy = rng.random((size, 2)) * 1e-4 + rng.integers(0, 2, (size, 2))
    xy[-1] = 1e10
    points = lib.points(xy)
    cls = g.SpatialIndex if lib is g else lib.STRtree
    tree = cls(points)
    q = lib.from_wkt("POINT (0.00003 0.00007)")
    expected = np.argmin(np.square(xy - [3e-5, 7e-5]).sum(axis=1))
    assert np.asarray(tree.nearest(q)).item() == expected
    measure("cluster.build", size, lib, lambda: cls(points))
    measure("cluster.nearest", size, lib, lambda: tree.nearest(q))


def binary_line(lib, size):
    xyz = np.random.default_rng(17).normal(size=(size, 3))
    ref = s.LineString(xyz)
    for order in (0, 1):
        data = s.to_wkb(ref, byte_order=order)
        obj = lib.from_wkb(data)
        np.testing.assert_array_equal(
            obj.coords if lib is g else lib.get_coordinates(obj, include_z=True),
            xyz,
        )
        measure(f"from_wkb.xyz.{order}", size, lib, lambda: lib.from_wkb(data))
        if order or lib is not g:

            def write():
                if lib is g:
                    return obj.to_wkb()
                return lib.to_wkb(obj) if order else lib.to_wkb(obj, byte_order=0)

            if not order:
                assert write() == data
            np.testing.assert_array_equal(
                s.get_coordinates(s.from_wkb(write()), include_z=True), xyz
            )
            measure("to_wkb.xyz" if order else "to_wkb.xyz.0", size, lib, write)


def binary_multipoint(lib, size):
    xy = np.random.default_rng(17).normal(size=(size, 2))
    data = s.MultiPoint(xy).wkb
    obj = lib.from_wkb(data)

    def write():
        return obj.to_wkb() if lib is g else lib.to_wkb(obj)

    assert write() == data
    measure("from_wkb.multipoint", size, lib, lambda: lib.from_wkb(data))
    measure("to_wkb.multipoint", size, lib, write)


def projection(lib, xy, label):
    size = len(xy)
    data = s.LineString(xy).wkb
    line = None

    def reset():
        nonlocal line
        line = lib.from_wkb(data)

    reset()
    ref = s.from_wkb(data)
    q = lib.from_wkt("POINT (1.25 0.1)")

    def locate():
        return line.line_locate(q) if lib is g else lib.line_locate_point(line, q)

    def interp():
        return (
            line.line_interpolate(0.8, normalized=True)
            if lib is g
            else lib.line_interpolate_point(line, 0.8, normalized=True)
        )

    np.testing.assert_allclose(
        [locate(), interp().x],
        [ref.project(s.Point(1.25, 0.1)), ref.interpolate(0.8, normalized=True).x],
    )
    measure(label + ".locate.first", size, lib, locate, reset)
    measure(label + ".locate.second", size, lib, locate, lambda: (reset(), locate()))
    measure(label + ".locate", size, lib, locate)
    measure(label + ".interpolate", size, lib, interp)


def bent(lib, size):
    x = np.arange(size) * 0.001
    projection(lib, np.column_stack([x, np.sin(x * 10)]), "bent")


def jumps(lib, size):
    # Consecutive segments have highly overlapping envelopes.
    projection(lib, np.random.default_rng(42).normal(size=(size, 2)), "jumps")


def overlay(lib, size):
    a, b = s.box(0, 0, 2, 2), s.box(1, 1, 3, 3)
    p, q = map(lib.from_wkt, [a.wkt, b.wkt])
    for name in ["intersection", "union", "difference", "symmetric_difference"]:
        op = getattr(lib, name)

        def run():
            return op(p, q)

        result = run()
        assert s.from_wkb(result.to_wkb() if lib is g else lib.to_wkb(result)).equals(
            getattr(s, name)(a, b)
        )
        measure(name, size, lib, run)


if __name__ == "__main__":
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(
        "operation size library repeats median_us min_us max_us calls_per_sec".split()
    )
    for test, sizes in [
        (overlay, [4]),
        (bent, [4096, 65536]),
        (jumps, [4096, 65536]),
        (scalar, [4, 64, 1024, 4096, 65536]),
        (shared_text, [4, 4096, 65536]),
        (line, [16, 256, 4096, 65536]),
        (batch, [1, 100, 1000, 10000, 100000]),
        (clustered, [10000, 100000]),
        (binary_line, [4096, 65536]),
        (binary_multipoint, [4096, 65536]),
        (route, [256, 4096, 65536]),
    ]:
        for size in sizes:
            for lib in (n, g, s):
                test(lib, size)
            sys.stdout.flush()
    print(
        "process maxrss (OS units)",
        resource.getrusage(resource.RUSAGE_SELF).ru_maxrss,
        file=sys.stderr,
    )
