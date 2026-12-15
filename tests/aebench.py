#!/usr/bin/env python3
"""aebench.py - transfer speed of the ApolloExplorer server, both ways.

Uses the protocol client of aetest.py (no Qt code), so the numbers are the
server's and the network's.  Every run works in its own drawer on the Amiga
(default RAM:aebench), so the disk does not limit it, and deletes it at the
end.

    tests/aebench.py --host <amiga> [--mb 16] [--small 100] [--repeat 3]

Measures, each --repeat times (the best and the median are printed):
  big upload    one --mb MB file, PC -> Amiga
  big download  the same file back, checked byte for byte
  small up      --small files of 8 KB, each its own PUT_FILE
  small down    the same files back, each its own GET_FILE
"""
import argparse
import os
import statistics
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import aetest  # noqa: E402


def run(host, mb, small, drawer):
    big = os.urandom(mb * 1024 * 1024)
    smalls = [os.urandom(8192) for _ in range(small)]
    s = aetest.Session(host, timeout=30.0).open()
    try:
        s.mkdir(drawer)
        res = {}
        t = time.monotonic()
        s.upload(f"{drawer}/big", big)
        res["big upload"] = len(big) / (time.monotonic() - t) / 1e6
        t = time.monotonic()
        back = s.download(f"{drawer}/big")
        res["big download"] = len(big) / (time.monotonic() - t) / 1e6
        if back != big:
            raise aetest.ProtocolError("big download differs from upload")
        s.delete(f"{drawer}/big")
        t = time.monotonic()
        for i, d in enumerate(smalls):
            s.upload(f"{drawer}/s{i}", d)
        dt = time.monotonic() - t
        res["small up"] = dt / small * 1000
        t = time.monotonic()
        for i, d in enumerate(smalls):
            if s.download(f"{drawer}/s{i}") != d:
                raise aetest.ProtocolError(f"small file {i} differs")
        dt = time.monotonic() - t
        res["small down"] = dt / small * 1000
        s.delete(drawer, is_dir=True)
        return res
    finally:
        s.close()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", required=True)
    ap.add_argument("--mb", type=int, default=16)
    ap.add_argument("--small", type=int, default=100)
    ap.add_argument("--repeat", type=int, default=3)
    ap.add_argument("--drawer", default="RAM:aebench")
    a = ap.parse_args()
    runs = [run(a.host, a.mb, a.small, a.drawer) for _ in range(a.repeat)]
    units = {"big upload": "MB/s", "big download": "MB/s", "small up": "ms/file", "small down": "ms/file"}
    for k, u in units.items():
        v = [r[k] for r in runs]
        best = max(v) if u == "MB/s" else min(v)
        print(f"{k:13s} best {best:7.2f}  median {statistics.median(v):7.2f} {u}")


if __name__ == "__main__":
    main()
