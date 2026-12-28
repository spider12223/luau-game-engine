import pathlib
root = pathlib.Path(__file__).resolve().parent.parent
info = dict(l.split("=", 1) for l in (root / "game.txt").read_text(encoding="utf8").splitlines() if "=" in l)
exe = root / (info.get("exe", "Game") + ".exe")
