# Widget plan

This file lists the widgets and layouts planned for tessera and for [`clap`](https://github.com/zane-lang/clap), and the features of the `gui` and `desktop` packages that they need. It is a working list: research adds rows, and a decision moves a row or changes its stage. [`design.md`](design.md) records how the parts that exist work.

## 1. How the widgets are divided

| Package | Holds |
| --- | --- |
| `tessera.gui` | Controls and containers that any program can use |
| `tessera.layout` | Layouts without state, which turn measured sizes into rectangles |
| `clap.widgets`, in `lib/widgets` | Controls and displays for audio plugins |

The package `clap.widgets` imports `tessera.gui` and not `lib/clap`, so a desktop program can show a knob without building the CLAP code.

Each row has a stage:

- **exists**: the package holds the widget today.
- **1**: other widgets build on it, or almost every program needs it.
- **2**: many programs need it.
- **3**: some programs need it, or it waits for a large feature.

## 2. How a container holds its children

Zane has no dynamic dispatch, so no container can hold a list of children of different types (design §3.2). A container in this plan is therefore one of three kinds:

- A **layout** has no state. It takes the children's sizes and returns one rectangle per child, as `layout$Row` does.
- A **frame** draws a decoration around one child and returns the child's rectangle. `Box` is a frame.
- A **stateful container** also handles input and keeps state, such as a scroll offset or the number of the open page. It returns the rectangles of the visible children, and the parent draws the children there.

In all three kinds, the parent's own code draws each child.

## 3. Tessera: layouts

| Layout | Purpose | Stage |
| --- | --- | --- |
| `Row`, `Column` | Children side by side, or one below the other | exists |
| `Flex` | A row or column whose children share the leftover space by weight | exists |
| `Stack` | Children on top of each other | exists |
| `Grid` | Rows of equally wide cells | exists |
| `Inset` | One child with a margin on each side | 1 |
| `Place` | One child aligned inside a larger space, such as centred | 1 |
| `Wrap` | A row that continues on the next line when it is full, as for tags | 2 |
| `Tracks` | A grid whose columns and rows have fixed, measured or weighted sizes, and whose children may span several cells | 2 |
| `Aspect` | One child at a fixed ratio of width to height | 2 |
| `Dock` | Children attached to the edges, with one child in the space that is left | 2 |
| `Limit` | One child with a smallest and a largest size | 2 |
| `Masonry` | Columns of children with different heights, each child in the shortest column | 3 |
| `Radial` | Children on a circle, as for labels around a knob | 3 |

## 4. Tessera: containers

| Container | Purpose | State | Stage |
| --- | --- | --- | --- |
| `Box` | Padding, background, border, corner radii and shadow around one child | none | exists |
| `Scroll` | A window onto larger content, scrolled on one axis or both, with scroll bars | offset, dragged bar | 1 |
| `ScrollBar` | The bar alone, for a widget that scrolls its own content | drag | 1 |
| `Pages` | Several pages of which one shows, with a sliding change, as in a slideshow; the arrows and the dots are optional | page, animation | 1 |
| `Tabs` | A row of tab captions that selects a page | selected tab | 1 |
| `Split` | Two areas with a divider that the user drags | divider position | 2 |
| `Collapse` | A heading that shows or hides its content | open, animation | 2 |
| `Accordion` | Several `Collapse` sections of which at most one is open | open section | 2 |
| `VirtualList` | A list that computes and draws only its visible rows | offset, selection | 2 |
| `Popover` | Content in front of the other widgets, attached to a rectangle | open | 2 |
| `Dialog` | Content in front of a dimmed app, which receives no input | open | 2 |
| `Drawer` | A panel that slides in from an edge | open, animation | 3 |
| `Group` | A border with a title around related controls | none | 2 |
| `Toolbar` | A row of controls that moves those without space into a menu | menu open | 3 |
| `Zoom` | Content that the user pans and zooms, as for a node graph or an image | offset, scale | 3 |

`Pages` and `Tabs` stay separate, because a program may change pages without tabs, as a wizard does with its Next button. A program with tabs passes the selected tab's number to `Pages`.

## 5. Tessera: text and display

| Widget | Purpose | Stage |
| --- | --- | --- |
| `Text` | Text without a background, with a font, a size, a colour, an alignment, line wrapping and an ellipsis for text that does not fit | 1 |
| `Picture` | An image that fits, fills or stretches over its space; `gui$Image` is the image's handle | 1 |
| `Divider` | A thin line between two areas | 1 |
| `Icon` | A symbol from a font or a set of shapes | 2 |
| `Progress` | A bar for a known fraction of a task, or an animation for an unknown one | 2 |
| `Spinner` | A turning arc for a short wait | 2 |
| `Tooltip` | A short text after the pointer rests on a widget | 2 |
| `Badge` | A small count or status on a coloured shape | 3 |
| `Breadcrumb` | The path to the open page, with a link to each parent page | 3 |
| `Toast` | A message that disappears after some seconds | 3 |
| `RichText` | Text with several fonts, colours and links | 3 |

## 6. Tessera: controls

| Widget | Purpose | Stage |
| --- | --- | --- |
| `Clickable` | The hover, hold and click state of a rectangle; it draws nothing, and `Button` will build on it | 1 |
| `Draggable` | The drag state of a rectangle; it draws nothing, and sliders, scroll bars, dividers and knobs build on it | 1 |
| `Button` | A caption in a `Box`; its click state is to move into `Clickable` | exists, to be extended |
| `Toggle` | An on-off switch | exists |
| `TextField` | One line of text to edit; it gains selection and the clipboard | exists, to be extended |
| `Checkbox` | A box with a check mark, and a third state for a mixed selection | 1 |
| `Radio` | A group of options of which one is chosen | 1 |
| `Slider` | A value on a line, horizontal or vertical | 1 |
| `Select` | A button that opens a list of options | 1 |
| `Segments` | Joined buttons of which one is chosen | 2 |
| `NumberField` | A number to type, to drag or to change with step buttons | 2 |
| `RangeSlider` | A lower and an upper value on one line | 2 |
| `TextArea` | Several lines of text to edit | 2 |
| `Combo` | A text field with a list of matching options | 2 |
| `Menu` | A list of commands with submenus, also used as a context menu | 2 |
| `MenuBar` | A row of menus at the top of a window | 3 |
| `Link` | Text that acts as a button | 2 |
| `List` | Rows to select, one or several; it builds on `VirtualList` | 2 |
| `Tree` | Rows nested in rows that open and close | 3 |
| `Table` | Rows and columns with headings that sort and resize | 3 |
| `ColorPicker` | A colour chosen from a surface, or typed | 3 |
| `DatePicker` | A date chosen from a calendar | 3 |
| `FileDrop` | An area that takes files the user drags in from the OS | 3 |
| `Reorder` | A list whose rows the user drags into a new order | 3 |

A password field is a `TextField` that draws a dot for each character, and a search field is a `TextField` with an icon, so neither is a widget of its own.

## 7. clap: controls

| Widget | Purpose | Stage |
| --- | --- | --- |
| `Knob` | A value on an arc | exists |
| `Fader` | A value on a line with a decibel scale, as in a mixer | 1 |
| `XYPad` | Two values from one point on a surface | 1 |
| `ParamToggle`, `ParamSelect` | A switch and a choice tied to a stepped parameter | 1 |
| `ValueBox` | A parameter's value as text with its unit, to drag or to type | 1 |
| `Envelope` | An attack, decay, sustain and release curve with points to drag | 2 |
| `Keyboard` | Piano keys that play notes and show the held notes | 2 |
| `PitchWheel`, `ModWheel` | Wheels beside a keyboard; the pitch wheel returns to its centre | 2 |
| `ModRange` | A ring or a bar that sets how far a modulation moves a knob or a fader | 2 |
| `MultiSlider` | Many vertical bars that one drag can draw over, as for harmonics | 2 |
| `StepSequencer` | A grid of steps to switch on, each with a value | 2 |
| `Curve` | A curve of points with adjustable bends, as for an LFO or a waveshaper | 2 |
| `FilterCurve` | A frequency response with one draggable point per band, as in an equalizer | 2 |
| `ParamList` | Every parameter in `ParamsKind.list` with a matching control, as a finished GUI for a new plugin | 2 |
| `PresetBar` | The preset's name with buttons for the previous and the next preset | 2 |
| `StripKnob` | A knob drawn from an image that holds one frame for each position; the widget moves the whole image so that `d!add` clips it to one frame. The GPU takes at most 8192 pixels a side, which limits the number of frames in one column | 3 |
| `ModMatrix` | A table of modulation sources, targets and amounts | 3 |
| `PianoRoll` | Notes on a grid of time and pitch | 3 |

## 8. clap: displays

| Widget | Purpose | Stage |
| --- | --- | --- |
| `Meter` | A level in decibels with a peak mark, for one or several channels | 1 |
| `Marks` | Tick marks and labels around a knob or beside a fader | 1 |
| `Led` | A light that shows a state, such as clipping | 1 |
| `Plot` | The graph of a function, as for a waveshaper | 2 |
| `ReductionMeter` | The gain that a compressor removes | 2 |
| `Waveform` | A recorded sample's shape, with an optional position and selection | 2 |
| `Scope` | The signal of the last moments | 2 |
| `Spectrum` | The level of each frequency on a logarithmic scale | 2 |
| `LoudnessMeter` | Loudness in LUFS | 3 |
| `Goniometer` | The relation between the left and the right channel | 3 |
| `Spectrogram` | The spectrum over time, as colours | 3 |
| `Tuner` | The nearest note and the distance from it | 3 |

## 9. What the widgets share

**Styles.** Each widget takes its look from a style (design §5.7): a kind lists the methods that the style declares, and the widget's type argument names the style's type. `Button`, `TextField`, `TextArea` and `Select` get their background from a `gui$Box` that the style returns. `Text` has no background. `gui$Theme` holds the colours and lengths that `gui$DefaultStyle` draws from. The widgets of `clap` will take styles the same way, with a default style of their own that also draws from a `gui$Theme`, because only the package that declares `gui$DefaultStyle` can add methods to it for a kind.

**Audio values.** The audio controls hold a value from 0 to 1, and a scale maps it to the parameter's unit: linear, stepped, decibels, or frequency on a logarithmic axis. `Knob`, `Fader`, `ValueBox`, `Spectrum` and `FilterCurve` share the scales. Each control also offers fine movement with Shift, a reset with a double-click, and steps with the wheel.

## 10. Features the widgets need first

| Missing feature | Needed by |
| --- | --- |
| Modifier keys in `gui$Input`; pugl reports them, and `gui` drops them | Fine drags, selection in text, selection of several rows |
| A click count, or the time of each event | Reset by double-click, selecting a word |
| The clipboard; pugl offers it | `TextField`, `TextArea`, `ValueBox` |
| The shape of the mouse pointer; pugl offers it | Text fields, `Split`, `Link`, drags |
| A method of `gui$Input` that removes a wheel event after a child has used it | A `Scroll` inside a `Scroll`, a knob inside a `Scroll` |
| Line wrapping in `gui$TextRun` | `Text`, `TextArea`, `Tooltip` |
| Drawing outside a widget's rectangle | `Select`, `Menu`, `Combo`, `Tooltip`, `Popover` |
| Opacity for a whole child drawing | Fades in `Dialog`, `Toast`, disabled controls |
| A rule for moving the keyboard focus | Tab in forms, control by keyboard |
| A filled path | `Waveform`, `Spectrum`, `Envelope`, `Icon` |
| Gesture events in `clap`, which mark a drag's start and end; design §7.2 of `clap` defers them | Every control tied to a parameter |
| Dropped files from the OS | `FileDrop`, a sampler's `Waveform` |
| The OS's dialog for opening and saving a file | `PresetBar`, samplers |
| Values from the audio thread to the GUI; `ParamsKind` carries parameters alone | Every display in §8 |

**Popups use an overlay list.** This part is decided. `gui$Drawn` gains a list of overlays, and a widget adds one with a command such as `d!overlay(r, child)`, where `r` is in the widget's own coordinates and may lie outside the widget. `d!add` moves a child's overlays with the child and does not clip them. The renderer paints the overlays after everything else, in the order in which the widgets added them, so a submenu covers its menu. A popup ends at the window's edge, so a popup widget needs the window's rectangle to choose a side with enough space.

**Clicks on a popup.** This part is a proposal. A widget drawn before the popup's owner has already read the frame's input, so the owner cannot mask the input for that widget. The runner can: it keeps the rectangles of the overlays it painted last, and puts them into the next frame's `gui$Input`. The user clicked on what the last frame showed, so those rectangles match what the user aimed at. `input:within` shifts them like every other position, and the queries ignore a press, a wheel event or the pointer inside them. The owner reads the popup's events through a separate query. A prototype has to settle how that query recognizes the owner's overlay when two popups overlap.

One part still needs a design decision before the displays of `clap` start:

- **Audio data for displays.** The audio thread must hand levels and samples to the GUI without waiting. `clap` needs a new requirement for it beside `params` and `show`.

## 11. Order of work

1. Give clap's `Knob` a style, and add `Clickable`, `Draggable` and `Text`.
2. Add modifier keys, click counts, wheel handling and the pointer's shape to the input, and add the overlay list to `gui$Drawn`.
3. Add the other stage 1 widgets of tessera.
4. Add gestures and audio data to `clap`, then its stage 1 widgets.
5. Add stage 2 by demand, and stage 3 when a program needs it.

## 12. Research

| Source | Status |
| --- | --- |
| [Radix Primitives](https://www.radix-ui.com/primitives/docs/overview/introduction) | Compared |
| [MDN's list of HTML elements](https://developer.mozilla.org/en-US/docs/Web/HTML/Reference/Elements) | Compared |
| Flutter's [layout](https://docs.flutter.dev/ui/widgets/layout) and [scrolling](https://docs.flutter.dev/ui/widgets/scrolling) widgets | Compared |
| [egui's widgets](https://docs.rs/egui/latest/egui/widgets/index.html) | Compared |
| [vizia's views](https://github.com/vizia/vizia/blob/main/crates/vizia_core/src/views/mod.rs) | Compared |
| [JUCE's classes](https://docs.juce.com/master/annotated.html) | Compared; it added `ParamList` and `FileDrop` |
| [iced_audio](https://github.com/iced-rs/iced_audio) | Compared |
| [VSTGUI's controls](https://steinbergmedia.github.io/vst3_doc/vstgui/html/group__controls.html) | Compared |
| [iPlug2's `IControls.h`](https://github.com/iPlug2/iPlug2/blob/master/IGraphics/Controls/IControls.h) | Compared |
| [iPlug2's example of all controls](https://github.com/iPlug2/iPlug2/blob/master/Examples/IPlugControls/IPlugControls.cpp) | Compared; it added `Marks`, `Led` and `Plot` |
| [ARIA Authoring Practices patterns](https://www.w3.org/WAI/ARIA/apg/patterns/) | Compared; it added `Breadcrumb` |

Some widgets of these sources are left out of the plan. An avatar, a rating, a chip and a card are each a `Box` with content, so a program writes them in a few lines. Web views, video and a code editor each need a large engine of their own.
