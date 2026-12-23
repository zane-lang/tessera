# Automatic redraw

On `main`, a widget that changes without an event has to call `d!animate()` or `d!wake(seconds)`, and it freezes when its author forgets the call. This experiment removes that duty: the runner runs the app's frame, compares the shapes with those that the window shows, and draws only when they differ. While the picture changes, the frames follow each other at full speed. While it stays the same, the runner checks it 10 times a second.

## How to run it

The prototype works in the desktop runner alone. The environment variable `TESSERA_CHECK` turns it on and holds the seconds between two checks. Without the variable, the runner behaves as on `main`.

| Value | Behaviour |
| --- | --- |
| not set | as on `main` |
| `0.1` | 10 checks a second |
| `inf` | no checks: the window sleeps until an event or a `d!wake(seconds)` |

With `TESSERA_STATS=1`, the runner writes one line for each frame to the standard error. This command builds the programs in `apps` and prints the tables below in about three minutes:

```bash
python3 docs/experiments/automatic-redraw/measure.py /tmp/automatic-redraw
```

The numbers come from the compiler v0.68, a virtual display (Xvfb) and Mesa's software renderer on 4 cores. The programs run in a machine without a GPU, so a drawn frame costs far more CPU time here than on a desktop computer. A frame that the runner only compares does not use the renderer, so its cost does not depend on that.

## Step 1: compare the pictures

**Design.** `tessera_is_shown` in `lib/desktop/native/window.c` compares the list of quads with a copy of the last drawn list. When both are equal, the runner prepares no glyphs and draws nothing. A new window size, a failed frame, and a window whose picture the window system lost make the runner draw again.

`Session` in `lib/gui/session.zn` sets the time of the next frame:

- After an event or a new picture, the next frame follows at once.
- After two frames in a row with the same picture, the next check follows after `TESSERA_CHECK` seconds, or sooner when a widget called `d!wake(seconds)`.
- A call of `d!animate()` has no effect.

`input:delta()` passes the real time between two checks, so a value that waits by adding deltas goes on. A frame with an event after a rest passes at most 1/60 of a second, so an animation that the event starts begins with the step of one frame.

**Idle cost.** No frame of an idle window reached the renderer. The last column is the share of one core:

| Widgets | `main` | 10 checks/s | 2 checks/s | 60 checks/s | Sleep |
| --- | --- | --- | --- | --- | --- |
| 40 | 0.05% | 0.26% | 0.08% | 1.0% | 0.05% |
| 400 | 0.04% | 1.0% | 0.24% | 5.2% | 0.03% |
| 4000 | 0.05% | 12.2% | 2.5% | 60.3% | 0.05% |

The comparison takes 3, 24 and 305 microseconds of frames of 0.19, 0.92 and 12.0 milliseconds, so the widgets' own `draw` causes almost all of the cost.

**Pointer motion.** 250 motions a second over a window with 400 widgets:

| | Frames/s | Drawn/s | One core |
| --- | --- | --- | --- |
| `main` | 132 | 132 | 267% |
| 10 checks/s | 239 | 3 | 24% |

`main` draws the whole window for each motion, also over an empty place. The software renderer makes the difference in CPU time larger than it is with a GPU.

**Animations.** None of these programs calls `d!animate()`:

- A `Spinner` runs at 222 frames a second in both modes. Its call of `d!animate()` has no effect in the prototype.
- A slide of 0.3 seconds that an event starts begins in the event's frame, with a first step of 4% of the way on average.
- A slide that starts by itself begins 45 milliseconds late on average and 89 at most. Its first step covers up to 34% of the way, because the delta of that frame holds the whole time since the last check.
- With `d!wake(seconds)` for the start, the slide begins 1 millisecond late on average. Its first step still covers 16% on average and 30% at most.
- The peak mark of a level meter holds and falls as it should: it falls at 1.77 seconds and ends at 4.05, where 1.80 and 4.17 are ideal. On `main` it stays.

## Step 2: check less often

Two checks a second lower the cost by a factor of 4 or 5. The peak mark then missed a sound of 0.3 seconds altogether, and a slide began up to 478 milliseconds late. A slower check therefore does not suit a window that shows a signal. No property of a drawing marks such a window.

## Step 3: sleep

`TESSERA_CHECK=inf` stands for a call with which an app gives up the checks. An idle window then costs as little as on `main`. A program whose widgets wait with `d!wake(seconds)` still runs as with checks. A widget that starts by itself without that call freezes until the next event.

## What remains

- The first step of an animation that starts by itself. A public helper for a value on its way to a goal could limit its first step.
- The embedded view, which plugins use, has no automatic mode.
- The call for sleep does not exist: `TESSERA_CHECK` sets it for the whole program.
- The code has never run on Windows or macOS, on a computer with a GPU, or on battery power.
