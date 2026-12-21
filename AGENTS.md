# notshapely

notshapely is a Python library for planar geometry with a Shapely-style API. It supports batch operations on NumPy arrays, ordered GeoJSON properties, JSON and MessagePack I/O, Geobuf encoding and decoding, and file and memory indexes. Spatial indexes include the top-level `STRtree` and `Flatbush` and `RBush` in `notshapely.extras`. See [Shapely compatibility](docs/compatibility.md) for API differences.

## Development references

- `../shapely/` supplies API and behavior examples.
- `../boost/` supplies Boost.Geometry and its dependencies. Import and verify headers from a single revision with `scripts/vendor_boost.py`. Build only with the vendored Boost headers.
- `../geobuf-cpp/` supplies the pybind11-geobuf fluent API, codec and index reference.
- `../headers/` supplies the Mapbox XYZ, mio and packedrtree sources used through cubao_headers.
- `../protozero/` supplies the upstream codec dependency. See [dependency versions](docs/dependencies.md).
- `../fast-crossing/` and `../headers/` provide point-in-polygon implementation references. For coordinate transforms, see the cheap-ruler mode in `../fast-crossing/` and `../pybind11_coordtransform/`.
- `../flatbush/` and `../rbush/` supply spatial index API references. Reuse `packedrtree.hpp` in C++.
- `../pybind11-jsoncons/` provides Python value conversion examples.
- `../jsoncons/` provides `jsoncons::ojson` and MessagePack with property insertion order preserved.
- `../fast_float/` supplies headers for parsing WKT and JSON floating-point values.
- `../pkgs/gometry/` provides planar geometry and Google Polyline API and behavior references.
- `../eigen-core-amalgamate/` supplies the amalgamated Eigen header.

## Implementation conventions

- Keep the C++17 core in `src/notshapely/include/` usable independently of Python. The nanobind bindings in `src/notshapely/bindings/` handle exports, type conversions and lifetimes. Python package modules only re-export symbols.
- Store data in the customized Mapbox GeoJSON containers with standard library variants and ordered jsoncons JSON. Avoid introducing RapidJSON or pybind11. Read attributes with `attr()` and return the object from `attr(value)`. Expose coordinates through `as_numpy()` as a read-only N×3 float64 snapshot.
- Share C++ implementations between top-level functions and methods. Accept Geometry and Feature inputs and return Mapbox objects for geometry results. Use Boost.Geometry only for internal XY operations. Populate caches on demand and reuse them. Replace nodes through setters when editing geometry. Never mutate cached coordinates in place.
- Decode Geobuf directly into Mapbox containers without an intermediate JSON string. Use the same index format in files and memory. Limit pybind11-geobuf to interoperability tests.
- Keep new APIs minimal. Do not add compatibility aliases for names introduced within the current branch. If a name is replaced before release, remove it and update the tests and documentation.

## Importing upstream source

Builds must be independent of neighboring repositories. Preserve upstream licenses and record source, version and path in the [dependency inventory](docs/dependencies.md). Commit byte-for-byte imports separately before adapting or formatting them. Never format or directly edit upstream snapshots under `src/notshapely/include/boost/` or `reference/shapely/`.

## Merging branches

Feature and fix branches must pass tests before merging into `main`. Squash each branch into one commit using `gh pr merge --squash` or `git merge --squash`. Do not fast-forward branch commits into `main`.

## Development and verification

- On first setup run `make lint_install` to install Git hooks. Run `make lint` and `make test` before committing and `make package` before distribution.
- Exercise new tests and benchmarks from Python only. Put Shapely differential tests in `tests/`. Initialize each library independently from the same WKT and compare results item by item. Run `make benchmark` to check performance.
- Use `make benchmark_docs` to record new measurements and regenerate the English tables. See [benchmark instructions](docs/benchmarks.md) for comparisons and offline checks.
- After binding changes inspect the generated main and extras stubs. Verify that the wheel contains both `.pyi` files and `py.typed`.
