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
without a window (`tasks.txt`) and in Chromium through Cambrian's page for other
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
that no box can show. `build nodes` makes `nodes.wasm`.

Three additions to tessera let a runner do this. A renderer still gets the same
primitives, and every golden image is unchanged.

- A `gui$Drawn` keeps each text as a string (`TextRun.text`) and turns the text
  into glyphs when a renderer asks for primitives.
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

`nodes/nodes.c` builds a tree of nodes from each picture, compares the tree with
the one that Cambrian shows, and sends the differences. A node whose place,
colour or opacity differs between the first frame after an event and the last one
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

## What remains

- An app cannot move the keyboard focus. tessera marks the task list's field as
  focused at the start, and what the user types goes there, but the field shows no
  caret before a click.
- Cambrian has no roles for a check box, a switch or a slider. The label holds the
  state instead, as in "Light theme, on".
- `Slider`, `NumberField`, `TextArea`, `DatePicker`, tables and trees declare no
  control or editable field yet. They draw and hear the pointer, but assistive
  technology cannot use them, and the text of a `TextArea` is not a text input.
- The runner's verbs `start`, `frame` and `show` change state in C, and their
  signatures do not declare it. They work in this build, but a runner that is kept
  needs a foreign handle for that state.
- Only the task list has run. A UI with popups, or with drawings nested deeper
  than Cambrian's limit of 48 nodes, is untested.
- Cambrian's font is the system's, so a text may be wider or narrower than tessera
  measured it. A centred text can then stand a little off the centre.
- A rectangle that changes its size jumps to the new one, and so does any shape in a
  surface.
- Rows outside the visible part of a list have no nodes, so Cambrian's search and
  assistive technology cannot find them.
- An app cannot read or write the clipboard, so a widget's own copy and paste do
  nothing. A text input has the browser's.
- Gradients draw in one colour, shadows are approximate, and images do not draw.
