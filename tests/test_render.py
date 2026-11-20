"""Regression tests for the real host renderer, with no audio device access."""
import array
import json
import math
from pathlib import Path
import subprocess
import sys
import wave

import pytest

ROOT = Path(__file__).resolve().parents[1]
RENDER = ROOT / "build" / "render"


def render(directory, scene="stretch", seconds="3"):
    wav = directory / "demo.wav"
    telemetry = directory / "demo.json"
    result = subprocess.run(
        [str(RENDER), str(wav), str(telemetry), scene, seconds],
        capture_output=True, text=True, check=False,
    )
    return result, wav, telemetry


@pytest.mark.parametrize("scene", ["stretch", "reverse", "sparse"])
def test_audio_and_telemetry(tmp_path, scene):
    result, wav_path, json_path = render(tmp_path, scene)
    assert result.returncode == 0, result.stderr
    scene_data = json.loads(json_path.read_text())
    with wave.open(str(wav_path), "rb") as wav:
        assert (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) == (1, 2, 22050)
        assert wav.getnframes() == 66150
        samples = array.array("h", wav.readframes(wav.getnframes()))
        if sys.byteorder != "little":
            samples.byteswap()
    assert 0 < max(abs(x) for x in samples) < 32767
    assert any(x for x in samples[44100:]), "Frozen grains must remain audible."
    frames = scene_data["frames"]
    assert frames[0]["t"] == 0 and frames[-1]["t"] == 3
    assert all(a["t"] < b["t"] for a, b in zip(frames, frames[1:]))
    assert len(frames) == 61
    assert all(not f["frozen"] for f in frames if f["t"] <= 2)
    assert all(f["frozen"] for f in frames if f["t"] > 2)
    assert all(f["valid"] == 44100 for f in frames if f["t"] >= 2)
    assert all(len(f["wave"]) == 96 for f in frames)
    assert all(len(f["grains"]) <= 16 for f in frames)
    assert all(f["dropped"] == 0 for f in frames)
    grains = [g for f in frames for g in f["grains"]]
    assert grains
    for g in grains:
        assert math.isfinite(g["position"]) and 0 <= g["position"] < 1
        assert 0 <= g["envelope"] <= 1
        assert 0 <= g["age"] < g["duration"]
        assert g["rate"] < 0 if scene == "reverse" else g["rate"] > 0


@pytest.mark.parametrize("scene,seconds", [
    ("unknown", "3"), ("stretch", "nan"), ("stretch", "inf"),
    ("stretch", "0"), ("stretch", "31"), ("stretch", "3oops"),
])
def test_bad_render_arguments_do_not_create_files(tmp_path, scene, seconds):
    result, wav, telemetry = render(tmp_path, scene, seconds)
    assert result.returncode == 2
    assert not wav.exists() and not telemetry.exists()


def test_deterministic_render(tmp_path):
    _, wav, telemetry = render(tmp_path)
    before = wav.read_bytes(), telemetry.read_bytes()
    result, _, _ = render(tmp_path)
    assert result.returncode == 0
    assert before == (wav.read_bytes(), telemetry.read_bytes())


def test_fractional_duration_and_final_snapshot(tmp_path):
    result, wav_path, telemetry = render(tmp_path, seconds="3.123")
    assert result.returncode == 0
    data = json.loads(telemetry.read_text())
    with wave.open(str(wav_path), "rb") as wav:
        expected = wav.getnframes() / wav.getframerate()
    assert abs(data["frames"][-1]["t"] - expected) < 0.000001
    assert abs(data["duration"] - expected) < 0.000001
