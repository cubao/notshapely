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
