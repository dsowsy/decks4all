#!/usr/bin/env python3
"""Exercise the same pad/key dispatch used by SDL with an offline audio fixture."""
import math
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import wave


ROOT = Path(__file__).resolve().parents[1]
BINARY = Path(sys.argv[1] if len(sys.argv) > 1 else "build/decks4all.host").resolve()


def track(path):
    rate = 22050
    with wave.open(str(path), "wb") as w:
        w.setparams((1, 2, rate, 0, "NONE", "not compressed"))
        for beat in range(40):
            pulse = [
                int(math.sin(i * 2 * math.pi * 85 / rate) * 26000 * math.exp(-i / 550))
                for i in range(rate // 2)
            ]
            w.writeframes(struct.pack(f"<{len(pulse)}h", *pulse))


def run(data, music, commands, **overrides):
    clean = {k: v for k, v in os.environ.items() if not k.startswith("OD2_")}
    env = dict(clean, SDL_VIDEODRIVER="dummy", OD2_TEST="1", OD2_TEST_INPUT="1",
               OD2_DATA=str(data), OD2_MUSIC=str(music), OD2_WAIT_LIBRARY="1",
               OD2_SECONDS="4", OD2_SCRIPT=commands, OD2_STICK_LAYOUT="single",
               OD2_RATE="22050")
    env.update(overrides)
    result = subprocess.run([str(BINARY)], env=env, text=True, capture_output=True, check=True, timeout=60)
    return result.stderr


def check(log, *patterns):
    p = 0
    for pattern in patterns:
        m = re.search(pattern, log[p:])
        if not m:
            raise AssertionError(f"Missing (in order): {pattern}\n{log}")
        p += m.end()


def tap(t, button):
    return f"{t}:press={button},{t}:release={button}"


def key(t, button):
    return f"{t}:keydown={button},{t}:keyup={button}"


with tempfile.TemporaryDirectory(prefix="decks4all-input-") as tmp:
    root = Path(tmp)
    music = root / "music"
    music.mkdir()
    track(music / "beat.wav")
    data = root / "data"
    data.mkdir()
    log = run(data, music, ",".join([
        tap(0, "SELECT"), "0.05:inputstate",
        "0.1:stickAx=0.6", "0.2:inputstate", "0.25:stickAx=0",
        tap(0.35, "SELECT"), "0.4:inputstate",
        "0.45:stickAx=0.6", "0.55:inputstate", "0.6:stickAx=0",
        "0.65:press=SELECT", "0.7:stickAy=0.65", "0.85:stickAy=0",
        "0.9:release=SELECT", "0.95:inputstate",
        "1:stickAy=-0.7", tap(1.05, "SELECT"), "1.1:fxstate", "1.12:inputstate",
        "1.15:stickAy=0", tap(1.2, "START"), "1.3:inputstate",
        "1.35:press=SELECT", tap(1.4, "DOWN"), "1.45:release=SELECT",
        "1.5:inputstate", tap(1.55, "START"), "1.6:inputstate",
    ]))
    check(log, r"context 0 layer 0 focus B", r"focus B scrub coarse jog 0\.00/0\.60",
          r"context 0 layer 0 focus A", r"focus A scrub coarse jog 0\.60/0\.00",
          r"focus A .*volume 0\.(?!000)\d+/1\.000", r"A up .*lock 1/0",
          r"context 0 layer 0 focus A", r"context 1 layer 0 focus A",
          r"context 1 layer 0 focus A", r"context 0 layer 0 focus A")

    custom = """\
pad plain START BROWSER
pad plain L3 ZOOM_IN
pad plain R3 ZOOM_OUT
bind browse plain X UI_plain_R2
bind settings plain Y UI_plain_B
bind editor plain X SCRUB
key browse plain 106 UI_plain_L2
midi cc 1 7 B_VOL
"""
    (data / "mapping.conf").write_text(custom)
    log = run(data, music, ",".join([
        tap(0, "L3"), "0.05:state", tap(0.1, "SELECT"), tap(0.2, "L3"), "0.25:state",
        tap(0.3, "START"), tap(0.4, "X"), "0.45:inputstate",
        tap(0.5, "Y"), "0.55:inputstate",
        tap(0.58, "DOWN"), key(0.6, "J"), "0.65:inputstate", tap(0.7, "X"), "0.75:inputstate",
        "0.8:midi=B0_07_40", "0.85:vols", tap(0.9, "B"), "0.95:inputstate",
    ]))
    check(log, r"zoom 4", r"zoom 6", r"context 2", r"context 1", r"context 9 .*scrub coarse",
          r"context 9 .*scrub fine", r"vols: A 1\.000 B 0\.504", r"context 1")
    log = run(data, music, ",".join([tap(0, "START"), tap(0.1, "X"), "0.2:inputstate"]),
              OD2_SAFE_BINDINGS="1")
    check(log, r"safe bindings", r"context 1")
    assert (data / "mapping.conf").read_text() == custom

    capture = root / "capture"
    capture.mkdir()
    # The first action is Deck A Cue. Review a collision, cancel it, then
    # wait longer than the old six-second deadline and confirm a different one.
    log = run(capture, music, ",".join([
        "0:settings=1", "0:sub=1", tap(.1, "A"), tap(.2, "UP"), tap(.3, "A"),
        tap(.5, "L2"), tap(.6, "B"),
        tap(.7, "A"), tap(.8, "UP"), tap(.9, "A"),
        tap(7.5, "R2"), tap(7.6, "A"), tap(7.7, "B"),
    ]), OD2_SECONDS="8")
    check(log, r"mapping: saved")
    saved = (capture / "mapping.conf").read_text()
    assert "pad plain R2 A_CUE\n" in saved and "pad plain L2 A_LOOP\n" in saved, saved

    shutil.copyfile(ROOT / "port/decks4all/examples/chord-free.mapping.conf", data / "mapping.conf")
    (data / "settings.conf").write_text("access_layer_mode = 1\naccess_repeat = 2\n")
    log = run(data, music, ",".join([
        tap(0, "START"), tap(0.05, "DOWN"), tap(0.1, "Y"), tap(0.2, "START"), tap(0.3, "B"), tap(0.4, "UP"),
        "0.45:inputstate", tap(0.5, "SELECT"), "0.55:inputstate",
        "0.6:press=RIGHT", "0.65:inputstate", "0.7:release=RIGHT", "0.75:inputstate",
        tap(0.8, "SELECT"), tap(0.9, "L1"), "0.95:inputstate",
        tap(1, "START"), tap(1.1, "L2"), "1.15:edlog", tap(1.2, "X"), tap(1.3, "R1"),
        "1.35:inputstate", "1.36:edlog", tap(1.37, "A"), tap(1.4, "B"), "1.45:inputstate",
        tap(1.5, "R2"), tap(1.6, "UP"), tap(1.7, "A"), "1.75:inputstate",
    ]), OD2_STICK_DISABLED="1")
    check(log, r"context 0 layer 0 focus B .*tracks 1/1", r"context 0 layer 1 focus B",
          r"layer 0 focus B .*jog 0\.00/0\.45", r"layer 0 focus B .*jog 0\.00/0\.00",
          r"volume 1\.000/0\.950", r"edlog:", r"context 9 .*scrub fine", r"edlog:", r"context 1",
          r"context 2 .*quit 1")

    log = run(data, music, ",".join([
        key(0, "Return"), key(.1, "Down"), key(.2, "A"), key(.3, "Return"), key(.4, "K"),
        key(.5, "Up"), "0.55:inputstate", key(.6, "Left Shift"), "0.65:inputstate",
        key(.7, "Q"), "0.75:inputstate", key(.8, "Return"), key(.9, "P"),
        key(1, "Up"), key(1.1, "L"), "1.2:inputstate",
    ]))
    check(log, r"context 0 layer 0 focus B .*tracks 1/1", r"context 0 layer 1 focus B",
          r"layer 0 focus B .*volume 1\.000/0\.950", r"context 2 .*quit 1")

    extra = root / "extra-settings"
    extra.mkdir()
    (extra / "mapping.conf").write_text(
        "bind link plain Y UI_plain_B\nkey dvs plain 106 UI_plain_B\n")
    log = run(extra, music, ",".join([
        "0:settings=1", "0:sub=7", "0.05:inputstate",
        tap(.1, "Y"), "0.15:inputstate",
        ".2:sub=8", ".25:inputstate", key(.3, "J"), ".35:inputstate",
    ]))
    check(log, r"context 10", r"context 2", r"context 11", r"context 2")

    banks = root / "mapping-banks"
    banks.mkdir()
    log = run(banks, music, ",".join([
        "0:settings=1", "0:sub=1",
        tap(.1, "UP"), tap(.15, "UP"), tap(.2, "A"), tap(.3, "B"), ".4:inputstate",
    ]))
    check(log, r"mapping: saved", r"loaded .*[/]mapping\.conf", r"context 2")
    assert "single_controls 2" in (banks / "mapping-single.conf").read_text()

print("Offline controller and keyboard workflows passed")
