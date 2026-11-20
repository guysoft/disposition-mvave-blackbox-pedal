"""Disposition read-only USB diagnostics. No ports, writes, OTA or soft keys."""
from dataclasses import dataclass
import struct

STATUS, SOURCE, LEVELS = 0x60, 0x62, 0x64
COMMANDS = frozenset((STATUS, SOURCE, LEVELS))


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


def request(command):
    if command not in COMMANDS:
        raise ValueError("not an allowlisted read-only diagnostic")
    return b"\xf0" + _pack(bytes((0, 0x59, command, 0, 0, 0, 255))) + b"\xf7"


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


@dataclass(frozen=True)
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
