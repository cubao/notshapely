import re
import subprocess
import sys
from importlib.resources import files

import pytest


tutorial = files("notshapely").joinpath("tutorial.md")
examples = re.findall(
    r"^```python\n(.*?)^```$", tutorial.read_text(encoding="utf-8"), re.M | re.S
)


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
    assert examples


@pytest.mark.parametrize("example", examples)
def test_tutorial_example(example):
    if "import pybind11_geobuf" in example:
        pytest.importorskip("pybind11_geobuf")
    exec(compile(example, "tutorial.md", "exec"), {})
