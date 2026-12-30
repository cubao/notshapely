import re
import subprocess
import sys
from importlib.resources import files
from pathlib import Path

import pytest


tutorial = files("notshapely").joinpath("tutorial.md")
readme = Path(__file__).resolve().parents[1] / "README.md"


def python_examples(document):
    source = document.read_text(encoding="utf-8")
    examples = re.findall(r"^```python\n(.*?)^```$", source, re.M | re.S)
    assert examples, document
    return [
        pytest.param(document.name, code, id=f"{document.name}-{i}")
        for i, code in enumerate(examples, 1)
    ]


def test_module_prints_tutorial(tmp_path):
    result = subprocess.run(
        [sys.executable, "-m", "notshapely"],
        cwd=tmp_path,
        check=True,
        capture_output=True,
    )
    assert result.stderr == b""
    assert result.stdout == tutorial.read_bytes()
    assert result.stdout.decode("utf-8").startswith("# notshapely ")


@pytest.mark.parametrize(
    "name,example", python_examples(tutorial) + python_examples(readme)
)
def test_tutorial_example(name, example, tmp_path, monkeypatch):
    if "import pybind11_geobuf" in example:
        pytest.importorskip("pybind11_geobuf")
    monkeypatch.chdir(tmp_path)
    exec(compile(example, name, "exec"), {})
