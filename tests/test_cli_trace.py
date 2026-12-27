"""`windsim-cli trace`: a flight of the game flown again without Unreal (P4-B3)."""

from __future__ import annotations

import json
import re
import subprocess
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parents[1]
# win-dev has the test sport, the release build has not.
CLI = next((REPO_ROOT / "build" / "win-dev").rglob("windsim-cli.exe"), None)
SCENARIO = REPO_ROOT / "scenarios" / "drift-point-uniform.json"

pytestmark = pytest.mark.skipif(CLI is None, reason="needs scripts/build.ps1 -Preset win-dev")


def cli(*args: str | Path) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [str(CLI), *map(str, args)], capture_output=True, text=True, cwd=REPO_ROOT, timeout=60
    )


def write_trace(path: Path, ticks: int, state: str, wind: dict | None = None) -> None:
    scenario = json.loads(SCENARIO.read_text(encoding="utf-8"))
    lines: list[dict] = [
        {
            "schema": "windsim-flight-trace",
            "version": 1,
            "note": 'a "scenario":{ in a text is not the scenario',
            "scenario": scenario,
        }
    ]
    if wind is not None:
        lines.append({"kind": "wind", "tick": 0, "mode": 1, "wind": wind})
    lines.append({"kind": "end", "tick": ticks, "hash": state, "outcome": "none"})
    path.write_text(
        "\n".join(json.dumps(line, separators=(",", ":")) for line in lines), encoding="utf-8"
    )


def test_a_trace_flies_again_and_a_change_is_seen(tmp_path: Path) -> None:
    run = cli("run", "--scenario", SCENARIO)
    found = re.search(r"Completed (\d+) ticks .*state_hash=([0-9a-f]+)", run.stdout)
    if found is None:
        pytest.fail(run.stdout + run.stderr)
    ticks, state = int(found[1]), found[2].zfill(16)
    trace = tmp_path / "trace.jsonl"

    write_trace(trace, ticks, state)
    same = cli("trace", "--file", trace, "--root", REPO_ROOT)
    assert same.returncode == 0, same.stdout + same.stderr
    assert "TRACE PASS: 1/1" in same.stdout

    write_trace(trace, ticks, state, {"type": "uniform", "from_deg": 90.0, "speed_ms": 3.0})
    other = cli("trace", "--file", trace, "--root", REPO_ROOT)
    assert other.returncode == 2
    assert "first difference" in other.stdout


def test_another_file_is_refused(tmp_path: Path) -> None:
    bad = tmp_path / "other.jsonl"
    bad.write_text('{"schema":"something"}\n', encoding="utf-8")
    assert cli("trace", "--file", bad).returncode == 1


def test_validate_every_record_including_trailing_spaces(tmp_path: Path) -> None:
    run = cli("run", "--scenario", SCENARIO)
    found = re.search(r"Completed (\d+) ticks .*state_hash=([0-9a-f]+)", run.stdout)
    assert found
    trace = tmp_path / "flight.jsonl"
    write_trace(trace, int(found[1]), found[2].zfill(16))
    header, end = trace.read_text().splitlines()
    sample = end.replace('"end"', '"sample"')
    bad = end.replace(found[2].zfill(16), "0000000000000000")
    trace.write_text(f"{header}\n{sample}\n{bad}  \t\n")
    result = cli("trace", "--file", trace)
    assert result.returncode == 2 and "1/2" in result.stdout
    trace.write_text(f'{header}\n{{"kind":\n{end}\n')
    assert cli("trace", "--file", trace).returncode == 1
    trace.write_text(f'{header}\n{sample}\n{{"kind":')
    assert cli("trace", "--file", trace).returncode == 0
