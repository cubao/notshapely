"""GeoJSON containers backed by Mapbox XYZ and jsoncons."""

import json
from pathlib import Path
import numpy as np
from . import _core as _core

_missing = object()


def _plain(value):
    if isinstance(value, GeoJSON):
        return value.to_dict()
    if isinstance(value, np.ndarray):
        return value.tolist()
    raise TypeError(type(value).__name__)


class GeoJSON:
    kind = None

    def __init__(self, value=None):
        self._set(_core.Node.parse(json.dumps(value, default=_plain, allow_nan=False)))

    def _set(self, node):
        d = json.loads(node.json())
        kind = d["type"] if d else None
        if self.kind and kind != self.kind:
            raise ValueError(f"Expected {self.kind}")
        if isinstance(self, Geometry) and kind in ("Feature", "FeatureCollection"):
            raise ValueError("Expected geometry")
        self._node = node
        return self

    def to_dict(self):
        return json.loads(self.to_json())

    @property
    def __geo_interface__(self):
        return self.to_dict()

    def to_json(self):
        return self._node.json()

    def from_json(self, text):
        return self._set(_core.Node.parse(text))

    def to_msgpack(self):
        return self._node.pack()

    def from_msgpack(self, data):
        return self._set(_core.Node.unpack(data))

    def to_geobuf(self):
        return Encoder().encode(self)

    def from_geobuf(self, data):
        return self.from_json(Decoder().decode(data).to_json())

    def dump(self, path):
        path = Path(path)
        if path.suffix in (".json", ".geojson"):
            path.write_text(self.to_json(), encoding="utf8")
        elif path.suffix in (".msgpack", ".mpk"):
            path.write_bytes(self.to_msgpack())
        elif path.suffix in (".geobuf", ".pbf"):
            path.write_bytes(self.to_geobuf())
        else:
            raise ValueError("Unknown format")
        return self

    def load(self, path):
        path = Path(path)
        if path.suffix in (".json", ".geojson"):
            return self.from_json(path.read_text(encoding="utf8"))
        if path.suffix in (".msgpack", ".mpk"):
            return self.from_msgpack(path.read_bytes())
        if path.suffix in (".geobuf", ".pbf"):
            return self.from_geobuf(path.read_bytes())
        raise ValueError("Unknown format")

    def _attr(self, key, value):
        obj = self.to_dict()
        if value is _missing:
            return obj.get(key)
        obj[key] = value
        return self.from_json(json.dumps(obj, default=_plain, allow_nan=False))

    def as_numpy(self):
        def rows(v):
            if isinstance(v, dict):
                key = {
                    "Feature": "geometry",
                    "GeometryCollection": "geometries",
                    "FeatureCollection": "features",
                }.get(v["type"], "coordinates")
                yield from rows(v[key])
            elif v:
                if isinstance(v[0], (float, int)):
                    yield (*v, 0) if len(v) == 2 else v
                else:
                    for part in v:
                        yield from rows(part)

        buf = np.asarray(list(rows(self.to_dict())), dtype=np.float64).tobytes()
        return np.frombuffer(buf, dtype=np.float64).reshape(-1, 3)


class Geometry(GeoJSON):
    pass


class _Coordinates(Geometry):
    def __init__(self, coordinates=()):
        super().__init__(dict(type=self.kind, coordinates=coordinates))

    def coordinates(self, value=_missing):
        return self._attr("coordinates", value)


class Point(_Coordinates):
    kind = "Point"

    def __init__(self, *args):
        super().__init__(args[0] if len(args) == 1 else args)


class LineString(_Coordinates):
    kind = "LineString"


class LinearRing(_Coordinates):
    kind = "LinearRing"


class Polygon(_Coordinates):
    kind = "Polygon"


class MultiPoint(_Coordinates):
    kind = "MultiPoint"


class MultiLineString(_Coordinates):
    kind = "MultiLineString"


class MultiPolygon(_Coordinates):
    kind = "MultiPolygon"


class GeometryCollection(Geometry):
    kind = "GeometryCollection"

    def __init__(self, geometries=()):
        super().__init__(dict(type=self.kind, geometries=geometries))

    def geometries(self, value=_missing):
        if value is _missing:
            return [_wrap(v) for v in self.to_dict()["geometries"]]
        return self._attr("geometries", value)


class Feature(GeoJSON):
    kind = "Feature"

    def __init__(self, geometry=None, properties=None):
        super().__init__(
            dict(
                type=self.kind,
                geometry=geometry,
                properties={} if properties is None else properties,
            )
        )

    def geometry(self, value=_missing):
        if value is _missing:
            return _wrap(self.to_dict()["geometry"])
        return self._attr("geometry", value)

    def properties(self, value=_missing):
        return self._attr("properties", value)

    def id(self, value=_missing):
        return self._attr("id", value)


class FeatureCollection(GeoJSON):
    kind = "FeatureCollection"

    def __init__(self, features=()):
        super().__init__(dict(type=self.kind, features=features))

    def features(self, value=_missing):
        if value is _missing:
            return [_wrap(v) for v in self.to_dict()["features"]]
        return self._attr("features", value)

    def __len__(self):
        return len(self.to_dict()["features"])

    def __getitem__(self, index):
        return self.features()[index]


def _wrap(v):
    if v is None:
        return None
    cls = {
        c.kind: c
        for c in (
            Point,
            LineString,
            LinearRing,
            Polygon,
            MultiPoint,
            MultiLineString,
            MultiPolygon,
            GeometryCollection,
            Feature,
            FeatureCollection,
        )
    }[v["type"]]
    return cls().from_json(json.dumps(v))


from .codec import Decoder as Decoder, Encoder as Encoder
