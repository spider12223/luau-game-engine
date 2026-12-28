"""Build the engine. Only needed after a change in engine/, never for game code.

  python build.py

Needs Visual Studio 2022 or newer, or its Build Tools, with "Desktop development with C++".
"""
import subprocess, sys, os, pathlib, concurrent.futures as cf
root = pathlib.Path(__file__).resolve().parent
os.chdir(root)
sys.path.insert(0, str(root / "tools"))
from engine import info
name = info.get("exe", "Game")
obj = root / "obj"
obj.mkdir(exist_ok=True)
cache = obj / "env.txt"
if not cache.exists() or "=" not in cache.read_text():
    where = pathlib.Path(os.environ["ProgramFiles(x86)"], "Microsoft Visual Studio/Installer/vswhere.exe")
    found = subprocess.run([where, "-products", "*", "-version", "[17,", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"], capture_output=True, text=True).stdout.split("\n") if where.exists() else []
    found = [p for f in found if f.strip() and (p := pathlib.Path(f.strip(), "VC/Auxiliary/Build/vcvars64.bat")).exists()]
    if not found: sys.exit("No C++ compiler. Install the free Visual Studio Build Tools with \"Desktop development with C++\". Game code in game/ needs no build.")
    cache.write_text(subprocess.run(f'"{found[0]}" >nul && set', shell=True, capture_output=True, text=True).stdout)
env = dict(l.split("=", 1) for l in cache.read_text().splitlines() if "=" in l)
cl = next(p for d in env["Path" if "Path" in env else "PATH"].split(";") if (p := pathlib.Path(d) / "cl.exe").exists())
flags = "/nologo /c /std:c++20 /O2 /MD /EHsc /Zi /FS /fp:fast /W1 /D_CRT_SECURE_NO_WARNINGS /Ithird_party/luau/include".split()
newest = (root / "engine/core.h").stat().st_mtime
def one(src):
    o = obj / (src.stem + ".obj")
    if o.exists() and o.stat().st_mtime > max(src.stat().st_mtime, newest): return ""
    r = subprocess.run([str(cl), *flags, f"/Fo{o}", f"/Fd{obj / (src.stem + '.pdb')}", str(src.relative_to(root))], env=env, capture_output=True, text=True)
    if r.returncode and o.exists(): o.unlink()
    return "\n".join(l for l in r.stdout.splitlines() if "error" in l or "warning" in l)
src = sorted((root / "engine").glob("*.cpp"))
with cf.ThreadPoolExecutor(6) as ex: out = [x for x in ex.map(one, src) if x]
if out: print("\n".join(out)[:4000])
if any("error" in x for x in out): sys.exit(1)
libs = [str(p) for p in (root / "third_party/luau/lib").glob("*.lib")]
rc = root / "tools/setup/game.rc"
if rc.exists():
    libs.append(str(obj / "game.res"))
    subprocess.run(["rc.exe", "/nologo", f"/fo{obj / 'game.res'}", rc.name], env=env, cwd=rc.parent, shell=True, check=True)
r = subprocess.run([str(cl.parent / "link.exe"), "/nologo", "/DEBUG", "/PDBALTPATH:%_PDB%", "/INCREMENTAL:NO", "/SUBSYSTEM:WINDOWS", "/ENTRY:mainCRTStartup", f"/PDB:{obj / (name + '.pdb')}", f"/OUT:{name}.exe", *[str(obj / (s.stem + ".obj")) for s in src], *libs], env=env, capture_output=True, text=True)
if "LNK1104" in r.stdout: print(f"{name}.exe is still running, close it first")
print(r.stdout[-3000:] or f"built {name}.exe"); sys.exit(r.returncode)
