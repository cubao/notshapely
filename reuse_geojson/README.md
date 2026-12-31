# Reuse the GeoJSON headers

`reuse_geojson` is a small C++17 nanobind extension. It reads GeoJSON, MessagePack
and Geobuf into `mapbox::geojson::Node` and passes ordinary Python values across
the module boundary. The extension has no Python runtime dependencies.

## Build and test

Run these commands in the directory containing this README, either in a Git
checkout or in the unpacked `reuse_geojson-*.tar.gz` source distribution.
You need uv, Make and a C++17 compiler.

```sh
make test
.venv/bin/python -c 'import reuse_geojson as r; print(r.geojson_brief(geojson={"type": "Point", "coordinates": [1, 2]}))'
```

| Command | Result |
| --- | --- |
| `make build` | Build and install the extension in a local `.venv`. |
| `make package` | Write a source distribution and a wheel built from that distribution to `dist/`. |
| `make test` | Build the packages, install the wheel, and run the Python tests with pytest and notshapely. |
| `make clean` | Remove build outputs and the pytest cache. |

The Makefile uses Python 3.12 by default. Set `PYTHON` when creating the
environment to choose another supported version. The tests use the published
notshapely package by default. To compare with a local checkout or wheel, run
`make test NOTSHAPELY=/absolute/path/to/notshapely`. Only the tests need it.

## Exchange data in Python

The extension accepts strings, dictionaries and bytes. For example, a process
that has only `reuse_geojson` installed can encode and decode a feature.

```python
import reuse_geojson as reuse

feature = {
    "type": "Feature",
    "id": 42,
    "geometry": {"type": "Point", "coordinates": [1, 2, 3]},
    "properties": {"city": "苏州"},
}
wire = reuse.geojson2geobuf(feature)
assert reuse.geobuf2geojson(wire) == feature
assert reuse.geojson_brief(geobuf=wire) == {
    "type": "Feature",
    "num_features": 1,
    "num_coordinates": 1,
    "has_z": True,
    "bbox": [1, 2, 1, 2],
}
```

The [integration tests](tests/test_reuse_geojson.py) create the same data with
notshapely and exchange it in both directions.

```python
import notshapely as ns
import reuse_geojson as reuse

feature = ns.Feature(ns.Point(1, 2, 3), {"city": "苏州"}).id(42)
wire = reuse.geojson2geobuf(feature.to_msgpack())
assert wire == reuse.geojson2geobuf(feature.to_json())
assert wire == reuse.geojson2geobuf(feature.to_dict())
assert ns.GeoJSON().from_geobuf(wire).to_dict() == feature.to_dict()
assert reuse.geobuf2geojson(feature.to_geobuf()) == feature.to_dict()
assert reuse.geojson_brief(msgpack=feature.to_msgpack()) == reuse.geojson_brief(
    geojson=feature.to_json()
)
```

- `geojson_brief` takes exactly one non-`None` keyword argument. Use `geojson=`
  for text or a dict, `msgpack=` for MessagePack bytes or `geobuf=` for Geobuf
  bytes. A bare geometry has zero features. A feature with null geometry still
  counts as one. The position count includes ring closures. The function
  computes XY bounds from the coordinates and returns `None` for an empty box.
- `geojson2geobuf(data)` accepts JSON text, a dict or MessagePack bytes.
  Bytes always mean MessagePack. The default matches `GeoJSON.to_geobuf()`
  with up to eight decimal places. When XY and XYZ positions share a message,
  Geobuf promotes XY positions to XYZ with Z set to zero.
- `geobuf2geojson(data)` returns a dict with IDs, ordered properties and foreign
  members. Use strings or signed 64-bit integers for feature IDs. Geobuf closes
  open polygon rings and decodes missing or null properties as an empty object.

## Use the headers in a downstream project

In a checkout, [`include/`](include/) and [`licenses/`](licenses/) use relative
symbolic links so the whole checkout can move. The build expands them into regular
files in the source distribution. You can copy its `include/` and `licenses/` directories
to another project. The wheel also installs the headers under
`reuse_geojson/include/`. To locate them after `make test`, run

```sh
.venv/bin/python -c 'from importlib.resources import files; print(files("reuse_geojson") / "include")'
```

Add that include directory to a C++17 target. The codecs work without Python,
nanobind, NumPy, Boost or Eigen. Only the [Python value adapter](include/bindings/json_values.hpp)
needs nanobind. See [CMakeLists.txt](CMakeLists.txt) and [src/module.cpp](src/module.cpp)
for the complete extension.

```cpp
#include <geobuf/geobuf.hpp>
#include <geojson_io.hpp>

std::string msgpack_to_geobuf(std::string_view bytes)
{
    const auto node = ns::read_msgpack(bytes);
    return mapbox::geojson::Codec().encode(node, ns::xyz(node) ? 3 : 2);
}
```

| Format | Read into a node | Write from a node |
| --- | --- | --- |
| JSON | `ns::json_input::parse(text)` | `ns::geometry_json(node)` |
| MessagePack | `ns::read_msgpack(bytes)` | `ns::msgpack_bytes(node)` |
| Geobuf | `mapbox::geojson::Codec().decode(data, size)` | `mapbox::geojson::Codec().encode(node, ns::xyz(node) ? 3 : 2)` |

Use `node.value()` to materialize the complete ordered `jsoncons::ojson` object.
The `fields` member holds placeholders for native coordinates and child nodes.
The adapter uses `binding::from_python` and `binding::python` for direct
conversion between Python values and ordered JSON.

## Extension boundaries

With compatible builds in the same nanobind domain, an extension taking
`const ns::GeoJSON &` can accept objects registered by notshapely. Registering
the same C++ type twice produces a warning. Different domains or incompatible
ABIs isolate type registrations. See the [nanobind FAQ](https://nanobind.readthedocs.io/en/latest/faq.html#how-can-i-avoid-conflicts-with-other-projects-using-nanobind).

This extension uses `NB_DOMAIN reuse_geojson` and registers no GeoJSON classes.
Each module owns its own nodes and can be built and loaded independently.
