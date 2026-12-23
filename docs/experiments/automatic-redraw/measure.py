"""Measures the experiment `automatic-redraw` in real windows on Xvfb.

Usage: python3 docs/experiments/automatic-redraw/measure.py WORK_DIRECTORY

It copies the library to WORK_DIRECTORY, builds the programs in `apps`, and
prints a table for each question. It needs zane, xvfb-run, a C compiler, Xlib
and a Vulkan driver, such as Mesa's lavapipe.
"""

import itertools
import math
import os
import shutil
import statistics
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
WORK = Path(sys.argv[1]).resolve()
SECONDS = 6
DISPLAYS = itertools.count(100)
MODES = {"main": None, "0.1 s": "0.1", "0.5 s": "0.5", "sleep": "inf", "1/60 s": "0.016667"}
APPS = {
    "board10": ("board", {"COUNT": "10"}),
    "board100": ("board", {"COUNT": "100"}),
    "board1000": ("board", {"COUNT": "1000"}),
    "ease": ("ease", {"EVENTS": "false", "WAKES": "false"}),
    "easewake": ("ease", {"EVENTS": "false", "WAKES": "true"}),
    "easeevent": ("ease", {"EVENTS": "true", "WAKES": "false"}),
    "meter": ("meter", {}),
    "spinner": ("spinner", {}),
}


def build():
    shutil.copytree(ROOT / "lib", WORK / "lib", dirs_exist_ok=True)
    for name in ("zane.coda", "zane-lock.coda"):
        shutil.copy(ROOT / name, WORK / name)
    for name, (source, values) in APPS.items():
        text = (HERE / "apps" / f"{source}.zn").read_text().replace("PACKAGE", name)
        for key, value in values.items():
            text = text.replace(key, value)
        (WORK / "bin" / name).mkdir(parents=True, exist_ok=True)
        (WORK / "bin" / name / "main.zn").write_text(text)
    subprocess.run(["cc", "-O1", HERE / "apps" / "inject.c", "-o", WORK / "inject", "-lX11"], check=True)

    def one(name):
        done = subprocess.run(["zane", "build", name], cwd=WORK, capture_output=True, text=True)
        if not (WORK / "out/host" / name).exists():
            raise SystemExit(done.stdout + done.stderr)

    one("board10")
    with ThreadPoolExecutor(2) as pool:
        list(pool.map(one, [name for name in APPS if name != "board10"]))


def used(process):
    """The CPU seconds of every thread of the process."""
    total = 0
    for task in Path(f"/proc/{process.pid}/task").iterdir():
        try:
            total += int((task / "schedstat").read_text().split()[0])
        except OSError:
            pass
    return total / 1e9


def run(app, check, seconds=SECONDS, motions=None):
    """Runs a program and returns its frames, after a start of 2 seconds, and its
    share of one core."""
    display = next(DISPLAYS)
    server = subprocess.Popen(["Xvfb", f":{display}", "-screen", "0", "1920x1200x24"], stderr=subprocess.DEVNULL)
    time.sleep(0.7)
    environment = dict(os.environ, DISPLAY=f":{display}", TESSERA_STATS="1")
    if check is not None:
        environment["TESSERA_CHECK"] = check
    log = WORK / f"{app}-{display}.log"
    with log.open("w") as out:
        process = subprocess.Popen([WORK / "out/host" / app], env=environment, stderr=out)
        time.sleep(2)
        skip, before, began = len(log.read_text().splitlines()), used(process), time.monotonic()
        if motions:
            subprocess.run([WORK / "inject", *map(str, motions)], env=environment, stdout=subprocess.DEVNULL, check=True)
        else:
            time.sleep(seconds)
        share = (used(process) - before) / (time.monotonic() - began)
        passed = time.monotonic() - began
        process.terminate()
        process.wait()
    server.terminate()
    server.wait()
    lines = [line.split()[1:] for line in log.read_text().splitlines()[skip:] if line.startswith("frame")]
    frames = [dict(zip(("time", "took", "compared", "shown", "events", "x"), map(float, line))) for line in lines if len(line) == 6]
    return frames, share, passed


def idle(job):
    app, mode = job
    frames, share, passed = run(app, MODES[mode])
    took = statistics.median(f["took"] for f in frames) * 1e3 if frames else 0.0
    compared = statistics.median(f["compared"] for f in frames) * 1e6 if frames else 0.0
    return f"| {int(app[5:]) * 4} | {mode} | {len(frames) / passed:.1f} | {sum(f['shown'] for f in frames) / passed:.1f} | {took:.2f} ms | {compared:.0f} us | {share * 100:.2f}% |"


def slides(frames):
    """The runs of frames in which the square moves, each with the
    frame before the first move."""
    found, current = [], None
    for last, now in zip(frames, frames[1:]):
        if now["x"] != last["x"]:
            current = current or [last]
            current.append(now)
        elif current:
            found.append(current)
            current = None
    return found


def ease(job):
    app, mode = job
    if app == "easeevent":
        frames, _, _ = run(app, MODES[mode], motions=(9, 800000))
        late = [0.0]
    else:
        frames, _, _ = run(app, MODES[mode], 14)
    found = slides(frames)
    if app != "easeevent":
        late = [math.fmod(s[1]["time"], 1.37) * 1e3 for s in found]
    steps = [abs(s[1]["x"] - s[0]["x"]) / 2 for s in found]
    gaps = [(b["time"] - a["time"]) * 1e3 for s in found for a, b in zip(s[1:], s[2:])]
    if not found:
        return f"| {app} | {mode} | 0 | | | |"
    return (f"| {app} | {mode} | {len(found)} | {statistics.mean(late):.0f} / {max(late):.0f} ms | {statistics.mean(steps):.0f} / {max(steps):.0f}% "
            f"| {statistics.median(gaps):.1f} / {max(gaps):.1f} ms |")


def meter(mode):
    frames, share, _ = run("meter", MODES[mode], 11)
    rows = []
    for last, now in zip(frames, frames[1:]):
        phase = math.fmod(now["time"], 5.0)
        if last["x"] == 385.0 and now["x"] < 385.0:
            rows.append(f"falls at {phase:.2f} s")
        if last["x"] > 100.0 and now["x"] == 100.0:
            rows.append(f"ends at {phase:.2f} s")
    return f"| {mode} | {', '.join(rows) or 'stays'} | {share * 100:.1f}% |"


def spinner(mode):
    frames, share, passed = run("spinner", MODES[mode])
    return f"| {mode} | {len(frames) / passed:.0f} | {share * 100:.0f}% |"


def motion(mode):
    frames, share, passed = run("board100", MODES[mode], motions=(1000, 4000))
    return f"| {mode} | {len(frames) / passed:.0f} | {sum(f['shown'] for f in frames) / passed:.0f} | {share * 100:.0f}% |"


def table(title, head, work, jobs, workers):
    with ThreadPoolExecutor(workers) as pool:
        rows = list(pool.map(work, jobs))
    print(f"\n{title}\n\n{head}\n|{' --- |' * (head.count('|') - 1)}")
    print("\n".join(rows), flush=True)


WORK.mkdir(parents=True, exist_ok=True)
build()
table("Idle window", "| Widgets | Check | Frames/s | Drawn/s | One frame | Comparison | One core |", idle,
      [(app, mode) for app in ("board10", "board100", "board1000") for mode in MODES], 2)
table("Slide of 0.3 s without `animate`", "| Program | Check | Slides | Late mean/max | First step mean/max | Frame gap median/max |", ease,
      [("ease", "main"), ("ease", "0.1 s"), ("ease", "0.5 s"), ("easewake", "0.1 s"), ("easewake", "sleep"), ("easeevent", "0.1 s"), ("easeevent", "sleep")], 3)
table("Peak mark, ideal: falls at 1.80 s, ends at 4.17 s", "| Check | Mark | One core |", meter, ["main", "0.1 s", "0.5 s"], 3)
table("Spinner", "| Check | Frames/s | One core |", spinner, ["main", "0.1 s"], 1)
table("Pointer over 400 widgets, 250 motions/s", "| Check | Frames/s | Drawn/s | One core |", motion, ["main", "0.1 s"], 1)
