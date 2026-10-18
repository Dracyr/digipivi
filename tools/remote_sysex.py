"""pvremote's SysEx (src/remote.h): F0 7D 50, the panel's raw messages 8-in-7, F7."""

HEAD = bytes([0xf0, 0x7d, 0x50])


def is_remote(msg):
    return bytes(msg[:3]) == HEAD and msg[-1] == 0xf7


def decode(msg):
    """-> the raw panel bytes one SysEx carries; ValueError if it is not pvremote's."""
    msg = bytes(msg)
    if not is_remote(msg):
        raise ValueError('not a pvremote SysEx: %s' % msg[:4].hex())
    body, out = msg[3:-1], bytearray()
    for i in range(0, len(body), 8):
        hi, group = body[i], body[i + 1:i + 8]
        out += bytes(b | (hi >> (6 - j) & 1) << 7 for j, b in enumerate(group))
    return bytes(out)
