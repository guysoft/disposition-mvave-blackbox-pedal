#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""One supervised V17 passthrough pilot. No automatic retry, resume or recovery.

No arguments shows help. `ports` only lists ports; `preflight` is read-only.
`install` requires fresh artifact/backup/source gates and explicit safety flags.
Uses the pinned Felucca transfer transport, not its permissive installer CLI.
"""
import argparse
from dataclasses import asdict
import fcntl
import hashlib
import importlib
import json
from pathlib import Path
import re
import struct
import sys
import time

from build_firmware import ROOT, VENDOR
import runtime_protocol as protocol
from validate_firmware import validate

sys.path.insert(0, str(VENDOR / "tools"))
ota = importlib.import_module("fm1_install")
remote = importlib.import_module("blackbox_remote")
pkg = importlib.import_module("blackbox_pkg")

BACKUP_SHA = "24aaca6c3eaef7dc7acc9fdfaa62f1428539fca87cc7bc90a9cf7372ff93e350"
JEDEC = 0xEB6014
LOADER_PORT = "Disposition Update:Disposition Update MIDI 1"
TARGET_PORT = "Disposition:Disposition MIDI 1"


def port_key(name):
    return re.sub(r" \d+:\d+$", "", name)


def verified_backups(directory):
    """This pilot is scoped to the already surveyed unit, not arbitrary Blackboxes."""
    manifest = json.loads((directory / "manifest.json").read_text())
    if (manifest.get("flash_size") != 1048576 or
            manifest.get("flash_jedec") != "0xeb6014" or
            manifest.get("matching_reads") is not True or
            manifest.get("dump_sha256") != BACKUP_SHA):
        raise ValueError("backup manifest does not describe the surveyed V17 unit")
    for name in ("flash-pass-1.bin", "flash-pass-2.bin"):
        content = (directory / name).read_bytes()
        if len(content) != 1048576 or hashlib.sha256(content).hexdigest() != BACKUP_SHA:
            raise ValueError(f"backup missing/changed: {name}")
    comparison = json.loads((directory / "stock-comparison.json").read_text())
    if (comparison.get("installed_app_base") != 0x4000 or
            comparison.get("double_read_verified") is not True or
            comparison.get("dump_sha256") != BACKUP_SHA):
        raise ValueError("backup layout evidence mismatch")
    return {"dump_sha256": BACKUP_SHA, "matching_reads": True, "bytes": 1048576,
            "app_base": 0x4000, "jedec": JEDEC, "flash_restore_tested": False}


class BoundUpdater(ota.Updater):
    """Only explicit exact port pairs; never vendor substring/first-output fallback."""
    def __init__(self, backend, emit=lambda *args, **kwargs: None, clock=time):
        super().__init__(backend)
        self.emit, self.clock = emit, clock

    def find_exact(self, key, identity):
        key = port_key(key)
        inputs = [name for name in self.backend.input_names() if port_key(name) == key]
        outputs = [name for name in self.backend.output_names() if port_key(name) == key]
        if len(inputs) > 1 or len(outputs) > 1:
            raise ValueError(f"ambiguous exact MIDI pair: {key}")
        if not inputs:
            return None
        if len(outputs) != 1:
            raise ValueError(f"missing exact MIDI output: {key}")
        link = self.backend.open(inputs[0], outputs[0])
        try:
            ident = ota.handshake(link, 1)
            if not ident or ident.text != identity:
                have = getattr(ident, 'text', None)
                raise ValueError(f"unexpected identity on {key}: got {have!r} expected {identity!r}")
            return ota.Device(link, ident, inputs[0])
        except BaseException:
            link.close()
            raise

    def wait_exact(self, key, identity, seconds):
        deadline = self.clock.monotonic() + seconds
        while self.clock.monotonic() < deadline:
            device = self.find_exact(key, identity)
            if device:
                return device
            self.clock.sleep(0.25)
        raise TimeoutError(f"{identity} did not appear on exact port {port_key(key)}; stopped")

    def transfer(self, link, image, finish, seconds):
        """Reuse the pinned request codec; reject wrong-phase completion before ACK."""
        deadline = self.clock.monotonic() + seconds
        last, requests = self.clock.monotonic(), 0
        while self.clock.monotonic() < deadline:
            packet = link.read(0.5)
            if packet is None:
                if link.lost:
                    raise ConnectionError("MIDI disconnected before completion; writes may have occurred")
                if self.clock.monotonic() - last > 8:
                    raise TimeoutError("device stopped requesting data; writes may have occurred")
                continue
            request = ota.parse_request(packet)
            if request is None:
                continue
            flags, address, count = request
            if count <= 0 or count > ota.MAXDATA:
                raise ValueError("invalid transfer request size")
            if address in (ota.FINISH_CHECK, ota.FINISH_WRITE):
                if address != finish or count != 8:
                    raise ValueError("wrong-phase completion request; not acknowledged")
                if not link.send(ota.response(address, b"success\0")):
                    raise ConnectionError("completion acknowledgement failed")
                self.emit("phase_complete", finish=finish, requests=requests)
                return
            if address > len(image) or count > len(image) - address:
                raise ValueError("request lies outside the validated package")
            requests += 1
            if requests > 10000:
                raise ValueError("transfer request budget exceeded")
            self.clock.sleep(0.01)  # proven transport pacing, not a retry/reflash
            if not link.send(ota.response(address, image[address:address + count], flags)):
                raise ConnectionError("transfer send failed; stopped")
            last = self.clock.monotonic()
            if not requests % 64:
                self.emit("transfer_progress", requests=requests, end=address + count)
        raise TimeoutError("total transfer deadline exceeded; stopped")

    def start_phase(self, device, image, finish, seconds):
        try:
            self.emit("phase_begin", identity=device.id.text, finish=finish)
            if not device.link.send(ota.UPGRADE):
                raise ConnectionError("upgrade request send failed; stopped")
            self.transfer(device.link, image, finish, seconds)
        finally:
            device.link.close()


def legacy_probe(device, emit, seconds=2.0, expected_source=None, clock=time):
    panel = remote.Panel(device.link)
    claim = expected_source is not None
    if claim:
        hello = panel.hello()  # Only after phone disconnect/supervised confirmation.
        if (hello["product"] != "BlackBox_950" or
                (hello["app_lo"], hello["app_hi"]) != (0x4000, 0xA3000) or
                hello["source_sha256"] != expected_source):
            raise ValueError("installed synth source/layout changed; refusing pilot")
        emit("before_source", **hello)
    calibration = panel.ble_calibration(read_only=True)
    if calibration.get("jedec") != JEDEC:
        raise ValueError("live flash ID does not match the backed-up unit")
    initial = panel.state(read_only=not claim)
    if not initial["flash_ok"] or initial["lcd_timeouts"]:
        raise ValueError("initial synth flash/LCD health failed")
    emit("before_health", state=initial, stateless=not claim)
    deadline = clock.monotonic() + seconds
    last = initial
    while clock.monotonic() < deadline:
        clock.sleep(max(0, min(0.25, deadline - clock.monotonic())))
        last = panel.state(read_only=not claim)
        remote.check_health(initial, last)
        emit("before_health", state=last, stateless=not claim)
    if claim:
        panel.request(6)  # Release our lease; physical MASTER must already be down.
    return last


def diagnostic(link, command, clock=time):
    link.drain()
    if not link.send(protocol.request(command)):
        raise ConnectionError("diagnostic send failed")
    deadline = clock.monotonic() + 2
    while clock.monotonic() < deadline:
        packet = link.read(max(0, deadline - clock.monotonic()))
        if packet is None:
            break
        decoded = ota.unpack7(packet[1:-1])
        if decoded[:3] != bytes((0, 0x59, command)):
            continue
        return protocol.decode_reply(packet, command)
    raise TimeoutError(f"Disposition diagnostic {command:#x} timed out")


def observe_target(device, source, expected_mode, emit, seconds=10.0, clock=time):
    if diagnostic(device.link, protocol.SOURCE, clock).hex() != source:
        raise ValueError("new application source fingerprint mismatch")
    initial = protocol.Status.from_body(diagnostic(device.link, protocol.STATUS, clock))
    if initial.mode != expected_mode or not initial.fault_free or not initial.flash_supported:
        raise ValueError(f"{expected_mode} startup health failed: {asdict(initial)}")
    emit("after_health", status=asdict(initial))
    deadline = clock.monotonic() + seconds
    last = initial
    while clock.monotonic() < deadline:
        clock.sleep(max(0, min(0.5, deadline - clock.monotonic())))
        last = protocol.Status.from_body(diagnostic(device.link, protocol.STATUS, clock))
        if (not last.fault_free or last.mode != expected_mode or not last.flash_supported or
                last.boots != initial.boots or last.blocks < initial.blocks or last.max_us >= 2902):
            raise ValueError(f"{expected_mode} runtime health failed: {asdict(last)}")
        emit("after_health", status=asdict(last))
    if last.blocks <= initial.blocks:
        raise ValueError("audio DMA did not advance")
    levels = struct.unpack("<8I", diagnostic(device.link, protocol.LEVELS, clock))
    if levels[6] > 32:
        raise ValueError("MASTER is not at the confirmed safe-down position; stop")
    emit("after_levels", words=list(levels))
    return {"source_sha256": source, "mode": last.mode, "status": asdict(last),
            "levels": list(levels), "transport_runtime": "passed",
            "physical_display": "awaiting user", "analog_audio": "not measured",
            "recovery": "not tested", "automatic_flashing_qualified": False}


def observe_disposition_before(device, source, emit, seconds=2.0, clock=time):
    if diagnostic(device.link, protocol.SOURCE, clock).hex() != source:
        raise ValueError("installed disposition source mismatch; refusing pilot")
    initial = protocol.Status.from_body(diagnostic(device.link, protocol.STATUS, clock))
    if initial.mode not in ("passthrough", "granular") or not initial.fault_free or not initial.flash_supported:
        raise ValueError(f"before-state not healthy disposition: {asdict(initial)}")
    emit("before_disposition", status=asdict(initial))
    deadline = clock.monotonic() + seconds
    last = initial
    while clock.monotonic() < deadline:
        clock.sleep(max(0, min(0.25, deadline - clock.monotonic())))
        last = protocol.Status.from_body(diagnostic(device.link, protocol.STATUS, clock))
        if not last.fault_free or last.mode not in ("passthrough", "granular") or last.flash_supported != initial.flash_supported:
            raise ValueError(f"before-state runtime degraded: {asdict(last)}")
        emit("before_health", status=asdict(last))
    return last


def install_once(updater, package, source, old_port, loader_port, target_port,
                 expected_before, emit, clock=time):
    """Exactly app -> expected loader -> expected app. Never resume an existing loader."""
    device = updater.find_exact(old_port, "BlackBox_950")
    if device is None:
        raise ConnectionError("expected synth application absent; refusing resume/recovery")
    try:
        legacy_probe(device, emit, expected_source=expected_before, clock=clock)
        emit("flash_begin", package_sha256=hashlib.sha256(package.raw).hexdigest(),
             intended_mode="passthrough")
        updater.start_phase(device, package.logical, ota.FINISH_CHECK, 90)
    finally:
        device.link.close()
    clock.sleep(0.5)
    loader = updater.wait_exact(loader_port, "ota-BlackBox_960", 30)
    updater.start_phase(loader, package.logical, ota.FINISH_WRITE, 180)
    clock.sleep(0.5)
    target = updater.wait_exact(target_port, "BlackBox_960", 40)
    try:
        return observe_target(target, source, "passthrough", emit, clock=clock)
    finally:
        target.link.close()


def install_granular_from_disposition(updater, package, source, before_port,
                                          loader_port, target_port, expected_before,
                                          emit, clock=time):
    """Any Disposition `BlackBox_960` -> expected granular `BlackBox_960`."""
    device = updater.find_exact(before_port, "BlackBox_960")
    if device is None:
        raise ConnectionError("expected disposition application absent; run passthrough pilot first")
    try:
        before = observe_disposition_before(device, expected_before, emit, clock=clock)
        emit("before_source", source_sha256=expected_before, boots=before.boots, before_mode=before.mode)
        updater.start_phase(device, package.logical, ota.FINISH_CHECK, 90)
    finally:
        device.link.close()
def install_granular_from_passthrough(updater, package, source, before_port,
                                      loader_port, target_port, expected_before,
                                      emit, clock=time):
    return install_granular_from_disposition(updater, package, source, before_port,
                                             loader_port, target_port, expected_before, emit, clock)
    clock.sleep(0.5)
    loader = updater.wait_exact(loader_port, "ota-BlackBox_960", 30)
    updater.start_phase(loader, package.logical, ota.FINISH_WRITE, 180)
    clock.sleep(0.5)
    target = updater.wait_exact(target_port, "BlackBox_960", 40)
    try:
        # First seconds are the riskiest: granular DSP is heavier than passthrough.
        return observe_target(target, source, "granular", emit, clock=clock)
    finally:
        target.link.close()


class Journal:
    def __init__(self, path):
        self.file = path.open("x")

    def emit(self, event, **data):
        self.file.write(json.dumps({"at": time.time(), "event": event, **data}) + "\n")
        self.file.flush()
        if event not in ("before_health", "after_health", "transfer_progress"):
            print(event, flush=True)

    def close(self):
        self.file.close()


def run(args, backend):
    if args.command == "ports":
        print(json.dumps({"inputs": backend.input_names(), "outputs": backend.output_names()}, indent=2))
        return
    report = validate(args.package.resolve())
    if report["mode"] not in ("passthrough", "granular"):
        raise ValueError("unknown pilot mode")
    if report["mode"] == "granular" and getattr(args, "install_kind", "passthrough") != "granular":
        raise ValueError("granular package requires --install-kind granular")
    backup = verified_backups(args.backup_dir.resolve())
    if args.command == "install":
        if not all(getattr(args, flag) for flag in
                   ("supervised", "master_down", "stable_power", "editors_closed", "phone_disconnected")):
            raise ValueError("missing explicit supervised/MASTER/power/editor/phone confirmations")
        if args.confirm_package_sha256 != report["package_sha256"]:
            raise ValueError("confirmation is not bound to this exact package")
        if re.fullmatch(r"[0-9a-f]{64}", args.expected_before_source or "") is None:
            raise ValueError("expected installed synth source fingerprint required")
    # Granular install also verifies exact before-source via disposition diagnostics;
    # see docs/FIRMWARE.md.
    run_dir = args.run_dir.resolve()
    if not run_dir.is_relative_to((ROOT / "artifacts/runs").resolve()):
        raise ValueError("pilot evidence must be under artifacts/runs")
    run_dir.mkdir(parents=True, exist_ok=False)  # A consumed/failed pilot is never resumed.
    journal = Journal(run_dir / "events.jsonl")
    lock_path = ROOT / "artifacts/device-pilot.lock"
    try:
        with lock_path.open("a") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            journal.emit("preflight", artifact=report, backup=backup,
                         ports={"old": port_key(args.application_port),
                                "loader": port_key(args.loader_port), "new": port_key(args.target_port)})
            updater = BoundUpdater(backend, journal.emit)
            if args.command == "preflight":
                expected = port_key(args.target_port)
                probe_port = port_key(args.application_port)
                if "BlackBox_950" in args.application_port or args.application_port.endswith(":950"):
                    # Legacy synth preflight — keep exact legacy path.
                    device = updater.find_exact(args.application_port, "BlackBox_950")
                    if device is None:
                        raise ConnectionError("expected synth application absent")
                    try:
                        result = legacy_probe(device, journal.emit)
                    finally:
                        device.link.close()
                    journal.emit("read_only_preflight_pass", state=result)
                    return
                # Current Disposition preflight: stateless, never claims BLE/session.
                device = updater.find_exact(probe_port, "BlackBox_960")
                if device is None:
                    raise ConnectionError("expected disposition application absent")
                try:
                    status = protocol.Status.from_body(diagnostic(device.link, protocol.STATUS))
                    source = diagnostic(device.link, protocol.SOURCE).hex()
                    journal.emit("read_only_preflight_pass",
                                 status=asdict(status), source_sha256=source, port=probe_port)
                finally:
                    device.link.close()
                return
            raw = args.package.read_bytes()
            if hashlib.sha256(raw).hexdigest() != report["package_sha256"]:
                raise ValueError("package changed after validation")
            (run_dir / "package.fwsc").write_bytes(raw)
            (run_dir / "manifest.json").write_bytes((args.package.parent / "manifest.json").read_bytes())
            package = pkg.inspect(raw)
            if report["mode"] == "granular":
                if args.install_kind != "granular":
                    raise ValueError("granular package requires --install-kind granular")
                result = install_granular_from_passthrough(
                    updater, package, report["source_sha256"],
                    args.before_port or args.application_port,
                    args.loader_port, args.target_port,
                    args.expected_before_source, journal.emit)
                print(f"[pilot debug] install returned type={type(result).__name__} value={str(result)[:200]}", flush=True)
                if result is None:
                    raise RuntimeError("granular install returned None (loader did not appear or health check failed)")
                (run_dir / "result.json").write_text(json.dumps(result, indent=2) + "\n")
                journal.emit("transport_runtime_pass", **result)
                return
            result = install_once(updater, package, report["source_sha256"],
                                  args.application_port, args.loader_port, args.target_port,
                                  args.expected_before_source, journal.emit)
            if False:  # keep granular conditional syntactically valid; real branch above returned
                if args.install_kind != "granular":
                    raise ValueError("granular package requires --install-kind granular")
                result = install_granular_from_passthrough(
                    updater, package, report["source_sha256"],
                    args.before_port or args.application_port,
                    args.loader_port, args.target_port,
                    args.expected_before_source, journal.emit)
            else:
                result = install_once(updater, package, report["source_sha256"],
                                      args.application_port, args.loader_port, args.target_port,
                                      args.expected_before_source, journal.emit)
            (run_dir / "result.json").write_text(json.dumps(result, indent=2) + "\n")
            journal.emit("transport_runtime_pass", **result)
    except BaseException as error:
        journal.emit("STOP", error=f"{type(error).__name__}: {error}",
                     automatic_retry=False, recovery=False)
        raise
    finally:
        journal.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command")
    sub.add_parser("ports")
    for name in ("preflight", "install"):
        child = sub.add_parser(name)
        child.add_argument("--package", type=Path, required=True)
        child.add_argument("--backup-dir", type=Path, required=True)
        child.add_argument("--run-dir", type=Path, required=True)
        child.add_argument("--application-port", required=True)
        child.add_argument("--loader-port", default=LOADER_PORT)
        child.add_argument("--target-port", default=TARGET_PORT)
        child.add_argument("--install-kind", choices=("passthrough", "granular"),
                             default="passthrough", help="granular requires passthrough as base")
        child.add_argument("--before-port", help="for granular: passthrough port to verify (defaults to application-port)")
        if name == "install":
            child.add_argument("--expected-before-source", required=True)
            child.add_argument("--confirm-package-sha256", required=True)
            for flag in ("supervised", "master-down", "stable-power", "editors-closed", "phone-disconnected"):
                child.add_argument(f"--{flag}", action="store_true")
    args = parser.parse_args()
    if not args.command:
        parser.print_help()
        return
    try:
        run(args, ota.MidoBackend())
    except (OSError, ValueError, TimeoutError, ConnectionError, ImportError) as error:
        parser.exit(2, f"STOP: {error}\nNo automatic retry, resume, recovery or stock restore.\n")


if __name__ == "__main__":
    main()
