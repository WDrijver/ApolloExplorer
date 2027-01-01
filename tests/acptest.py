#!/usr/bin/env python3
"""
acptest.py - what does acp do when things go wrong?  Runs acp against
tests/mockserver.py on this machine (no Amiga needed) and checks that every
failure ends by itself, with an exit code that is not 0 and without a crash,
and that good transfers are byte-exact.

Usage:  tests/acptest.py path/to/acp [name of one test]
"""
import os, shutil, subprocess, sys, tempfile, threading, time
from types import SimpleNamespace
import mockserver as mock

ACP = os.path.abspath(sys.argv[1])
ONLY = sys.argv[2] if len(sys.argv) > 2 else None
HOST = "127.0.0.1"
tmp = tempfile.mkdtemp(prefix="acptest")
results = []


def put(path, data):
    with mock.LOCK:
        mock.FILES[path.lower()] = (path, data)
        while "/" in path:
            path = path.rpartition("/")[0]
            mock.DIRS.add(path.lower())


def acp(*args, limit=30):
    t = time.time()
    try:
        p = subprocess.run([ACP, *args], capture_output=True, text=True, errors="replace", timeout=limit, cwd=tmp)
        return SimpleNamespace(rc=p.returncode, out=p.stdout + p.stderr, t=time.time() - t)
    except subprocess.TimeoutExpired as e:
        return SimpleNamespace(rc="HANGS", out=str(e.stdout or ""), t=time.time() - t)


def check(name, r, ok, want):
    results.append(ok)
    print(f"{'PASS' if ok else 'FAIL'}  {name:34} exit {r.rc} after {r.t:.1f} s; wanted {want}", flush=True)
    if not ok and r.out.strip():
        print("      " + r.out.strip().replace("\r", "\n").splitlines()[-1][:150])


def fails(name, *args, **kw):
    if ONLY and ONLY not in name:
        return
    r = acp(*args, **kw)
    check(name, r, isinstance(r.rc, int) and r.rc > 0, "an error")


def works(name, args, test):
    if ONLY and ONLY not in name:
        return
    r = acp(*args)
    try:
        good = test()
    except OSError:
        good = False
    check(name, r, r.rc == 0 and good, "success")


def local(name, data=None):
    p = os.path.join(tmp, name)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    if data is None:
        return open(p, "rb").read()
    open(p, "wb").write(data)
    return p


sys.argv = [sys.argv[0], "--quiet"]  # mockserver.main() reads it
threading.Thread(target=mock.main, daemon=True).start()
time.sleep(0.5)
big = os.urandom(500000)
os.mkdir(os.path.join(tmp, "dl"))

# downloads
put("RAM:good.bin", big)
works("download", (f"{HOST}:RAM/good.bin", "dl"), lambda: local("dl/good.bin") == big)
put("RAM:empty", b"")
works("download an empty file", (f"{HOST}:RAM/empty", "dl"), lambda: local("dl/empty") == b"")
put("RAM:odd [1] (x) #&'!.txt", big[:777])
works("download, brackets in the name", (f"{HOST}:RAM/odd [1] (x) #&'!.txt", "dl"),
      lambda: local("dl/odd [1] (x) #&'!.txt") == big[:777])
works("download, other upper/lower case", (f"{HOST}:RAM/GOOD.BIN", "dl"),
      lambda: any(n.lower() == "good.bin" for n in os.listdir(os.path.join(tmp, "dl"))))
for i in range(3):
    for j in range(5):
        put(f"RAM:tree/d{i}/f{j}", big[:i * 40000 + j])
put("RAM:tree/zero", b"")
works("download a tree", ("-r", f"{HOST}:RAM/tree", "dl"),
      lambda: all(local(f"dl/tree/d{i}/f{j}") == big[:i * 40000 + j] for i in range(3) for j in range(5)))
for i in range(6000):
    put(f"RAM:many/a file with quite a long name {i:05}", b"x")
works("list a directory of 6000 files", ("-d", f"{HOST}:RAM/many"), lambda: True)
fails("download, no such file", f"{HOST}:RAM/nothere", "dl")
fails("download into a missing folder", f"{HOST}:RAM/good.bin", "nofolder")
for w in ("refuse", "midfail", "dropmid"):
    put(f"RAM:{w}.bin", big)
    fails(f"download, {w}", f"{HOST}:RAM/{w}.bin", "dl")
put("RAM:silent.bin", big)
fails("download, silent", f"{HOST}:RAM/silent.bin", "dl", limit=90)
if os.name == "posix" and os.geteuid() != 0:  # root and Windows can write there
    os.mkdir(os.path.join(tmp, "ro"), 0o555)
    fails("download into a read-only folder", f"{HOST}:RAM/good.bin", "ro")

# uploads
src = local("up.bin", big)
works("upload", (src, f"{HOST}:RAM/"), lambda: mock.FILES["ram:up.bin"][1] == big)
local("ut/a/one", b"1"); local("ut/a/b/two", big); local("ut/zero", b"")
works("upload a tree", ("-r", os.path.join(tmp, "ut"), f"{HOST}:RAM/"),
      lambda: mock.FILES.get("ram:ut/a/b/two", (0, 0))[1] == big and "ram:ut/zero" in mock.FILES)
fails("upload, no such file", "nothere", f"{HOST}:RAM/")
fails("upload a directory without -r", os.path.join(tmp, "ut"), f"{HOST}:RAM/")
for w in ("refuse", "midfail", "dropmid"):
    fails(f"upload, {w}", local(f"{w}.bin", big), f"{HOST}:RAM/")
fails("upload, silent", local("silent.bin", big), f"{HOST}:RAM/", limit=90)
fails("nobody at the address", f"192.0.2.1:RAM/x", "dl")

shutil.rmtree(tmp, ignore_errors=True)
print(f"{results.count(True)} of {len(results)} passed")
sys.exit(0 if all(results) else 1)
