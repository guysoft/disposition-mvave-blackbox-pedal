# Disposition

An ambient micro-looper + we channel for the M‑VAVE ANN BlackBox V17. Catch a phrase you’ve already played, stretch or reverse it, and run it through reverb, delay, or pitch-shifted snippets.

There is also a web version, VST3, CLAP and LV2 plugins you an use in your DAW.

**[Try Disposition in your browser](https://disposition.kitch.win/)** — click **Start audio**. No pedal needed.

![Disposition Performance screen with six knobs, three switches, and a held Tape loop](docs/images/performance.png)

*Performance screen rendered from the firmware, with a simulated battery reading.*

This pedal is a work in progress, there is still stuff to add, but basic functionally is in place and you an totally play around with it with your pedal and DAW.
## How to use it

1. Play a phrase. The looper records in the background while listening.
2. Tap **Capture** to play back what you just played. Tap again to resume listening.
3. Turn **PARA** to edit the highlighted control. Tap it to move forward; hold it to move back. Use **− / +** to turn PARA in the browser.

Tap the left footswitch to toggle **Wet**. With Wet on, hold it for about half a second to freeze the effect: **Delay** repeats the echo, **Slip** repeats a slice you can pitch or reverse with MODIFY, and **Reverb** holds a pattern or pad. Turning up Reverb MODIFY smears the held sound; turning it back down won't undo that. Release to thaw, or enable **LATCH** and hold again to thaw hands-free.

Try **Tape** for speed and direction changes, **Stretch** for slowing or repeating a slice, or **Env** for repeats triggered by your playing. On a held Tape or Stretch loop, hold **Capture** (about half a second) to overdub. Enable **LATCH** on the DIP Switches page to start and stop overdubbing with separate holds: one hold starts it, the next stops it, and it survives passing through Env. A hold released too early changes nothing — it never releases your loop. Only a quick tap does that.

Once you start overdubbing a loop, tapping **Capture** to release it opens a full-screen warning. The loop keeps playing. Press the **left footswitch (YES)** to resume listening and replace it, or the **right footswitch (NO)** to keep it. No answer within three seconds keeps it too.

## Desktop plugin (VST3 / CLAP / LV2)

The same engine runs as a DAW plugin on Linux, Windows and macOS. Download the
archive for your platform from the
[releases](https://github.com/guysoft/disposition-mvave-blackbox-pedal/releases):
VST3 and CLAP for most hosts, LV2 for Ardour and other Linux hosts. Copy the
bundles into your plugin folders — the archive's `README.txt` lists the paths.
The plugin is unsigned on macOS; allow it after the first host scan. No pedal is
required.

On Linux x86‑64, close REAPER and run `./install_plugin.sh` for the latest
stable VST3 or `./install_plugin.sh --pre` for the latest prerelease. The
installer needs `curl` and `jq`, backs up any previous Disposition VST3,
and installs to `~/.vst3`. For a local build, run `make plugin` then
`./install_plugin.sh --local`. Local mode uses the existing build without
contacting GitHub.

In the plugin panel, drag a knob up or right to increase it, or down or left
to decrease it. The scroll wheel also works. In REAPER's generic FX view, the
shared CLOCK is **Tape Clock**; **Clock** is for legacy modes.

For stereo Stretch, turn **MISO** and **SPREAD** on under **DIP Switches**. Start with Wet off or routed to **Input** only. The held loop pans as you play over it; your guitar stays centered. **CLOCK** and the loop-side **MODIFY** change the pan speed.

## Installing on a pedal

To build and flash the firmware, follow the [installation instructions](docs/FIRMWARE.md). Tested on one M‑VAVE ANN BlackBox V17.

The V17 granular build includes [two-way USB audio](docs/FIRMWARE.md#usb-audio-granular-build): send a DAW track through the pedal and record the stereo return. Both USB streams opened simultaneously on Linux; the non-silent signal path still needs checking.

The [browser firmware checker](https://disposition.kitch.win/installer/) can check your pedal and firmware file. It does not flash yet.

Donate
------
Disposition is 100% free and open source and maintained by Guy Sheffer. If it's helping your life, your gigs or makes you happy, please consider making a donation. It means I can code more and worry less about my balance. Any amount counts.

[![Donate with PayPal](https://img.shields.io/badge/Donate-PayPal-00457C?style=for-the-badge&logo=paypal&logoColor=white)](https://www.paypal.com/cgi-bin/webscr?cmd=_s-xclick&hosted_button_id=26VJ9MSBH3V3W&source=url)

## License

Original code is [GPL‑3.0-only](LICENSE). Bundled components retain their own licenses; see [Credits](CREDITS.md) and [source references](docs/REFERENCES.md).


Code contribution would be appreciated!
