#!/usr/bin/env python3
"""
guitest.py - the app's upload and download dialogs against tests/mockserver.py on
this machine.  No Amiga and no screen needed.

Build:  mkdir b && cd b && qmake ../tests/guitest/guitest.pro && make -j8
Usage:  tests/guitest.py path/to/guitest [name of one test]
"""
import os, shutil, subprocess, sys, tempfile, threading, time
import mockserver as mock

EXE = os.path.abspath(sys.argv[1])
ONLY = sys.argv[2] if len(sys.argv) > 2 else None
tmp = tempfile.mkdtemp(prefix="guitest")
os.mkdir(tmp + "/dl")
sys.argv = [sys.argv[0], "--quiet", "--slow", "20"]
threading.Thread(target=mock.main, daemon=True).start()
time.sleep(0.5)
big = os.urandom(2000000)
results = []


def run(name, limit, mode, target, *paths, want, test):
    if ONLY and ONLY not in name:
        return
    t = time.time()
    p = subprocess.run([EXE, "127.0.0.1", str(limit), mode, target, *paths], capture_output=True, text=True,
                       errors="replace", env=dict(os.environ, QT_QPA_PLATFORM="offscreen", QT_LOGGING_RULES="*=false"))
    ok = p.returncode == want and test()
    results.append(ok)
    says = {0: "all done", 1: "message box", 3: "NEVER ENDS"}
    print(f"{'PASS' if ok else 'FAIL'}  {name:38} {says.get(p.returncode, p.returncode)} after {time.time() - t:.1f} s;"
          f" wanted {says[want]}{'' if test() else ', FILES WRONG'}", flush=True)
    for line in p.stdout.splitlines():
        if line.startswith("box:"):
            print("      " + line[:160])


def up(name, data=big):
    open(f"{tmp}/{name}", "wb").write(data)
    return f"{tmp}/{name}"


def remote(*names):
    return lambda: all(mock.FILES.get("ram:" + n, (0, 0))[1] == open(f"{tmp}/{n}", "rb").read() for n in names)


def there(*names):
    for n in names:
        mock.FILES["ram:" + n] = ("RAM:" + n, big)
    return ["RAM:" + n for n in names]


def local(*names):
    return lambda: all(os.path.exists(f"{tmp}/dl/{n}") and open(f"{tmp}/dl/{n}", "rb").read() == big for n in names)


yes = lambda: True
run("upload two files", 30, "up", "RAM:", up("u1"), up("u2"), want=0, test=remote("u1", "u2"))
os.makedirs(tmp + "/ut/a/b"); up("ut/a/one", b"1"); up("ut/a/b/two"); up("ut/zero", b"")
run("upload a tree with an empty file", 30, "up", "RAM:", tmp + "/ut", want=0, test=remote("ut/a/one", "ut/a/b/two", "ut/zero"))
run("upload, refused", 30, "up", "RAM:", up("refuse1"), want=1, test=yes)
run("upload, dropped once", 40, "up", "RAM:", up("a1"), up("dropmid.once"), up("z1"), want=0,
    test=remote("a1", "dropmid.once", "z1"))
run("upload, last file silent once", 60, "up", "RAM:", up("silent.once"), want=0, test=remote("silent.once"))
run("upload, always dropped", 90, "up", "RAM:", up("dropmid.up"), want=1, test=yes)
run("upload, never complete", 60, "up", "RAM:", up("midfail.up"), want=1, test=yes)
run("upload after a cancelled one", 30, "cancelup", "RAM:", up("cancelled"), up("after"), want=0,
    test=lambda: remote("after")() and mock.FILES["ram:cancelled"][1] != big)
run("download two files", 30, "down", tmp + "/dl", *there("d1", "d2"), want=0, test=local("d1", "d2"))
run("download, refused", 30, "down", tmp + "/dl", *there("refuse2"), want=1, test=yes)
run("download, second of three dropped once", 40, "down", tmp + "/dl", *there("b1", "dropmid2.once", "b2"), want=0,
    test=local("b1", "dropmid2.once", "b2"))
run("download, silent once", 60, "down", tmp + "/dl", *there("silent2.once", "b3"), want=0,
    test=local("silent2.once", "b3"))
run("download, always dropped", 90, "down", tmp + "/dl", *there("dropmid.dn"), want=1, test=yes)
shutil.rmtree(tmp, ignore_errors=True)
print(f"{results.count(True)} of {len(results)} passed")
sys.exit(0 if all(results) else 1)
