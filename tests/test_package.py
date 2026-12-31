"""Check the installed Python distribution against the release sources."""

import json
import re
from importlib.metadata import distribution
from pathlib import Path


def test_package_versions_match():
    root = Path(__file__).resolve().parents[1]
    npm = json.loads((root / "npm/package.json").read_text(encoding="utf-8"))
    version = distribution("notshapely").version
    assert version == npm["version"]
    readme = (root / "README.md").read_text(encoding="utf-8")
    examples = re.findall(
        r"dist/notshapely-([^/\s]+?)-cp\d+-cp\d+-pyemscripten_", readme
    )
    assert examples and set(examples) == {version}


def test_installed_package_excludes_build_sources():
    files = distribution("notshapely").files
    assert files
    assert not any(p.suffix in {".cpp", ".h", ".hpp"} for p in files)
