# Widget plan

This file lists the widgets and layouts planned for tessera and for [`clap`](https://github.com/zane-lang/clap). It is a working list: research adds rows, and a decision moves a row or changes its stage. [`design.md`](design.md) records how the parts that exist work, and the apps `widgets`, `layouts` and `charts` of the [README](../README.md) show them.

## 1. How the widgets are divided

| Package | Holds |
| --- | --- |
| `tessera.gui` | Controls and containers that any program can use |
| `tessera.layout` | Layouts without state, which turn measured sizes into rectangles |
| `tessera.plot`, in `lib/plot` | Plots of data: axes, series, legends and colour maps |
| `clap.widgets`, in `lib/widgets` | Controls and displays for audio plugins |

The package `tessera.plot` imports `tessera.gui`, and `tessera.gui` never imports `tessera.plot`, so a program without plots builds none of its code.

The package `clap.widgets` imports `tessera.gui` and not `lib/clap`, so a desktop program can show a knob without building the CLAP code.

Each row has a stage:

- **exists**: the package holds the widget today.
- **1**: other widgets build on it, or almost every program needs it.
- **2**: many programs need it.
- **3**: some programs need it, or it waits for a large feature.

## 2. How a container holds its children

Zane has no dynamic dispatch, so no container can hold a list of children of different types (design §3.2). A container is therefore one of three kinds:

- A **layout** has no state. It takes the children's sizes and returns one rectangle per child, as `layout$Row` does.
- A **frame** draws a decoration around one child and returns the child's rectangle. `Box` is a frame.
- A **stateful container** also handles input and keeps state, such as a scroll offset or the number of the open page. Its type argument names the type of its content. `Scroll[TrackList, DefaultStyle]` holds one widget, and draws it through the kind `Widget`. `Pages`, `Accordion`, `Toolbar` and `Table` hold one value that draws all parts by number, through a kind such as `PageSet` (design §5.6).

The parent's own code draws the children of a layout and of a frame.

A widget that changes with time requests no redraw: the runner compares each frame's picture with the picture that the window shows, and draws when they differ (design §5.4). A widget therefore only advances its state by `input:delta()`, or draws what belongs to `input:time()`. A value that moves to a goal is a `gui$Glide`, at a constant speed, or a `gui$Transition`, in a set time along an easing function. Both start an animation without a jump. A widget calls `d!wake(seconds)` in two cases: when it needs a frame at an exact time, as `Tooltip` does, and when several frames of an animation without either type may show the same picture, as those of `Progress` do.

## 3. Tessera: layouts

| Layout | Purpose | Stage |
| --- | --- | --- |
| `Row`, `Column` | Children side by side, or one below the other | exists |
| `Flex` | A row or column whose children share the leftover space by weight | exists |
| `Stack` | Children on top of each other | exists |
| `Grid` | Rows of equally wide cells | exists |
| `Inset` | One child with a margin on each side | exists |
| `Place` | One child aligned inside a larger space, such as centred | exists |
| `Wrap` | A row that continues on the next line when it is full, as for tags | exists |
| `Tracks` | A grid whose columns and rows have fixed, measured or weighted sizes, and whose children may span several cells | exists |
| `Aspect` | One child at a fixed ratio of width to height | exists |
| `Dock` | Children attached to the edges, with one child in the space that is left | exists |
| `Limit` | One child with a smallest and a largest size | exists |
| `Masonry` | Columns of children with different heights, each child in the shortest column | exists |
| `Radial` | Children on a circle, as for labels around a knob | exists |

## 4. Tessera: containers

| Container | Purpose | State | Stage |
| --- | --- | --- | --- |
| `Box` | Padding, background, border, corner radii and shadow around one child | none | exists |
| `Scroll` | A window onto larger content, scrolled on one axis or both, with scroll bars | offset, dragged bar | exists |
| `ScrollBar` | The bar alone, for a widget that scrolls its own content | drag | exists |
| `Pages` | Several pages of which one shows, with a sliding change, as in a slideshow; the arrows and the dots are optional | page, animation | exists |
| `Tabs` | A row of tab captions that selects a page | selected tab, animation | exists |
| `Split` | Two areas, side by side or one above the other, with a divider that the user drags | divider position | exists |
| `Resizable` | One child whose edges and corners the user drags, as for a side panel in a row; the parent lays the other children out around its size | size | exists |
| `Collapse` | A heading that shows or hides its content | open, animation | exists |
| `Accordion` | Several `Collapse` sections of which at most one is open | open section | exists |
| `VirtualList` | A list that computes and draws only its visible rows | offset, selection | exists |
| `Popover` | Content in front of the other widgets, attached to a rectangle | open | exists |
| `Dialog` | Content in front of a dimmed app, which receives no input | open | exists |
| `Drawer` | A panel that slides in from an edge | open, animation | exists |
| `Group` | A border with a title around related controls | none | exists |
| `Toolbar` | A row of controls that moves those without space into a menu | menu open | exists |
| `Zoom` | Content that the user pans and zooms, as for a node graph or an image | offset, scale | exists |

`Pages` and `Tabs` stay separate, because a program may change pages without tabs, as a wizard does with its Next button. A program with tabs passes the selected tab's number to `Pages`.

## 5. Tessera: text and display

| Widget | Purpose | Stage |
| --- | --- | --- |
| `Text` | Text without a background, with a font, a size, a colour, an alignment, line wrapping and an ellipsis for text that does not fit | exists |
| `Picture` | An image that fits, fills or stretches over its space; `gui$Image` is the image's handle | exists |
| `Divider` | A thin horizontal or vertical line between two areas | exists |
| `Icon` | One of the symbols of `gui$Symbol`, drawn from lines | exists |
| `Progress` | A bar for a known fraction of a task, or an animation for an unknown one | exists |
| `Spinner` | A turning arc for a short wait | exists |
| `Tooltip` | A short text after the pointer rests on a widget | exists |
| `Badge` | A small count or status on a coloured shape | exists |
| `Breadcrumb` | The path to the open page, with a link to each parent page | exists |
| `Toast` | A message that disappears after some seconds | exists |
| `RichText` | Text with several fonts, colours and links | exists |

## 6. Tessera: controls

| Widget | Purpose | Stage |
| --- | --- | --- |
| `Enabled` | A child that draws faint and receives no event while it is off | exists |
| `Clickable` | The hover, hold and click state of a rectangle; it draws nothing, and `Button` builds on it | exists |
| `Draggable` | The drag state of a rectangle; it draws nothing, and sliders, scroll bars, dividers and knobs build on it | exists |
| `Button` | A caption in a `Box` | exists |
| `Toggle` | An on-off switch | exists |
| `TextField` | One line of text to edit, with selection and the clipboard | exists |
| `Checkbox` | A box with a check mark, and a third state for a mixed selection | exists |
| `Radio` | A group of options of which one is chosen | exists |
| `Slider` | A value on a line, horizontal or vertical | exists |
| `Select` | A button that opens a list of options | exists |
| `Segments` | Joined buttons of which one is chosen | exists |
| `NumberField` | A number to type, to drag or to change with step buttons | exists |
| `RangeSlider` | A lower and an upper value on one line | exists |
| `TextArea` | Several lines of text to edit | exists |
| `Combo` | A text field with a list of matching options | exists |
| `Menu` | A list of commands with submenus, also used as a context menu | exists |
| `MenuBar` | A row of menus at the top of a window | exists |
| `Link` | Text that acts as a button | exists |
| `ListBox` | Rows of text to select, one or several | exists |
| `Tree` | Rows nested in rows that open and close | exists |
| `Table` | Rows and columns with headings that sort and resize | exists |
| `ColorPicker` | A colour chosen from a surface, or typed | exists |
| `DatePicker` | A date chosen from a calendar | exists |
| `FileDrop` | An area that takes files the user drags in from the OS, or picks in a dialog after a click | exists |
| `FileDialog` | The OS's dialog for opening and saving files, which shows nothing in the window itself (design §5.8) | exists |
| `Reorder` | A list whose rows the user drags into a new order | exists |

A search field is a `TextField` with an icon, so it is not a widget of its own.

tessera has no password field yet. A style that draws a dot for each character hides the text in a window only: a `TextField` still copies its text, and in Cambrian the text input shows the text itself. The planned solution, which is deferred, has two parts. `TextField` gets a field `masked`, with which tessera draws the dots and copies no text, and Cambrian gets a password input, which the `cambrian` package shows for a masked field. The second part changes Cambrian's interface for apps (`ui.wit`), so every Cambrian app then needs a new build.

## 7. Tessera: plots

The README shows a [program with a plot](../README.md#drawing-plots).

### 7.1 Widgets

| Widget | Purpose | Stage |
| --- | --- | --- |
| `Plot` | Series of data in one plot area, with axes, a grid, a title and a legend | exists |
| `ColorBar` | The colours of a colour map beside the values they stand for | exists |
| `Sparkline` | A small line or row of bars without axes, as in a table cell | exists |
| `Pie` | Shares of a whole as wedges, or as a ring | exists |

### 7.2 Series

A `Plot` holds a list of series. The elements of a list have one type, so `plot$Series` is one type with a constructor for each kind of series. The constructor names where the data comes from:

| Constructor | Data |
| --- | --- |
| `Series.points(xs, ys)` | Points of a dataset, at any distances |
| `Series.samples(values, from, to)` | Values at even distances |
| `Series.function(f)` | A function, which the plot calls for the range in view |
| `Series.bars`, `Series.band`, `Series.errors`, `Series.heatmap`, `Series.histogram`, `Series.boxes` | The values of the shape with that name |

A plot calls a function for about four values in each pixel column, and again when the range or the size changes. The graph therefore stays sharp at every zoom, while a dataset shows straight lines between its points. A result that is not finite leaves a gap, and so does a jump higher than a hundredth of the graph; the plot draws a smaller jump as a steep line. The y-axis leaves out the far ends of a pole, such as those of the tangent. A lambda cannot read the variables around it, so `Series.function(f, parameters)` passes a list of numbers to a function of two parameters.

| Series | Purpose | Stage |
| --- | --- | --- |
| Function | The graph of a function | exists |
| Line | A line through the points, or steps between them; a missing value leaves a gap | exists |
| Scatter | A marker at each point | exists |
| Bar | One bar per value, with several series side by side or stacked | exists |
| Area | The space between a line and a baseline, or between two lines, as for a band of uncertainty | exists |
| Error bars | The uncertainty of each point | exists |
| Heatmap | A grid of values as colours, with one colour map | exists |
| More colour maps | Maps for values on both sides of a centre, and maps that a program defines | exists |
| Histogram | The number of values in each interval | exists |
| Box plot | The median, the quartiles and the outliers of a group of values | exists |

### 7.3 Axes and interaction

| Feature | Purpose | Stage |
| --- | --- | --- |
| Axis scales | Linear, logarithmic, time, and named categories for bars, each with ticks that suit the range in view | exists |
| Second y-axis | Two units over the same x-axis, such as temperature and pressure | exists |
| Range as a value | The program reads and sets the range that each axis shows | exists |
| Linked plots | Several plots share an x-range and the position of the cursor | exists |
| Pan and zoom | A drag moves the range, the wheel scales it, and a double-click shows all the data | exists |
| Readout | The values under the pointer | exists |
| Legend | The name of each series, with a click that hides or shows the series | exists |
| Annotations | Horizontal and vertical lines, shaded ranges, and text at a point of the data | exists |
| Live data | A series that takes new samples and drops its oldest samples, under an axis that follows the newest sample | exists |
| Reduction | A line with more than three points for each pixel column draws the first, the lowest, the highest and the last point of each column | exists |
| Selection | While the program turns selection on, the user chooses a range or a box with a drag, which then leaves the view in place, and the program reads the chosen range of the data | exists |
| Draggable points and lines | Thresholds and curves that the user edits | exists |
| PNG export | An image file of a plot, drawn by the CPU renderer | exists |

The reduction exists because `d!polyline` adds one drawing primitive for each segment, so a line through a million points would add a million primitives in every frame. A plot keeps the reduced line until the data, the range or the size changes. A scatter plot with more than 2000 points in view draws one marker for each pixel that holds the middle of one.

A plot finds the nearest point of a line for the readout by its x coordinate, and the nearest point of a scatter plot by its distance from the pointer. The readout of a heatmap shows the cell under the pointer.

### 7.4 What the plots need from `gui`

| Drawing command | Used for | Stage |
| --- | --- | --- |
| Rotated text | The title of a y-axis, and long labels under an x-axis | exists |
| Dashed lines | Annotations, and series that differ in more than colour | exists |
| Filled paths | The wedges of `Pie`, and markers of any shape | exists |

Both renderers draw each command.

The kind `plot$PlotStyle` lists the methods that a plot's style declares. The package has a default style of its own, `plot$ChartStyle`, that draws from a `gui$Theme`, for the reason that §10 gives for `widgets$AudioStyle`.

### 7.5 What `clap` shares

| Part of `clap.widgets` | Decision |
| --- | --- |
| `Plot` | `tessera.plot` replaces it, and `clap` then removes its own |
| The reduction in `Waveform` | `plot$extremes` replaces it, so both packages use one reduction |
| `Scale` | It stays in `clap`. It maps the position of a control, so it limits every position to the range from 0 to 1, spreads decibels as a fader does and reads typed text. An axis also has to place points outside the range in view, or a line that leaves the plot would bend at the edge |
| `Scope`, `Spectrum`, `Spectrogram`, `Goniometer`, `Curve`, `FilterCurve` | They stay in `clap`, because they work on audio signals and on the parameters of a plugin |

### 7.6 Left out

3D plots, maps, contour plots, candlestick charts, and node or flow diagrams are left out of the plan. Each is specialised or a project of its own.

## 8. clap: controls

| Widget | Purpose | Stage |
| --- | --- | --- |
| `Knob` | A value on an arc | exists |
| `Fader` | A value on a line with a decibel scale, as in a mixer | exists |
| `XYPad` | Two values from one point on a surface | exists |
| `ParamToggle`, `ParamSelect` | A switch and a choice tied to a stepped parameter | exists |
| `ValueBox` | A parameter's value as text with its unit, to drag or to type | exists |
| `Envelope` | An attack, decay, sustain and release curve with points to drag | exists |
| `Keyboard` | Piano keys that play notes and show the held notes | exists |
| `PitchWheel`, `ModWheel` | Wheels beside a keyboard; the pitch wheel returns to its centre | exists |
| `ModRange` | A ring or a bar that sets how far a modulation moves a knob or a fader | exists |
| `MultiSlider` | Many vertical bars that one drag can draw over, as for harmonics | exists |
| `StepSequencer` | A grid of steps to switch on, each with a value | exists |
| `Curve` | A curve of points with adjustable bends, as for an LFO or a waveshaper | exists |
| `FilterCurve` | A frequency response with one draggable point per band, as in an equalizer | exists |
| `ParamList` | Every parameter in `ParamsKind.list` with a matching control, as a finished GUI for a new plugin | exists |
| `PresetBar` | The preset's name with buttons for the previous and the next preset | exists |
| `StripKnob` | A knob drawn from an image that holds one frame for each position; the widget moves the whole image so that `d!add` clips it to one frame. The GPU takes at most 8192 pixels a side, which limits the number of frames in one column | exists |
| `ModMatrix` | A table of modulation sources, targets and amounts | exists |
| `PianoRoll` | Notes on a grid of time and pitch | exists |

## 9. clap: displays

| Widget | Purpose | Stage |
| --- | --- | --- |
| `Meter` | A level in decibels with a peak mark, for one or several channels | exists |
| `Marks` | Tick marks and labels around a knob or beside a fader | exists |
| `Led` | A light that shows a state, such as clipping | exists |
| `Plot` | The graph of a function, as for a waveshaper; `tessera.plot` replaces it (§7.5) | exists |
| `ReductionMeter` | The gain that a compressor removes | exists |
| `Waveform` | A recorded sample's shape, with an optional position and selection | exists |
| `Scope` | The signal of the last moments | exists |
| `Spectrum` | The level of each frequency on a logarithmic scale | exists |
| `LoudnessMeter` | Loudness in LUFS | exists |
| `Goniometer` | The relation between the left and the right channel | exists |
| `Spectrogram` | The spectrum over time, as colours | exists |
| `Tuner` | The nearest note and the distance from it | exists |

## 10. What the widgets share

**Styles.** Each widget takes its look from a style (design §5.7): a kind lists the methods that the style declares, and the widget's type argument names the style's type. `Button`, `TextField`, `TextArea` and `Select` get their background from a `gui$Box` that the style returns. `Text` has no background. `gui$Theme` holds the colours and lengths that `gui$DefaultStyle` draws from. The widgets of `clap` take styles the same way. Their default style, `widgets$AudioStyle`, also draws from a `gui$Theme`. It is a type of its own because only the package that declares `gui$DefaultStyle` can add methods to it for a kind.

**Audio values.** The audio controls hold a value from 0 to 1, and a scale maps it to the parameter's unit: linear, stepped, decibels, or frequency on a logarithmic axis. `Knob`, `Fader`, `ValueBox`, `Spectrum` and `FilterCurve` share the scales. Each control also offers fine movement with Shift, a reset with a double-click, and steps with the wheel.

## 11. Research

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
