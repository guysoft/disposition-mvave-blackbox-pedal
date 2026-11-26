"""Scripted screen peer. No USB device, no NOR access and no real-time waiting."""
import hashlib
import importlib
from pathlib import Path
import sys

import pytest

ROOT = Path(__file__).resolve().parents[1]


@pytest.fixture
def tools(monkeypatch):
    monkeypatch.syspath_prepend(str(ROOT / "tools"))
    return importlib.import_module("runtime_protocol"), importlib.import_module("screen_dump")


class Clock:
    def monotonic(self):
        return 0.0


class Peer:
    """Answers screen commands exactly as firmware/target/app.c does."""

    def __init__(self, protocol, pixels):
        self.protocol, self.pixels = protocol, pixels
        self.frozen, self.sent, self.replies = False, [], []
        self.refuse_reads = False

    # -- wire helpers -------------------------------------------------------
    def _frame(self, command, body):
        raw = bytes((0, 0x59, command, len(body), 0, 0)) + body
        raw += bytes(((~sum(body)) & 255,))
        return b"\xf0" + self.protocol._pack(raw) + b"\xf7"

    def _decode_request(self, wire):
        assert wire[0] == 0xF0 and wire[-1] == 0xF7
        message = self.protocol._unpack(wire[1:-1])
        assert message[:2] == bytes((0, 0x59))
        count = message[3]
        assert len(message) == 7 + count
        body = message[6:-1]
        assert message[-1] == (~sum(body) & 255)
        return message[2], body

    # -- link interface -----------------------------------------------------
    def send(self, wire):
        self.sent.append(wire)
        command, body = self._decode_request(wire)
        assert command == self.protocol.SCREEN
        operation = body[0]
        if operation == self.protocol.FREEZE:
            self.frozen = True
            self.replies.append(self._frame(command, bytes((1, 240, 240, 16))))
        elif operation == self.protocol.RELEASE:
            self.frozen = False
            self.replies.append(self._frame(command, bytes((0, 240, 240, 16))))
        else:
            index = body[1] | body[2] << 8
            if not self.frozen or self.refuse_reads:
                self.replies.append(self._frame(self.protocol.SCREEN_REFUSED, bytes((2,))))
            else:
                chunk = self.pixels[index:index + self.protocol.CHUNK]
                assert len(chunk) == self.protocol.CHUNK
                body = b"".join(v.to_bytes(2, "little") for v in chunk)
                self.replies.append(self._frame(command, body))
        return True

    def read(self, timeout):
        return self.replies.pop(0) if self.replies else None

    def drain(self):
        self.replies.clear()


def ramp(protocol):
    """A deterministic frame whose pixels differ per position."""
    return [((x * 7 + y * 131) & 0xFFFF) for y in range(protocol.HEIGHT)
            for x in range(protocol.WIDTH)]


def test_capture_round_trips_a_frame_through_the_wire(tools):
    protocol, screen_dump = tools
    values = ramp(protocol)
    peer = Peer(protocol, values)
    pixels = screen_dump.capture(peer, clock=Clock())
    assert len(pixels) == protocol.PIXELS
    expected = [protocol.rgb565(v) for v in values]
    assert pixels == expected
    operations = [protocol._unpack(wire[1:-1])[6] for wire in peer.sent]
    assert operations[0] == protocol.FREEZE
    assert operations[-1] == protocol.RELEASE
    assert operations.count(protocol.FREEZE) == 1
    assert len(operations) == 2 + protocol.PIXELS // protocol.CHUNK
    assert not peer.frozen, "the framebuffer lease must be released"


def test_capture_releases_even_when_a_read_is_refused(tools):
    protocol, screen_dump = tools
    peer = Peer(protocol, ramp(protocol))
    peer.refuse_reads = True
    with pytest.raises(ValueError, match="refused"):
        screen_dump.capture(peer, clock=Clock())
    assert peer.sent[-1] == protocol.screen_request(protocol.RELEASE)
    assert not peer.frozen


def test_capture_reports_a_silent_device(tools):
    protocol, screen_dump = tools
    peer = Peer(protocol, ramp(protocol))
    peer.read = lambda timeout: None                       # nothing ever answers
    with pytest.raises(TimeoutError, match="timed out"):
        screen_dump.capture(peer, clock=Clock())


def test_ppm_matches_the_captured_pixels(tools):
    protocol, screen_dump = tools
    values = ramp(protocol)
    pixels = screen_dump.capture(Peer(protocol, values), clock=Clock())
    image = protocol.screen_ppm(pixels)
    header = b"P6\n240 240\n255\n"
    assert image.startswith(header)
    assert len(image) == len(header) + protocol.PIXELS * 3
    # spot-check the far corner, where an off-by-one in chunk indexing would show
    corner = len(header) + (protocol.PIXELS - 1) * 3
    assert tuple(image[corner:corner + 3]) == protocol.rgb565(values[-1])
    assert hashlib.sha256(image).hexdigest()
