# notshapely 0.3.0 benchmarks and interoperability

The [0.3.0 CSV](gometry-0.3.0.csv) records three builds measured together. The [earlier paired report](gometry-optimization.md) describes the planar changes. See the [current benchmarks](benchmarks.md) for the latest scripts and results.

| Column | Build |
| --- | --- |
| `baseline_us` | Initial baseline, `0704595` |
| `planar_us` | Point array, index and linear referencing changes, `9a1bc6d` |
| `release_us` | 0.3.0 with fast_float and Polyline, `896c11f` |
| `speedup` | Baseline time divided by release time |
| `gometry_us`, `shapely_us`, `polyline_rs_us` | Reference libraries measured alongside the release |

Each time is in microseconds per call. Blank cells indicate missing operations. Per-process columns retain the three measurements for each build. [Peak memory](history/peak-memory.csv) covers the input array, constructed points and index in separate processes.

## Workloads

- **WKT and JSON.** `shared.from_wkt` and `shared.from_geojson` read identical text created by Shapely from a regular polygon. WKT uses 15 decimal places. Other cases read the libraries' own default text. Prepending `"tag":0.125` to the object tests the full ordered JSON path and verifies the extra field. Streaming and ordered parsing both use [fast_float](dependencies.md#fast_float) for decimal numbers.
- **Google Polyline.** Straight lines advance by 0.001 on X at precision 5. Seed 42 generates integer steps from −100 to 100 on each axis for changing routes. XY uses precision 6 and Z uses precision 2. Geometry construction is outside the timer. Decoding includes allocation and release of the returned objects. polyline-rs uses Python sequences. gometry and notshapely use native geometries. See the [format conventions](../src/notshapely/tutorial.md#google-polyline).
- **Line queries.** The first projection scans the line. The second may build a block index. Later calls can reuse it. Random jumps create overlapping boxes and can require a scan. The projection tests separate these phases.
- **Point queries.** The rectangle suffix is its side length in a unit square. The index contains points only. More general predicates, holes, rotations and mixed geometry inputs require additional checks. Tree construction includes destruction.

## Method and checks

The host was an Apple M3 running macOS 27.0.1 arm64, CPython 3.12.10 and NumPy 2.5.5. Reference wheels were gometry 4.0.0, Shapely 2.2.0 and polyline-rs 3.0.2. Each wheel was tested with the same benchmark script. The starting build rotated across three rounds of processes. Each process measured seven rounds per call. The CSV reports the median of process medians. WKB setup and any earlier projection were outside the timer. Shapely was used without manual preparation. Rayon was limited to one thread.

[Interoperability tests](../tests/test_gometry.py) create geometries from identical WKT and check encoded bytes, cross-decoded coordinates and re-encoding across precisions. [Polyline tests](../tests/test_polyline.py) cover independent XY and Z precision, quantization, error bounds, invalid groups and overflow. The polyline-rs decoder multiplies by reciprocal precision, so the changing route allows one ULP of rounding difference. [Interchange tests](../tests/test_interchange.py) cover rounding boundaries, subnormal values, signed zero and 64-bit integer properties.

The 0.3.0 checks also covered an isolated wheel, a macOS 11 deployment target and the Python 3.9 subset. Shapely 2.0.7 differed from the 2.2.0 format expectations for empty points, Z in GeoJSON and MultiPoint WKT. The differences also occurred before the parser change.
