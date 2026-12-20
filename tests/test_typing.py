import ast
from importlib.metadata import distribution


def test_installed_stubs():
    dist = distribution("notshapely")
    assert dist.locate_file("notshapely/py.typed").is_file()
    transforms = {"lla2enu_cheap", "enu2lla_cheap", "wgs84_to_gcj02", "gcj02_to_wgs84"}
    for path, names in [
        (
            "__init__",
            {
                "GeoJSON",
                "GeobufIndex",
                "from_wkt",
                "area",
                "from_polyline",
                "to_polyline",
            },
        ),
        (
            "extras",
            {
                "Flatbush",
                "RBush",
                "convex_hull",
                "convex_hull_indexes",
                "concave_hull",
                "concave_hull_indexes",
                "densify_polyline",
                "lla2ecef",
                "ecef2lla",
                "lla2enu",
                "enu2lla",
                "ecef2enu",
                "enu2ecef",
                "R_ecef_enu",
                "T_ecef_enu",
                "apply_transform",
                "apply_transform_inplace",
                "cheap_ruler_k",
                "orientation",
                "clockwise",
                "colinear",
                "wgs84_to_east_north",
            }
            | transforms,
        ),
    ]:
        source = dist.locate_file(f"notshapely/_core/{path}.pyi").read_text(
            encoding="utf8"
        )
        body = ast.parse(source).body
        assert names <= {
            item.name
            for item in body
            if isinstance(item, (ast.ClassDef, ast.FunctionDef))
        }
        target = "GeoJSON" if path == "__init__" else "Flatbush"
        methods = transforms if path == "__init__" else {"search", "search_batch"}
        cls = next(
            node
            for node in body
            if isinstance(node, ast.ClassDef) and node.name == target
        )
        assert methods <= {f.name for f in cls.body if isinstance(f, ast.FunctionDef)}
