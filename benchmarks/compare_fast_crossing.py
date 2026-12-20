"""XY segment, projection and crop comparisons. Run make benchmark_fast_crossing."""

import csv
import sys
from importlib.metadata import version
from statistics import median
from timeit import Timer

import fast_crossing as fc
import gometry as g
import numpy as np
import shapely as s

import notshapely as n


def measure(test, lib, count, size, hits, fn, setup=None):
    timer = Timer(fn, setup or (lambda: None))
    repeats = 1 if setup else max(1, min(5000, int(0.003 / max(timer.timeit(1), 1e-9))))
    times = [t * 1e6 / repeats for t in timer.repeat(7, repeats)]
    writer.writerow(
        [test, count, size, lib.__name__, hits, repeats]
        + [round(t, 4) for t in (median(times), min(times), max(times))]
    )


def roads(count, size):
    # Monotone x makes endpoint projection unambiguous even with many visits.
    rng = np.random.default_rng(31)
    x = np.linspace(0, 1024, size + 1)
    y = (np.arange(count)[:, None] + 0.5) * 1024 / count
    phase = rng.uniform(0, np.pi * 2, (count, 1))
    y = y + 123 * np.sin(x / 53 + phase) + 11 * np.cos(x / 13 + 2 * phase)
    return np.stack(np.broadcast_arrays(x, y), axis=-1)


CENTER = np.array([501.375, 493.625])


def windows():
    square = np.array([[-1, -1], [1, -1], [1, 1], [-1, 1], [-1, -1]])
    yield "small", CENTER + 8.25 * square
    yield "rotated", CENTER + (square * [33, 13]) @ [[0.8, -0.6], [0.6, 0.8]]
    notch = [
        [-74, -63],
        [74, -63],
        [74, 61],
        [19, 61],
        [19, -13],
        [-22, -13],
        [-22, 61],
        [-74, 61],
        [-74, -63],
    ]
    yield "concave", CENTER + notch
    yield "large", CENTER + 217.25 * square


def crossing(xy):
    index = fc.FastCrossing()
    for i, coords in enumerate(xy):
        index.add_polyline(coords, index=i)
    index.finish()
    return index


def geometry_array(lib, coords):
    return g.line_strings(coords) if lib is g else lib.linestrings(coords)


def build(lib, xy):
    if lib is fc:
        return None, crossing(xy)
    lines = geometry_array(lib, xy)
    cls = g.SpatialIndex if lib is g else lib.STRtree
    return lines, cls(lines)


def offsets(lib, lines, ids, clipped):
    # For simple lines the two endpoint positions recover each crop interval.
    if lib is s:
        parts, parent = s.get_parts(clipped, return_index=True)
        rows = ids[parent]
        src = lines[rows]
        a = s.line_locate_point(src, s.get_point(parts, 0))
        b = s.line_locate_point(src, s.get_point(parts, -1))
        return list(zip(rows, np.minimum(a, b), np.maximum(a, b)))
    if lib is g:
        parts = clipped.parts
        rows = np.repeat(ids, parts.counts)
        src = lines[rows]
        a = src.line_locate(parts.values.line_interpolate(0))
        b = src.line_locate(parts.values.line_interpolate(1, normalized=True))
        return list(zip(rows, np.minimum(a, b), np.maximum(a, b)))
    spans = []
    for i, obj in zip(ids, clipped):
        line = lines[i]
        parts = (obj,) if isinstance(obj, n.LineString) else obj.geoms
        for part in parts:
            a = line.project(n.get_point(part, 0))
            b = line.project(n.get_point(part, -1))
            spans.append((i, min(a, b), max(a, b)))
    return spans


def check_clip(lib, clipped, reference):
    if lib is fc:
        chunks = {i: [p[:, :2] for p in obj.values()] for i, obj in clipped.items()}
    else:
        ids, pieces = clipped
        wkb = (
            [p.to_wkb() for p in pieces]
            if lib is g
            else [lib.to_wkb(p) for p in pieces]
        )
        chunks = {
            i: [np.asarray(p.coords) for p in s.get_parts(item)]
            for i, item in zip(ids, s.from_wkb(wkb))
        }
    assert chunks.keys() == reference.keys()
    for i, parts in chunks.items():
        # All source lines run left to right. Overlay may reverse a part.
        ordered = [xy if xy[0, 0] < xy[-1, 0] else xy[::-1] for xy in parts]
        ordered.sort(key=lambda xy: xy[0, 0])
        assert len(ordered) == len(reference[i])
        for xy, ref in zip(ordered, reference[i]):
            np.testing.assert_allclose(xy, ref.coords, atol=1e-8, rtol=0)


def window_queries(lib, xy, lines, index, edges, truth):
    count, points, _ = xy.shape
    size = points - 1
    for name, ring in windows():
        polygon = s.Polygon(ring)
        bbox = np.asarray(polygon.bounds)
        if lib is fc:
            bush = index.bush()

            def boxes():
                return bush.search(bbox)

            def exact():
                return index.within(polygon=ring)

            def selected():
                return {i for i, _ in exact()}

            def clip():
                return fc.crop(index, ring)

            def labels():
                return fc.crop_labels(index, ring)

        else:
            window = lib.from_wkt(s.to_wkt(polygon, rounding_precision=-1))
            get = edges.candidates if lib is g else edges.query
            get_lines = index.candidates if lib is g else index.query

            def boxes():
                return get(window)

            def exact():
                return edges.query(window, predicate="intersects")

            def selected():
                return index.query(window, predicate="intersects")

            def clip():
                ids = selected()
                return ids, lib.intersection(lines[ids], window)

            def labels():
                return offsets(lib, lines, *clip())

            def line_boxes():
                return get_lines(window)

            np.testing.assert_array_equal(np.sort(line_boxes()), truth[name]["boxes"])
            measure(
                "line.bbox." + name, lib, count, size, len(line_boxes()), line_boxes
            )

        matches = exact()
        if lib is fc:
            matches = [i * size + j for i, j in matches]
        ref = truth[name]
        np.testing.assert_array_equal(np.sort(boxes()), ref["edges"])
        np.testing.assert_array_equal(np.sort(matches), ref["exact"])
        np.testing.assert_array_equal(sorted(selected()), sorted(ref["parts"]))
        check_clip(lib, clip(), ref["parts"])
        spans = labels()
        if lib is fc:
            spans = [(i, r[2], r[5]) for i, items in spans.items() for r in items]
        np.testing.assert_allclose(sorted(spans), ref["offsets"], atol=1e-8, rtol=0)
        if name == "small":
            # Fresh lines and index per repetition. Exclude construction.
            warm = lines, index

            def reset():
                nonlocal index, lines
                lines, index = build(lib, xy)

            reset()
            np.testing.assert_array_equal(sorted(selected()), sorted(ref["parts"]))
            measure(
                "line.intersects.first",
                lib,
                count,
                size,
                len(ref["parts"]),
                selected,
                reset,
            )

            def after_first():
                reset()
                selected()

            # A lazy index can move its construction cost to the next query.
            after_first()
            np.testing.assert_array_equal(sorted(selected()), sorted(ref["parts"]))
            measure(
                "line.intersects.second",
                lib,
                count,
                size,
                len(ref["parts"]),
                selected,
                after_first,
            )
            lines, index = warm
        for label, fn, hits in (
            ("segment.bbox", boxes, len(ref["edges"])),
            ("segment.intersects", exact, len(matches)),
            ("line.intersects", selected, len(ref["parts"])),
            ("crop", clip, len(spans)),
            ("crop.offsets", labels, len(spans)),
        ):
            measure(label + "." + name, lib, count, size, hits, fn)


def projections(lib, lines, index, ref, size, label="project"):
    point = s.Point(*CENTER)
    coords = np.array([*CENTER, 0.0])
    q = None if lib is fc else lib.from_wkt(point.wkt)
    distances = s.distance(ref, point)
    ranked = np.argsort(distances)
    for k in (1, 5, None):
        radius = 64.0
        expected = ranked[distances[ranked] <= radius][:k]
        expected_offsets = s.line_locate_point(ref[expected], point)
        expected_xy = s.get_coordinates(
            s.line_interpolate_point(ref[expected], expected_offsets)
        )

        def project():
            if lib is fc:
                return index.query(coords, radius, k=k)
            if lib is g and k is not None:
                ids, d = index.nearest(
                    q, k=k, max_distance=radius, return_distance=True
                )
            elif k == 1:
                ids, d = index.query_nearest(
                    q, max_distance=radius, return_distance=True, all_matches=False
                )
            else:
                ids = index.query(q, predicate="dwithin", distance=radius)
                d = lib.distance(lines[ids], q)
                order = np.argsort(d)[:k]
                ids, d = ids[order], d[order]
            chosen = lines[ids]
            if lib is g:
                loc = chosen.line_locate(q)
                feet = chosen.line_interpolate(loc)
            elif lib is s:
                loc = s.line_locate_point(chosen, q)
                feet = s.line_interpolate_point(chosen, loc)
            else:
                loc = [ln.project(q) for ln in chosen]
                feet = [ln.interpolate(t) for ln, t in zip(chosen, loc)]
            return ids, d, loc, feet

        result = project()
        if lib is fc:
            ids = [p.polyline_index for p in result]
            d = [p.distance for p in result]
            loc = [p.offset for p in result]
            xy = [p.position[:2] for p in result]
        else:
            ids, d, loc, feet = result
            xy = [[p.x, p.y] for p in feet]
        np.testing.assert_array_equal(ids, expected)
        np.testing.assert_allclose(d, distances[expected], atol=1e-9, rtol=0)
        np.testing.assert_allclose(loc, expected_offsets, atol=1e-8, rtol=0)
        np.testing.assert_allclose(xy, expected_xy, atol=1e-8, rtol=0)
        measure(label + "." + str(k or "all"), lib, len(ref), size, len(ids), project)


def moving_windows(lib, index, ref, size):
    # Use a different query at every step to avoid a single hot branch path.
    xy = np.random.default_rng(53).uniform(112, 912, (64, 2))
    rings = xy[:, None, :] + 8.25 * np.array(
        [[-1, -1], [1, -1], [1, 1], [-1, 1], [-1, -1]]
    )
    expected = [np.flatnonzero(s.intersects(ref, s.Polygon(r))) for r in rings]
    if lib is fc:

        def run():
            return [{i for i, _ in index.within(polygon=r)} for r in rings]
    else:
        boxes = [
            lib.from_wkt(s.to_wkt(s.Polygon(r), rounding_precision=-1)) for r in rings
        ]

        def run():
            return [index.query(b, predicate="intersects") for b in boxes]

    for rows, control in zip(run(), expected):
        np.testing.assert_array_equal(sorted(rows), control)
    measure("line.intersects.64", lib, len(ref), size, sum(map(len, expected)), run)


def segment_windows(segments, lo, hi):
    # Check the same sequence of translations at both road resolutions.
    shifts = np.random.default_rng(467).uniform(-360, 360, (48, 2))
    for name, ring in windows():
        if name not in ("small", "rotated"):
            continue
        rings = ring + shifts[:, None, :]
        polygons = s.polygons(rings)
        bounds = s.bounds(polygons)
        candidates, exact = [], []
        for polygon, (x, y, u, v) in zip(polygons, bounds):
            ids = np.flatnonzero(
                (lo[:, 0] <= u) & (lo[:, 1] <= v) & (hi[:, 0] >= x) & (hi[:, 1] >= y)
            )
            candidates.append(ids)
            exact.append(ids[s.intersects(segments[ids], polygon)])
        yield name, rings, bounds, candidates, exact


def moving_segments(lib, index, edges, count, size, cases):
    for name, rings, bounds, candidates, exact in cases:
        if lib is fc:
            bush = index.bush()

            def boxes():
                return [bush.search(b) for b in bounds]

            def hits():
                return [index.within(polygon=r) for r in rings]
        else:
            get = edges.candidates if lib is g else edges.query
            queries = [
                lib.from_wkt(s.to_wkt(s.Polygon(r), rounding_precision=-1))
                for r in rings
            ]

            def boxes():
                return [get(q) for q in queries]

            def hits():
                return [edges.query(q, predicate="intersects") for q in queries]

        for label, fn, expected in [
            ("bbox", boxes, candidates),
            ("intersects", hits, exact),
        ]:
            results = fn()
            assert len(results) == len(expected)
            for rows, control in zip(results, expected):
                if lib is fc and label == "intersects":
                    rows = [i * size + j for i, j in rows]
                np.testing.assert_array_equal(np.sort(rows), control)
            measure(
                f"segment.{label}.{name}.48",
                lib,
                count,
                size,
                sum(map(len, expected)),
                fn,
            )


def return_trips(count, size):
    # Each line passes the query, travels hundreds of segments away, and
    # passes it again on the way back. The second pass wins on every line.
    half = size // 2
    x = np.r_[np.linspace(0, 1024, half), np.linspace(1024, 0, size + 1 - half)]
    y = np.empty((count, size + 1))
    delta = (np.arange(count) + 0.5) / count
    y[:, :half] = CENTER[1] + 35 + (25 * delta)[:, None]
    y[:, half:] = CENTER[1] - (25 * delta)[:, None]
    xy = np.stack(np.broadcast_arrays(x, y), axis=-1)
    ref = s.linestrings(xy)
    for lib in (n, fc, s, g):
        lines, index = build(lib, xy)
        projections(lib, lines, index, ref, size, "return")


def compare(count, size):
    xy = roads(count, size)
    segments = np.stack((xy[:, :-1], xy[:, 1:]), axis=2).reshape(-1, 2, 2)
    ref = s.linestrings(xy)
    seg = s.linestrings(segments)
    lo, hi = segments.min(axis=1), segments.max(axis=1)
    moving = list(segment_windows(seg, lo, hi))
    truth = {}
    for name, ring in windows():
        poly = s.Polygon(ring)
        ids = np.flatnonzero(s.intersects(ref, poly))
        pieces = s.intersection(ref[ids], poly)
        b = poly.bounds
        truth[name] = dict(
            edges=np.flatnonzero(((lo <= b[2:]) & (hi >= b[:2])).all(axis=1)),
            exact=np.flatnonzero(s.intersects(seg, poly)),
            boxes=np.flatnonzero(s.intersects(s.envelope(ref), poly.envelope)),
            parts={
                i: sorted(s.get_parts(item), key=lambda p: p.bounds[0])
                for i, item in zip(ids, pieces)
            },
            offsets=sorted(offsets(s, ref, ids, pieces)),
        )
    for lib in (n, fc, s, g):
        print(f"{count} lines x {size} segments: {lib.__name__}", file=sys.stderr)
        lines, index = build(lib, xy)
        measure("line.build", lib, count, size, count, lambda: build(lib, xy))
        edges = None
        if lib is not fc:
            cls = g.SpatialIndex if lib is g else lib.STRtree
            measure(
                "line.construct",
                lib,
                count,
                size,
                count,
                lambda: geometry_array(lib, xy),
            )
            measure("line.index", lib, count, size, count, lambda: cls(lines))
            measure(
                "segment.build",
                lib,
                count,
                size,
                len(segments),
                lambda: cls(geometry_array(lib, segments)),
            )
            segment_lines = geometry_array(lib, segments)
            edges = cls(segment_lines)
            measure(
                "segment.index",
                lib,
                count,
                size,
                len(segments),
                lambda: cls(segment_lines),
            )

        window_queries(lib, xy, lines, index, edges, truth)
        moving_windows(lib, index, ref, size)
        moving_segments(lib, index, edges, count, size, moving)
        projections(lib, lines, index, ref, size)


if __name__ == "__main__":
    if fc.__version__ != "0.2.1":
        raise RuntimeError("This comparison requires fast-crossing 0.2.1")
    for name in ("notshapely", "fast-crossing", "shapely", "gometry", "numpy"):
        print(name, version(name), file=sys.stderr)
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(
        "operation lines segments_per_line library hits repeats median_us min_us max_us".split()
    )
    for count, size in [(256, 256), (64, 2048)]:
        compare(count, size)
    return_trips(64, 2048)
