#!/usr/bin/env python3
"""Make the status icons of the ApolloExplorer server and write them as C data.

    python3 Amiga/icons/mkstatusicons.py

Writes Amiga/statusicons.h: one complete tool icon (.info) per state, a
GlowIcon (OS 3.5+ palette-mapped image) with the old two-plane AE image as
the classic image.  AEStatusIcon.c writes them to T: and loads them with
GetDiskObject(): the AmigaOS 3.9 Workbench that ApolloOS uses refuses a
DiskObject built in memory with NewDiskObject() as AppIcon.  Also writes a
PNG preview and the .info file of every state to Amiga/icons/preview/.

The image is the ApolloExplorer icon of ApolloOS (SYS:Tools/ApolloExplorer.info,
copied to Amiga/icons/ApolloExplorer.info), normal and selected, with a
status badge in its top right corner: none when idle, blue when a client is
connected, green with an arrow for the direction data moves (up = the Amiga
sends, down = it receives, both arrows for both), red with "!" after an
error.

No third-party Python modules: the badge is drawn with signed distances and
4x4 supersampling over the icon's own pixels; its colours are added to each
image's palette (256 at most).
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

# Colours per image, the transparent one included.  The Workbench maps an
# icon's palette to screen pens, also on a true colour screen: with the 176
# and 228 colours of the source icon most of the badge's colours came out as
# the nearest free pen (wrong).  The status icons of 1.5.0 drew right with 63.
MAXCOLOURS = 64

GREEN_BADGE = ((150, 236, 120), (22, 140, 52))
BLUE_BADGE = ((120, 190, 255), (22, 90, 190))
RED_BADGE = ((255, 130, 110), (180, 24, 24))
WHITE = lambda x, y: (255, 255, 255)

# The badge sits in the top right corner, the free part of the AE icon.
BX, BY, BR = 39.0, 8.6, 7.6


def layers(state):
    """The badge of a state, back to front: (sdf, colour function, outline
    width[, opacity]).  Idle has no badge: the plain ApolloExplorer icon."""
    if state == "idle":
        return []
    colours = {"error": RED_BADGE, "connected": BLUE_BADGE}.get(state, GREEN_BADGE)
    out = [(lambda x, y: sd_circle(x, y, BX, BY, BR), grad(*colours, BY - BR, BY + BR), 1.3)]
    out.append((lambda x, y: sd_circle(x, y, BX - 1.6, BY - 2.6, 3.2), WHITE, 0, 0.3))
    if state == "error":
        out.append((lambda x, y: sd_roundrect(x, y, BX - 1.2, BY - 5.0, BX + 1.2, BY + 1.6, 1.1), WHITE, 0))
        out.append((lambda x, y: sd_circle(x, y, BX, BY + 4.1, 1.35), WHITE, 0))
    elif state in ("receiving", "sending"):
        pts = arrow(BX, BY - 4.8, BY + 4.8, state == "sending", shaft=1.3, head=3.7, headlen=4.4)
        out.append((lambda x, y: sd_poly(x, y, pts), WHITE, 0))
    elif state == "both":
        up = arrow(BX - 2.5, BY - 4.8, BY + 4.8, True, shaft=0.9, head=2.3, headlen=3.6)
        down = arrow(BX + 2.5, BY - 4.8, BY + 4.8, False, shaft=0.9, head=2.3, headlen=3.6)
        out.append((lambda x, y: sd_poly(x, y, up), WHITE, 0))
        out.append((lambda x, y: sd_poly(x, y, down), WHITE, 0))
    return out


def render_badge(state):
    """-> per pixel None (no badge) or (rgb, coverage 0..1)."""
    lay = layers(state)
    res = []
    for py in range(H):
        for px in range(W):
            acc = [0.0, 0.0, 0.0]
            cov = 0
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
                        col = c if (col is None or opacity >= 1.0) else lerp(col, c, opacity)
                    if col is not None:
                        cov += 1
                        for i in range(3):
                            acc[i] += col[i]
            res.append(None if cov == 0 else (tuple(v / cov for v in acc), cov / (SS * SS)))
    return res


# ------------------------------------------------------------ the AE icon

SOURCE = os.path.join(HERE, "ApolloExplorer.info")


def unrle_bits(data, count, depth):
    out = []
    bits = nb = i = 0
    def get(n):
        nonlocal bits, nb, i
        while nb < n:
            bits = (bits << 8) | (data[i] if i < len(data) else 0)
            i += 1
            nb += 8
        nb -= n
        return (bits >> nb) & ((1 << n) - 1)
    while len(out) < count:
        n = get(8)
        if n < 128:
            out += [get(depth) for _ in range(n + 1)]
        elif n > 128:
            out += [get(depth)] * (257 - n)
    return out[:count]


def source_images():
    """The images of SYS:Tools/ApolloExplorer.info (normal and selected):
    list of (palette, indices, transparent index)."""
    d = open(SOURCE, "rb").read()
    f = d.find(b"FORM")
    while d[f + 8:f + 12] != b"ICON":
        f = d.find(b"FORM", f + 4)
    k, end = f + 12, f + 8 + struct.unpack(">I", d[f + 4:f + 8])[0]
    images = []
    while k + 8 <= end:
        tag, n = d[k:k + 4], struct.unpack(">I", d[k + 4:k + 8])[0]
        c = d[k + 8:k + 8 + n]
        if tag == b"FACE":
            assert c[0] + 1 == W and c[1] + 1 == H
        if tag == b"IMAG":
            trans, ncol1, flags, imgfmt, palfmt, depth, isz, psz = struct.unpack(">BBBBBBHH", c[:10])
            img = c[10:10 + isz + 1]
            praw = c[10 + isz + 1:10 + isz + 1 + psz + 1]
            idx = unrle_bits(img, W * H, depth) if imgfmt else list(img[:W * H])
            if flags & 2:
                pal_bytes = unrle_bits(praw, (ncol1 + 1) * 3, 8) if palfmt else list(praw)
                pal = [tuple(pal_bytes[i * 3:i * 3 + 3]) for i in range(ncol1 + 1)]
            else:
                pal = images[0][0]
            images.append((pal, idx, trans if flags & 1 else None))
        k += 8 + n + (n & 1)
    return images


def compose(image, badge):
    """The badge over one source image, reduced to MAXCOLOURS colours."""
    pal, idx, trans = image
    rgb = [None if v == trans else pal[v] for v in idx]
    for i, b in enumerate(badge):
        if b is None:
            continue
        c, cov = b
        if rgb[i] is None:
            if cov < 0.5:
                continue
        else:
            c = lerp(rgb[i], c, cov)
        rgb[i] = tuple(int(round(v)) for v in c)
    colours = reduce_colours([c for c in rgb if c is not None], MAXCOLOURS - 1)
    full = [(0, 0, 0)] + colours
    cache = {}
    out = []
    for c in rgb:
        if c is None:
            out.append(0)
            continue
        if c not in cache:
            cache[c] = 1 + min(range(len(colours)), key=lambda k: sum((colours[k][j] - c[j]) ** 2 for j in range(3)))
        out.append(cache[c])
    return full, out, 0


# ------------------------------------------------------------ palette

def reduce_colours(pixels, limit):
    """Merges the closest pair of colours (weighted by use) until at most
    limit remain."""
    counts = {}
    for p in pixels:
        counts[p] = counts.get(p, 0) + 1
    cols = [[c[0], c[1], c[2], n] for c, n in counts.items()]
    while len(cols) > limit:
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
    return [tuple(int(round(v)) for v in c[:3]) for c in cols]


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


def imag_chunk(pal, idx, trans):
    depth = max(1, (len(pal) - 1).bit_length())
    img = rle_bits(idx, depth)
    palette = bytes(v for c in pal for v in c)
    flags = 2 | (1 if trans is not None else 0)
    return iff_chunk(b"IMAG", struct.pack(">BBBBBBHH", trans or 0, len(pal) - 1, flags, 1, 0, depth,
                                           len(img) - 1, len(palette) - 1) + img + palette)


def glowicon(images):
    """A tool icon (.info): the classic DiskObject with the old planar image,
    then a FORM ICON with the palette-mapped images (OS 3.5+ GlowIcon):
    normal and selected."""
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
    # FACE's last field is the largest palette, counted in colours - 1 as
    # the source icon has it (counted in bytes, icon.library drew the
    # colours past the first image's palette wrong).
    maxpal = max(len(pal) for pal, _, _ in images)
    face = struct.pack(">BBBBH", W - 1, H - 1, 0, 0x11, maxpal - 1)
    body = b"ICON" + iff_chunk(b"FACE", face) + b"".join(imag_chunk(*im) for im in images)
    return disk + image + b"FORM" + struct.pack(">I", len(body)) + body


def main():
    os.makedirs(os.path.join(HERE, "preview"), exist_ok=True)
    out = ["/* Generated by Amiga/icons/mkstatusicons.py: do not edit. */",
           "/* Status icons of the ApolloExplorer server: complete .info files (GlowIcons). */",
           "#ifndef STATUSICONS_H", "#define STATUSICONS_H", ""]
    table = []
    sources = source_images()
    for state in STATES:
        badge = render_badge(state)
        images = [compose(im, badge) for im in sources]
        # the preview shows the normal image as the Amiga gets it
        pal, idx, trans = images[0]
        write_png(os.path.join(HERE, "preview", f"{state}.png"),
                  [None if i == trans else pal[i] for i in idx])
        info = glowicon(images)
        with open(os.path.join(HERE, "preview", f"{state}.info"), "wb") as f:
            f.write(info)
        out.append(c_array(f"si_{state}_info", "UBYTE", list(info), 24))
        table.append((state, len(info)))
        print(f"{state}: {[len(im[0]) for im in images]} colours, {len(info)} bytes")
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
