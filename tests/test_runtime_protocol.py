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


def test_screen_requests_are_bounded_and_typed():
    freeze = protocol.screen_request(protocol.FREEZE)
    assert freeze == protocol.request(protocol.SCREEN, 0)
    assert protocol.screen_request(protocol.RELEASE) == protocol.request(protocol.SCREEN, 2)
    first = protocol.screen_request(protocol.READ, 0)
    last = protocol.screen_request(protocol.READ, protocol.PIXELS - protocol.CHUNK)
    for wire in (freeze, first, last):
        assert wire[0] == 0xF0 and wire[-1] == 0xF7
        assert all(x < 128 for x in wire[1:-1])
    with pytest.raises(ValueError, match="outside the framebuffer"):
        protocol.screen_request(protocol.READ, protocol.PIXELS)
    with pytest.raises(ValueError, match="outside the framebuffer"):
        protocol.screen_request(protocol.READ, 1)          # not a chunk boundary
    with pytest.raises(ValueError, match="unknown screen operation"):
        protocol.screen_request(3)


def test_screen_state_replies():
    assert protocol.decode_screen_state(reply(protocol.SCREEN, bytes((1, 240, 240, 16)))) is True
    assert protocol.decode_screen_state(reply(protocol.SCREEN, bytes((0, 240, 240, 16)))) is False
    with pytest.raises(ValueError, match="geometry"):
        protocol.decode_screen_state(reply(protocol.SCREEN, bytes((1, 120, 120, 16))))
    with pytest.raises(ValueError, match="state"):
        protocol.decode_screen_state(reply(protocol.SCREEN, bytes((0, 240, 240))))


def test_screen_chunk_round_trip_keeps_white_and_black():
    values = [0xFFFF, 0x0000, 0xF800, 0x07E0, 0x001F] + [0x1234] * 11
    body = b"".join(v.to_bytes(2, "little") for v in values)
    pixels = protocol.decode_screen_chunk(reply(protocol.SCREEN, body))
    assert pixels[0] == (255, 255, 255)                     # a white pixel starts with 0xFF
    assert pixels[1] == (0, 0, 0)
    assert pixels[2] == (255, 0, 0)
    assert pixels[3] == (0, 255, 0)
    assert pixels[4] == (0, 0, 255)
    assert pixels[5] == (16, 69, 165)                       # 0x1234 expanded per channel
    with pytest.raises(ValueError, match="pixel bytes"):
        protocol.decode_screen_chunk(reply(protocol.SCREEN, bytes(31)))


def test_screen_refusal_is_not_a_pixel_chunk():
    with pytest.raises(ValueError, match="refused"):
        protocol.decode_screen_chunk(reply(protocol.SCREEN_REFUSED, bytes((2,))))


def test_screen_transport_damage_is_rejected():
    wire = reply(protocol.SCREEN, bytes((1, 240, 240, 16)))
    damaged = bytearray(wire)
    damaged[-2] ^= 1
    with pytest.raises(ValueError, match="checksum"):
        protocol.decode_screen_state(bytes(damaged))
    with pytest.raises(ValueError):
        protocol.decode_screen_state(wire[:-1])
    with pytest.raises(ValueError):
        protocol.decode_screen_state(b"\xf0\x00\x32\x45\xf7")


def test_ppm_image_has_the_declared_geometry():
    pixels = [(1, 2, 3)] * protocol.PIXELS
    image = protocol.screen_ppm(pixels)
    header = b"P6\n240 240\n255\n"
    assert image.startswith(header)
    assert len(image) == len(header) + protocol.PIXELS * 3
    assert image[len(header):len(header) + 3] == bytes((1, 2, 3))
    with pytest.raises(ValueError):
        protocol.screen_ppm(pixels[:-1])
