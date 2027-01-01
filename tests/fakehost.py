#!/usr/bin/env python3
"""
fakehost.py - mockserver.py with a few files in it, which also announces itself
to the app on this machine as the host "MOCK", so that the app's windows can be
looked at without an Amiga.  With AutoConnect on for MOCK the app opens its
file window by itself.
"""
import socket, struct, threading, time
import mockserver as mock

for path, size in (("RAM:Read me first.txt", 1200), ("RAM:Picture [1].iff", 48000),
                   ("RAM:Demo.exe", 310000), ("RAM:Music/Song.mod", 96000), ("RAM:Empty", 0)):
    mock.FILES[path.lower()] = (path, b"x" * size)
mock.DIRS.add("ram:music")

announce = struct.pack(">III32s32s32s32s", mock.MAGIC, 0x21, 12 + 4 * 32,
                       b"MOCK", b"ApolloOS", b"R10", b"V4-SA (StandAlone)")


def announcer():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    while True:
        s.sendto(announce, ("127.0.0.1", 30301))
        time.sleep(1)


threading.Thread(target=announcer, daemon=True).start()
mock.main()
