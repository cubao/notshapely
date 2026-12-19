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
    cls = g.SpatialIndex if lib is g else lib.STRtree
    tree = cls(a)
    measure("build", size, lib, lambda: cls(a))
    assert np.asarray(tree.nearest(q)).item() == expected.argmin()
    measure("nearest", size, lib, lambda: tree.nearest(q))
    for end in [0.01, 0.9]:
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
