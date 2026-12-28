"""Read all game code and list mistakes without starting the game.

  python tools/check.py          every file in game/
  python tools/check.py --all    also small things, like names nobody uses

It finds names that do not exist, also Host functions, files and things asked
from another file, functions written twice, and conditions that always give the
same answer, and sounds that are not there. Run it after every change, it takes a few seconds.
"""
import re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
from engine import root

GIVEN = {"Host", "Vector3", "CFrame", "Color3", "Random", "task", "script", "warn"}
QUIET = {"SameLineStatement", "MultiLineStatement", "LocalShadow", "ImplicitReturn", "UnknownType", "DuplicateCondition", "TypeError", "ForRange"}
SMALL = {"LocalUnused", "ImportUnused", "FunctionUnused"}

def read(files):
    return subprocess.run([str(root / "tools/bin/luau-analyze.exe"), "--formatter=plain", *files], cwd=root, capture_output=True, text=True, encoding="utf8", errors="replace").stdout

def names():
    """Host functions, and for every file what it hands out. None when that cannot be known."""
    engine = (root / "engine/script.cpp").read_text(encoding="utf8", errors="replace")
    host = set(re.findall(r'\{ "(\w+)", h[A-Z]\w* \}', engine)) | set(re.findall(r"\bHost\.(\w+)(?=\(| =[^=])", engine))
    code = {f.stem: re.sub(r"--\[\[.*?\]\]|--[^\n]*", lambda m: "\n" * m[0].count("\n"), f.read_text(encoding="utf8", errors="replace")) for f in (root / "game").glob("*.luau")}
    gives, uses, every = {}, {}, {}
    for file, text in code.items():
        uses[file] = {}
        for m in re.finditer(r"(?m)^local ([\w, ]+?) = ((?:require\(\"\./\w+\"\)(?:, )?)+)$", text):
            for a, b in zip(m[1].split(","), re.findall(r'"\./(\w+)"', m[2])): uses[file][a.strip()] = b
        every[file] = dict(uses[file])
        for a in [a for a in uses[file] if len(re.findall(rf"\b(?:local|for|function)\b[^=\n]*?\b{a}\b(?=[^=\n]*?(?: = | in |\)|\n))", text)) > 1]: del uses[file][a]
        back = re.search(r"\nreturn (\w+)\s*$", text); own = back and back[1]
        made = own and re.search(rf"\nlocal {own}(?:: \w+)? = (\{{.*?\}})(?=\n)", "\n" + text, re.S)
        if not made or re.search(rf"\b{own}\[(?!\")|setmetatable\({own}\b|\bin {own} do|table\.insert\({own},", text): gives[file] = None; continue
        gives[file] = set(re.findall(r"[{,;\s](\w+) = ", made[1])) | set(re.findall(rf"\b{own}[.:](\w+)(?=\(|[^=~<>\n]*? [-+*/.]*=(?!=))", text)) | set(re.findall(rf'\b{own}\["(\w+)"\] =', text))
    for file, short in every.items():
        for a, b in short.items():
            if gives.get(b) is not None: gives[b] |= set(re.findall(rf"\b{a}\.(\w+)(?=[^=~<>\n]*? [-+*/.]*=(?!=))", code[file]))
    return host, code, gives, uses

def crossed():
    host, code, gives, uses = names()
    for file, text in code.items():
        for n, line in enumerate(text.split("\n"), 1):
            for m in re.finditer(r"\bHost\.(\w+)", line):
                if m[1] not in host: yield f"{file}.luau", n, f"Host.{m[1]} does not exist"
            for m in re.finditer(r'require\("\./(\w+)"\)', line):
                if m[1] not in code: yield f"{file}.luau", n, f"there is no file game/{m[1]}.luau"
            for m in re.finditer(r"(?<![\w.:])(\w+)\.(\w+)", line):
                there = uses[file].get(m[1]); known = gives.get(there)
                if known is not None and m[2] not in known: yield f"{file}.luau", n, f"{m[1]}.{m[2]} does not exist, game/{there}.luau never sets it"

def silent():
    have = {f.stem for f in (root / "assets/sfx").glob("*.wav")}
    for f in (root / "game").glob("*.luau"):
        for n, line in enumerate(f.read_text(encoding="utf8", errors="replace").split("\n"), 1):
            for name in re.findall(r'\bSounds\.(?:ui|at)\("(\w+)"', line):
                if name not in have and name + "1" not in have: yield f.name, n, f"there is no sound {name}"

def main():
    files = sorted(f"game/{f.name}" for f in (root / "game").glob("*.luau"))
    with ThreadPoolExecutor(4) as pool: text = "".join(pool.map(read, (files[i::4] for i in range(4))))
    found = set(crossed()) | set(silent())
    for m in re.finditer(r"(?:.*[/\\])?(\w+\.luau):(\d+):\S* \(W?E?\d+\) (\w+): (.*)", text):
        file, line, kind, why = m[1], int(m[2]), m[3], m[4]
        name = re.match(r"Unknown global '(\w+)'", why)
        if name and name[1] not in GIVEN: found.add((file, line, f"{name[1]} does not exist here"))
        elif kind not in QUIET and (kind not in SMALL or "--all" in sys.argv): found.add((file, line, f"{kind}: {why}"))
    for file, line, why in sorted(found): print(f"game/{file}:{line} {why[:200]}")
    print(f"{len(found)} mistakes in {len(files)} files" if found else f"code ok: {len(files)} files")
    sys.exit(bool(found))

main()
