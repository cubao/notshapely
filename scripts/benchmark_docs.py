"""Measure the Python benchmarks and refresh the tables in docs/."""

import argparse
import csv
import io
import json
import math
import os
import platform
import subprocess
import sys
from pathlib import Path
from statistics import median

ROOT = Path(__file__).resolve().parents[1]
DOCS = ROOT / "docs"
DEFAULT_RUNS = 3
SUITES = {
    "geometry": ("geometry.py",),
    "extras": ("extras.py",),
    "spatial-indexes": ("compare_spatial.py",),
    "planar-performance": ("compare_gometry.py",),
    "line-performance": ("compare_fast_crossing.py",),
    "coordinate-transforms": ("coordinate_transforms.py", "--timings"),
}
LIBRARIES = {
    "notshapely": "notshapely",
    "baseline": "Baseline",
    "shapely": "Shapely",
    "gometry": "gometry",
    "geoindex_rs": "geoindex-rs",
    "rstar_python": "rstar-python",
    "polyline_rs": "polyline-rs",
    "fast_crossing": "fast-crossing",
    "pybind11_coordtransform": "pybind11-coordtransform",
}
BEGIN = "<!-- benchmark:begin -->"
END = "<!-- benchmark:end -->"


def run(python, *args):
    return subprocess.check_output(
        [python, *args],
        cwd=ROOT / "benchmarks",
        env={**os.environ, "RAYON_NUM_THREADS": "1"},
        text=True,
    )


def environment(python):
    packages = [
        "numpy",
        "mpmath",
        "arro3-core",
        *(k for k in LIBRARIES if k != "baseline"),
    ]
    return json.loads(
        run(
            python,
            "-c",
            f"""
import json, platform
from importlib.metadata import version
print(json.dumps({{
    "Python": platform.python_version(),
    **{{p.replace("_", "-"): version(p) for p in {packages!r}}}
}}))
""",
        )
    )


def measurements(suite, python, baseline):
    if suite == "geometry-memory":
        libraries = ["notshapely"] if baseline else ["notshapely", "shapely", "gometry"]
        for lib in libraries:
            output = run(python, "geometry_memory.py", lib, "--snapshot", "--csv")
            yield from csv.DictReader(io.StringIO(output))
    else:
        yield from csv.DictReader(io.StringIO(run(python, *SUITES[suite])))


def collect(suite, python, baseline):
    value = "peak_mib" if suite == "geometry-memory" else "median_us"
    results = {}
    for row in measurements(suite, python, baseline):
        lib = row["library"]
        if baseline and lib != "notshapely":
            continue
        key = tuple(row[k] for k in dimensions(suite)) + (lib,)
        number = float(row[value])
        if key in results or not math.isfinite(number) or number <= 0:
            raise ValueError(f"Duplicate or invalid measurement in {suite}: {row}")
        results[key] = number
    if not results:
        raise ValueError(f"No measurements for {suite}")
    return results


def dimensions(suite):
    if suite == "line-performance":
        return ["operation", "lines", "segments_per_line", "hits"]
    return ["operation", "size"]


def csv_text(headers, rows):
    output = io.StringIO()
    writer = csv.writer(output, lineterminator="\n")
    writer.writerow(headers)
    writer.writerows(rows)
    return output.getvalue()


def measure(suite, baseline, count=DEFAULT_RUNS):
    runs = []
    for i in range(count):
        order = [(sys.executable, False)]
        if baseline:
            order.append((baseline, True))
        if i % 2 == 0:
            order.reverse()
        result = {}
        for python, previous in order:
            print(f"{suite} {i + 1}/{count} ({python})", flush=True)
            values = collect(suite, python, previous)
            for (*case, lib), value in values.items():
                result[(*case, "baseline" if previous else lib)] = value
        if runs and result.keys() != runs[0].keys():
            raise ValueError(f"Inconsistent cases across processes in {suite}")
        if baseline:
            current = {k[:-1] for k in result if k[-1] == "notshapely"}
            previous_cases = {k[:-1] for k in result if k[-1] == "baseline"}
            if current != previous_cases:
                raise ValueError(f"Inconsistent baseline cases in {suite}")
        runs.append(result)

    unit = "mib" if suite == "geometry-memory" else "us"
    fields = [f"run_{i + 1}_{unit}" for i in range(count)]
    return csv_text(
        [*dimensions(suite), "library", *fields],
        ([*case, *(r[case] for r in runs)] for case in runs[0]),
    )


def benchmark(baseline, baseline_ref=None, count=DEFAULT_RUNS):
    if sys.platform not in ("darwin", "linux"):
        raise SystemExit("Benchmark collection requires Linux or macOS for peak RSS.")
    info = environment(sys.executable)
    if baseline:
        base = environment(baseline)
        if any(base[k] != v for k, v in info.items() if k != "notshapely"):
            raise SystemExit(
                f"Match Python and reference packages between environments: {info} vs {base}"
            )
        info["Baseline"] = base["notshapely"]
        if baseline_ref:
            info["Baseline revision"] = baseline_ref
    info["System"] = (
        f"{platform.system()} {platform.release()} ({platform.machine()})"
        if sys.platform == "linux"
        else f"macOS {platform.mac_ver()[0]} ({platform.machine()})"
    )
    info["Processes per case"] = count
    cpu = platform.processor()
    if sys.platform == "darwin":
        cpu = subprocess.check_output(
            ["sysctl", "-n", "machdep.cpu.brand_string"], text=True
        ).strip()
    elif Path("/proc/cpuinfo").exists():
        cpu = next(
            (
                line.split(":", 1)[1].strip()
                for line in Path("/proc/cpuinfo").read_text().splitlines()
                if line.startswith("model name")
            ),
            cpu,
        )
    info["CPU"] = cpu or platform.machine()
    files = {
        "benchmark-environment.csv": csv_text(["setting", "value"], info.items()),
        "coordinate-accuracy.csv": run(
            sys.executable, "coordinate_transforms.py", "--accuracy"
        ),
    }
    for suite in [*SUITES, "geometry-memory"]:
        files[suite + ".csv"] = measure(suite, baseline, count)
    return files


def table(headers, rows):
    def line(values):
        return "| " + " | ".join(values) + " |"

    return "\n".join(
        [line(headers), line(["---"] + ["---:"] * (len(headers) - 1)), *map(line, rows)]
    )


def number(x):
    return f"{x:.4f}" if x < 1 else f"{x:.2f}"


def timings(suite, data, info):
    dims = dimensions(suite)
    unit = "mib" if suite == "geometry-memory" else "us"
    cases = {}
    for row in csv.DictReader(io.StringIO(data)):
        key = tuple(row[k] for k in dims)
        values = cases.setdefault(key, {})
        lib = row["library"]
        runs = [
            float(row[f"run_{i + 1}_{unit}"])
            for i in range(int(info["Processes per case"]))
        ]
        if (
            lib not in LIBRARIES
            or lib in values
            or not all(math.isfinite(x) and x > 0 for x in runs)
        ):
            raise ValueError(f"Invalid row for {suite}: {row}")
        values[lib] = median(runs)
    if not cases:
        raise ValueError(f"Empty suite: {suite}")
    for key, values in cases.items():
        if "notshapely" not in values or ("baseline" in values) != ("Baseline" in info):
            raise ValueError(f"Missing or unexpected build for {suite}: {key}")

    libraries = [lib for lib in LIBRARIES if any(lib in row for row in cases.values())]
    headers = [d.replace("_", " ").capitalize() for d in dims]
    headers += [LIBRARIES[lib] for lib in libraries]
    if "Baseline" in info:
        headers.append("Baseline / current")
    rows = []
    largest = {}
    if suite == "planar-performance":
        for op, size in cases:
            largest[op] = max(largest.get(op, 0), int(size))
    for key, values in cases.items():
        if largest and int(key[1]) < largest[key[0]]:
            continue
        row = [f"`{key[0]}`", *(f"{int(d):,}" for d in key[1:])]
        row += [number(values[lib]) if lib in values else "—" for lib in libraries]
        if "Baseline" in info:
            row.append(f"{values['baseline'] / values['notshapely']:.2f}×")
        rows.append(row)
    label = "Peak RSS (MiB)" if unit == "mib" else "Time (µs)"
    result = f"{label} · [All {len(cases)} cases]({suite}.csv)\n\n" + table(
        headers, rows
    )
    if suite == "geometry":
        ratios = []
        for (op, size), values in cases.items():
            if op == "area.cold":
                warm = cases["area.warm", size]["notshapely"]
                ratios.append([f"{int(size):,}", f"{values['notshapely'] / warm:.2f}×"])
        result += "\n\n" + table(["Vertices", "notshapely area, cold / warm"], ratios)
    return result


def accuracy(data):
    rows = []
    for row in csv.DictReader(io.StringIO(data)):
        rows.append(
            [
                LIBRARIES[row["library"]],
                f"{int(row['forward_points']):,}",
                f"{float(row['max_deg']):.3g}",
                f"{float(row['max_ulp']):g}",
                f"{int(row['inverse_points']):,}",
                *(
                    f"{float(row[k]):.4g}"
                    for k in ("p50_m", "p95_m", "max_m", "inverse_max_deg")
                ),
            ]
        )
    if len(rows) != 2:
        raise ValueError("Expected accuracy measurements for both libraries")
    return table(
        [
            "Library",
            "Forward N",
            "Forward max (°)",
            "Max ULP",
            "Inverse N",
            "P50 (m)",
            "P95 (m)",
            "Max (m)",
            "Inverse max (°)",
        ],
        rows,
    )


def render(files):
    def read(name):
        if name in files:
            return files[name]
        return (DOCS / name).read_text(encoding="utf-8")

    settings = csv.DictReader(io.StringIO(read("benchmark-environment.csv")))
    info = {row["setting"]: row["value"] for row in settings}

    def results(suite):
        return timings(suite, read(suite + ".csv"), info)

    sections = {
        "benchmarks": [
            "## Measurement environment",
            table(["Setting", "Value"], [[k, str(v)] for k, v in info.items()]),
            "## Geometry, batches and frame updates",
            results("geometry"),
            "## Point queries and bounding box indexes",
            results("extras"),
        ],
        "planar-performance": [
            "## Largest input for each operation",
            results("planar-performance"),
            "## Memory by stage",
            results("geometry-memory"),
        ],
        "line-performance": [results("line-performance")],
        "spatial-indexes": [results("spatial-indexes")],
        "coordinate-transforms": [
            "## Numerical error",
            "[Full precision values](coordinate-accuracy.csv)",
            accuracy(read("coordinate-accuracy.csv")),
            "## Conversion time",
            results("coordinate-transforms"),
        ],
    }
    for name, blocks in sections.items():
        path = name + ".md"
        content = read(path)
        if (
            content.count(BEGIN) != 1
            or content.count(END) != 1
            or content.index(BEGIN) > content.index(END)
        ):
            raise ValueError(f"Expected one benchmark block in {path}")
        prefix, rest = content.split(BEGIN)
        _, suffix = rest.split(END)
        files[path] = (
            prefix + BEGIN + "\n\n" + "\n\n".join(blocks) + "\n\n" + END + suffix
        )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group()
    group.add_argument(
        "--baseline",
        metavar="PYTHON",
        help="Python interpreter with the previous build and matching dependencies",
    )
    parser.add_argument("--baseline-ref", help="Source revision of the baseline wheel")
    parser.add_argument(
        "--runs",
        type=int,
        default=DEFAULT_RUNS,
        help="Processes per build and case (default: %(default)s)",
    )
    group.add_argument(
        "--render-only",
        action="store_true",
        help="Refresh Markdown from saved measurements",
    )
    group.add_argument(
        "--check", action="store_true", help="Fail if the Markdown tables are stale"
    )
    args = parser.parse_args()
    if args.runs < 1:
        parser.error("--runs must be positive")
    if args.baseline_ref and not args.baseline:
        parser.error("--baseline-ref requires --baseline")
    baseline = str(Path(args.baseline).absolute()) if args.baseline else None
    files = (
        {}
        if args.check or args.render_only
        else benchmark(baseline, args.baseline_ref, args.runs)
    )
    render(files)
    # Only write after every subprocess and table has succeeded.
    stale = []
    for name, content in files.items():
        path = DOCS / name
        if path.exists() and path.read_text(encoding="utf-8") == content:
            continue
        if args.check:
            stale.append(name)
        else:
            path.write_text(content, encoding="utf-8")
            print(f"Updated docs/{name}")
    if stale:
        raise SystemExit(
            f"Stale tables in {', '.join(stale)}. Run python3 scripts/benchmark_docs.py --render-only"
        )


if __name__ == "__main__":
    main()
