"""The presentation page: nothing missing, both languages, the warning (P4-B7)."""

from __future__ import annotations

import re
from pathlib import Path

from tools.release import installer

SITE = Path(__file__).resolve().parents[1] / "website"
PAGE = (SITE / "index.html").read_text(encoding="utf-8")


def test_every_local_file_of_the_page_exists() -> None:
    style = (SITE / "style.css").read_text(encoding="utf-8")
    links = re.findall(r'(?:src|href)="(?!https?:)([^"]+)"', PAGE)
    links += re.findall(r"url\(([^)]+)\)", style)
    assert links
    assert [name for name in links if not (SITE / name).is_file()] == []


def test_every_text_is_in_both_languages() -> None:
    assert PAGE.count('<span lang="fr">') == PAGE.count('<span lang="en">') > 0


def test_the_page_warns_that_it_is_only_a_simulator() -> None:
    assert "Ne vous y fiez jamais" in PAGE
    assert "Never rely on it" in PAGE
    assert "DISCLAIMER.md" in PAGE


def test_the_download_buttons_open_the_current_version() -> None:
    assert set(re.findall(r"releases/tag/([^\"]+)", PAGE)) == {f"v{installer.VERSION}"}
