"""Turn the game into a Roblox place, to open in Roblox Studio.

  python tools/roblox.py FILE.rbxlx                the whole game
  python tools/roblox.py FILE.rbxlx --main=Street  start with another file than Main
  python tools/roblox.py FILE.rbxlx --seed=5       game options, read with Host.arg

roblox/Host.luau does the work of the engine there. Every file in roblox/ is
used instead of the file with the same name in game/. The last lines tell what
the game uses that Roblox does not have yet.
"""
import re, sys
from engine import root, info

FONTS = {"Source Sans Pro": "SourceSansBold", "Source Sans Pro SemiBold": "SourceSansSemibold", "Oswald": "Oswald", "Special Elite": "SpecialElite", "Permanent Marker": "PermanentMarker"}
MOST = 200_000
if len(sys.argv) < 2 or sys.argv[1].startswith("-"): sys.exit(__doc__)
args = dict((a[2:].split("=", 1) + ["1"])[:2] for a in sys.argv[2:])
main = args.pop("main", "Main")
fonts = [FONTS.get(info[f"font{i}"].split(",")[1].strip(), "SourceSansSemibold") for i in range(8) if f"font{i}" in info] or ["SourceSansSemibold"]
quote = lambda s: '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'
sounds = {}
ids = root / "roblox/sounds.txt"
if ids.exists(): sounds = dict(l.split("=", 1) for l in ids.read_text(encoding="utf8").splitlines() if "=" in l)
files = {"Info": "return { args = { " + ", ".join(f"[{quote(k)}] = {quote(v)}" for k, v in args.items()) + " }, fonts = { " + ", ".join(f"Enum.Font.{f}" for f in fonts) + " }, sounds = { " + ", ".join(f"[{quote(k)}] = {quote(v)}" for k, v in sounds.items()) + " } }\n"}
todo, uses = ["Host", main], {}
while todo:
    name = todo.pop()
    if name in files: continue
    path = next((p for p in (root / f"roblox/{name}.luau", root / f"game/{name}.luau") if p.exists()), None)
    if not path: sys.exit(f"there is no {name}.luau")
    code = path.read_text(encoding="utf8")
    todo += re.findall(r'require\("\./(\w+)"\)', code)
    if name != "Host" and "Host." in code:
        for k in re.findall(r"\bHost\.(\w+)", code): uses.setdefault(k, set()).add(name)
        head = re.match(r"(?:--!.*\n)*", code).end()
        code = code[:head] + 'local Host = require("./Host") ' + code[head:]
    files[name] = code
    if len(code) > MOST: print(f"{name}.luau has {len(code)} letters. Roblox Studio cannot save scripts over {MOST}, split it or put a smaller one in roblox/")

n = 0
def item(kind, name, inside="", props=""):
    global n; n += 1
    return f'<Item class="{kind}" referent="R{n}"><Properties><string name="Name">{name}</string>{props}</Properties>{inside}</Item>\n'
def script(kind, name, code): return item(kind, name, props='<ProtectedString name="Source"><![CDATA[' + code.replace("]]>", "]]]]><![CDATA[>") + "]]></ProtectedString>")
START = f'''local folder = game:GetService("ReplicatedStorage"):WaitForChild("Game")
while #folder:GetChildren() < {len(files)} do task.wait() end
local Host = require(folder.Host)
Host.run(require(folder[{quote(main)}]))
'''
SERVER = '''local Physics = game:GetService("PhysicsService")
Physics:RegisterCollisionGroup("Bits")
Physics:CollisionGroupSetCollidable("Bits", "Bits", false)
'''
place = '<roblox version="4">\n' + "".join((
    item("Workspace", "Workspace", props='<bool name="StreamingEnabled">false</bool>'),
    item("Lighting", "Lighting", props='<bool name="GlobalShadows">true</bool><token name="Technology">4</token>'),
    item("Players", "Players", props='<bool name="CharacterAutoLoads">false</bool>'),
    item("ReplicatedStorage", "ReplicatedStorage", item("Folder", "Game", "".join(script("ModuleScript", k, files[k]) for k in sorted(files)))),
    item("ServerScriptService", "ServerScriptService", script("Script", "Setup", SERVER)),
    item("StarterPlayer", "StarterPlayer", item("StarterPlayerScripts", "StarterPlayerScripts", script("LocalScript", "Start", START) + script("ModuleScript", "PlayerModule", "return {}\n"))),
)) + "</roblox>\n"
open(sys.argv[1], "w", encoding="utf8", newline="\n").write(place)
host = (root / "roblox/Host.luau").read_text(encoding="utf8")
has = set(re.findall(r"^(?:function )?Host\.(\w+)", host, re.M))
empty = set(re.findall(r'"(\w+)"', re.search(r"for _, k in \{ (.*?) \} do Host\[k\]", host).group(1))) | {"online", "mail", "serve", "join", "read", "length", "describe", "shot"}
print(f"{sys.argv[1]}: {len(files)} scripts, {len(place) // 1000} KB")
for title, names in (("does nothing in Roblox", sorted(k for k in uses if k in empty)), ("missing in Roblox", sorted(k for k in uses if k not in has | empty | {"roblox"}))):
    if names: print(f"{title}: " + ", ".join(f"{k} ({', '.join(sorted(uses[k])[:3])})" for k in names))
