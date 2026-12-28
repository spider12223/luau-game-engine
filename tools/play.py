"""Play the game through commands, so an AI can press keys, look and ask.

  python tools/play.py start [--name=a] [--window] [--live] [game options]
  python tools/play.py "key W 2" "turn 300 0" "shot street" "state"
  python tools/play.py help        this text, and the names of all commands when the game runs
  python tools/play.py stop

  state                    what the game says about itself
  shot NAME                picture in logs/shots/NAME.png
  what                     what the crosshair points at, for shots and for walking
  key W 2                  hold a key for 2 seconds, "key W+Shift 1" holds two
  turn X Y                 move the mouse to look around, in pixels
  mouse X Y, click X Y, drag X0 Y0 X1 Y1, wheel 1, type TEXT      menus
  wait 3, until 10 CODE    let time pass, or wait until something is true
  lua CODE                 run code in the game, print and return show up
  replay, quit

Each argument is one command. The game holds still between commands, so take
your time. --live keeps it running, needed when other players are connected.
"""
import sys, time, subprocess, pathlib
from engine import root, exe

def send(name, text, patience=0.0):
    end = time.time() + patience
    while True:
        try:
            with open(rf"\\.\pipe\{name}", "r+b", buffering=0) as p:
                p.write(text.encode() + b"\0")
                got = b""
                while True:
                    try: b = p.read(65536)
                    except OSError: break
                    if not b: break
                    got += b
                return got.decode(errors="replace")
        except OSError:
            if time.time() > end: return None
            time.sleep(0.1)

def main(args):
    name = "engine_" + root.name
    for a in [a for a in args if a.startswith("--name=")]: args.remove(a); name = "engine_" + a[7:]
    if not args or args[0] in ("-h", "--help"): return print(__doc__)
    if args[0] == "start":
        if send(name, "state") is not None: return print("it is already running, use it or stop it first")
        args = args[1:]; run = [str(exe), f"--remote={name}"]
        if "--live" in args: args.remove("--live"); run.append("--live=1")
        if "--window" in args: args.remove("--window"); run.append("--windowed")
        else: run += ["--hidden", "--mute=1", "--tape=1"] + (["--real=1"] if "--live=1" in run else [])
        if not any(a.startswith("--size=") for a in args): args.append("--size=1280x720")
        game = subprocess.Popen(run + args, cwd=root, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=subprocess.CREATE_NEW_PROCESS_GROUP | subprocess.DETACHED_PROCESS)
        for _ in range(60):
            got = send(name, "wait 0.5\nstate", 1)
            if got is not None: return print("running\n" + got)
            if game.poll() is not None: return print(f"the game closed right away, code {game.returncode}, see the newest file in logs")
        return print("the game does not answer")
    if args[0] == "help": print(__doc__)
    text = "quit" if args[0] == "stop" else sys.stdin.read() if args == ["-"] else "\n".join(args)
    got = send(name, text, 2)
    if args[0] == "stop" and got is not None:
        for _ in range(50):
            if send(name, "state") is None: break
            time.sleep(0.2)
    print("the game is not running, begin with: python tools/play.py start" if got is None else got.rstrip() or "done")

main(sys.argv[1:])
