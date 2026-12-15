#!/usr/bin/env python3
"""Draw the status icons of the ApolloExplorer server and write them as C data.

    python3 Amiga/icons/mkstatusicons.py

Writes Amiga/statusicons.h: one complete tool icon (.info) per state, a
GlowIcon (OS 3.5+ palette-mapped image) with the old two-plane AE image as
the classic image.  AEStatusIcon.c writes them to T: and loads them with
GetDiskObject(): the AmigaOS 3.9 Workbench that ApolloOS uses refuses a
DiskObject built in memory with NewDiskObject() as AppIcon.  Also writes a
PNG preview and the .info file of every state to Amiga/icons/preview/.

The look follows the ApolloOS icon set: 48x48, grey with dark outlines, a
binary transparent colour. Colour is used only for the state: the arrow of
the active direction turns green, the badge shows blue (a client is
connected) or red (an error). Up = the Amiga sends, down = it receives.

No third-party Python modules: shapes are drawn with signed distances and
4x4 supersampling, then the colours are reduced to one palette per image.
"""
import math
import os
import struct
import zlib

W = H = 48
SS = 4
HERE = os.path.dirname(os.path.abspath(__file__))

STATES = ["idle", "connected", "receiving", "sending", "both", "error"]

OUTLINE = (24, 24, 24)

# Colours per image (index 0, transparent, included in the count below): the
# gradients need about 60; fewer keeps the Workbench's pen use low.
MAXCOLOURS = 63


# ------------------------------------------------------------ shapes (sdf)

def sd_roundrect(x, y, x0, y0, x1, y1, r):
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    hx, hy = (x1 - x0) / 2 - r, (y1 - y0) / 2 - r
    qx, qy = abs(x - cx) - hx, abs(y - cy) - hy
    return math.hypot(max(qx, 0), max(qy, 0)) + min(max(qx, qy), 0) - r


def sd_circle(x, y, cx, cy, r):
    return math.hypot(x - cx, y - cy) - r


def sd_poly(x, y, pts):
    d = 1e9
    inside = False
    n = len(pts)
    for i in range(n):
        ax, ay = pts[i]
        bx, by = pts[(i + 1) % n]
        ex, ey = bx - ax, by - ay
        wx, wy = x - ax, y - ay
        t = max(0.0, min(1.0, (wx * ex + wy * ey) / (ex * ex + ey * ey)))
        d = min(d, math.hypot(wx - ex * t, wy - ey * t))
        if (ay > y) != (by > y) and x < ax + (y - ay) * ex / (ey or 1e-9):
            inside = not inside
    return -d if inside else d


def arrow(cx, top, bottom, up, shaft=2.6, head=6.4, headlen=8.0):
    """Arrow polygon pointing up (or down) between top and bottom."""
    if up:
        hb = top + headlen
        return [(cx, top), (cx + head, hb), (cx + shaft, hb), (cx + shaft, bottom),
                (cx - shaft, bottom), (cx - shaft, hb), (cx - head, hb)]
    hb = bottom - headlen
    return [(cx, bottom), (cx - head, hb), (cx - shaft, hb), (cx - shaft, top),
            (cx + shaft, top), (cx + shaft, hb), (cx + head, hb)]


def lerp(a, b, t):
    t = max(0.0, min(1.0, t))
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


def grad(top_rgb, bottom_rgb, y0, y1):
    return lambda x, y: lerp(top_rgb, bottom_rgb, (y - y0) / (y1 - y0))


# ------------------------------------------------------------ the icon

GREY_ARROW = ((118, 118, 118), (58, 58, 58))
GREEN_ARROW = ((150, 236, 120), (22, 140, 52))
BLUE_BADGE = ((120, 190, 255), (22, 90, 190))
RED_BADGE = ((255, 130, 110), (180, 24, 24))


def layers(state):
    """Back to front: (sdf, colour function, outline width)."""
    out = []
    # the plate: a light grey rounded tile, like the ApolloOS drawers
    plate = lambda x, y: sd_roundrect(x, y, 4, 5, 40, 41, 7)
    out.append((plate, grad((246, 246, 246), (150, 150, 150), 5, 41), 1.3))
    # a soft highlight on the upper half of the plate
    hl = lambda x, y: sd_roundrect(x, y, 6.5, 7.5, 37.5, 22, 5)
    out.append((hl, grad((255, 255, 255), (226, 226, 226), 7, 22), 0))

    up_on = state in ("sending", "both")
    down_on = state in ("receiving", "both")
    up = arrow(16.5, 10, 36, True)
    down = arrow(27.5, 10, 36, False)
    out.append((lambda x, y: sd_poly(x, y, up),
                grad(*(GREEN_ARROW if up_on else GREY_ARROW), 10, 36), 1.1))
    out.append((lambda x, y: sd_poly(x, y, down),
                grad(*(GREEN_ARROW if down_on else GREY_ARROW), 10, 36), 1.1))

    if state != "idle":
        colours = RED_BADGE if state == "error" else BLUE_BADGE
        badge = lambda x, y: sd_circle(x, y, 38.5, 38.5, 7.6)
        out.append((badge, grad(*colours, 31, 46), 1.3))
        shine = lambda x, y: sd_circle(x, y, 37.2, 36.2, 3.4)
        out.append((shine, lambda x, y: (255, 255, 255), 0, 0.35))
        if state == "error":
            bar = lambda x, y: sd_roundrect(x, y, 37.3, 33.6, 39.7, 40.4, 1.1)
            dot = lambda x, y: sd_circle(x, y, 38.5, 43.0, 1.35)
            out.append((bar, lambda x, y: (255, 255, 255), 0))
            out.append((dot, lambda x, y: (255, 255, 255), 0))
    return out


def render(state, selected=False):
    rgba = []
    lay = layers(state)
    for py in range(H):
        for px in range(W):
            acc = [0.0, 0.0, 0.0]
            cov = 0.0
            for sy in range(SS):
                for sx in range(SS):
                    x = px + (sx + 0.5) / SS
                    y = py + (sy + 0.5) / SS
                    col = None
                    for item in lay:
                        sdf, fill, ow = item[0], item[1], item[2]
                        opacity = item[3] if len(item) > 3 else 1.0
                        d = sdf(x, y)
                        if d > 0:
                            continue
                        c = OUTLINE if (ow and d > -ow) else fill(x, y)
                        if col is None or opacity >= 1.0:
                            col = c
                        else:
                            col = lerp(col, c, opacity)
                    if col is not None:
                        cov += 1
                        for i in range(3):
                            acc[i] += col[i]
            n = SS * SS
            if cov / n < 0.5:
                rgba.append(None)
                continue
            c = [acc[i] / cov for i in range(3)]
            if selected:
                c = [v * 0.72 for v in c]
            rgba.append(tuple(int(round(v)) for v in c))
    return rgba


# ------------------------------------------------------------ palette

def palettize(pixels):
    """-> (palette list of RGB, index list). Index 0 is transparent.

    Merges the closest pair of colours (weighted by use) until at most
    MAXCOLOURS - 1 remain, then maps every pixel to its nearest colour."""
    counts = {}
    for p in pixels:
        if p is not None:
            counts[p] = counts.get(p, 0) + 1
    cols = [[c[0], c[1], c[2], n] for c, n in counts.items()]
    while len(cols) > MAXCOLOURS - 1:
        best = None
        for i in range(len(cols)):
            for j in range(i + 1, len(cols)):
                a, b = cols[i], cols[j]
                d = (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 + (a[2] - b[2]) ** 2
                cost = d * min(a[3], b[3])
                if best is None or cost < best[0]:
                    best = (cost, i, j)
        _, i, j = best
        a, b = cols[i], cols[j]
        n = a[3] + b[3]
        cols[i] = [(a[k] * a[3] + b[k] * b[3]) / n for k in range(3)] + [n]
        del cols[j]
    pal = [(0, 0, 0)] + [tuple(int(round(v)) for v in c[:3]) for c in cols]
    def nearest(p):
        return min(range(1, len(pal)), key=lambda k: sum((pal[k][i] - p[i]) ** 2 for i in range(3)))
    cache = {}
    idx = []
    for p in pixels:
        if p is None:
            idx.append(0)
        else:
            if p not in cache:
                cache[p] = nearest(p)
            idx.append(cache[p])
    return pal, idx


# ------------------------------------------------------------ output

def write_png(path, pixels):
    raw = b""
    for y in range(H):
        raw += b"\0"
        for x in range(W):
            p = pixels[y * W + x]
            raw += bytes(p) + b"\xff" if p else b"\0\0\0\0"
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 6, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def c_array(name, ctype, values, per_line=16):
    lines = []
    for i in range(0, len(values), per_line):
        lines.append("\t" + ",".join(str(v) for v in values[i:i + per_line]) + ",")
    return f"static const {ctype} {name}[{len(values)}] =\n{{\n" + "\n".join(lines) + "\n};\n"


# ------------------------------------------------------------ the .info file

def classic_image():
    """The old two-plane AE image (Amiga/wbicon.h): the image a Workbench
    without GlowIcon support shows."""
    src = open(os.path.join(HERE, "..", "wbicon.h")).read()
    body = src[src.index("iconData[270]"):]
    body = body[body.index("{") + 1:body.index("}")]
    words = [int(w, 16) for w in __import__("re").findall(r"0x([0-9A-Fa-f]{4})", body)]
    assert len(words) == 270
    return 41, 45, 2, b"".join(struct.pack(">H", w) for w in words)


def rle_bits(values, depth):
    """GlowIcon RLE: runs and literals of depth-bit values in a bit stream."""
    out = bytearray()
    acc = 0
    nbits = 0

    def put(v, n):
        nonlocal acc, nbits
        acc = (acc << n) | (v & ((1 << n) - 1))
        nbits += n
        while nbits >= 8:
            nbits -= 8
            out.append((acc >> nbits) & 0xFF)

    i = 0
    n = len(values)
    while i < n:
        run = 1
        while i + run < n and run < 128 and values[i + run] == values[i]:
            run += 1
        if run >= 3:
            put(257 - run, 8)
            put(values[i], depth)
            i += run
            continue
        start = i
        while i < n and i - start < 128:
            if i + 2 < n and values[i] == values[i + 1] == values[i + 2]:
                break
            i += 1
        put(i - start - 1, 8)
        for v in values[start:i]:
            put(v, depth)
    if nbits:
        out.append((acc << (8 - nbits)) & 0xFF)
    return bytes(out)


def iff_chunk(tag, data):
    return tag + struct.pack(">I", len(data)) + data + (b"\0" if len(data) & 1 else b"")


def glowicon(pal, idx):
    """A tool icon (.info): the classic DiskObject with the old planar image,
    then a FORM ICON with the palette-mapped image (OS 3.5+ GlowIcon)."""
    cw, ch, cd, planes = classic_image()
    gadget = struct.pack(">IhhhhHHHIIIiIHI",
                         0, 0, 0, cw, ch,
                         4,          # GFLG_GADGIMAGE, complement highlight
                         3,          # RELVERIFY | GADGIMMEDIATE
                         1,          # BOOLGADGET
                         1, 0, 0, 0, 0, 0,
                         1)          # UserData: WB_DISKREVISION
    disk = struct.pack(">HH", 0xE310, 1) + gadget + struct.pack(
        ">BBIIiiIIi", 3, 0,         # WBTOOL
        0, 0,                       # no default tool, no tool types
        -0x80000000, -0x80000000,   # NO_ICON_POSITION
        0, 0, 4096)
    image = struct.pack(">hhhhhIBBI", 0, 0, cw, ch, cd, 1, 3, 0, 0) + planes
    depth = max(1, (len(pal) - 1).bit_length())
    img = rle_bits(idx, depth)
    palette = bytes(v for c in pal for v in c)
    face = struct.pack(">BBBBH", W - 1, H - 1, 0, 0x11, len(palette) - 1)
    imag = struct.pack(">BBBBBBHH", 0, len(pal) - 1, 3, 1, 0, depth,
                       len(img) - 1, len(palette) - 1) + img + palette
    body = b"ICON" + iff_chunk(b"FACE", face) + iff_chunk(b"IMAG", imag)
    return disk + image + b"FORM" + struct.pack(">I", len(body)) + body


def main():
    os.makedirs(os.path.join(HERE, "preview"), exist_ok=True)
    out = ["/* Generated by Amiga/icons/mkstatusicons.py: do not edit. */",
           "/* Status icons of the ApolloExplorer server: complete .info files (GlowIcons). */",
           "#ifndef STATUSICONS_H", "#define STATUSICONS_H", ""]
    table = []
    for state in STATES:
        # Only the normal image: the Workbench draws a selected icon darkened.
        px = render(state)
        pal, idx = palettize(px)
        # the preview shows the image as the Amiga gets it: after the palette
        write_png(os.path.join(HERE, "preview", f"{state}.png"),
                  [None if i == 0 else pal[i] for i in idx])
        info = glowicon(pal, idx)
        with open(os.path.join(HERE, "preview", f"{state}.info"), "wb") as f:
            f.write(info)
        out.append(c_array(f"si_{state}_info", "UBYTE", list(info), 24))
        table.append((state, len(info)))
        print(f"{state}: {len(pal)} colours, {len(info)} bytes")
    out.append("struct StatusIconFile\n{\n\tconst UBYTE *data;\n\tULONG size;\n\tconst char *name;\n};\n")
    out.append("/* One entry per state, in the order of AEStatusState_t. */")
    out.append("static const struct StatusIconFile statusIconFiles[] =\n{")
    for state, n in table:
        out.append(f'\t{{ si_{state}_info, {n}, "{state}" }},')
    out.append("};\n\n#endif\n")
    with open(os.path.join(HERE, "..", "statusicons.h"), "w") as f:
        f.write("\n".join(out))


if __name__ == "__main__":
    main()
