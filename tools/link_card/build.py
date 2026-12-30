"""Draw the card that Meta Quest Link shows for the simulator in its app list.

Link has no description field for apps from outside its store. The images are all it shows
besides the name, so the short description is part of the wide ones.

    uv run python -m tools.link_card.build --out build/link-card
"""

from __future__ import annotations

import argparse
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

BACKGROUND = Path(__file__).with_name("background.jpg")  # The game above Annecy, WindSimShot
FONTS = Path("C:/Windows/Fonts")
TITLE = "FREE FLIGHT LAB"
TAGLINE = "Parapente en VR sur de vrais sites"
DESCRIPTION = (
    "Provence, Verdon et lac d'Annecy en relief réel",
    "Thermiques, brise, rouleaux sous le vent",
)
# Name: (width, height, lines of text below the title)
IMAGES = {
    "original.jpg": (256, 256, 0),
    "icon_image.jpg": (192, 192, 0),
    "cover_square_image.jpg": (360, 360, 1),
    "cover_landscape_image.jpg": (360, 202, 1),
    "cover_landscape_image_large.png": (720, 406, 3),
    "small_landscape_image.jpg": (270, 90, 0),
}
# Steam non-Steam shortcut appid (0x9F4A2B1C = 2672438044 in steam_vr.iss)
STEAM_APP_ID = "2672438044"
SCALE = 4  # Drawn larger, then reduced


def _font(name: str, size: float) -> ImageFont.FreeTypeFont:
    return ImageFont.truetype(str(FONTS / name), max(8, round(size)))


def _fit(text: str, name: str, size: float, max_width: float) -> ImageFont.FreeTypeFont:
    width = _font(name, size).getlength(text)
    return _font(name, size * min(1.0, max_width / width))


def draw_card(width: int, height: int, text_lines: int) -> Image.Image:
    w, h = width * SCALE, height * SCALE
    photo = Image.open(BACKGROUND).convert("RGB")
    # The wing and the lake are left of the middle and in the upper part of the photo.
    if w / h >= 1.5:
        crop_h = min(photo.height, photo.width * h / w)
        crop_w = crop_h * w / h
        top = min(photo.height * 0.10, photo.height - crop_h)
        box = (0, top, crop_w, top + crop_h)
    elif w < h:
        # Portrait card (e.g. Steam 600x900 capsule): center on the glider and pilot over the lake.
        crop_h = photo.height * 0.92
        crop_w = crop_h * w / h
        left = max(0.0, min(photo.width - crop_w, photo.width * 0.52 - crop_w / 2))
        box = (left, 0, left + crop_w, crop_h)
    else:
        crop_h = photo.height * 0.86
        crop_w = crop_h * w / h
        left = photo.width * 0.485 - crop_w / 2
        box = (left, 0, left + crop_w, crop_h)
    card = photo.resize((w, h), Image.Resampling.LANCZOS, box=box)

    # Dark foot behind the text (skipped when text_lines < 0 for clean hero banners)
    if text_lines >= 0:
        shade = Image.new("L", (1, h))
        start = 0.45 if text_lines < 3 else 0.35
        for y in range(h):
            shade.putpixel(
                (0, y), round(235 * min(1.0, max(0.0, (y / h - start) / (0.95 - start))))
            )
        card.paste(Image.new("RGB", (w, h), (6, 18, 34)), (0, 0), shade.resize((w, h)))

    if text_lines < 0:
        return card.resize((width, height), Image.Resampling.LANCZOS)

    draw = ImageDraw.Draw(card)
    margin = 0.055 * w
    usable = w - 2 * margin
    y = h - 0.06 * h
    lines: list[tuple[str, ImageFont.FreeTypeFont, str]] = []
    if text_lines >= 3:
        lines += [(t, _fit(t, "segoeui.ttf", 0.058 * h, usable), "#d5e4f2") for t in DESCRIPTION]
    if text_lines >= 1:
        size = (0.078 if w > h else (0.038 if w < h else 0.062)) * h
        lines.insert(0, (TAGLINE, _fit(TAGLINE, "seguisb.ttf", size, usable), "#ffb35c"))
    title_size = (0.095 if w < h else 0.16) * h
    lines.insert(0, (TITLE, _fit(TITLE, "segoeuib.ttf", title_size, usable), "#ffffff"))
    for text, font, color in reversed(lines):
        draw.text((margin, y), text, font=font, fill=color, anchor="ls")
        y -= font.size * 1.28
    return card.resize((width, height), Image.Resampling.LANCZOS)


def draw_logo(width: int, height: int) -> Image.Image:
    """Title on a transparent ground."""
    logo = Image.new("RGBA", (width * SCALE, height * SCALE), (0, 0, 0, 0))
    draw = ImageDraw.Draw(logo)
    font = _fit(TITLE, "segoeuib.ttf", 0.3 * height * SCALE, 0.9 * width * SCALE)
    middle = (width * SCALE / 2, height * SCALE / 2)
    shadow_offset = max(2, round(0.015 * height * SCALE))
    draw.text(
        (middle[0] + shadow_offset, middle[1] + shadow_offset),
        TITLE,
        font=font,
        fill=(6, 18, 34, 180),
        anchor="mm",
    )
    draw.text(middle, TITLE, font=font, fill="white", anchor="mm")
    return logo.resize((width, height), Image.Resampling.LANCZOS)


def build_steam_grid(out: Path) -> list[Path]:
    """Draw the four Steam custom library images (portrait cover, wide capsule, hero, logo)."""
    out.mkdir(parents=True, exist_ok=True)
    specs = {
        f"{STEAM_APP_ID}p.jpg": (600, 900, 1),
        f"{STEAM_APP_ID}.jpg": (920, 430, 1),
        f"{STEAM_APP_ID}_hero.jpg": (1920, 620, -1),
    }
    paths = []
    for name, (width, height, lines) in specs.items():
        path = out / name
        draw_card(width, height, lines).save(path, quality=92)
        paths.append(path)
    logo = out / f"{STEAM_APP_ID}_logo.png"
    draw_logo(600, 200).save(logo)
    paths.append(logo)
    return paths


def build(out: Path) -> list[Path]:
    out.mkdir(parents=True, exist_ok=True)
    paths = []
    for name, (width, height, lines) in IMAGES.items():
        path = out / name
        card = draw_card(width, height, lines)
        if path.suffix == ".png":
            card.convert("RGBA").save(path)
        else:
            card.save(path, quality=92)
        paths.append(path)
    logo = out / "logo_transparent_image.png"
    draw_logo(360, 202).save(logo)
    return [*paths, logo]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", type=Path, default=Path("build/link-card"))
    for path in build(parser.parse_args().out):
        print(path)


if __name__ == "__main__":
    main()
