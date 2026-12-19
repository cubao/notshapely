import ast
from importlib.metadata import distribution


def test_installed_stubs():
    dist = distribution("notshapely")
    assert dist.locate_file("notshapely/py.typed").is_file()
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
        ("extras", {"Flatbush", "RBush"}),
    ]:
        source = dist.locate_file(f"notshapely/_core/{path}.pyi").read_text(
            encoding="utf8"
        )
        assert names <= {
            item.name
            for item in ast.parse(source).body
            if isinstance(item, (ast.ClassDef, ast.FunctionDef))
        }
