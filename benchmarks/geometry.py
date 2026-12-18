"""Run with make benchmark. Construction and cache invalidation are untimed."""

import statistics
import timeit

import numpy as np
import shapely as sh
import notshapely as ns


def measure(fn, number=500, setup=lambda: None):
    runs = timeit.Timer(fn, setup=setup).repeat(7, number)
    return statistics.median(runs) * 1e6 / number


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
    print(
        f"{vertices} vertices: area cold {cold:.3f} us, warm {warm:.3f} us, ratio {cold / warm:.2f}x"
    )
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
        print(f"{name:20} {measure(fn):10.3f} {measure(oracle):10.3f}")


if __name__ == "__main__":
    print(f"Median us/op       notshapely   shapely {sh.__version__}")
    for size in (64, 1024, 4096):
        run(size)


def compare_batch():
    rng = np.random.default_rng(42)
    sites = rng.normal(size=(1024, 2))
    query = rng.normal(size=(128, 2))
    left, right = ns.points(sites), sh.points(sites)
    a, b = ns.points(query), sh.points(query)
    index, oracle = ns.STRtree(left), sh.STRtree(right)
    line, ref = ns.LineString(sites), sh.LineString(sites)
    feature = ns.Feature(line)
    data, wkb = feature.to_geobuf(), ref.wkb
    assert feature.from_geobuf(data).as_numpy().shape == (1024, 3)
    np.testing.assert_array_equal(index.nearest(a), oracle.nearest(b))
    np.testing.assert_allclose(ns.distance(left, a[0]), sh.distance(right, b[0]))
    print("Batch median us/call, 1024 sites or 128 queries")
    for name, fn, other in [
        (
            "distance[1024]",
            lambda: ns.distance(left, a[0]),
            lambda: sh.distance(right, b[0]),
        ),
        (
            "coords[1024]",
            lambda: ns.get_coordinates(left),
            lambda: sh.get_coordinates(right),
        ),
        ("nearest[128]", lambda: index.nearest(a), lambda: oracle.nearest(b)),
        ("from_wkb", lambda: ns.from_wkb(wkb), lambda: sh.from_wkb(wkb)),
        ("to_wkb", lambda: ns.to_wkb(line), lambda: sh.to_wkb(ref)),
        ("buffer", lambda: ns.buffer(a[0], 1), lambda: sh.buffer(b[0], 1)),
        (
            "line_locate_point",
            lambda: ns.line_locate_point(line, a[0]),
            lambda: sh.line_locate_point(ref, b[0]),
        ),
    ]:
        print(f"{name:20} {measure(fn, 20):10.3f} {measure(other, 20):10.3f}")
    print(
        f"from_geobuf[1024] {measure(lambda: feature.from_geobuf(data), 50):10.3f} us"
    )


if __name__ == "__main__":
    compare_batch()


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
    print("64 lines x 64 points, median us/frame")
    print(f"set_coordinates {measure(lambda: fc.set_coordinates(positions), 100):.3f}")
    print(f"update + encode {measure(reuse, 20):.3f}")
    print(f"rebuild + encode {measure(rebuild, 10):.3f}")


if __name__ == "__main__":
    compare_frames()
