# Cambrian

This experiment tests whether a tessera UI can run as an app of
[Cambrian](https://github.com/TheLazyCat00/cambrian), whose apps are
WebAssembly components. The WebAssembly build of `zanec` has its own log, in
`docs/experiments/wasm` of
[zane-lang/compiler](https://github.com/zane-lang/compiler) on the branch
`claude/jolly-edison-082771`.

## Step 1: the task list in one surface

**Design.** `tasks/tasks.zn` is a runner like the package `desktop`: it turns
Cambrian's events into an `Input`, draws `tasklist$TaskList`, and passes the
primitives to `tasks/surface.c`. The C code makes Cambrian's drawing commands of
them, and draws each glyph as the path of its outline. `gui`, `layout` and
`tasklist` are unchanged.

Cambrian calls an app for events alone. So after an event the runner draws the
frames that follow at once, a tenth of a second of animation apart, until the
picture rests.

**Results.** `build` makes `tasks.wasm`, built with std v0.33. The task list
starts, draws, checks off a task and switches its theme, in Cambrian's host
without a window (`events.txt`) and in Chromium through Cambrian's page for other
browsers. The picture is from Chromium, after a click on the third task and one
on the switch. Cambrian's own window has not been tried.

![The task list, drawn in Chromium](tasks.png)

| Measure | Result |
| --- | --- |
| Component | 843 KB, 284 KB with gzip |
| One pointer motion, with the frames after it | about 4 ms |
| Memory from the first frame on | 66 MiB, the same after 6,000 motions |
| Commands for the whole picture | 214 |

The time is that of 300 motions in Cambrian's host built without optimization,
less the start, on a cloud machine.

## What remains

- The user cannot type or scroll: a `surface` reports the pointer's main button
  and its motion, and neither keys nor the wheel.
- An animation jumps to its end, because Cambrian has no event for a frame.
- Text in a surface cannot be selected, found or read by assistive technology.
- A surface has no clip, so a glyph or an outline that is partly outside a list
  draws whole. Gradients draw in one colour, shadows are approximate, and images
  do not draw.
- Each event sends the whole picture again.

Cambrian's own nodes for the structure, the texts and the text fields would
remove the first three and the last. The draw list must then keep each text as a
string, and a widget must declare its role. A surface would draw only what no
node can show.
