"""Check what a downstream project can use after installing the wheel."""

import os
import re
from pathlib import Path

import reuse_geojson

ROOT = Path(__file__).resolve().parents[1]


def test_checkout_links_are_relative():
    for directory in ("include", "licenses"):
        for path in (ROOT / directory).rglob("*"):
            if path.is_symlink():
                assert not os.path.isabs(os.readlink(path)), path
                assert path.exists(), path


def test_installed_headers_match_source():
    source = ROOT / "include"
    installed = Path(reuse_geojson.__file__).parent / "include"
    # Git links whole dependency directories. Wheels contain ordinary files.
    headers = {
        (Path(directory) / name).relative_to(source)
        for directory, _, names in os.walk(source, followlinks=True)
        for name in names
        if name.endswith((".h", ".hpp"))
    }
    assert {Path("geojson_io.hpp"), Path("geobuf/geobuf.hpp")} <= headers
    assert {
        p.relative_to(installed) for p in installed.rglob("*") if p.is_file()
    } == headers
    for path in headers:
        assert (installed / path).read_bytes() == (source / path).read_bytes(), path


def test_readme_examples():
    readme = (ROOT / "README.md").read_text(encoding="utf-8")
    examples = re.findall(r"^```python\n(.*?)^```$", readme, re.MULTILINE | re.DOTALL)
    assert examples
    for code in examples:
        exec(compile(code, "README.md", "exec"), {})
