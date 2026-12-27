"""One contact sheet out of many screenshots: cheaper to look at than each picture alone.

    python sheet.py OUT.jpg NAME [NAME...] [--cols 3] [--width 1600] [--crop 0.2,0.1,0.8,0.8]

NAME is a screenshot name (without .jpg) in SPF_Screenshots, or a path. Needs Pillow.
"""

import argparse
from pathlib import Path

from game_ctl import skse_folder
from PIL import Image, ImageDraw

ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
ap.add_argument("out")
ap.add_argument("names", nargs="+")
ap.add_argument("--cols", type=int, default=3)
ap.add_argument("--width", type=int, default=1600)
ap.add_argument("--crop", default="0,0,1,1", help="left,top,right,bottom as parts of the picture")
a = ap.parse_args()
box = [float(v) for v in a.crop.split(",")]
w, tiles = a.width // a.cols, []
for name in a.names:
    path = Path(name)
    if not path.is_file():
        path = (
            skse_folder() / "SPF_Screenshots" / (name if name.endswith(".jpg") else name + ".jpg")
        )
    try:
        im = Image.open(path).convert("RGB")
        im = im.crop([round(b * im.size[i % 2]) for i, b in enumerate(box)])
        im = im.resize((w, round(im.height * w / im.width)), Image.LANCZOS)
    except OSError as exc:
        im = Image.new("RGB", (w, w * 9 // 16))
        ImageDraw.Draw(im).text((8, 24), str(exc)[:80], fill="red")
    ImageDraw.Draw(im).text((6, 6), path.stem, fill="yellow")
    tiles.append(im)
h = max(t.height for t in tiles)
sheet = Image.new("RGB", (w * a.cols, h * -(-len(tiles) // a.cols)))
for i, t in enumerate(tiles):
    sheet.paste(t, (i % a.cols * w, i // a.cols * h))
sheet.save(a.out, quality=86)
print(a.out, sheet.size)
