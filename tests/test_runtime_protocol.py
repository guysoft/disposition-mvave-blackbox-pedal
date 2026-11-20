import importlib.util
from pathlib import Path
import struct
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("runtime_protocol", ROOT / "tools/runtime_protocol.py")
protocol = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = protocol
SPEC.loader.exec_module(protocol)


def reply(command, body):
    raw = bytes((0, 0x59, command, len(body), 0, 0)) + body + bytes((~sum(body) & 255,))
    return b"\xf0" + protocol._pack(raw) + b"\xf7"


@pytest.mark.parametrize("command", [protocol.STATUS, protocol.SOURCE, protocol.LEVELS])
def test_read_only_requests_and_replies(command):
    request = protocol.request(command)
    assert request[0] == 0xF0 and request[-1] == 0xF7
    assert all(x < 128 for x in request[1:-1])
    body = bytes(range(224, 256))
    assert protocol.decode_reply(reply(command, body), command) == body


@pytest.mark.parametrize("command", [0x11, 0x30, 0x7D, 0x7F, 0xFF])
def test_write_and_update_namespaces_not_available(command):
    with pytest.raises(ValueError, match="allowlisted"):
        protocol.request(command)


def test_bad_diagnostic_frames():
    wire = reply(protocol.STATUS, bytes(32))
    with pytest.raises(ValueError):
        protocol.decode_reply(wire[:-1], protocol.STATUS)
    with pytest.raises(ValueError):
        protocol.decode_reply(wire, protocol.SOURCE)
    with pytest.raises(ValueError):
        protocol.decode_reply(reply(protocol.STATUS, bytes(31)), protocol.STATUS)
    damaged = bytearray(wire); damaged[4] ^= 2
    with pytest.raises(ValueError):
        protocol.decode_reply(damaged, protocol.STATUS)
    damaged = bytearray(wire); damaged[1] = 128
    with pytest.raises(ValueError):
        protocol.decode_reply(damaged, protocol.STATUS)


def test_status_does_not_claim_audio_correctness():
    body = struct.pack("<8I", 1 | (1 << 16), 0, 40, 0, 800, 0, 1, 1)
    status = protocol.Status.from_body(body)
    assert status.mode == "granular" and status.fault_free and status.blocks == 40
    assert not protocol.Status.from_body(struct.pack("<8I", 1, 5, 40, 1, 3000, 0, 1, 1)).fault_free
    with pytest.raises(ValueError):
        protocol.Status.from_body(bytes(32))
