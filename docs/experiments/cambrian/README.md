# Cambrian

This experiment tests whether a tessera UI can run as an app of
[Cambrian](https://github.com/TheLazyCat00/cambrian), whose apps are
WebAssembly components. The WebAssembly build of `zanec` has its own log, in
`docs/experiments/wasm` of
[zane-lang/compiler](https://github.com/zane-lang/compiler). Only the apps of step 4
are in the repository; the package `cambrian` replaced the runners of the earlier
steps.

## Step 1: the task list in one surface

**Design.** `tasks.zn` was a runner like the package `desktop`: it turned
Cambrian's events into an `Input`, drew `tasklist$TaskList`, and passed the
primitives to `surface.c`. The C code made Cambrian's drawing commands of
them, and drew each glyph as the path of its outline. `gui`, `layout` and
`tasklist` are unchanged.

Cambrian calls an app for events alone. So after an event the runner draws the
frames that follow at once, a tenth of a second of animation apart, until the
picture rests.

**Results.** The app was built with std v0.33. The task list
starts, draws, checks off a task and switches its theme, in Cambrian's host
without a window and in Chromium through Cambrian's page for other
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

## Step 2: the task list as Cambrian's nodes

**Design.** `nodes/` is a second runner. It shows the same task list with
Cambrian's own boxes, texts and text fields, and uses a `surface` for the shapes
that no box can show. Step 4 moved it to `lib/cambrian`.

Three additions to tessera let a runner do this. A renderer still gets the same
primitives, and every golden image is unchanged.

- A `gui$Drawn` keeps each text as a string (`TextRun.text`) and turns the text
  into glyphs when a renderer calls `primitives`.
- A widget declares its controls with `d!control` and its text field with
  `d!field`. `Button`, `Toggle`, `Checkbox`, `Radio`, `Segments`, `Tabs`, `Link`,
  `Select`, `Combo`, lists, menus, `Collapse` and `TextField` do so, as does the
  task list's own `RemoveButton`. `Toggle.label` and `TextField.hint` are new.
- `d:elements()` returns the drawing as a list of shapes, texts, controls, fields,
  and the starts and ends of the drawings inside it.

| Drawing | Node |
| --- | --- |
| A drawing inside another one | a box that clips |
| A rectangle or circle in one colour | a box with a background or a border |
| A line of text | a text |
| A control | a box with the role `button` and a label |
| A text field's line | a text input |
| Any other shapes, next to each other | one surface around them |

`nodes.c` builds a tree of nodes from each picture, compares it with
the tree that Cambrian shows, and sends the differences. A node whose place,
colour or opacity differs between the first frame after an event and the last frame
gets a `transition`, so Cambrian draws tessera's animation and the app gets no
frame events.

Cambrian needed changes too, on its branch `claude/jolly-edison-082771`: a box
hears its size and the pointer, boxes and surfaces hear the wheel and keys, and a
negative margin works in Cambrian's own window.

**Results.** Checked in Cambrian's host without a window (`nodes.txt`) and in
Chromium through Cambrian's page for other browsers: typing and Enter add a task
while the field keeps the keyboard focus, the wheel scrolls the list, a click and
Enter on a focused button press it, and the theme's switch slides. The picture is
from Chromium, after those steps. Cambrian's own window has not been tried.

![The task list as nodes, drawn in Chromium](nodes.png)

| Measure | One surface | Nodes |
| --- | --- | --- |
| Component | 859 KB, 286 KB with gzip | 900 KB, 299 KB with gzip |
| 1,000 pointer motions | 2.4 s | 1.7 s |
| 4,000 pointer motions | 7.4 s | 5.6 s |

Both columns are single runs of `browser-app`, built without optimization, on a
cloud machine, and include the start of the program.

**A rule for foreign verbs.** The compiler counts a foreign verb as pure when its
signature names no capability and no foreign handle. A verb of the runner read a
text from a variable in C without naming either, and the optimized program always
got an empty text. The exported methods now take the text as an argument.

## Step 3: every widget

**Design.** The runner no longer names a UI. It was built with four of them: the task
list, and the packages `widgetbook`, `chartbook` and `layoutbook`, which show every
widget, chart and layout of tessera.

**Results.** All four run in Chromium through Cambrian's page for other browsers. The
pictures are from there. Cambrian's own window has not been tried.

![The widget book, drawn in Chromium](widgets.png)

![Popups, and fields in use](popups.png)

![The chart book](charts.png)

![The layout book](layouts.png)

Every page of the widget and chart books was compared with the picture that tessera's
own `CpuRenderer` draws. On eight of the ten pages, at most 1.3 % of the pixels differ
by more than 60 of 255, mostly at the edges of text. The other two are the page with
the blank `Picture` and the page with live charts, drawn at another moment. A script in Chromium also operated the menus,
the popover, dialog, drawer, toast and tooltip, typing in `Combo` and `TextArea`, the
arrows of `NumberField`, and drags of sliders, `ColorPicker`, `Split`, `Resizable`,
`Reorder`, a table column and a chart selection. "What remains" lists what fails.

The pages showed faults, now fixed:

- A gradient drew in one colour. The runner now draws it as bands.
- Filled curves and ring charts showed thin stripes, because the edges of touching
  shapes were smoothed one by one. The runner now joins them into one path. Faint seams
  remain in the ring chart.
- The heat maps made 5,883 nodes. A run of 64 or more shapes now goes into one
  surface, and the page has 173 nodes.
- A `Tooltip` never appeared, because it waits 0.6 seconds without an event. The runner
  now passes over a wait of up to a second, so the tooltip appears at once.
- A drag over a widget also selected the page's text. In Cambrian, a drag that begins
  in a node that hears the pointer no longer selects text.

## Step 4: the package `cambrian`

**Design.** The runner is the library package `lib/cambrian`, whose one parameter is
the widget's type. An app is a plugin package that exports it, such as
`apps/bin/tasks/main.zn`:

```zane
package tasks;

import tessera.tasklist;

export tessera.cambrian[tasklist$TaskList];
```

`apps/` is a project of its own, which depends on this checkout as a user's project
depends on tessera. The package `cambrian` lists `wasm32`
as its one target, so `zane build` needs no `--target`. It writes `out/wasm32/tasks.wasm`:

```bash
cd apps
zane build tasks
```

The apps pin compiler v0.84, whose release holds the linker, the C library and the tools
for WebAssembly, so the build needs no other program.

The runner's verbs now belong to the foreign capability `cambrian$Page`, so their
signatures show that they change the page. That found a fault in the compiler: a
parameterized package could not use a foreign capability, because each instance looked
for a C global of its own. Compiler v0.83 fixes it.

**Results.** The four apps draw the same pictures in Chromium as in step 3, in 15
pictures compared pixel by pixel. One of them differs in a focus ring, since the
clicks before it were others, and another in a single pixel. The task list makes the same tree of nodes in Cambrian's
host without a window (`nodes.txt`).

## Step 5: Cambrian's own window

**Design.** The runner gave every drawing a box that clips, as large as tessera measured
the drawing. Cambrian's font can be wider than tessera's, and the box then cut the end
of a text. The runner now clips a drawing only if one of its texts or shapes reaches over
its edges by tessera's own measure. A drawing that reaches over the upper or lower edge
alone, such as a list that scrolls, gets a wider box.

**Results.** The four apps run in Cambrian's own window on Linux, with a Vulkan driver
that draws on the CPU. Typing, Enter, clicks, the wheel and the theme's switch work in the
task list. In the widget book, labels such as "Snap to the grid" lost their last letter
before the change and are whole after it. The pages of the widget book and the first
pages of the chart book and the layout book were compared by eye with those before the
change.

## What remains

- An app cannot move the keyboard focus. tessera marks the task list's field as
  focused at the start, and the field receives the typed text, but it shows no
  caret before a click.
- Cambrian has no roles for a check box, a switch or a slider. The label holds the
  state instead, as in "Light theme, on".
- `Slider`, `NumberField`, `TextArea`, `DatePicker`, tables and trees declare no
  control or editable field yet. They draw and hear the pointer, but assistive
  technology cannot use them, and the text of a `TextArea` is not a text input.
- CI builds the four apps and runs none of them, because it has no Cambrian.
- Drawings nested deeper than Cambrian's limit of 48 nodes are untested.
- Cambrian has no node and no drawing command for an image, so a `Picture` is blank.
- Cambrian calls an app for events alone. A `Spinner`, a `Progress` of an unknown
  fraction and live charts move only when an event arrives, and a `Toast` stays until
  enough events have followed it.
- Cambrian reports the main mouse button alone, so a menu that opens with the right
  button never opens.
- Cambrian has no file dialog, so `FileDialog.failure` holds that reason after a click
  on a `FileDrop`. Nobody has tested dropping a file on a `FileDrop`.
- Cambrian has no password input, so a `TextField` whose style draws dots shows its real
  text. The solution is deferred ([widgets.md](../../widgets.md#6-tessera-controls)).
- Cambrian's font is the system's, so a text may be wider or narrower than tessera
  measured it. A centred text can then stand a little off the centre, and a wider text can
  reach into the space beside it. A container whose content is wider than itself still cuts
  a text at its edge, also where the text would fit in tessera's font.
- A rectangle that changes its size jumps to the new size, and so does any shape in a
  surface.
- Rows outside the visible part of a list have no nodes, so Cambrian's search and
  assistive technology cannot find them.
- An app cannot read or write the clipboard, so a widget's own copy and paste do
  nothing. A text input has the browser's.
- Shadows are approximate, and a gradient that is not horizontal or vertical is
  untested.
