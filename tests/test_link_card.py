"""The card for Meta Quest Link has the names and sizes that Link writes itself."""

from pathlib import Path

import pytest
from PIL import Image

from tools.link_card.build import FONTS, STEAM_APP_ID, build, build_steam_grid


@pytest.mark.skipif(not FONTS.exists(), reason="needs the Windows fonts")
def test_card_images_have_the_sizes_of_link(tmp_path: Path) -> None:
    sizes = {}
    for path in build(tmp_path):
        with Image.open(path) as image:
            sizes[path.name] = image.size
    assert sizes == {
        "original.jpg": (256, 256),
        "icon_image.jpg": (192, 192),
        "cover_square_image.jpg": (360, 360),
        "cover_landscape_image.jpg": (360, 202),
        "cover_landscape_image_large.png": (720, 406),
        "small_landscape_image.jpg": (270, 90),
        "logo_transparent_image.png": (360, 202),
    }


@pytest.mark.skipif(not FONTS.exists(), reason="needs the Windows fonts")
def test_steam_grid_images_have_standard_sizes(tmp_path: Path) -> None:
    sizes = {}
    for path in build_steam_grid(tmp_path):
        with Image.open(path) as image:
            sizes[path.name] = image.size
    assert sizes == {
        f"{STEAM_APP_ID}p.jpg": (600, 900),
        f"{STEAM_APP_ID}.jpg": (920, 430),
        f"{STEAM_APP_ID}_hero.jpg": (1920, 620),
        f"{STEAM_APP_ID}_logo.png": (600, 200),
    }
