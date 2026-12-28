"""Run code inside Roblox Studio through Roblox's own MCP server.

  python tools/studio.py                       list what the server can do
  python tools/studio.py --about=NAME          how to use one of its tools
  python tools/studio.py FILE.luau             run a file in Edit mode, print what it returns
  python tools/studio.py --call=NAME k=v ...   use one of its tools

Studio must be open with "Enable Studio as MCP server" on (Assistant, ..., Manage MCP Servers).
Pictures that come back are saved in logs/shots/studio.png.
"""
import base64, json, os, pathlib, queue, subprocess, sys, threading, time
from engine import root

sys.stdout.reconfigure(encoding="utf8")
def connect():
    exe = sorted(pathlib.Path(os.environ["LOCALAPPDATA"], "Roblox/Versions").glob("*/StudioMCP.exe"), key=lambda p: p.stat().st_mtime)
    if not exe: sys.exit("Roblox Studio is not installed here, or it is too old")
    p = subprocess.Popen([str(exe[-1]), "--stdio"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, encoding="utf8", bufsize=1)
    lines, n = queue.Queue(), [0]
    threading.Thread(target=lambda: [lines.put(l) for l in p.stdout], daemon=True).start()
    def ask(method, params=None, limit=60):
        n[0] += 1
        p.stdin.write(json.dumps({"jsonrpc": "2.0", "id": n[0], "method": method, "params": params or {}}) + "\n")
        end = time.time() + limit
        while True:
            try: d = json.loads(lines.get(timeout=max(end - time.time(), 0.01)))
            except queue.Empty: sys.exit(f"no answer to {method} after {limit} s")
            if d.get("id") == n[0]: return d.get("result") or d
    ask("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "engine", "version": "1"}})
    p.stdin.write('{"jsonrpc":"2.0","method":"notifications/initialized"}\n')
    return p, ask

def show(result):
    for q in result.get("content", []) or [{"type": "text", "text": json.dumps(result)}]:
        if q["type"] == "image":
            f = root / "logs/shots/studio.png"; f.parent.mkdir(parents=True, exist_ok=True)
            f.write_bytes(base64.b64decode(q["data"])); print("saved", f)
        else: print(q.get("text", json.dumps(q)))

if __name__ == "__main__":
    p, ask = connect()
    try:
        a = sys.argv[1:]
        if not a:
            for t in ask("tools/list")["tools"]: print(t["name"], "-", t.get("description", "").replace("\n", " ")[:110])
        elif a[0].startswith("--about="):
            for t in ask("tools/list")["tools"]:
                if t["name"] == a[0][8:]: print(t["description"], json.dumps(t["inputSchema"], indent=1), sep="\n")
        else:
            named = a[0].startswith("--call=")
            args = dict((k, json.loads(v) if v[:1] in "[{" else v) for k, v in (x.split("=", 1) for x in a[1:]))
            if not named: args["code"] = pathlib.Path(a[0]).read_text(encoding="utf8")
            for _ in range(40):
                open_ = json.loads(ask("tools/call", {"name": "list_roblox_studios", "arguments": {}})["content"][0]["text"])["studios"]
                if open_: break
                time.sleep(1)
            else: sys.exit("no Studio answered in 40 s. Is one open with \"Enable Studio as MCP server\" on?")
            args = {"studio_id": open_[0]["id"], "datamodel_type": "Edit"} | args
            if a[0] == "--call=screen_capture": args.setdefault("capture_id", "ScreenCapture_1")
            show(ask("tools/call", {"name": a[0][7:] if named else "execute_luau", "arguments": args}, 200))
    finally: p.kill()
