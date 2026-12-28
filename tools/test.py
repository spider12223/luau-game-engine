"""Test everything and print one list.

  python tools/test.py                     every test in tests.txt, each in a new random world
  python tools/test.py menu land           only these, a name also matches its start: "work"
  python tools/test.py land --worlds=8     the same test in 8 random worlds
  python tools/test.py land --seed=1234    again in the world that failed
  python tools/test.py --jobs=3            fewer games at once, use it while someone plays
  python tools/test.py --list              what each test is

A test passes when the game ended by itself, without errors, and checked or
pictured something. After a failure look at the log it names and at the newest
file in replays: python tools/replay.py last
"""
import sys, re, time, random, secrets, subprocess, threading, os
from concurrent.futures import ThreadPoolExecutor
from engine import root, exe

def load():
    tests, both = {}, ""
    for line in (root / "tests.txt").read_text(encoding="utf8").splitlines():
        if not line.strip() or line.startswith("#"): continue
        name, rest = (s.strip() for s in line.split("|", 1))
        if name == "all": both = rest; continue
        limit, runs = (s.strip() for s in rest.split("|", 1)); tests[name] = (int(limit), runs)
    return tests, both

def clean(s): return re.sub(r"[^\w-]", "_", s)

def game(cmd, log, limit, out, i):
    with open(log, "w", encoding="utf8", errors="replace") as f:
        p = subprocess.Popen(cmd, cwd=root, stdout=f, stderr=subprocess.STDOUT, creationflags=subprocess.BELOW_NORMAL_PRIORITY_CLASS)
        try: out[i] = p.wait(limit)
        except subprocess.TimeoutExpired: p.kill(); p.wait(); out[i] = "late"

def one(name, limit, runs, both, seed):
    port, code = 20000 + random.randrange(20000), "".join(secrets.choice("23456789ABCDEFGHJKMNPQRSTUVWXYZ") for _ in range(8))
    began = time.time()
    if runs.startswith("$"):
        p = subprocess.run([sys.executable if a == "python" else a for a in runs[1:].split()], cwd=root, capture_output=True, text=True, errors="replace")
        return name, None, p.returncode == 0, (p.stdout + p.stderr).strip().split("\n")[-6:] if p.returncode else [], (p.stdout.strip().split("\n") or [""])[-1][:70], time.time() - began, []
    bits = re.split(r"(\+\+|>>)", runs); parts, after = bits[::2], [False] + [b == ">>" for b in bits[1::2]]; out, threads, logs = {}, [], []
    for i, part in enumerate(parts):
        if after[i]:
            for t in threads: t.join()
        words = part.split(); wait = float(words.pop(0)[1:]) if words and words[0].startswith("@") else 0
        time.sleep(wait)
        given = {w.split("=")[0] for w in words}
        args = words + [w for w in both.split() if w.split("=")[0] not in given]
        args = [a.replace("{port}", str(port)).replace("{code}", code) for a in args]
        if "--seed" not in given: args.append(f"--seed={seed}")
        args.append(f"--tag={clean(name)}{i or ''}_")
        log = root / f"logs/tests/{clean(name)}_{seed}{'_' + str(i + 1) if len(parts) > 1 else ''}.txt"; logs.append(log)
        t = threading.Thread(target=game, args=([str(exe), "--hidden", "--tape=1", *args], log, max(limit - (time.time() - began), 5), out, i)); t.start(); threads.append(t)
    for t in threads: t.join()
    why, good, pictures = [], 0, 0
    for i, log in enumerate(logs):
        s = log.read_text(encoding="utf8", errors="replace"); who = f"player {i + 1}: " if len(logs) > 1 else ""
        v = re.search(r"verdict: (\d+) passed, (\d+) failed", s); good += int(v[1]) if v else 0
        pictures += len(re.findall(r"INFO  shot", s))
        why += [who + e.strip()[:150] for e in dict.fromkeys(re.findall(r"ERROR \S+ +(.*)", s))][:6]
        if out[i] == "late": why.append(f"{who}not finished after {limit} seconds")
        elif "end after" not in s: why.append(f"{who}the game crashed, code {out[i]}")
        if not v and "INFO  shot" not in s and len(logs) == 1: why.append("it checked nothing")
    return name, seed, not why, why, f"{good} checks" + (f", {pictures} pictures" if pictures else ""), time.time() - began, logs

def main(args):
    opt = dict((a[2:].split("=", 1) + ["1"])[:2] for a in args if a.startswith("--")); names = [a for a in args if not a.startswith("--")]
    tests, both = load()
    if "help" in opt: return print(__doc__)
    if "list" in opt: return print("\n".join(f"{n:16} {l:4} s  {r}" for n, (l, r) in tests.items()))
    pick = [n for n in tests if not names or n in names or any(n.startswith(x + " ") for x in names)]
    if not pick: return print("no such test, see --list")
    worlds = int(opt.get("worlds", 1)); jobs = int(opt.get("jobs", max(1, min((os.cpu_count() or 4) // 3, 5))))
    (root / "logs/tests").mkdir(parents=True, exist_ok=True); (root / "logs/shots").mkdir(parents=True, exist_ok=True)
    work = [(n, *tests[n], both, int(opt["seed"]) if "seed" in opt else random.randrange(1, 100000)) for _ in range(worlds) for n in pick]
    work.sort(key=lambda w: -w[1] * (1 + w[2].count("++"))); began = time.time(); bad = []
    print(f"{len(work)} runs, {jobs} at a time", flush=True)
    with ThreadPoolExecutor(jobs) as pool:
        for f in [pool.submit(one, *w) for w in work]: f.add_done_callback(lambda f: show(f.result(), bad))
    print(f"\n{len(work) - len(bad)} of {len(work)} passed in {time.time() - began:.0f} s")
    for name, seed, _, why, _, _, logs in bad:
        print(f"\nFAILED {name}" + (f", again with: python tools/test.py \"{name}\" --seed={seed}" if seed else ""))
        for w in why: print("   ", w)
        for l in logs: print("    log:", l.relative_to(root))
    return 1 if bad else 0

lock = threading.Lock()
def show(r, bad):
    with lock:
        name, seed, ok, why, what, took, _ = r
        if not ok: bad.append(r)
        print(f"{'ok    ' if ok else 'FAILED'} {name:18} {('world ' + str(seed)) if seed else '':12} {took:4.0f} s  {what if ok else (why or ['?'])[0][:110]}", flush=True)

sys.exit(main(sys.argv[1:]))
