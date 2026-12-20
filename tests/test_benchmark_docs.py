"""Report generation must be testable without the optional benchmark packages."""

import importlib.util
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "benchmark_docs.py"
spec = importlib.util.spec_from_file_location("benchmark_docs", SCRIPT)
reports = importlib.util.module_from_spec(spec)
spec.loader.exec_module(reports)


def test_saved_benchmark_tables_are_current():
    subprocess.run([sys.executable, SCRIPT, "--check"], check=True)


@pytest.mark.parametrize("name", ["line-performance.md", "spatial-indexes.md"])
def test_offline_regeneration(tmp_path, name):
    script = tmp_path / "scripts" / "benchmark_docs.py"
    script.parent.mkdir()
    shutil.copyfile(SCRIPT, script)
    docs = tmp_path / "docs"
    docs.mkdir()
    for path in reports.DOCS.glob("*.*"):
        if path.is_file():
            shutil.copyfile(path, docs / path.name)
    report = docs / name
    original = report.read_text(encoding="utf-8")
    stale = original.replace(reports.BEGIN, reports.BEGIN + "\nout of date")
    report.write_text(stale, encoding="utf-8")
    command = [sys.executable, script]
    result = subprocess.run([*command, "--check"], capture_output=True)
    assert result.returncode != 0 and name.encode() in result.stderr
    assert report.read_text(encoding="utf-8") == stale
    subprocess.run([*command, "--render-only"], check=True)
    assert report.read_text(encoding="utf-8") == original


def test_baseline_ref_requires_baseline():
    result = subprocess.run(
        [sys.executable, SCRIPT, "--baseline-ref", "previous"],
        capture_output=True,
    )
    assert result.returncode != 0
    assert b"--baseline-ref requires --baseline" in result.stderr


def test_positive_process_count_required():
    result = subprocess.run(
        [sys.executable, SCRIPT, "--runs", "0"], capture_output=True
    )
    assert result.returncode != 0
    assert b"--runs must be positive" in result.stderr


def test_process_count_and_alternating_order(monkeypatch):
    calls = []

    def collect(suite, python, previous):
        calls.append(python)
        return {("flat.build", "10", "notshapely"): len(calls)}

    monkeypatch.setattr(reports, "collect", collect)
    data = reports.measure("spatial-indexes", "old", 5)
    assert calls == ["old", sys.executable, sys.executable, "old"] * 2 + [
        "old",
        sys.executable,
    ]
    assert "flat.build,10,baseline,1,4,5,8,9" in data
    assert "flat.build,10,notshapely,2,3,6,7,10" in data
    info = {"Baseline": "old", "Processes per case": 5}
    assert "6.00 | 5.00 | 0.83×" in reports.timings("spatial-indexes", data, info)


def test_paired_report_uses_medians_before_rounding():
    data = """operation,size,library,run_1_us,run_2_us,run_3_us
build,10,baseline,2,2,20
build,10,notshapely,1,1,5
build,1000,baseline,5,1.004,1
build,1000,notshapely,1.006,0.8,7
"""
    info = {"Baseline": "previous", "Processes per case": 3}
    table = reports.timings("planar-performance", data, info)
    assert "All 2 cases" in table
    assert table.count("`build`") == 1
    assert "| `build` | 1,000 | 1.01 | 1.00 | 1.00× |" in table


@pytest.mark.parametrize("invalid", ["nan", "inf", "0", "-1"])
def test_invalid_timings_are_rejected(invalid):
    data = f"operation,size,library,run_1_us\nbuild,10,notshapely,{invalid}\n"
    with pytest.raises(ValueError, match="Invalid row"):
        reports.timings("extras", data, {"Processes per case": 1})
