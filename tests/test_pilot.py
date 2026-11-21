"""Scripted MIDI peer checks. No USB device, NOR write or real-time waiting."""
from collections import deque
import hashlib
import importlib
import json
from pathlib import Path
import struct
from types import SimpleNamespace

import pytest

ROOT = Path(__file__).resolve().parents[1]
OLD = "Felucca:Felucca MIDI 1"
NEW = "Disposition:Disposition MIDI 1"
LOADER = "Disposition Update:Disposition Update MIDI 1"
BEFORE, AFTER = "11" * 32, "22" * 32


@pytest.fixture
def pilot(monkeypatch):
    monkeypatch.syspath_prepend(str(ROOT / "tools"))
    return importlib.import_module("pilot")


class Clock:
    def __init__(self):
        self.value = 0

    def monotonic(self):
        return self.value

    def sleep(self, seconds):
        assert seconds >= 0
        self.value += seconds


def u7(value):
    return bytes((value >> (7 * k)) & 127 for k in range(5))


class Peer:
    def __init__(self, pilot):
        self.pilot, self.clock = pilot, Clock()
        self.stage = 0
        self.opened, self.upgrades = [], []
        self.block = 100
        self.image = bytes(range(256)) * 4
        self.source_before, self.source_after = BEFORE, AFTER
        self.after_fault = 0
        self.wrong_finish = False
        self.duplicate_loader = False
        self.drop_phase = None
        self.master = 0
        self.jedec = pilot.JEDEC
        self.granular = False

    def port(self, stage):
        return [NEW if self.granular else OLD, LOADER, NEW][stage]

    def input_names(self):
        key = self.port(self.stage)
        result = ["Other Keyboard:Other Keyboard MIDI 1 20:0", key + " 32:0"]
        if self.stage == 1 and self.duplicate_loader:
            result.append(key + " 33:0")
        return result

    def output_names(self):
        return self.input_names()

    def open(self, inp, out):
        assert inp == out
        assert inp.startswith(self.port(self.stage) + " ")
        self.opened.append(inp)
        return Link(self)


class Link:
    def __init__(self, peer):
        self.peer, self.queue, self.closed = peer, deque(), False
        self.stage = peer.stage
        self.name = peer.port(self.stage) + " 32:0"
        self.sent = []

    @property
    def lost(self):
        return self.peer.drop_phase == self.stage

    def drain(self):
        self.queue.clear()

    def close(self):
        self.closed = True

    def read(self, timeout):
        if self.lost:
            self.peer.clock.sleep(timeout)
            return None
        if self.queue:
            return self.queue.popleft()
        self.peer.clock.sleep(timeout)
        return None

    def packet(self, command, body):
        raw = bytes((0, 0x59, command, len(body), 0, 0)) + body + bytes((~sum(body) & 255,))
        return b"\xf0" + self.peer.pilot.ota.pack7(raw) + b"\xf7"

    def request(self, address, length=8):
        body = b"\0" + address.to_bytes(4, "little") + length.to_bytes(3, "little")
        return self.packet(0x30, body)

    def send(self, message):
        p = self.peer.pilot
        self.sent.append(message)
        if message == p.ota.HS_QUERY:
            identity = ["BlackBox_960" if self.peer.granular else "BlackBox_950",
                        "ota-BlackBox_960", "BlackBox_960"][self.stage]
            self.queue.append(self.packet(0x11, identity.encode().ljust(27, b"\0")))
        elif message == p.ota.UPGRADE:
            self.peer.upgrades.append(self.stage)
            self.queue.append(self.request(0, 64))
            finish = p.ota.FINISH_CHECK if self.stage == 0 else p.ota.FINISH_WRITE
            if self.peer.wrong_finish:
                finish = p.ota.FINISH_WRITE
            self.queue.append(self.request(finish))
        elif message.startswith(p.remote.HEADER):
            command = message[4]
            if command == 1:
                token = message[5]
                body = bytes((1, token, 120, 120, 7, 14, 27)) + u7(0x4000) + u7(0xA3000)
                body += b"BlackBox_950\0" + self.peer.source_before.encode() + b"\0"
            elif command == 4:
                self.peer.block += 100
                body = b"".join(u7(value) for value in (
                    self.peer.block * 10, 10, self.peer.block, 13,
                    self.peer.block, 0, 30, 64, 1,
                ))
            elif command == 11:
                fields = p.remote.BLE_CAL_FIELDS + p.remote.BLE_CAL_CONTROL_FIELDS
                words = [0] * len(fields)
                words[0] = 2
                words[fields.index("jedec")] = self.peer.jedec
                body = b"".join(u7(value) for value in words)
            elif command == 6:
                body = b""
            else:
                raise AssertionError(f"unexpected remote command {command}")
            self.queue.append(p.remote.HEADER + bytes((command, 0)) + body + b"\xf7")
        else:
            raw = p.ota.unpack7(message[1:-1])
            command = raw[2]
            if command in p.protocol.COMMANDS:
                if command == p.protocol.SOURCE:
                    body = bytes.fromhex(self.peer.source_before if self.stage == 0 else self.peer.source_after)
                elif command == p.protocol.STATUS:
                    self.peer.block += 100
                    body = struct.pack("<8I", 0x10001 if self.peer.granular else 1,
                                       self.peer.after_fault, self.peer.block, 0, 100, 0, 1, 1)
                else:
                    body = struct.pack("<8I", 0, 0, 0, 0, 0, 0, self.peer.master, 0)
                self.queue.append(self.packet(command, body))
            elif command == 0x30:
                address = int.from_bytes(raw[7:11], "little")
                data = raw[14:-1]
                if address in (p.ota.FINISH_CHECK, p.ota.FINISH_WRITE):
                    assert data == b"success\0"
                    self.peer.stage += 1
                else:
                    assert data == self.peer.image[address:address + len(data)]
            else:
                raise AssertionError(f"unexpected MIDI command {command}")
        return True


def install(pilot, peer, events=None):
    if events is None:
        events = []
    emit = lambda event, **fields: events.append((event, fields))
    updater = pilot.BoundUpdater(peer, emit, peer.clock)
    package = SimpleNamespace(raw=peer.image, logical=peer.image)
    result = pilot.install_once(updater, package, AFTER, OLD, LOADER, NEW, BEFORE,
                                emit, clock=peer.clock)
    return result, events


def test_full_scripted_transfer_and_health(pilot):
    peer = Peer(pilot)
    result, events = install(pilot, peer)
    assert peer.upgrades == [0, 1] and peer.stage == 2
    assert result["transport_runtime"] == "passed"
    assert result["analog_audio"] == "not measured"
    assert result["automatic_flashing_qualified"] is False
    assert sum(event == "flash_begin" for event, _ in events) == 1
    assert all("Other Keyboard" not in name for name in peer.opened)


@pytest.mark.parametrize("master", [0, 100])
def test_granular_handoff_and_master_gate(pilot, master):
    peer = Peer(pilot)
    peer.granular, peer.master = True, master
    updater = pilot.BoundUpdater(peer, clock=peer.clock)
    package = SimpleNamespace(raw=peer.image, logical=peer.image)

    def run():
        return pilot.install_granular_from_disposition(
            updater, package, AFTER, NEW, LOADER, NEW, BEFORE, updater.emit, clock=peer.clock)

    if master:
        with pytest.raises(ValueError, match="MASTER"):
            run()
        assert peer.upgrades == []
    else:
        assert run()["mode"] == "granular"
        assert peer.upgrades == [0, 1]
        assert peer.opened == [port + " 32:0" for port in (NEW, LOADER, NEW)]


def test_source_mismatch_before_upgrade_never_writes(pilot):
    peer = Peer(pilot); peer.source_before = "33" * 32
    with pytest.raises(ValueError, match="source/layout changed"):
        install(pilot, peer)
    assert peer.upgrades == []


def test_read_only_preflight_does_not_claim_hello_or_upgrade(pilot):
    peer = Peer(pilot)
    updater = pilot.BoundUpdater(peer, clock=peer.clock)
    device = updater.find_exact(OLD, "BlackBox_950")
    pilot.legacy_probe(device, lambda *args, **kwargs: None, clock=peer.clock)
    assert peer.upgrades == []
    assert not any(message.startswith(pilot.remote.HEADER + b"\x01") for message in device.link.sent)


def test_wrong_phase_finish_is_not_acknowledged(pilot):
    peer = Peer(pilot); peer.wrong_finish = True
    with pytest.raises(ValueError, match="wrong-phase"):
        install(pilot, peer)
    assert peer.stage == 0 and peer.upgrades == [0]


def test_ambiguous_loader_stops_without_second_phase(pilot):
    peer = Peer(pilot); peer.duplicate_loader = True
    with pytest.raises(ValueError, match="ambiguous"):
        install(pilot, peer)
    assert peer.stage == 1 and peer.upgrades == [0]


@pytest.mark.parametrize("phase", [0, 1])
def test_disconnect_is_not_retried(pilot, phase):
    peer = Peer(pilot); peer.drop_phase = phase
    with pytest.raises((ValueError, ConnectionError), match="identity|disconnected"):
        install(pilot, peer)
    assert peer.upgrades.count(phase) <= 1


def test_wrong_new_source_stops_after_single_install(pilot):
    peer = Peer(pilot); peer.source_after = "44" * 32
    with pytest.raises(ValueError, match="source fingerprint"):
        install(pilot, peer)
    assert peer.upgrades == [0, 1]


def test_new_audio_fault_stops_after_single_install(pilot):
    peer = Peer(pilot); peer.after_fault = 5
    with pytest.raises(ValueError, match="startup health"):
        install(pilot, peer)
    assert peer.upgrades == [0, 1]


def test_no_substring_port_matching(pilot):
    peer = Peer(pilot)
    updater = pilot.BoundUpdater(peer, clock=peer.clock)
    assert updater.find_exact("Felucca", "BlackBox_950") is None
    assert not peer.opened


def test_missing_safety_confirmation_refuses_before_open(pilot, monkeypatch, tmp_path):
    peer = Peer(pilot)
    monkeypatch.setattr(pilot, "validate", lambda path: {"mode": "passthrough", "package_sha256": "ab" * 32})
    monkeypatch.setattr(pilot, "verified_backups", lambda path: {})
    args = SimpleNamespace(
        command="install", package=tmp_path / "package.fwsc", backup_dir=tmp_path,
        supervised=False, master_down=True, stable_power=True,
        editors_closed=True, phone_disconnected=True,
    )
    with pytest.raises(ValueError, match="confirmations"):
        pilot.run(args, peer)
    assert not peer.opened and not peer.upgrades


def test_flash_id_mismatch_never_upgrades(pilot):
    peer = Peer(pilot); peer.jedec = 0xEB6015
    with pytest.raises(ValueError, match="flash ID"):
        install(pilot, peer)
    assert peer.upgrades == []


def test_master_not_down_stops_after_single_install(pilot):
    peer = Peer(pilot); peer.master = 500
    with pytest.raises(ValueError, match="MASTER"):
        install(pilot, peer)
    assert peer.upgrades == [0, 1]


def test_existing_loader_is_not_resumed(pilot):
    peer = Peer(pilot); peer.stage = 1
    with pytest.raises(ConnectionError, match="refusing resume"):
        install(pilot, peer)
    assert peer.upgrades == [] and not peer.opened


def test_granular_package_refused_before_open(pilot, monkeypatch, tmp_path):
    peer = Peer(pilot)
    monkeypatch.setattr(pilot, "validate", lambda path: {"mode": "granular", "package_sha256": "ab" * 32})
    monkeypatch.setattr(pilot, "verified_backups", lambda path: {})
    monkeypatch.setattr(pilot, "ROOT", tmp_path)
    args = SimpleNamespace(command="install", package=tmp_path / "granular.fwsc",
                          backup_dir=tmp_path, run_dir=tmp_path / "artifacts/runs/refused",
                          install_kind="passthrough", application_port="Disposition:Disposition MIDI 1",
                          loader_port="Disposition Update:Disposition Update MIDI 1", target_port="Disposition:Disposition MIDI 1",
                          expected_before_source=BEFORE, confirm_package_sha256="ab" * 32,
                          supervised=True, master_down=True, stable_power=True,
                          editors_closed=True, phone_disconnected=True)
    with pytest.raises(ValueError, match="granular.*granular"):
        pilot.run(args, peer)
    assert not peer.opened


def test_changed_backup_is_refused(pilot, monkeypatch, tmp_path):
    content = bytes(1048576)
    digest = hashlib.sha256(content).hexdigest()
    monkeypatch.setattr(pilot, "BACKUP_SHA", digest)
    manifest = {"flash_size": 1048576, "flash_jedec": "0xeb6014",
                "matching_reads": True, "dump_sha256": digest}
    comparison = {"installed_app_base": 0x4000, "double_read_verified": True,
                  "dump_sha256": digest}
    (tmp_path / "manifest.json").write_text(json.dumps(manifest))
    (tmp_path / "stock-comparison.json").write_text(json.dumps(comparison))
    for name in ("flash-pass-1.bin", "flash-pass-2.bin"):
        (tmp_path / name).write_bytes(content)
    assert pilot.verified_backups(tmp_path)["flash_restore_tested"] is False
    (tmp_path / "flash-pass-2.bin").write_bytes(b"changed")
    with pytest.raises(ValueError, match="backup missing/changed"):
        pilot.verified_backups(tmp_path)


def test_confirmation_binds_exact_package_before_open(pilot, monkeypatch, tmp_path):
    peer = Peer(pilot)
    monkeypatch.setattr(pilot, "validate", lambda path: {"mode": "passthrough", "package_sha256": "ab" * 32})
    monkeypatch.setattr(pilot, "verified_backups", lambda path: {})
    args = SimpleNamespace(
        command="install", package=tmp_path / "package.fwsc", backup_dir=tmp_path,
        supervised=True, master_down=True, stable_power=True, editors_closed=True,
        phone_disconnected=True, confirm_package_sha256="cd" * 32,
        expected_before_source=BEFORE,
    )
    with pytest.raises(ValueError, match="exact package"):
        pilot.run(args, peer)
    assert not peer.opened


def test_evidence_directory_cannot_be_reused(pilot, monkeypatch, tmp_path):
    peer = Peer(pilot)
    monkeypatch.setattr(pilot, "ROOT", tmp_path)
    monkeypatch.setattr(pilot, "validate", lambda path: {"mode": "passthrough"})
    monkeypatch.setattr(pilot, "verified_backups", lambda path: {})
    run_dir = tmp_path / "artifacts/runs/consumed"
    run_dir.mkdir(parents=True)
    args = SimpleNamespace(
        command="preflight", package=tmp_path / "package.fwsc",
        backup_dir=tmp_path, run_dir=run_dir,
    )
    with pytest.raises(FileExistsError):
        pilot.run(args, peer)
    assert not peer.opened
