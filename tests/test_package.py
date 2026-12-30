"""Check the installed Python distribution against the release sources."""

import json
from importlib.metadata import distribution
from pathlib import Path


def test_package_versions_match():
    manifest = Path(__file__).resolve().parents[1] / "npm/package.json"
    npm = json.loads(manifest.read_text(encoding="utf-8"))
    assert distribution("notshapely").version == npm["version"]


def test_installed_package_excludes_build_sources():
    files = distribution("notshapely").files
    assert files
    assert not any(p.suffix in {".cpp", ".h", ".hpp"} for p in files)
