# Vendored dependencies and upstream references

Record the upstream SHA before updating. Commit an unmodified copy first and any adaptations separately. Builds, tests and packaging use the sources in this repository. The sibling paths below identify the checkouts used during development.

## Source inventory

| Checkout | Revision | Source path |
| --- | --- | --- |
| `../eigen-core-amalgamate/` | `fb081626d60bd87a7e9cdd382ebbd5c5e6fd0130` | `eigen-dst/Eigen` |
| `../headers/` | `a34a57024dfffd46cb93d5e594ce572f8ff497ff` | `include/mapbox` |
| `../pybind11-jsoncons/` | `c9facadefd8bfa81e09cae4c6a600d81f3d916de` | `src` |
| `../jsoncons/` | `1d198d833d98ed6fa76ba106e78e11321c264f2d` | `include` |
| `../geobuf-cpp/` | `7949fec8632ca3585d505aa9a31f97f4dfaa9965` | `src/pybind11_geojson.cpp` and `src/geobuf` |
| `../headers/` | `a34a57024dfffd46cb93d5e594ce572f8ff497ff` | `include/mio` and `include/packedrtree.hpp` |
| `../headers/` v0.1.3 | `09f4a2a3fd21cd6e9c06893d04a7c1d437359ee7` | `include/cubao/{crs_transform,densify_polyline}.hpp` |
| `../concave_hull/` 0.1.3 | `9e27581c339313358c48cf6a28c99dfc06f99969` | `src/concaveman.h` and `src/{convex_hull2,orient2d,macros}.hpp` |
| `../protozero/` | `c6ea615c70ba6cbad9fdb7f3e67632cf55ce0534` | `include/protozero` |

The array algorithms under `src/notshapely/include/extras/` come from [cubao/headers](https://github.com/cubao/headers) in `cubao/` and [cubao/concave_hull](https://github.com/cubao/concave_hull) in `concave_hull/`. The wheel includes the [headers license](licenses/headers) and [concave_hull license](licenses/concave_hull).

The hull adaptation replaces the upstream orientation macros with the vendored Boost.Geometry adaptive side predicate and uses the local packed tree and RBush. Equal-distance candidate ties use input order. The CRS adaptation shares the WGS84 ellipsoid and cheap-ruler scales across conversions. ENU to ECEF uses the forward rigid transform. Densification accepts XY as well as XYZ. See [array tests](../tests/test_array_extras.py).

The [packed R-tree header](../src/notshapely/include/packedrtree.hpp) is a local adaptation of the `../headers/` snapshot above. Keep its FlatGeobuf license. The local code adds Hilbert ranking, shared range and nearest queries, and checked import of top-down nodes. [Flatbush v3 serialization](../src/notshapely/include/extras/spatial.hpp) and [Geobuf index framing](../src/notshapely/include/geobuf/index.hpp) use different storage layouts. Run the [index compatibility tests](../tests/test_geobuf_index.py) after changes to either layout.

The official mapbox/protozero headers replaced the copy from `../headers/`. See the [protozero license](licenses/protozero.md) and [Folly notice](licenses/protozero.from_folly). Update the upstream checkout with `git pull --ff-only`, synchronize the entire header tree and verify with `diff -qr`.

## fast_float

- [fast_float](https://github.com/fastfloat/fast_float) v9.0.1 comes from `../fast_float/` at `dd25733fc73159330a883da357632ca517e17703`. The unmodified `include/fast_float/` tree is vendored in `src/notshapely/include/fast_float/`.
- The distribution includes the [Apache](licenses/fast_float.LICENSE-APACHE), [Boost](licenses/fast_float.LICENSE-BOOST) and [MIT](licenses/fast_float.LICENSE-MIT) license options.
- Verify the version and SHA, replace all headers and licenses, and check with `diff -qr ../fast_float/include/fast_float src/notshapely/include/fast_float`. Exclude the imported files from formatting and commit them separately.
- The WKT reader in `interchange.hpp` calls `fast_float::from_chars`. The local jsoncons adaptation is in `read_decimal` in `jsoncons/json_parser.hpp` and serves both ordered DOM and streaming reads. Reapply it after a jsoncons update. Preserve integers, big-number tags, property order and signed zero on floating-point underflow. See [interchange tests](../tests/test_interchange.py).

## Algorithm and API references

- `../fast-crossing/` v0.2.1 at `594e1479be7450b0006309ec00d28126848521b1` supplies examples of [segment boxes, projection, clipping and polyline attributes](https://github.com/cubao/fast-crossing/pull/31), point-in-polygon tests and local metric coordinates in `src/quiver.hpp`. Comparisons use `tf.lla2enu` and `tf.enu2lla` with `cheap_ruler=True`. See also `../headers/include/cubao/crs_transform.hpp`.
- `../pybind11_coordtransform/` v0.1.3 at `070051f7027a2c120082417f453f5dbddb328c3a` implements the WGS84 and GCJ-02 approximation in `src/main.cpp`. Reference tests disable its regional check.
- Both coordinate transform families have independent C++17 implementations in [coordinate_transforms.hpp](../src/notshapely/include/extras/coordinate_transforms.hpp). The two reference repositories' licenses match the bundled [pybind11-jsoncons license](licenses/pybind11-jsoncons) byte for byte. The reference wheels and mpmath are used only for tests and benchmarks.
- `../flatbush/` [v4.10.0](https://github.com/mourner/flatbush/releases/tag/v4.10.0) at `0701b9d186499d73fee1ddfcb1f1e0e873de052d` defines the static index and v3 binary format. Its changes to Hilbert sorting inspired the radix passes in [packedrtree.hpp](../src/notshapely/include/packedrtree.hpp).
- [TG's polygon indexing notes](https://github.com/tidwall/tg/blob/6d723eb9aaa58708048fa0c842656648c7018f2c/docs/POLYGON_INDEXING.md) describe consecutive segment groups and horizontal stripes. [GEOS IndexedFacetDistance](https://libgeos.org/doxygen/classgeos_1_1operation_1_1distance_1_1IndexedFacetDistance.html) describes caching a boundary index for repeated distance queries. [line_index.hpp](../src/notshapely/include/line_index.hpp) and [polygon_query.hpp](../src/notshapely/include/polygon_query.hpp) implement these ideas on Mapbox coordinates.
- [geoindex-rs 0.2.1](https://github.com/georust/geo-index/tree/py-v0.2.1) at `f7117a0245650e03ff7e19f961f03d7cb0314c63` and [rstar-python 0.3.0](https://github.com/kephale/rstar-python/tree/v0.3.0) at `a0072ef4fb96e24facad36bf6010ae3704858f7e` provide the optional Python references for [spatial index tests](../tests/test_spatial_indexes.py) and [measurements](spatial-indexes.md). No source from these projects, TG or GEOS is bundled.
- `../rbush/` at `e59712716a84dda2e31f9b471b32faa178d8056f` defines the dynamic index and JSON structure.

## Shapely tests

The snapshot under `reference/shapely/` preserves `src/shapely/tests`, including legacy data, and `LICENSE.txt` from `../shapely/` at `243d410180d4b1a79464ad057b50348659ef966d`. Import tracked files with `git archive` and commit the snapshot separately. Keep adapters in `tests/` and leave the snapshot unchanged.

## Updating sources

Compare `git rev-parse HEAD` in the neighboring checkout with `git ls-remote origin HEAD`. For [jsoncons](https://github.com/danielaparker/jsoncons), the upstream revision above replaces the version bundled with pybind11-jsoncons. Replace both `include/jsoncons` and `include/jsoncons_ext` in full, verify licenses, record the old and new SHAs, commit the import separately, reapply local changes and run `make test` and `make package`.

Mapbox retains the original XYZ containers and uses standard library variants and `ojson` for properties. The old pybind11 bindings, RapidJSON code and original Geobuf files remain in the import commits. The current implementation uses protozero for the same wire protocol. The amalgamated Eigen file comes from `eigen-dst` and its notices from `eigen-src/COPYING.*` in the same checkout.

## Boost.Geometry

- `../boost/` at `boost-1.93.0`, commit `7b29ce9925907d4aa7c464f17207b49dd1c02d76`
- `libs/geometry` at `f39de8c30322067d0ed2c99b52ab9a140ea53c66`
- Files from `../boost/libs/<module>/include/boost/` are copied verbatim to `src/notshapely/include/boost/`. The Boost superproject pins the revisions of all 55 modules through its submodule entries. The import contains 4,425 files. See the [Boost license](licenses/LICENSE_1_0.txt).

Start with all Geometry headers and collect includes recursively, retaining platform-specific branches. Keep complete headers for modules that select files by compiler or macro, including Config, MPL, Preprocessor, FunctionTypes and NumericConversion. Include the Math Horner templates. The source distribution includes these headers. Wheels include the compiled extension, Python API and package resources.

For an update, initialize the submodules for the selected revision in `../boost` and update `REVISION` in `scripts/vendor_boost.py` and this inventory. Generate a separate copy and verify the vendored headers with the commands below. The `boost` directory in the generation target must be absent before the first command.

```sh
python3 scripts/vendor_boost.py ../boost build/boost-new
python3 scripts/vendor_boost.py ../boost src/notshapely/include --check
```

Replace the old `boost` directory with the generated one and repeat the verification. Commit the raw import separately and leave it unformatted. To verify a source distribution, unpack it and run the same `--check` command against its include directory.
