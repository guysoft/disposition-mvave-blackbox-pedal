"""Disposition read-only USB diagnostics. No ports, writes, OTA or soft keys."""
from dataclasses import dataclass
import struct

STATUS, SOURCE, LEVELS = 0x60, 0x62, 0x64
SCREEN, SCREEN_REFUSED = 0x68, 0x69
FREEZE, READ, RELEASE = 0, 1, 2
WIDTH = HEIGHT = 240
CHUNK = 16                      # pixels per reply, fixed by the 32-byte diagnostic body
PIXELS = WIDTH * HEIGHT
COMMANDS = frozenset((STATUS, SOURCE, LEVELS, SCREEN))


def _pack(data):
    accumulator = bits = 0
    packed = bytearray()
    for byte in data:
        accumulator |= byte << bits
        bits += 8
        while bits >= 7:
            packed.append(accumulator & 127)
            accumulator >>= 7
            bits -= 7
    if bits:
        packed.append(accumulator & 127)
    return bytes(packed)


def _unpack(data):
    accumulator = bits = 0
    result = bytearray()
    for byte in data:
        if byte > 127:
            raise ValueError("non-7-bit SysEx data")
        accumulator |= byte << bits
        bits += 7
        if bits >= 8:
            result.append(accumulator & 255)
            accumulator >>= 8
            bits -= 8
    if accumulator:
        raise ValueError("nonzero packing padding")
    return bytes(result)


def request(command, *args):
    if command not in COMMANDS:
        raise ValueError("not an allowlisted read-only diagnostic")
    body = bytes(args)
    if len(body) > 240:
        raise ValueError("diagnostic body too long")
    raw = bytes((0, 0x59, command, len(body), 0, 0)) + body
    raw += bytes(((~sum(body)) & 255,))
    return b"\xf0" + _pack(raw) + b"\xf7"


def decode_reply(wire, command):
    if command not in COMMANDS or len(wire) > 64 or wire[:1] != b"\xf0" or wire[-1:] != b"\xf7":
        raise ValueError("invalid diagnostic framing")
    message = _unpack(wire[1:-1])
    if len(message) != 39 or message[:3] != bytes((0, 0x59, command)):
        raise ValueError("unexpected diagnostic reply")
    if int.from_bytes(message[3:6], "little") != 32:
        raise ValueError("unexpected diagnostic length")
    body = message[6:-1]
    if message[-1] != (~sum(body) & 255):
        raise ValueError("diagnostic checksum mismatch")
    return body


def screen_request(operation, index=0):
    """Freeze, read one 16-pixel chunk at `index`, or release the framebuffer."""
    if operation in (FREEZE, RELEASE):
        return request(SCREEN, operation)
    if operation != READ:
        raise ValueError("unknown screen operation")
    if not 0 <= index <= PIXELS - CHUNK or index % CHUNK:
        raise ValueError("screen read outside the framebuffer")
    return request(SCREEN, READ, index & 255, index >> 8)


def _screen_body(wire):
    """Validate a screen reply and return its body; refusals become ValueError."""
    if not 8 <= len(wire) <= 96 or wire[:1] != b"\xf0" or wire[-1:] != b"\xf7":
        raise ValueError("invalid screen framing")
    message = _unpack(wire[1:-1])
    if len(message) < 8 or message[:2] != bytes((0, 0x59)) or message[2] not in (SCREEN, SCREEN_REFUSED):
        raise ValueError("unexpected screen reply")
    if message[4] or message[5]:
        raise ValueError("unexpected screen reply header")
    n = message[3]
    if n > 32 or len(message) != 7 + n:
        raise ValueError("unexpected screen reply length")
    body = message[6:-1]
    if message[-1] != (~sum(body) & 255):
        raise ValueError("screen checksum mismatch")
    if message[2] == SCREEN_REFUSED:
        raise ValueError(f"screen command refused (reason {body[0] if body else '?'}): "
                         "freeze first, or the read was outside the framebuffer")
    return body


def decode_screen_state(wire):
    """Freeze/release reply: the frozen flag plus the geometry the firmware reports."""
    body = _screen_body(wire)
    if len(body) != 4 or body[0] > 1:
        raise ValueError("unexpected screen state reply")
    if (body[1], body[2], body[3]) != (WIDTH, HEIGHT, CHUNK):
        raise ValueError("screen geometry mismatch: "
                         f"{body[1]}x{body[2]} in {body[3]}-pixel chunks")
    return bool(body[0])


def rgb565(value):
    r, g, b = (value >> 11) & 0x1F, (value >> 5) & 0x3F, value & 0x1F
    return (r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2)


def decode_screen_chunk(wire):
    """One 16-pixel reply as 16 (r, g, b) triples, in framebuffer order."""
    body = _screen_body(wire)
    if len(body) != CHUNK * 2:
        raise ValueError(f"expected {CHUNK * 2} pixel bytes, got {len(body)}")
    return [rgb565(int.from_bytes(body[i:i + 2], "little")) for i in range(0, len(body), 2)]


def screen_ppm(pixels):
    """RGB P6 bytes for the assembled 240x240 image."""
    if len(pixels) != PIXELS:
        raise ValueError(f"expected {PIXELS} pixels, got {len(pixels)}")
    return b"P6\n%d %d\n255\n" % (WIDTH, HEIGHT) + bytes(v for pixel in pixels for v in pixel)


@dataclass
class Status:
    version: int
    mode: str
    fault: int
    blocks: int
    late: int
    max_us: int
    lcd_timeouts: int
    boots: int
    flash_supported: bool

    @classmethod
    def from_body(cls, body):
        if len(body) != 32:
            raise ValueError("status must be 32 bytes")
        flags, fault, blocks, late, maximum, lcd, boots, flash = struct.unpack("<8I", body)
        if flags & 65535 != 1 or flags >> 16 not in (0, 1) or flash not in (0, 1):
            raise ValueError("unsupported status")
        return cls(1, "granular" if flags >> 16 else "passthrough",
                   fault, blocks, late, maximum, lcd, boots, bool(flash))

    @property
    def fault_free(self):
        # Does not prove audio progress, quality, deadlines since a baseline,
        # physical display, recovery, or analog input/output.
        return not (self.fault or self.late or self.lcd_timeouts)
