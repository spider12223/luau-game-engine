"""Look at a saved replay: what the player did, saw and what the game said.

  python tools/replay.py                       list the replays
  python tools/replay.py last                  timeline and picture sheet of the newest one
  python tools/replay.py FILE -12 -8           only those seconds before it was saved
  python tools/replay.py FILE -12 -8 --every   every picture instead of about 16

Players save one with F8. The game also saves one by itself after an error or a crash.
"""
import sys, os, io, zipfile, pathlib, re
from PIL import Image, ImageDraw
from engine import root

def main(args):
    every = "--every" in args; args = [a for a in args if a != "--every"]
    files = sorted((root / "replays").glob("*.zip"), key=lambda f: f.stat().st_mtime)
    if not args:
        for f in files: print(f.name, f.stat().st_size // 1024, "KB")
        return print(__doc__ if not files else "")
    if not files and args[0] == "last": return print("there are no replays yet, F8 in the game saves one")
    path = files[-1] if args[0] == "last" else pathlib.Path(args[0]) if pathlib.Path(args[0]).exists() else root / "replays" / args[0]
    lo, hi = (float(args[1]), float(args[2])) if len(args) > 2 else (-99, 99)
    z = zipfile.ZipFile(path); head, body = z.read("timeline.txt").decode(errors="replace").split("\n\n", 1)
    rows = [(float(m[1]), m[2]) for l in body.splitlines() if (m := re.match(r"\s*(-?[\d.]+) (.*)", l))]
    rows = [r for r in rows if lo <= r[0] <= hi]
    pics = [(t, s[8:]) for t, s in rows if s.startswith("PICTURE ")]
    print(path.name + "\n" + head + "\n")
    was = None
    for t, s in rows:
        if s.startswith("PICTURE"): continue
        if s.startswith("INPUT"):
            keys = s[6:].split("|")[0].strip(); slow = re.search(r"slowest (\d+)", s)
            if keys == was and not (slow and int(slow[1]) > 40): continue
            was = keys
        print(f"{t:7.2f} {s}")
    if not pics: return print("no pictures in that part")
    pick = pics if every else [pics[round(i * (len(pics) - 1) / max(min(16, len(pics)) - 1, 1))] for i in range(min(16, len(pics)))]
    cols = min(4, len(pick)); ims = [Image.open(io.BytesIO(z.read(n))) for _, n in pick]
    w = 480; h = round(w * ims[0].height / ims[0].width); sheet = Image.new("RGB", (cols * w, -(-len(ims) // cols) * h)); d = ImageDraw.Draw(sheet)
    for i, im in enumerate(ims):
        x, y = i % cols * w, i // cols * h; sheet.paste(im.resize((w, h)), (x, y)); d.rectangle((x, y, x + 62, y + 14), fill="black"); d.text((x + 3, y + 1), f"{pick[i][0]:.1f} s", fill="white")
    out = root / "logs/shots/replay.png"; out.parent.mkdir(parents=True, exist_ok=True); sheet.save(out); print("\npictures:", out)

try: main(sys.argv[1:]); sys.stdout.flush()
except OSError as e:
    if e.errno not in (22, 32): raise
    os._exit(0)
