"""Packed and mutable rectangle trees and Geobuf feature indexes."""

import csv
import sys
from functools import partial
from itertools import chain
from statistics import median
from timeit import Timer

import geoindex_rs
import numpy as np
import rstar_python
from geoindex_rs import rtree

import notshapely as ns
from notshapely.extras import Flatbush, RBush


def measure(name, n, lib, fn, inputs=None):
    if inputs is None:
        timer, units = Timer(fn), 1
    else:

        def run():
            for args in inputs:
                fn(*args)

        timer, units = Timer(run), len(inputs)
    number = max(1, min(1000, int(0.003 / max(timer.timeit(1), 1e-9))))
    t = median(timer.repeat(7, number)) * 1e6 / (units * number)
    writer.writerow([name, n, lib.__name__, round(t, 4)])


def packed(data):
    builder = rtree.RTreeBuilder(len(data))
    builder.add(data)
    return builder.finish()


def rstar(lo, hi):
    tree = rstar_python.BBoxRTree(2)
    tree.bulk_load(lo, hi)
    return tree


def scalar_batch(tree, windows):
    # Reproduce the same two intp arrays on a build with only scalar search.
    rows = [tree.search(q) for q in windows]
    offsets = np.cumsum([0, *map(len, rows)], dtype=np.intp)
    return np.fromiter(chain.from_iterable(rows), np.intp, offsets[-1]), offsets


def geobuf(xy, probes):
    # Integer coordinates make the encoded geometry exact. Keep feature rows
    # in random order so index writers see the same unsorted source.
    n = len(xy)
    scale = 1_000_000
    points = np.floor(xy * scale)
    data = ns.FeatureCollection(
        [ns.Feature(ns.Point(x, y), {}) for x, y in points]
    ).to_geobuf(precision=0)
    packed = ns.GeobufIndex.indexing_bytes(data)
    tree = ns.GeobufIndex()
    tree.init(packed)
    measure("geobuf.build", n, ns, lambda: ns.GeobufIndex.indexing_bytes(data))
    measure("geobuf.open", n, ns, lambda: ns.GeobufIndex().init(packed))
    for width in [0.01, 0.1, 1.0]:
        starts = np.floor(np.asarray(probes) * (1 - width) * scale)
        if width == 1.0:
            starts = starts[:1]
        windows = [(a.tolist(), (a + width * scale).tolist()) for a in starts]
        for a, b in windows:
            inside = ((points >= a) & (points <= b)).all(axis=1)
            assert tree.query(a, b) == set(np.flatnonzero(inside).tolist())
        measure(f"geobuf.query.{width}", n, ns, tree.query, windows)


def compare(data, probes, outlier=False):
    n = len(data)
    prefix = "outlier" if outlier else "flat"
    lo, hi = data[:, :2].copy(), data[:, 2:].copy()
    flat = Flatbush.load(data)
    geo = packed(data)
    star = rstar(lo, hi)
    assert len(flat) == geo.metadata.num_items == len(star) == n
    measure(f"{prefix}.build", n, ns, lambda: Flatbush.load(data))
    measure(f"{prefix}.build", n, geoindex_rs, lambda: packed(data))
    measure(f"{prefix}.build", n, rstar_python, lambda: rstar(lo, hi))

    for width in [0.01] if outlier else [0.01, 0.5]:
        anchors = probes[:32] if width < 0.5 else probes[:8]
        windows = [(x, y, x + width, y + width) for x, y in anchors]
        split = [(q[:2], q[2:]) for q in windows]

        search = partial(rtree.search, geo)

        for q, (a, b) in zip(windows, split):
            ids = np.flatnonzero(((lo <= b) & (hi >= a)).all(axis=1)).tolist()
            assert sorted(flat.search(*q)) == ids
            assert sorted(search(*q).to_pylist()) == ids
            assert sorted(star.intersection(a, b)) == ids
        name = f"{prefix}.search.{width}"
        measure(name, n, ns, flat.search, windows)
        measure(name, n, geoindex_rs, search, windows)
        measure(name, n, rstar_python, star.intersection, split)

    if not outlier:
        search_batch = getattr(flat, "search_batch", partial(scalar_batch, flat))
        starts = np.random.default_rng(52).random((1024, 2))
        for count, width in [(32, 0.01), (1024, 0.01), (8, 0.5)]:
            low = starts[:count]
            high = low + width
            batch = np.column_stack((low, high))
            ids, offsets = search_batch(batch)
            other, positions = star.intersection_batch(low, high)
            np.testing.assert_array_equal(offsets, positions)
            for i, j, (x, y, u, v) in zip(offsets, offsets[1:], batch):
                hits = (
                    (lo[:, 0] <= u)
                    & (lo[:, 1] <= v)
                    & (hi[:, 0] >= x)
                    & (hi[:, 1] >= y)
                )
                expected = np.flatnonzero(hits)
                np.testing.assert_array_equal(np.sort(ids[i:j]), expected)
                np.testing.assert_array_equal(np.sort(other[i:j]), expected)
            name = f"flat.batch.{count}.{width}"
            measure(name, n, ns, lambda: search_batch(batch))
            measure(name, n, rstar_python, lambda: star.intersection_batch(low, high))

    def neighbors(x, y, k):
        return rtree.neighbors(geo, x, y, max_results=k)

    limits = [5] if outlier else [1, 5, 50]
    for x, y in probes:
        d = np.maximum(np.maximum(lo - (x, y), (x, y) - hi), 0)
        distances = np.hypot(*d.T)
        nearest = np.argsort(distances, kind="stable")
        for k in limits:
            assert flat.neighbors(x, y, k) == nearest[:k].tolist()
            ids = neighbors(x, y, k).to_pylist()
            assert len(set(ids)) == k
            np.testing.assert_array_equal(distances[ids], distances[nearest[:k]])
    for k in limits:
        queries = [(x, y, k) for x, y in probes]
        name = f"{prefix}.nearest.{k}"
        measure(name, n, ns, flat.neighbors, queries)
        measure(name, n, geoindex_rs, neighbors, queries)
    if outlier:
        return
    saved = flat.data
    assert len(saved) == len(bytes(geo))
    assert Flatbush.from_bytes(saved).data == saved
    measure("flat.to_bytes", n, ns, lambda: flat.data)
    measure("flat.to_bytes", n, geoindex_rs, lambda: bytes(geo))
    measure("flat.from_bytes", n, ns, lambda: Flatbush.from_bytes(saved))

    # RBush retains the original objects. Give both mutable trees Python lists.
    rows = data.tolist()
    lower, upper = lo.tolist(), hi.tolist()
    measure("mutable.load", n, ns, lambda: RBush().load(rows))
    measure("mutable.load", n, rstar_python, lambda: rstar(lower, upper))
    tree = RBush().load(rows)
    ids = {id(row): i for i, row in enumerate(rows)}
    windows = [(x, y, x + 0.01, y + 0.01) for x, y in probes]
    split = [(q[:2], q[2:]) for q in windows]
    for q, (a, b) in zip(windows, split):
        actual = sorted(ids[id(row)] for row in tree.search(*q))
        assert actual == sorted(star.intersection(a, b))
    measure("mutable.search.0.01", n, ns, tree.search, windows)
    measure("mutable.search.0.01", n, rstar_python, star.intersection, split)


if __name__ == "__main__":
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["operation", "size", "library", "median_us"])
    for size in [1024, 100_000]:
        rng = np.random.default_rng(51)
        xy = rng.random((size, 2))
        boxes = np.column_stack((xy, xy + rng.uniform(0, 0.003, xy.shape)))
        queries = np.random.default_rng(52).random((32, 2)).tolist()
        compare(boxes, queries)
        boxes[-1] += 1e8
        compare(boxes, queries, outlier=True)
        geobuf(xy, queries)
