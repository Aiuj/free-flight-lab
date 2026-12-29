"""Players see Free Flight Lab, never the internal name of the project (ADR-0035)."""

from __future__ import annotations

import re
from pathlib import Path

SOURCE = Path(__file__).resolve().parents[1] / "unreal/WindSimUE/Source"


def test_no_text_of_the_game_shows_the_internal_name() -> None:
    found = []
    for path in sorted(SOURCE.rglob("*.cpp")):
        for line in path.read_text(encoding="utf-8").splitlines():
            # Titles are in capitals. WINDSIM_ROOT and the like are variables, not texts.
            if re.search(r'"[^"]*\bWINDSIM\b[^"]*"', line):
                found.append(f"{path.name}: {line.strip()}")
    assert found == []
