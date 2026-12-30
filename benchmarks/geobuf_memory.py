"""Measure the working memory of file and in-memory Geobuf index builds."""

import resource
import subprocess
import sys
from pathlib import Path
from statistics import median
from tempfile import TemporaryDirectory
from timeit import repeat

import notshapely as ns

COUNT = 100_000


def peak_mib():
    divisor = 1024**2 if sys.platform == "darwin" else 1024
    return resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / divisor


def run(mode, directory):
    src = directory / "lines.pbf"
    dst = directory / "lines.idx"
    if mode == "prepare":
        line = ns.LineString([[10.25, 20.1, 5], [0, 4.125, 2], [2.234, 3.412, 1]])
        row = ns.Feature(line, {"label": "A", "x": 1, "meta": {"values": [1, 2, 3]}})
        src.write_bytes(ns.FeatureCollection([row] * COUNT).to_geobuf())
        return

    if mode == "file":

        def build():
            ns.GeobufIndex.indexing(src, dst)

    else:
        data = src.read_bytes()

        def build():
            return ns.GeobufIndex.indexing_bytes(data)

    initial = peak_mib()
    elapsed = median(repeat(build, number=1, repeat=5))
    delta = peak_mib() - initial
    print(f"{mode},{COUNT},{elapsed * 1000:.2f},{delta:.2f}")
    if mode == "memory":
        assert build() == dst.read_bytes()
    index = ns.GeobufIndex()
    assert index.mmap_init(dst, src)
    assert index.num_features == COUNT
    assert index.decode_feature(COUNT - 1).properties("label") == "A"


if __name__ == "__main__":
    if len(sys.argv) == 1:
        print("mode,features,median_ms,peak_increase_mib", flush=True)
        with TemporaryDirectory() as directory:
            for mode in ("prepare", "file", "memory"):
                subprocess.run([sys.executable, __file__, mode, directory], check=True)
    else:
        run(sys.argv[1], Path(sys.argv[2]))
