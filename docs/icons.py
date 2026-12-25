"""Draws src/fine.ico and src/slow.ico. Needs Pillow."""
from pathlib import Path
from PIL import Image, ImageDraw

SIZES = [16, 20, 24, 32, 48, 64, 128, 256]


def icon(size, pipe, middle):
    n = 1024
    picture = Image.new("RGBA", (n, n))
    draw = ImageDraw.Draw(picture)
    wide, narrow = 330, 95 if size > 24 else 120
    edge = []
    for k in range(101):
        x = k / 100
        t = min(1, max(0, (abs(x - 0.5) - 0.12) / 0.2))
        edge.append((40 + x * (n - 80), narrow + (wide - narrow) * t * t * (3 - 2 * t)))
    draw.polygon([(x, n / 2 - h) for x, h in edge] + [(x, n / 2 + h) for x, h in reversed(edge)], fill=pipe)
    a, b = 40 + 0.36 * (n - 80), 40 + 0.64 * (n - 80)
    draw.rectangle([a, n / 2 - narrow * 1.03, b, n / 2 + narrow * 1.03], fill=middle)
    return picture.resize((size, size), Image.LANCZOS)


for name, pipe, middle in (("fine", "#4a8fc4", "#4a8fc4"), ("slow", "#4a8fc4", "#f26b21")):
    pictures = [icon(s, pipe, middle) for s in SIZES]
    pictures[-1].save(Path(__file__).parent.parent / "src" / f"{name}.ico", sizes=[(s, s) for s in SIZES], append_images=pictures[:-1])
