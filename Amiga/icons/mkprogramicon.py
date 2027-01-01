#!/usr/bin/env python3
"""Make the icon of Tools/ApolloExplorer, which is the server itself since 1.5.4.

  mkprogramicon.py ApolloExplorer.info OUT.info [TOOLTYPE ...]

Takes the picture of ApolloExplorer.info (a project icon for a start script) and
writes a tool icon without a default tool, with a 32 KB stack and the tool types
given.  ApolloOS R10 gets NOICON: its dock shows that the server runs.  The other
systems get (NOICON), which is the same switched off.
"""
import struct
import sys

WBTOOL = 3


def strings(data, pos):
    count, = struct.unpack_from(">I", data, pos)
    pos += 4
    for _ in range(count // 4 - 1):
        size, = struct.unpack_from(">I", data, pos)
        pos += 4 + size
    return pos


def main(source, target, *tooltypes):
    data = open(source, "rb").read()
    magic, = struct.unpack_from(">H", data, 0)
    assert magic == 0xE310, "not an icon"
    head = bytearray(data[:78])
    render, select = struct.unpack_from(">II", head, 22)
    tool, types, _, _, drawer, window = struct.unpack_from(">IIiiII", head, 50)
    assert not drawer and not window, "not a tool or project icon"

    pos = 78
    for image in (render, select):
        if image:
            _, _, width, height, depth, bits = struct.unpack_from(">hhhhhI", data, pos)
            pos += 20 + ((width + 15) // 16 * 2 * height * depth if bits else 0)
    images = data[78:pos]
    if tool:
        pos += 4 + struct.unpack_from(">I", data, pos)[0]
    # The picture itself is in the old NewIcons or in the GlowIcons part: only the
    # latter stays, so it must be there
    if types:
        pos = strings(data, pos)
    assert data[pos:pos + 4] == b"FORM" and data[pos + 8:pos + 12] == b"ICON", "no GlowIcon picture"

    head[48] = WBTOOL
    struct.pack_into(">II", head, 50, 0, 1 if tooltypes else 0)
    struct.pack_into(">I", head, 74, 32768)
    block = b""
    if tooltypes:
        block = struct.pack(">I", (len(tooltypes) + 1) * 4)
        for text in tooltypes:
            raw = text.encode("latin-1") + b"\0"
            block += struct.pack(">I", len(raw)) + raw
    open(target, "wb").write(bytes(head) + images + block + data[pos:])


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
