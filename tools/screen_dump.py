#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Read the Disposition 240x240 framebuffer over USB MIDI and write a PPM.

Read-only: diagnostic 0x68 freezes redrawing, copies pixels and releases again.
No flash, settings, sample or OTA command is sent, and the firmware never
transmits anything it did not already draw.

  tools/screen_dump.py --out artifacts/pedal-screen.ppm
  tools/screen_dump.py --out /tmp/pedal-ui.ppm --port 'Disposition:Disposition MIDI 1'

The image is the framebuffer the firmware renders, not a photograph or a readback
of the physical LCD: panel contrast, backlight and ageing are not measured.
"""
import argparse
import hashlib
import importlib
import sys
import time
from pathlib import Path

import pilot
import runtime_protocol as protocol
from build_firmware import ROOT, VENDOR

sys.path.insert(0, str(VENDOR / "tools"))
ota = importlib.import_module("fm1_install")


def screen_reply(link, operation, index=0, clock=time, timeout=2.0):
    """Send one screen command and return the raw reply frame."""
    link.drain()
    if not link.send(protocol.screen_request(operation, index)):
        raise ConnectionError("screen request send failed")
    wanted = {protocol.SCREEN, protocol.SCREEN_REFUSED}
    deadline = clock.monotonic() + timeout
    while clock.monotonic() < deadline:
        packet = link.read(max(0, deadline - clock.monotonic()))
        if packet is None:
            break
        try:
            decoded = ota.unpack7(packet[1:-1])
        except ValueError:
            continue
        if decoded[:2] != bytes((0, 0x59)) or decoded[2] not in wanted:
            continue
        return packet
    raise TimeoutError(f"screen command {operation} at {index} timed out")


def capture(link, clock=time, progress=None):
    """Freeze, read every chunk, release. Returns 240*240 (r, g, b) triples."""
    if not protocol.decode_screen_state(screen_reply(link, protocol.FREEZE, clock=clock)):
        raise ValueError("firmware did not freeze the framebuffer")
    pixels = []
    try:
        for index in range(0, protocol.PIXELS, protocol.CHUNK):
            pixels.extend(protocol.decode_screen_chunk(
                screen_reply(link, protocol.READ, index, clock=clock)))
            if progress and len(pixels) % 9600 == 0:
                progress(len(pixels))
    finally:
        protocol.decode_screen_state(screen_reply(link, protocol.RELEASE, clock=clock))
    return pixels


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", type=Path, required=True, help="PPM file to write")
    parser.add_argument("--port", default=pilot.TARGET_PORT,
                        help="exact ALSA/MIDI port, without the trailing client:port index")
    args = parser.parse_args()
    try:
        updater = pilot.BoundUpdater(ota.MidoBackend())
        device = updater.find_exact(args.port, "BlackBox_960")
        if device is None:
            parser.exit(2, f"STOP: no Disposition application on {pilot.port_key(args.port)}\n")
        try:
            started = time.monotonic()
            pixels = capture(device.link, progress=lambda n: print(f"  {n}/{protocol.PIXELS} px", flush=True))
            elapsed = time.monotonic() - started
        finally:
            device.link.close()
        image = protocol.screen_ppm(pixels)
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_bytes(image)
        lit = sum(1 for pixel in pixels if max(pixel) > 64)
        print(f"screen: {args.out}  {protocol.WIDTH}x{protocol.HEIGHT}  {elapsed:.1f}s")
        print(f"ppm sha256: {hashlib.sha256(image).hexdigest()}")
        print(f"lit pixels: {lit}/{protocol.PIXELS} ({100 * lit // protocol.PIXELS}%)")
        print("This is the rendered framebuffer, not a readback of the physical LCD.")
    except (OSError, ValueError, TimeoutError, ConnectionError, ImportError) as error:
        parser.exit(2, f"STOP: {error}\nNo flash, settings or OTA command was sent.\n")


if __name__ == "__main__":
    main()
