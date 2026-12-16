from . import _core, GeoJSON, _wrap


class Encoder:
    def encode(self, value):
        if not isinstance(value, GeoJSON):
            value = GeoJSON(value)

        def xyz(obj):
            if isinstance(obj, list):
                return any(map(xyz, obj))
            if isinstance(obj, dict):
                if "coordinates" in obj:

                    def check(a):
                        return bool(a) and (
                            any(map(check, a))
                            if isinstance(a[0], list)
                            else len(a) == 3
                        )

                    return check(obj["coordinates"])
                return any(
                    xyz(obj.get(k)) for k in ("features", "geometry", "geometries")
                )
            return False

        return value._node.encode(xyz(value.to_dict()))


class Decoder:
    def decode(self, data):
        return _wrap(GeoJSON()._set(_core.Node.decode(data)).to_dict())

    decode_to_geojson = decode
