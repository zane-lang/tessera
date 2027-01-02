# tessera design

tessera gives Zane a widget-based, immediate-mode GUI library. Users define every widget, layouts included, and the main UI of a program is a widget too, which runs in a window, inside another widget, and in a plugin loaded by a host. This document records the design of the `gui`, `desktop`, `cambrian`, `layout`, `plot` and `video` packages and the decisions behind it. The language rules the design relies on live in the [Zane specification](https://github.com/zane-lang/spec); this document cites them by file and section and does not restate them.

## 1. Goals and scope

The library has six packages: `gui` holds the widget protocol, the drawing primitives, text and the CPU renderer; `desktop` runs a widget in a window of its own (§6.1) or draws it in a host's window (§6.2), on the GPU; `cambrian` shows a widget as an app of the browser Cambrian (§6.4); `layout` holds optional layout helpers (§9); `plot` holds plots of data, which [widgets.md](widgets.md#7-tessera-plots) describes; `video` makes videos of widgets (§6.3). `desktop`, `cambrian`, `layout`, `plot` and `video` import `gui`, `video` also imports `desktop`, and `gui` imports none of them.

The library has four goals:

- **User-defined widgets.** A widget draws with primitives and draws other widgets inside its own space. Any widget can be reused anywhere, because it sees only its own space and its own input.
- **User-defined layouts.** Flexbox, grid, scrolling-list and hexagonal layouts are ordinary user code with the same power as anything the library ships. The library forces no layout model.
- **One UI, many hosts.** A desktop program, a CLAP or VST3 plugin, a Python extension module and a game-engine plugin run the same main widget, and any other widget may hold it. Only the runner around the widget differs.
- **GPU rendering**, with a CPU renderer beside it for headless tests.

Unicode text shaping is out of scope for the first version, but the text API is designed so that shaping can be added later without changing any widget (§7.1).

## 2. Decisions

| Decision | Reason |
| --- | --- |
| A widget is a value `struct` holding its state and configuration, with a read-only `size` method and a `mut` `draw` method that returns a `gui$Drawn`; widgets do not mutate a shared `Ui` | A widget's state lives in its parent's field, which keeps its place across frames, so no IDs are needed. Parents call children concretely and compose them through typed fields, so no dynamic dispatch is needed. A shared `Ui` that lays out a recorded tree would need stored callbacks with typed data, which Zane cannot express (§3.6) |
| A `gui$Drawn` holds a draw list, not a pixel buffer | Pixel buffers cost memory per widget per frame, need a texture upload each on the GPU, and blur when scaled (§3.5) |
| Layout protocol: measure, then lay out, then draw | A widget's `draw` method receives the widget's size, so it tests input against the current frame and draws at its true size in one call, and a parent may skip drawing a child (§4) |
| Widgets use local coordinates: `draw` receives a size, and the parent places the child's drawing with `d!add(r, child)` and passes `input:within(r)` | Only the parent's `draw` method places a child, so a widget draws and behaves identically wherever it is placed (§4.1) |
| One `gui$Drawn` type takes commands and children | Panels and scroll views mix their own commands with children in one paint order; returning the builder is a move, so no conversion step is needed (§3.4) |
| Coordinates and sizes are logical pixels of type `gui$Px`, a `struct` that wraps a `Float`, scaled by the OS UI scale and any plugin zoom | Widgets look the same size next to the OS's controls and the host's other plugins on every screen; a length cannot be mixed up with a plain number (§4.2) |
| An unbounded axis has an IEEE infinite maximum, `gui$unbounded`; a `size` method never returns an infinite size, and `c:fill()` guarantees it | Scroll views and natural-size measurement need "as big as you like"; IEEE arithmetic keeps `fit` and `min` correct with no special case (§4.3) |
| A widget handles raw events itself in `draw`, tested in its own coordinates; the core library interprets no events, and the runner keeps no widget state | No global registry holds all widgets; each widget's behaviour is ordinary code that anyone can write differently (§5) |
| The `gui` package ships no layout it relies on; layout helpers live in the optional `layout` package | Layouts written by users have the same power as the library's (§4.4, §9) |
| The main UI of a program is an ordinary widget, whose methods a runner calls | A program can hold the whole UI of another program as a widget. Plugin hosts own the event loop, so the UI never may; the same widget then runs on desktop too (§6) |
| The desktop runner is a package of its own, `desktop`, and `gui` offers renderers a small public interface | `gui` needs no window system and no GPU library, so a plugin or a headless program can use it alone; a renderer outside `gui`, such as one for another GPU library, draws the same primitives and glyphs (§8.3) |
| Runners are generic over the type of the main widget | A method's subject may be a type parameter, so runners need no dynamic dispatch (§6) |
| Widgets are value `struct`s, and runners and containers take a `gui$Widget`, which must be of a value type; a program may define a `#struct` widget and call it concretely | Widgets need no identity, references or moves; `List[T]` needs a value element type, value siblings can draw in parallel, and snapshots are defined for values (§3.3) |
| Images and fonts are value handles into the renderer's tables, loaded through the runner's capability | A value type cannot hold a `#handle`; a stale handle names no table entry and draws nothing, so it cannot corrupt memory (§3.3) |
| First drawing primitives: UI shapes, arcs, polylines and filled paths | These are the primitives most UI needs (§7) |
| No Unicode shaping now, but a shaping-ready text API | Unicode can then be added without breaking widgets (§7.1) |
| No real-time rule, neither audio-specific nor general | A rule for audio alone would special-case one kind of caller; a general real-time annotation in function signatures may come later (§6.2) |

## 3. Widget model

A widget is a value `struct` that holds the widget's own state and configuration, with two methods: `size` returns the widget's preferred size within the given constraints, and `draw` draws the widget into a space of the size its parent assigned, starting at (0, 0), and returns a `gui$Drawn` value. A widget without state, such as a label, may be a plain function instead.

```zane
type Knob = struct {
    value Float;
    _dragging Bool;
}

gui$Size size(this Knob, c gui$Constraints) => c:fit(gui$Size(48, 48));

gui$Drawn draw(this Knob, size gui$Size, input gui$Input) mut {
    // a press inside the knob's space starts the drag, a release ends it
    // while dragging, this.value follows the mouse's vertical movement
    d gui$Drawn();
    d!circle(...);
    d!arc(this.value, ...);
    return d;
}
```

The sketch leaves literals unwrapped and the event handling in comments. `size` is a read-only method, called with `:`. `draw` is a `mut` method, called with `!`, because handling input changes the widget's state. The builder `d` is owned by `draw`, so building it is not a write the caller sees ([`effects.md`](https://github.com/zane-lang/spec/blob/main/spec/effects.md) §3).

### 3.1 State lives in the parent's field

A widget's state lives in its parent's field, and that field keeps its place across frames. A drag continues after the pointer leaves the knob because the knob itself stores `_dragging`, so widgets need no IDs.

### 3.2 Composition

Widgets compose through fields. A composite widget holds its parts as typed fields, and a list of like widgets is a homogeneous list, such as `List[ChannelStrip]`:

```zane
type ChannelStrip = struct {
    gain Knob;
    mute Button[DefaultStyle];
}
```

No container holds children of different types in one list: a parent's own code calls each child's methods concretely. Widget structs therefore work although Zane has no dynamic dispatch. A list of widgets mirrors its data: when the user adds a track, the program also adds a `ChannelStrip`.

### 3.3 Widgets are value types

Widgets are value `struct`s. The main widget of a program, and a widget inside a container such as `gui$Scroll`, must be of a value type, because runners and containers take it through `gui$Widget`, which is within `Type` (§6). A parent may hold a `#struct` widget and call its methods concretely, but its own widgets and examples use `struct`, because the widget design uses nothing that only a reference type offers:

- **No identity is needed.** Nothing points at a widget; its state lives in its parent's field, and a value is mutable in place through a `mut` subject ([`memory.md`](https://github.com/zane-lang/spec/blob/main/spec/memory.md) §2.3), exactly as a `#struct` is.
- **No `&` fields are needed.** A widget receives the data it shows as a parameter each frame. A track list's `draw` may take `tracks List[Track]` as an extra argument, because parents call their children's methods concretely.
- **No moves are needed.** Widgets stay in their parent's fields and are never handed between owners.

Value types bring three benefits in return:

- **Lists of widgets work as written.** `List[T]` requires a value element type ([`generics.md`](https://github.com/zane-lang/spec/blob/main/spec/generics.md) §8.3), so `List[ChannelStrip]` compiles. With `#struct` widgets the list would have to be a `ListRef[ChannelStrip]`, whose elements are roaming owners ([`memory.md`](https://github.com/zane-lang/spec/blob/main/spec/memory.md) §2.1).
- **Siblings can draw in parallel.** Two value-typed children are two disjoint locations, so a parent may spawn `this.volume!draw(...)` and `this.cutoff!draw(...)` at once ([`concurrency.md`](https://github.com/zane-lang/spec/blob/main/spec/concurrency.md) §4.2, §4.3).
- **Any part of a widget tree can be read as a snapshot** across threads ([`concurrency.md`](https://github.com/zane-lang/spec/blob/main/spec/concurrency.md) §4.4), since snapshots are defined for values.

A value type cannot hold a `#handle`, so GPU textures and font atlases stay with the renderer. A widget holds a small value handle that names one, and the runner's capability loads it:

```zane
type Image = struct { id Int; width Px; height Px; }   // an entry in the renderer's table

d!image(this.logo, gui$Rect(0, 0, size));
```

Fonts work the same way, except that a `gui$Font` also holds the font's metrics, because `size` measures text without a renderer (§7.1). A handle to an image that was already freed names no entry in the renderer's table, so the renderer draws nothing in its place; a stale handle cannot corrupt memory. Dear ImGui names textures by plain IDs for the same reason.

A value is copied on assignment, so `k Knob = this.volume; k!draw(...)` changes the copy and leaves `this.volume` as it was. Widget code calls methods on the field itself, `this.volume!draw(...)`, as with every other value type in Zane.

### 3.4 `gui$Drawn`

A `gui$Drawn` holds a draw list in the widget's own coordinates, which start at (0, 0). It holds no position or size, because the parent assigned the child's rectangle and already holds it.

A widget builds its `gui$Drawn` itself, with one type for commands and children alike:

- `d gui$Drawn()` starts empty, and `d!circle(...)` and the other commands (§7) append to it.
- `d!add(r, child)` moves a child's `gui$Drawn` in, shifted by the top-left corner of `r` and clipped to the size of `r`, so a child never draws outside its space.
- Commands and children append in one order, and that order determines what paints on top: a panel paints its background, adds its children and draws a border over them with one builder.

Returning `d` is its last use, so the compiler moves it instead of copying ([`memory.md`](https://github.com/zane-lang/spec/blob/main/spec/memory.md) §2.3); moving keeps composition cheap, and the renderer flattens the tree once per frame. A `gui$Drawn` may hold a list of `gui$Drawn`, since a recursive member is boxed ([`adt.md`](https://github.com/zane-lang/spec/blob/main/spec/adt.md) §4). Relative commands cost the same as window coordinates and stay valid when a parent moves the child.

### 3.5 Why draw lists, not pixel buffers

A widget that returns a pixel buffer allocates and fills an image every frame: a 400×300 widget on a 2× display is 800×600×4 bytes, about 1.9 MB. The parent then copies that image into its own, the GPU needs each image uploaded as a texture, and scaling blurs it. A draw list keeps the same isolation without those costs. The pixel buffer survives as one renderer: a CPU rasterizer that turns a draw list into pixels for golden-image tests (§8).

### 3.6 Why widgets do not mutate a shared `Ui`

The alternative design records widget calls into a `Ui` tree and lays the tree out afterwards. That design cannot support user-defined layouts: the library would have to call the user's layout code later with the layout's own settings, and Zane cannot store that. Lambdas do not capture ([`functions.md`](https://github.com/zane-lang/spec/blob/main/spec/functions.md) §7.4), callables are not values (§7.1), there is no dynamic dispatch, and generic function values are deferred ([`generics.md`](https://github.com/zane-lang/spec/blob/main/spec/generics.md) §9).

### 3.7 What the split into `size` and `draw` brings

- `size` writes nothing, so the compiler may cache it and evaluate the sizes of static widgets at compile time. A stateless widget's drawing writes nothing either, so it may run in parallel with its siblings. A stateful widget's `draw` is `mut`, so these gains apply to it less.
- Each widget can be tested alone: a state and an input in, commands and the new state out, compared against a golden image.

## 4. Layout protocol

Every widget follows one protocol: measure, then lay out, then draw.

1. **Measure.** A parent gets each child's preferred size by calling the child's `size` method with **constraints**: the minimum and maximum size the child may take. Nothing is drawn yet.
2. **Lay out.** The parent computes each child's final rectangle from the measured sizes. The parent may also skip drawing a child, such as one scrolled out of view, collapsed or clipped.
3. **Draw.** The parent calls the `draw` method of each child it keeps with that child's final size, and places the returned `gui$Drawn` at the child's rectangle.

A layout is therefore any code that turns measured sizes into rectangles, and the `gui` package ships none it relies on. A container is itself a widget: its `size` method measures its children and computes its own size from theirs, so a row nests inside a column like any other child.

### 4.1 Local coordinates

Every widget draws and handles input in its own coordinates. Its space runs from (0, 0) to the size its parent assigned, and only the parent places the widget, so a widget never receives its position.

- `draw` receives a `gui$Size`, not a rectangle.
- The parent places the child's drawing with `d!add(r, child)`, which shifts the child's commands by the top-left corner of `r` and clips them to its size.
- The parent passes `input:within(r)`, which shifts every pointer position by the top-left corner of `r`. `within` drops no events, so a drag that leaves a knob keeps reaching the knob, with coordinates outside the knob's size.

A widget therefore draws and behaves identically wherever it sits. A test draws a knob at 48×48 with input in the knob's own coordinates, and a parent may reuse a child's `gui$Drawn` after moving the child. The cost is that each child call names its rectangle three times: in `add`, in `size()` and in `within`. No helper can fold the three into one call, because Zane blocks take no parameters ([`control-flow.md`](https://github.com/zane-lang/spec/blob/main/spec/control-flow.md) §2.2) and lambdas do not capture.

### 4.2 Logical pixels: `gui$Px`

Coordinates and sizes are **logical pixels**, of type `gui$Px`. One logical pixel covers as many physical pixels as the OS's UI scale: 1 at 100%, 1.5 at 150%, 2 at 200%. A 48×48 knob therefore looks the same size next to the OS's own controls on every screen, as with macOS points, Windows device-independent pixels and CSS pixels. The runner converts logical pixels to physical pixels with the OS scale, which CLAP passes through `set_scale`, multiplied by the plugin's own zoom if it offers one. Widget code never sees physical pixels.

`gui$Px` is a `struct` that wraps a `Float`, so a length in logical pixels cannot be mixed up with a plain number such as a knob's 0-to-1 `value`, a zoom factor or an angle, and a `Px` cannot slip into DSP code as a `Float`. The `gui` package builds every verb of `Px` from `Float`'s public verbs, so it depends on nothing private to `core`:

```zane
type Px = struct { value Float; }

Px(value Float) => init{value;}
implicit Px(literal @concepts$Int) => init{value = Float(literal);}
implicit Px(literal @concepts$Float) => init{value = Float(literal);}

Px +(left Px, right Px) => Px(left.value + right.value);
Px ~(p Px) => Px(~p.value);
Bool <(left Px, right Px) => left.value < right.value;

Px +(left Px, right @concepts$Int) => left + Px(right);
Px +(left @concepts$Int, right Px) => Px(left) + right;
```

An operator converts no operand ([`operators.md`](https://github.com/zane-lang/spec/blob/main/spec/operators.md) §2.7), so `gui` declares overloads of `+`, `==` and `<` that take a literal on either side, and of `*` and `/` that take a float literal for the `Float`. A widget therefore writes `size.width - 8` and `size.height / 2.0`.

A verb that takes a `List` also accepts an array literal, because `core` converts one to a list implicitly: `Radio(["Sine", "Saw"], 1)`. The conversion does not reach a list whose element type is a type parameter, so `RichText` declares an overload that takes the literal.

| Verb | Result | Use |
| --- | --- | --- |
| `a + b`, `a - b`, `~a` | `Px` | moving, growing and offsetting; `-` derives from `+` and `~` ([`operators.md`](https://github.com/zane-lang/spec/blob/main/spec/operators.md) §2.3) |
| `a * k`, `k * a`, `a / k`, with `k` a `Float` | `Px` | scaling and halving |
| `a / b` | `Float` | ratios, such as a fraction of a width |
| `a == b`, `a < b` | `Bool` | layout decisions; `>`, `<=` and `>=` derive from `<` |
| `Px(f)`, `p.value` | `Px`, `Float` | crossing to and from plain arithmetic on purpose |

`Px * Px` is left out, because an area is not a length. Literals convert implicitly, so `gui$Size(48, 48)` works, but a `Float` value does not, because converting one would undo the separation. `Px` types the fields of `Size`, `Point` and `Rect`, the argument of `inset`, the radii, stroke widths and font sizes in `gui$Drawn`'s commands, and `Image`'s `width` and `height`. Knob values, angles and colours stay `Float`.

A unit anchored to a physical length, such as 1 cm times the UI scale, was considered and rejected. The OS often does not know a screen's physical size, the UI scale already accounts for viewing distance, almost no edge would land on a physical pixel, and the plugin would look a different size from the host and every other plugin. A program that needs real centimetres, such as a ruler, can ask the runner for the screen's physical size where the OS knows it.

### 4.3 Geometry and constraints

```zane
type Size = struct { width Px; height Px; }
type Point = struct { x Px; y Px; }
type Rect = struct { x Px; y Px; width Px; height Px; }
type Constraints = struct { min Size; max Size; }
```

`gui$Axis` is `x`, from left to right, or `y`, from top to bottom. A widget or a layout that can run in either direction has a field `axis`, which a program can also pass to the constructor:

| Type | What runs along `axis` | Without an `axis` |
| --- | --- | --- |
| `Split` | the two children, so the divider between them lies across it | `x` |
| `Slider`, `ScrollBar` | the thumb | `x` for a `Slider`, `y` for a `ScrollBar` |
| `Divider` | the line | `x` |
| `layout$Flex` | the children | `Flex.row` is `x`, `Flex.column` is `y` |

For example, `gui$Split(list, details, 0.5, gui$Axis.y)` puts `details` below `list`. A `Divider` between two such areas runs across the direction in which they follow each other, so it takes `gui$Axis.x`, and a `Divider` in a row takes `gui$Axis.y`.

`gui$Rect` offers `size`, `origin`, `contains(p gui$Point)` and `inset(by Px)`. `gui$Constraints` offers:

| Name | Result |
| --- | --- |
| `Constraints.loose(max Size)` | Any size from zero to `max` |
| `Constraints.tight(s Size)` | Exactly `s` |
| `c:fit(wanted Size)` | `wanted`, clamped to `c` on each axis |
| `c:fill()` | `c.max` on a bounded axis, `c.min` on an unbounded one |
| `c:loosen()` | The same maximum, with the minimum at zero |
| `c:inset(by Px)` | Both bounds shrunk by padding on every side |
| `c:boundedWidth()`, `c:boundedHeight()` | Whether that axis has a finite maximum |

An **unbounded axis** has a maximum of infinity, the package constant `gui$unbounded`, which is `Px(Float(1) / 0.0)` under IEEE 754 ([`operators.md`](https://github.com/zane-lang/spec/blob/main/spec/operators.md) §2.6). An unbounded axis lets a child take any size on that axis. A scroll view measures its content with an unbounded height to learn how far it can scroll, and a row measures a label with an unbounded width to learn the width of its text on one line. The child still answers with a finite size, its natural size: **a `size` method never returns an infinite size.**

- **Most widgets never look at the maximum.** A widget with a natural size returns `c:fit(natural)`, and clamping against infinity leaves the natural size unchanged.
- **A widget that fills all the space returns `c:fill()`,** which falls back to the minimum on an unbounded axis, so a waveform inside a scroll view never reports an infinite height.
- **A container that does arithmetic with the maximum checks the axis first.** IEEE arithmetic keeps `∞ − 8` and `math$min(300, ∞)` correct, but `∞ − ∞` gives a NaN, and a flex row sharing infinite leftover space would give every growing child an infinite width. Such a container tests `c:boundedWidth()` and gives growing children their measured size when nothing is left to share.

`d!add(r, child)` skips the child when `r` is not finite: the child draws nothing, and the rest of the frame draws as usual. A mistake in one container therefore leaves a gap in the window and does not end the program, which in a plugin would end the host's whole process ([`packages.md`](https://github.com/zane-lang/spec/blob/main/spec/packages.md) §6.3). A container's author can test a rectangle with `r:isFinite()` before the call to `add`.

### 4.4 Layouts in practice

A layout works on sizes, not on widgets, because Zane has no dynamic dispatch: the parent measures its children, hands the sizes to the layout, and draws each child at the rectangle it gets back, so one layout serves any mix of child types. A layout's measurement must match its placement, as every widget's `size` must match its `draw`. A row with the `layout` package (§9), inside a `draw` method whose space has the size `size`:

```zane
c gui$Constraints = gui$Constraints.loose(size);
sizes List[gui$Size] = List([this.volume:size(c), this.caption:size(c)]);
rects List[gui$Rect] = layout$Row(8):place(size, sizes);
d gui$Drawn();
d!add(rects[1], this.volume!draw(rects[1]:size(), input:within(rects[1])));
d!add(rects[2], this.caption!draw(rects[2]:size(), input:within(rects[2])));
```

**A layout that ignores content.** A hexagonal palette computes its cells by pure math, and its size function computes its size from the number of colours the same way; its swatches are stateless, so they are plain functions. The block passed to `loop` writes `d`, a binding of the enclosing scope, which [`control-flow.md`](https://github.com/zane-lang/spec/blob/main/spec/control-flow.md) §2.2 allows.

```zane
gui$Drawn palette(size gui$Size, input gui$Input, colors List[Color]) {
    cells List[gui$Rect] = hexCells(size, colors:size(), 40);
    d gui$Drawn();
    loop(colors:size()) {
        (i);
        d!add(cells[i], swatch(cells[i]:size(), input:within(cells[i]), colors[i]));
    }
    return d;
}
```

**A growing child.** A flexbox measures its fixed children, gives the remaining space to its growing children, and computes every rectangle before any child draws. A waveform that fills the remaining space therefore draws at its true size, in one call.

**A scrolling list.** A scrolling list computes which rows are visible from its scroll offset and its row height, and draws only those. A list of 100,000 rows costs as much as the 20 on screen.

### 4.5 Costs

- **Each widget has two methods, which must agree.** For a fixed-size widget, `size` is one line. For text, both methods lay out the same text, so they share a helper.
- **A container measures its children twice:** once in its own `size` method, and again in its `draw` method to compute the rectangles. `size` writes nothing, so the compiler may cache the repeated measurement, and measuring is cheap next to drawing.
- **A parent holds one field per stateful widget**, and a list of widgets must be kept in step with its data.
- **The caller drives each layout explicitly**, instead of a library laying out a recorded tree.

## 5. Input and widget state

A widget handles the frame's raw events itself. `gui$Input` holds the frame's events, the pointer's position and the frame's time (§5.4), and a widget's `draw` method tests them in its own coordinates and updates the widget's state, with calls such as `input:pressedIn(r)`, `input:released()` and `input:mouseDelta()`. A parent passes each child `input:within(r)`, so the pointer's position arrives in the child's coordinates.

State that spans frames lives in the widget structs:

- a knob's drag flag, in the knob;
- a scrolling list's offset, in the list;
- a text field's focus, in the text field, which drops its focus when a click lands outside it.

### 5.1 The core library interprets no events

The core of the library (`gui$Input`, `gui$Drawn` and the runners) interprets nothing. `gui$Input` carries the window's raw events exactly as they arrive: key presses, modifier keys, typed and pasted text, mouse buttons, movement, wheel, dropped files and the answers of file dialogs. A widget sees every event its parent passes on: `within` only shifts positions, and `outside` holds back what a popup covers (§5.2). Helpers such as `input:pressedIn(r)` are only queries over those events and store no state.

Widgets interpret events, each by its own rules. A text field's `draw` method marks the field focused when a click lands inside it and then takes the following key presses. A knob's `draw` method starts a drag on a press. Tab is an ordinary key: a text field ignores it, and a form moves the focus between its controls with `input:tab(focused)` (§5.6). Focus stays consistent without global bookkeeping, because each text field drops its focus when a click lands outside it.

A widget is free to define whatever methods it needs beyond `size` and `draw`. A text field may offer `focus` and `blur`, a list may offer `scrollTo`, and a parent calls them like any other method. None of these are concepts of the `gui` package.

### 5.2 Overlapping widgets

A popup, such as a menu, lies in front of the other widgets and may reach past its owner's rectangle. A widget shows one with `d!overlay`, at a rectangle in the widget's own coordinates. No parent clips a popup, and the popups paint after everything else: in the order of the tree, with a popup inside a popup after it.

A popup takes the events over it. The user aims at what the last frame showed, so the runner keeps the rectangles of that frame's popups and leaves the presses and the scrolling inside them out of the next frame's input. `over` answers false while the pointer is inside one. Releases and motions stay, so a drag that began beneath a popup still ends when the user releases the button over it.

Keys and typed text stay too: a press inside the popup is no click for the text field beneath it, so the field keeps its focus, as an editor with a completion list needs. A popup shown as `modal` takes the keys, the typed text and the pasted text as well.

The popup's owner holds a `gui$Overlay`, which returns the events that belong to the popup:

```zane
if(this.open) {
    r Rect = input:popup(Rect(0, 0, size), this.list:size(c));
    content Input = this._overlay!input(input, r);
    d!overlay(this._overlay, this.list!draw(r:size(), content));
}
```

- **`input:popup(anchor, size)`** returns a rectangle below `anchor`, or above it when only the space above is large enough, inside the window.
- **`this._overlay!input(input, r)`** returns the popup's input in the popup's coordinates. A press outside the popup is part of it, so the owner can close the popup on one.
- **The frame that opens a popup** passes it no press, scrolling or key, because the user aimed those at what the window showed before.
- **`d!overlay(this._overlay, child)`** shows the popup at `r`. The overlay records when it opened, and the runner keeps that time with the popup's rectangle. The next frame's `input` finds the popup by both, so two dialogs that fill the whole window stay apart.
- **`this._overlay!close()`** forgets the popup's place, and the owner calls it when the popup closes.

A parent that draws a popup itself, without `overlay`, passes the widgets beneath it `input:outside(r)`, which leaves out the same events.

### 5.3 The runner keeps no widget state

The runner keeps the pointer's position, the modifier keys, the number of releases of a mouse button and the last frame's popups in a `gui$Session`, and nothing that belongs to a widget. Each frame, the runner reads the clock, collects the window's events into a `gui$Input`, calls `widget!draw(size, input)` on the main widget with the window's size, and renders the returned `gui$Drawn`. `session!input(events, size, time)` makes the input, `session!shown(d)` records the popups of the drawing, and `session!paced(same, wake)` returns the seconds until the next frame (§5.4).

A widget sends the runner a request through its drawing, the only output of `draw`, and `shown` returns the requests:

| Command | Request |
| --- | --- |
| `d!cursor(r, shape)` | the pointer's shape while it is over `r`, such as `gui$Cursor.text`; the last command in the drawing that covers the pointer wins |
| `d!cursor(shape)` | the pointer's shape everywhere in the window, for a widget that the user drags |
| `d!copy(text)` | the clipboard holds `text` |
| `d!paste()` | the clipboard's text arrives in a later frame, as the event `paste` |
| `d!askForFiles(query)` | the system's file dialog opens, and its answer arrives in a later frame, as the event `picked` (§5.8) |
| `d!wake(seconds)` | another frame follows after `seconds` at the latest (§5.4) |

`d!scrolls(r)` is a mark for a scrolling parent, not for the runner: the widget uses the wheel over `r`. A parent draws its child first, and leaves the wheel to the child when `child:scrollsAt(p)` is true at the pointer.

### 5.4 The frame's time arrives in the input

A widget never requests a redraw. The runner calls the main widget's `draw`, turns the drawing into the list of quads that the GPU draws, and compares the list with the quads that the window shows. It draws only when the two differ. A frame that the runner only compares costs the processor time of the widgets' `draw` methods and no GPU time.

The runner sets the time of the next frame after each one (`session!paced`):

- **At once**, after an event, a new window size, a change of the popups or a new picture. A widget that drew before another widget handled the event shows the change in this next frame. As long as each frame changes the picture, the frames follow each other at the speed of the display, so a `Spinner` turns without a request.
- **After a tenth of a second**, once the last tenth of a second, and at least two frames, had none of these causes. The picture then rests, and each such frame is a **check**. A check finds a change without an event, such as a level that the audio thread measures or a sample that the program added to a plot. An animation that starts by itself therefore begins at most a tenth of a second late.
- **Sooner than the next check**, when a widget called `d!wake(seconds)`. The call is optional and gives a change an exact time: a `Tooltip` requests the frame that shows its text. When the drawing holds several requests, the runner follows the earliest. A widget repeats the call in every frame of the wait.

Some changes make the runner draw a picture although its quads are the same: a new window size, a frame that the GPU could not show, and a message of the window system that it lost a part of the picture. A hidden window runs no frames.

The edges of rectangles lie on whole pixels (§7), so a slow animation may show the same picture for several frames. The runner takes them for a rest only when an edge needs at least a tenth of a second for one pixel. The edge then takes each step up to a tenth of a second late. An animation that may move an edge so slowly calls `d!wake` with 1/60 of a second while it moves, as a `Progress` without a value does. `gui$Glide` makes this request for a widget.

The runner reads a monotonic clock once per frame and stores the reading in the frame's `gui$Input`. A widget reads it with `input:time()`, the frame's timestamp, and `input:delta()`, the time since the previous frame. Both are queries over the input, like `input:pressedIn(r)`, so `input:within(r)` passes them to a child unchanged. `delta` is 0 in the first frame. Checks pass their time too, so a value that adds up the deltas while the picture stands still follows the clock, such as the 1.5 seconds for which a level meter holds a peak. While the picture rests, `delta` is at most 0.2 seconds, so a value does not jump after a window with a resting picture was hidden for an hour.

An animation that starts after a rest would jump, because the delta of its first frame holds the time since the last check. `gui$Glide` prevents the jump. It is a number that moves to a goal at a constant speed, and the first step with which it leaves its resting place takes at most 1/60 of a second:

```zane
type Lamp = struct {
	on Bool;
	_light Glide;
}

Lamp() => init{ on = Bool(false); _light = Glide(0.0, 0.15); }   // 0.15 seconds from 0 to 1

Drawn draw(this Lamp, size Size, input Input) mut {
	goal Float(0);
	if(this.on) {
		goal = Float(1);
	}
	this._light!follow(goal, input);
	d Drawn();
	d!follow(this._light);
	d!rect(Rect(0, 0, size), Color.rgb(240, 200, 80):fade(this._light.value));
	return d;
}
```

`d!follow(glide)` requests the next frame while the value moves. The two calls are separate because a `mut` method writes its subject alone ([`effects.md`](https://github.com/zane-lang/spec/blob/main/spec/effects.md) §4.2). `Pages`, `Collapse`, `Accordion`, `Dialog` and `Drawer` use a `Glide`.

`gui$Transition` is a number that moves to each new goal in a set time, along an **easing function**. A `Glide` takes twice the time for twice the distance, and a `Transition` takes the same time for every distance. A widget uses both in the same manner:

```zane
type Meter = struct {
	level Float;
	_width Transition;
}

Meter() => init{ level = Float(0); _width = Transition(0.0, 0.3, easeOut); }   // 0.3 seconds for each move

Drawn draw(this Meter, size Size, input Input) mut {
	this._width!follow(this.level, input);
	d Drawn();
	d!follow(this._width);
	d!rect(Rect(0, 0, size.width * this._width.value, size.height), Color.rgb(40, 110, 220));
	return d;
}
```

An easing function takes the part of the time that has passed, from 0 to 1, and returns the part of the way that the value has covered. The package has four, and a program passes its own as a lambda, such as `Float(part Float) => part * part * part`:

| Easing function | Speed |
| --- | --- |
| `gui$linear` | constant |
| `gui$ease` | a slow start and a slow end; a `Transition` without an easing function uses it |
| `gui$easeIn` | a slow start |
| `gui$easeOut` | a slow end |

A goal that changes during a move starts a new move from the current value. The new move takes less time when its way is shorter than that of the interrupted move, so a value that turns around halfway returns in half the time. A goal that changes in every frame, such as the pointer's position, starts a new move in every frame, so a `Glide` suits it better.

These widgets of `gui` move when their state changes, whether the user or the program changed it:

| Widget | Move | Seconds |
| --- | --- | --- |
| `Toggle`, `Checkbox`, `Radio` | the thumb slides, the mark fades and the dot grows | 0.15 |
| `Tabs`, `Segments` | the box behind the chosen caption slides to the newly chosen caption | 0.2 |
| `Button`, `Select`, the thumb of a `ScrollBar` | the look under the pointer fades in and out; a press shows at once | 0.1 |
| `Enabled` | the child fades between faint and full | 0.15 |
| `Progress` | the bar grows or shrinks to `value` | 0.3 |
| `Tooltip`, `Toast` | the popup fades in | 0.1 for a `Tooltip`, 0.15 for a message of a `Toast` |

The fields, such as `on` and `chosen`, change at once, and only the picture follows. Except for a popup, a widget shows the state of its first frame without a move, so a program may set the fields before the first `draw`.

A widget moves between two looks of its style with `mix`: `a:mix(b, part)` returns the `gui$Color`, the `gui$Paint` or the `gui$Box` at `part` of the way from `a` to `b`. A program's own widget animates a colour with a `Transition` from 0 to 1 and `mix`.

A widget measures a hold or a double-click window by storing `input:time()` at the press and comparing a later frame's `input:time()` with it. A timestamp serves those cross-frame measurements without drift: a widget that summed deltas instead would accumulate their rounding.

The runner reads the clock where it already runs C. The desktop runner reads pugl's clock (`puglGetTime`) and a host-format library reads the platform's clock in its C glue, so a frame calls no clock of its own. Time therefore reaches widgets the way events and the window's size do:

- **One time per frame.** Every widget in a frame sees the same time, so two animations that start together stay in step.
- **No capability to pass down.** Zane code reads the clock through `@capabilities$Clock` ([`effects.md`](https://github.com/zane-lang/spec/blob/main/spec/effects.md) §6.6), so a widget that read the clock itself would need that capability passed through every parent. The input already reaches every widget.
- **Deterministic tests.** A test builds a `gui$Input` with chosen times and draws a widget across frames, so an animation's frames are golden outputs like any other drawing.

### 5.5 The queries of `gui$Input`

A test builds the input with `gui$Input(pointer, events, time, delta)`, and a runner with a `gui$Session` (§5.3): the pointer's position when the frame began, the frame's `gui$Event` values in order, and the frame's time in seconds. A key event holds a `gui$KeyPress`: whether the key went down, and its `code`, which is the Unicode code point the key types without modifiers, or a constant such as `gui$KeyPress.backspace`, `gui$KeyPress.enter` or `gui$KeyPress.left` for a key that types none. Widgets read the `events` field directly or use the queries:

| Member | Result |
| --- | --- |
| `events` | the raw events: `motion`, `press`, `release`, `wheel`, `key`, `text`, `paste`, `modifiers`, `drop` and `picked` |
| `modifiers()` | the modifier keys that the user holds: `shift`, `control`, `alt`, `command`, and `shortcut`, which is Command on macOS and Control elsewhere |
| `window()` | the window's rectangle in the widget's coordinates |
| `within(r)` | the input for a child at `r` (§4.1) |
| `outside(r)` | the input for the widgets beneath a popup at `r` (§5.2) |
| `inside(r)` | the input for content of which only the part inside `r` shows, as in a scrolling container |
| `scaled(factor)` | the input for a child drawn `factor` times as large as its own coordinates (§7.2) |
| `pointer()`, `over(r)` | the pointer's position when the frame ended, and whether it is inside `r` with no popup above it |
| `pressedIn(r)`, `pressedIn(r, button)` | whether the left button, or `button`, went down inside `r` |
| `pressed()` | whether the left button went down anywhere |
| `released()`, `released(button)` | whether the left button, or `button`, went up anywhere |
| `releasedIn(r)` | whether the left button went up inside `r`, where no popup covers it |
| `mouseDelta()`, `scrolled()` | the distance the pointer moved and the wheel scrolled during the frame |
| `typed()` | the text the user typed during the frame |
| `wentDown(code)` | whether the key `code` went down |
| `droppedIn(r)` | the paths of the files that the user dragged from another program and dropped inside `r` |
| `tab(focused)` | the number of the control that Tab moves the focus to (§5.6) |
| `withoutTab()` | the input for a child whose focus the parent moves: every event except Tab (§5.6) |
| `time()`, `delta()` | the frame's timestamp and the time since the previous frame, in seconds |

### 5.6 The widgets `gui` ships

The widgets of `gui` draw with the commands of `gui$Drawn` and read the public fields and queries of `gui$Input`, so a program can write its own with the same power. A widget reports its value and its clicks through its fields: a parent reads `this.mute.on` after drawing the toggle, and `this.ok.clicked` is true after the frame in which the user releases the left button over the widget, having pressed it there. `draw` sets the field, so a parent that skips drawing the button in a frame does not read `clicked` in that frame. A widget with a look of its own also holds its `style` (§5.7), while `Enabled`, `Picture` and `Zoom` need none. [`widgets.md`](widgets.md) lists the widgets. A text field holds its `text` and whether it is `focused`; it edits one line, so it draws a line feed as a space and leaves the control characters out of typed text. A text field also selects text with the pointer or with Shift, and copies, cuts and pastes it.

**Containers.** `gui$Widget` is the kind of every type with the methods `size(c)` and `draw(size, input)`. A container that keeps state holds its child as a field and names the child's type, as in `gui$Scroll[TrackList, gui$DefaultStyle]`, so a child may be any widget, another container included. A container with several parts holds one value that draws them by number. `gui$Pages` takes a type of the kind `gui$PageSet`, which declares `pageCount()` and `drawPage(page, size, input)`:

```zane
type Setup = struct {
    name TextField[DefaultStyle];
    volume Slider[DefaultStyle];
}

Int pageCount(this Setup) => Int(2);

Drawn drawPage(this Setup, page Int, size Size, input Input) mut {
    if(page == 1) {
        return this.name!draw(size, input);
    }
    return this.volume!draw(size, input);
}
```

`gui$RowSet` serves `VirtualList` and `Reorder` the same way, `gui$SectionSet` serves `Accordion`, `gui$ToolSet` serves `Toolbar`, and `gui$CellSet` serves `Table`.

**Popups.** `Popover`, `Dialog`, `Drawer`, `Tooltip`, `Toast` and `Menu` have no space of their own, so they have no `size` method. The parent calls `draw` with its own input, and with the rectangle that a `Popover`, a `Tooltip` or a `Menu` belongs to, and adds the drawing at its own rectangle. The program sets the field `open` of a `Popover`, a `Dialog`, a `Drawer` or a `Menu`, and the widget clears it when the user closes the popup. A `Tooltip` shows by itself after the pointer has rested on its rectangle for `delay` seconds. A `Toast` shows each message that the program passes to `show`, for `seconds` seconds.

**Keyboard focus.** A widget that takes keys has a field `focused`. The parent may set the field. A press inside a widget that edits text or lists rows sets it. A press on a button, a tab or a slider clears it, because a press already acts there, and the keys would act a second time. A form passes the fields of its controls to `input:tab(focused)` and writes the result back:

```zane
next Int = input:tab([this.name.focused, this.save.focused]);
this.name.focused = next == 1;
this.save.focused = next == 2;
```

A form that another form may hold, such as the main widget of a program, offers the same two steps as methods:

- **`stops()`** returns a `List[Bool]` with one entry per control, in the order in which Tab visits them: whether the control has the focus.
- **`focus(stop)`** gives the focus to control number `stop` and takes it from the others. No control has the focus after a number outside `stops`.

The form calls `this!focus(input:tab(this:stops()))` at the start of its `draw`, so it handles Tab when it is the main widget. A parent form puts the child's stops between its own, and its `focus` passes the number, less the stops before the child, to the child's `focus`. It draws its children with `input:withoutTab()`. The child's own call of `tab` then changes nothing, and Tab moves from the child's last control to the parent's next one. `stops` and `focus` are a convention between forms, and no kind of `gui` requires them. A program that puts two forms into one container, such as a `Split`, writes such a parent around the container, because each form would otherwise handle Tab on its own.

`gui$Clickable` and `gui$Draggable` hold the state of a click and of a drag. They draw nothing: a widget holds one, calls `update(r, input)` once per frame, and reads its fields, such as `clicked`, `held` and `moved`. `gui$Click` counts the clicks in a row, so a widget finds a double-click in `count`.

A container may leave a widget undrawn while the user holds the button, as `VirtualList` does with a row that scrolls away, and the widget then receives no release. A `gui$Session` therefore counts the releases of each button, and its inputs carry the counts. `Clickable` and `Draggable` compare the count of the left button with the count in the last input they received, and forget a press or a drag when it has grown in between. A widget that uses them needs no help from its container. An input that a test builds without a session counts no releases.

`gui` ships the widgets that programs of every kind use. Controls for audio, such as knobs, live in the `widgets` package of [`clap`](https://github.com/zane-lang/clap). The knobs in this document's examples are widgets that the example's own program defines.

### 5.7 Styles

A widget's look comes from its style, a value that the widget holds in its public field `style`. The style's type is the widget's type argument, and a kind lists the methods it declares:

| Kind | Methods of its own | Widgets |
| --- | --- | --- |
| `gui$TextStyle` | `text(text, width)`, the text laid out in lines of at most `width`; `ink(state)`, the colour of text | `Text`, `Icon`, and every kind below that names it |
| `gui$ButtonStyle` | those of `TextStyle`, `button(state)`, the `gui$Box` around the caption, and `buttonInk(state)`, the caption's colour | `Button` |
| `gui$ToggleStyle` | `toggleSize()`; `toggleTrack(state)` and `toggleThumb(state)`, the two colours | `Toggle` |
| `gui$FieldStyle` | those of `TextStyle`, `field(state)`, the box around the text, `caret()`, the cursor's colour, and `selection()`, the colour behind the selected text | `TextField`, `NumberField`, `ColorPicker`, `FileDrop` |
| `gui$CheckStyle` | those of `TextStyle`, `check(state)`, the box around the mark, and `checkMark(state)` | `Checkbox`, `Radio` |
| `gui$TrackStyle` | `track(state)`, `fill(state)` and `thumb(state)`, the three colours of a value on a line | `Slider`, `RangeSlider`, `Progress`, `Spinner`, `Pages`, and the scroll bar of `Scroll`, `ScrollBar` and `VirtualList` |
| `gui$TabStyle` | those of `TextStyle`, and `tab(state)`, the box of a caption | `Tabs`, `Segments` |
| `gui$RowStyle` | those of `TextStyle`, `row(state)`, the box of a row, and `popup()`, the box of a popup | `Menu`, `MenuBar`, `Toolbar`, `Collapse`, `Accordion`, `DatePicker` |
| `gui$PanelStyle` | those of `TextStyle`, `popup()`, `note()` and `panel()`, the boxes of a popup, of a small panel and of a large one, and `dim()`, the colour over the app behind a dialog | `Popover`, `Dialog`, `Drawer`, `Tooltip`, `Toast` |
| `gui$LinkStyle`, `gui$BadgeStyle`, `gui$GroupStyle` | those of `TextStyle`, and `link(state)`, `badge()` with `badgeInk()`, or `group()` | `Link`, `RichText`, `Breadcrumb`; `Badge`; `Group` |
| `gui$LineStyle` | `line()`, the colour of a thin line | `Divider`, `Split`, `Resizable`, `Reorder` |

Four kinds join others: `ListStyle` is `RowStyle and TrackStyle`, for `ListBox`, `Tree` and `Table`; `SelectStyle` is `ButtonStyle and ListStyle`; `ComboStyle` is `FieldStyle and ListStyle`; and `AreaStyle` is `FieldStyle and TrackStyle`, for `TextArea`.

`gui$State` holds the widget's interaction state: `hovered`, `held`, `focused` and `on`. The widget's `size` method asks for the box in the default state, so the padding of the other states does not change the widget's natural size. A widget that moves from one state to another asks for the looks of both and mixes them (§5.4), so a style describes the states and no move.

Two kinds share a method only where it draws the same part, so one type can style every widget of a program. `gui$DefaultStyle` is such a type. It draws from a `gui$Theme`, which holds four colours, a corner radius and a font size, and `Theme.dark` and `Theme.light` are the themes that `gui` ships.

| Decision | Reason |
| --- | --- |
| The style is a type argument | The compiler checks that a style declares every method, and each look has one definition. Zane has no dynamic dispatch, so a field cannot hold a style of any type |
| A kind requires methods, not associated constants | A style with fields, such as `gui$DefaultStyle`, changes while the program runs, and a method may depend on the state |
| The widget holds the style | A parent calls `size` and `draw` without a style |
| A style lays out the text instead of returning a `gui$Font` | A `Font` holds an entry for each character it maps, and a style that held or returned one would copy that list |

A list holds widgets of one style type, because its elements have one type. A program that needs buttons of several looks in one list declares one style type with a field that holds the look's number.

`gui$Box` is the decoration around some content: padding, fill, border, corner radii and shadow. `d!box(r, box)` draws it over a rectangle, `box:size(content)` measures it and `box:inner(size)` returns the content's rectangle. A container uses it the same way. The shadow reaches past `r`, so a parent draws a box with a shadow inside its own space. A widget's own box fills the widget's space, and `d!add` clips a shadow there.

### 5.8 File dialogs

A program opens and saves files through the system's own dialog. A widget holds a `gui$FileDialog`, calls `open` with a `gui$FileQuery`, and adds the dialog's drawing to its own:

```zane
if(this.load.clicked) {
	this.dialog!open(FileQuery.open([FileFilter("Audio", [".wav"])]));
}
d!add(r, this.dialog!draw(input));
if(this.dialog.picked) {
	this!read(this.dialog.files[1]);
}
```

`FileQuery.open`, `openMany`, `folder` and `save` make the four questions. The dialog returns paths, and the program reads and writes the files itself.

The dialog stays open until the user answers it, while the window keeps handling events. A frame may not wait for it, because the host of a plugin runs other windows on the same thread. The dialog's answer is therefore an event, `picked`. It holds the paths, or no path after the user cancelled the dialog. When the system shows no dialog, it holds the reason, which `FileDialog` keeps in `failure`.

Every widget receives `picked`, and a `FileDialog` takes it only after its own request. The answer therefore has to belong to one request, so the window has at most one dialog. `gui$Session` keeps presses, the wheel, keys, pasted text and dropped files from the widgets between the request and the answer. The user can then click no button that opens a second dialog. Motions and releases still arrive, so a drag ends.

The runners show the dialog in C (`lib/desktop/native/dialog.c`):

| System | Dialog |
| --- | --- |
| Linux | The [desktop portal](https://flatpak.github.io/xdg-desktop-portal/), which shows the dialog of the user's desktop. The program reaches it over D-Bus with `libdbus-1.so.3`, which it loads at the first request |
| Windows | `IFileOpenDialog` and `IFileSaveDialog`, on a thread of their own, because they return only after the user has picked a file |
| macOS | `NSOpenPanel` and `NSSavePanel` |

A view that closes also closes its dialog.

## 6. Runners

The UI of a program is one widget, its **main widget**, and a **runner** calls that widget's methods. The main widget never owns an event loop, so it runs unchanged on desktop, inside any plugin host and as a child of another widget.

A plugin host drives everything:

- it hands the plugin a native parent window (`HWND`, `NSView` or an X11 window);
- it calls GUI functions on its main thread and polls the plugin through timers;
- it calls audio processing on its own audio thread.

On desktop, the `desktop` package plays the host's part: it opens a window, runs the loop, and calls the same methods.

```zane
type Synth = struct {
    volume Knob;
    cutoff Knob;
}

gui$Size size(this Synth, c gui$Constraints) => c:fill();

gui$Drawn draw(this Synth, size gui$Size, input gui$Input) mut {
    c gui$Constraints = gui$Constraints.loose(size);
    rects List[gui$Rect] = layout$Row(8):place(size, [this.volume:size(c), this.cutoff:size(c)]);
    d gui$Drawn();
    d!add(rects[1], this.volume!draw(rects[1]:size(), input:within(rects[1])));
    d!add(rects[2], this.cutoff!draw(rects[2]:size(), input:within(rects[2])));
    return d;
}
```

Runners are generic over the type of the main widget. They take a `gui$Widget`, as the containers of `gui` do, and it requires the two methods of every widget ([`generics.md`](https://github.com/zane-lang/spec/blob/main/spec/generics.md) §3.11):

```zane
kind Widget = Type;
Size size(this Widget, c Constraints);
Drawn draw(this Widget, size Size, input Input) mut;
```

A runner takes the main widget as a parameter of kind `gui$Widget`, such as the parameter `widget W Widget` of `desktop$run`, and reaches the widget, a veiled value, only through the requirements ([`generics.md`](https://github.com/zane-lang/spec/blob/main/spec/generics.md) §3.8). It therefore calls `widget!draw(size, input)` with no dynamic dispatch. `size` is the window's size, so a runner never calls the widget's `size` method, which serves a parent that holds the widget. A type satisfies `gui$Widget` when its home package declares a matching `size` and `draw` ([`generics.md`](https://github.com/zane-lang/spec/blob/main/spec/generics.md) §3.12), and the compiler reports a type that does not where the type enters the runner, such as the `desktop$run` call, naming the missing method ([`generics.md`](https://github.com/zane-lang/spec/blob/main/spec/generics.md) §3.6). `gui$Widget` is within `Type`, so the main widget is a value (§3.3).

A value cannot hold a capability, such as the GPU that computes what the window shows. `desktop$Running` therefore takes a **screen**, a value or a reference type with the `draw` of a widget:

```zane
kind Screen = Either;
Drawn draw(this Screen, size Size, input Input) mut;
```

A program with a capability declares a `#struct` that holds the capability and the main widget. The `draw` of the `#struct` updates the widget and returns what the widget draws. `main` takes a `desktop$Windows` and makes the `Running` itself: a method may write a capability only through its own subject, so `desktop$run` cannot take a screen that holds one. Containers still require a `gui$Widget`.

### 6.1 The desktop runner

The package `desktop` holds the runner. A desktop program's `main` takes a `desktop$Desktop` as a parameter and hands the main widget to it:

```zane
Unit?@primitives$String main(desktop desktop$Desktop) {
    ran Unit = desktop!desktop$run(Synth(...), "Synth") ? reason {
        abort @primitives$String(reason);
    }
    return ran;
}
```

`desktop$Desktop` wraps the window capability `desktop$Windows`, a foreign variable ([`ffi.md`](https://github.com/zane-lang/spec/blob/main/spec/ffi.md) §5.1), as `Console` in `std` wraps the console. Its only constructor takes a `&desktop$Windows`, so an entry point may declare it as a capability parameter ([`effects.md`](https://github.com/zane-lang/spec/blob/main/spec/effects.md) §6.1). The runner keeps a reference to `desktop$Windows` while the loop runs, and a method cannot keep its own subject, so `run` is a method of the wrapper. `run` returns when the user closes the window. It aborts with a reason when the window cannot open or the GPU fails. A third argument sets the window's size in logical pixels, which is 800 by 600 without it. One window runs at a time.

`desktop$Windows` holds the GPU renderer's tables: `desktop!load(pixels)` adds an image and `desktop!loadFont(file)` adds a font (§3.3, §7.1). `desktop!render(d, size, scale)` draws a `gui$Drawn` on the GPU into pixels, without a window, and `desktop!render(widget, size, scale)` does the same with a widget's first frame (§6.3).

The runner waits until a frame is due (§5.4). Consecutive frames that change the picture, as in an animation, follow the display's own rate, and at most 250 a second on a display that makes no frame wait. When the window does not show a frame, as while another window covers it on macOS, the runner draws another after a tenth of a second. A wheel's line scrolls 48 logical pixels. The window is black where the main widget draws nothing.

The runner supports Linux with X11 and macOS, both on x86-64 and ARM64, and Windows on x86-64. wgpu-native enters every build as an `archive` row. pugl compiles from source on Linux and Windows. Its macOS code is Objective-C, which the toolchain does not compile, so pugl is an `archive` row there too. tessera's own releases hold these archives ([`native/`](../native/README.md)).

The window library's loop calls back into Zane, and on Windows and macOS it calls back during a window resize, while the loop call has not returned. A context, the pointer C hands back to each callback, is always of a reference type ([`ffi.md`](https://github.com/zane-lang/spec/blob/main/spec/ffi.md) §3.8), and the main widget is a value. The runner therefore holds the widget in a reference type of its own, `type Running[S Screen] = #struct { _screen S; ... }`, and passes that as the subject of the foreign loop method. The loop method is generic over `S`, which it may be because `S` appears only inside the type of its context, and C receives every context as the same `void *` ([`ffi.md`](https://github.com/zane-lang/spec/blob/main/spec/ffi.md) §3.1). The loop method is `mut`, so a callback declares `this Running[S] mut` and calls `this._screen!draw(...)`. A program whose main widget needs no capability never sees the wrapper.

### 6.2 Plugin hosts

A plugin is a dynamic library: a project's plugin package in `bin/` names, in an `export` line, the host-format library whose exported lambdas go into the file ([`packages.md`](https://github.com/zane-lang/spec/blob/main/spec/packages.md) §8). A host-format library such as [`clap`](https://github.com/zane-lang/clap) is a parameterized package that takes a type of the plugin as its argument, and reads the plugin's other types and facts through that type's associated members ([`packages.md`](https://github.com/zane-lang/spec/blob/main/spec/packages.md) §2.6). It draws the plugin's UI with the main widget's `draw`, as the desktop runner does. The project layout keeps the main widget in `lib/` once and adds one root per host:

```text
synth/
  lib/
    synth/           package synth: the main widget, the DSP
  bin/
    synthapp/        package synthapp: main runs the widget in a desktop window
    synthclap/       package synthclap: export clap.clap[synth$Synth];
  zane.coda
```

A host-format library draws the main widget in the host's window with an **embedded view**, `desktop$Embedded`: a child view inside a native parent window of the host. [clap's design](https://github.com/zane-lang/clap/blob/main/docs/design.md) §8 describes how `clap` uses it.

| Name | Does |
| --- | --- |
| `desktop$Embedded(windows, windows!desktop$view())` | makes a view that is not open yet; `windows` is the capability `desktop$Windows`, whose images and fonts the view draws with |
| `view!open(parent, size)` | opens the view inside the host's window `parent`, a native handle as a number: an `HWND`, an `NSView *` or an X11 window. Aborts with the reason when it cannot |
| `view!close()` | closes the view, which may open again |
| `view!isOpen()` | whether the view is open. After the host destroyed the parent window, the view closes at the next `input` |
| `view!resize(size)`, `view!setHidden(hidden)` | resize, hide and show the view |
| `view!scale()`, `view!setScale(scale)` | the physical pixels per logical pixel: the host's scale, or the window system's when the host sets none |
| `view!isDue(time)` | whether the view needs a frame at `time`: after an event, at the time that §5.4 sets, which is a tenth of a second after the last frame at the latest, or when the view does not show its last picture; false while the view is closed or hidden |
| `view!input(time)`, `view:size()` | the `gui$Input` with every event since the last call, and the size that belongs to it |
| `view!draw(d)` | draws a `gui$Drawn` into the view, and leaves the GPU alone when the view shows the same picture already. Aborts with the reason when the GPU fails |

The host owns the event loop and calls the library on a timer. At each tick, the library calls `view!isDue(time)`, and calls the view's `input`, the main widget's `draw` and the view's `draw` only when the result is true. A change of the main widget's state without an event, such as a parameter that the host automates, shows at the next check: at the first tick that comes at least a tenth of a second after the last frame. A timer with longer pauses between its ticks shows the change later. A library may also make the three calls at every tick without `isDue`. The view then shows such a change at the next tick, each tick passes its time to the widgets, and `draw` still leaves the GPU alone while the picture does not change. Each view compares a drawing with its own last picture, so several open views do not affect each other. `open` waits until the GPU is ready. `draw` presents a frame without waiting for the display where the GPU offers such a mode, because several plugins share the host's main thread and each wait would hold up all of them. Where the GPU offers none, `draw` waits for the display. The desktop runner does wait, which paces its consecutive frames (§6.1).

The view's C code queues pugl's events in C, and `input` reads the queue. On X11 the events arrive when `isDue` or `input` asks pugl for them, and on Windows and macOS also between two calls, when the host's loop hands them to the view. No C code calls back into Zane, so the view needs no callback context, unlike the runner's loop.

A process may hold several plugins, each with its own copy of tessera and pugl. Windows finds a window class by its name, so each copy names its class after an address of its own. On X11, a host may destroy its window before it closes the view. The view's window is then gone too, and a request that names it is an X11 error, on which Xlib by default ends the process. The view therefore ignores X11 errors on its own connection while it runs pugl, and hands all others to the host's handler. Configuring a GPU surface whose window is gone would end the process too, so the view first finds out whether the window exists. Xlib has one handler for the whole process, so the view sets its own only for the length of each call.

Three facts of the plugin design shape the `gui` package:

- **The widgets live in the plugin.** The main widget lives in the instance object that the host's main-thread calls write, not in the GUI view. A host may close and reopen a plugin's window while the instance lives on, and the widgets keep their state.
- **The audio side never reads the widgets.** The GUI copies the widgets' values into a flat parameter value, which the audio side reads as a snapshot ([`concurrency.md`](https://github.com/zane-lang/spec/blob/main/spec/concurrency.md) §4.7). A snapshot of a flat value is one fixed-size copy; a snapshot of a value with lists allocates and copies the whole structure.
- **No real-time rule applies.** Zane's allocation takes no lock and reaches the OS only for a new chunk or a block above 1 MiB ([`memory.md`](https://github.com/zane-lang/spec/blob/main/spec/memory.md) §3.2), so long allocation times are rare. A general real-time annotation in function signatures, for any code with a deadline, may be added to the language later.

### 6.3 Images and videos

The package `video` makes videos of widgets. Its three types build on each other:

| Type | Does |
| --- | --- |
| `video$Recording` | runs a widget without a window: `next()` returns the `gui$Drawn` of the next frame, and `next(events)` passes the widget events as if the user had caused them |
| `video$Encoder` | turns `gui$Pixels` into the bytes of a WebM file |
| `video$VideoWriter` | does both and saves the file with one call, `save` |

Frame `n` of a recording has the time `(n - 1) / rate`, so a recording reads no clock, and its frames come at even times however long each takes to draw. It never shortens a frame's delta, as the runner does while the picture rests (§5.4).

Each step uses the capability that it needs and no other:

| Step | Capability |
| --- | --- |
| `recording!next()` draws the widget | none |
| `desktop!render(d, size, scale)` makes the pixels, or `gui$CpuRenderer` does | `desktop$Windows`, or none |
| `encoder!add(pixels)` and `encoder!finish()`, or `pixels:png()`, encode them | none |
| `files!write(path, bytes)` in the program | `Filesystem` |

A method may write a capability only through its own subject, and every other parameter is read-only ([`effects.md`](https://github.com/zane-lang/spec/blob/main/spec/effects.md) §4.1). `VideoWriter` therefore keeps references to the `Desktop` and the `Filesystem` that its constructor receives, and `save` takes neither. It is the only type of tessera that writes files, and `main` shows it, because `main` has to hand over the `Filesystem`.

The program holds one frame of pixels at a time, because ten seconds of video at 1920 by 1080 pixels and 60 frames a second take about 5 GB. The compressed video stays in memory until `finish`. A WebM file names its length and the places of its key frames near its start, and `Filesystem` only writes whole files or appends. `save` therefore writes the file once, and a failure before that leaves an older file at the path as it was.

A recording has no runner behind it, so it drops the widgets' requests for a cursor, the clipboard or a file dialog. After a request for a file dialog, the widgets receive no press, wheel or key event until the program passes a `picked` event (§5.8). Pixels that the widget leaves empty are transparent in an image and black in a video.

The codec is VP9 from [libvpx](https://github.com/webmproject/libvpx), which anyone may use without a fee. H.264, which MP4 files commonly hold, has patent licences to pay for. `video` compiles libvpx's plain C code without assembly, so it needs no prebuilt archives. Assembly would nearly halve the time: at equal settings, a frame of 1920 by 1280 pixels took 48 ms without it and 27 ms with it. `video` is a package of its own because a program links the C code of every package that it imports, and most programs make no video.

### 6.4 The Cambrian runner

The package `cambrian` runs a widget as an app of [Cambrian](https://github.com/TheLazyCat00/cambrian), a browser whose apps are WebAssembly components. Like a host-format library (§6.2), it is a parameterized package that a plugin package exports: `export tessera.cambrian[hello$Hello];`. Cambrian opens an app without arguments, so the package's kind `cambrian$Screen` requires a constructor without parameters beside `draw`.

Cambrian keeps a tree of nodes, such as boxes, texts and text fields, and an app sends it changes. The runner therefore turns each drawing into nodes instead of pixels. `d:elements()` returns the drawing's texts as strings, its controls with their labels and its text fields. The runner builds a tree from them, compares it with the tree that Cambrian shows and sends the differences. A shape that no node can show goes to a `surface`, Cambrian's canvas. Cambrian draws texts with its own font, which can be wider than tessera's, so the runner clips a drawing only if one of its texts or shapes reaches over its edges by tessera's own measure. The foreign capability `cambrian$Page` is the page, as `desktop$Windows` is the window system.

Cambrian calls an app only for events, and gives it no timer. After an event, the runner draws frames a tenth of a second of animation apart until three in a row show the same picture, and sends the last frame. A node that changed on the way gets a transition, which Cambrian draws by itself.

The package runs on WebAssembly alone, and its `package.coda` lists `wasm32` as its one target. A plain `zane build` therefore builds every app that exports the package for `wasm32`, and a release's archives for other targets leave the package out. `native/interface.c` holds the encoding of `wit/ui.wit`, the interface file in Cambrian's repository, and the compiler makes the app's component from it. After a change to `wit/ui.wit`, generate the file again with the compiler's `dev/wasm/component-type`, from the root of its repository:

```sh
WASM_TOOLS=<release>/share/wasm/bin/wasm-tools dev/wasm/component-type <cambrian>/wit app cambrian > <tessera>/lib/cambrian/native/interface.c
```

[The experiment's log](experiments/cambrian/README.md) has the results and the limits.

## 7. Drawing primitives

The first version draws the primitives most UI needs:

- rectangles with a radius per corner, borders and drop shadows;
- circles, ellipses and arcs, for knobs and progress rings;
- lines, polylines, dashed lines and the areas between them, for meters, waveforms and curves;
- filled paths of lines and Bézier curves, for shapes of any outline;
- linear and radial gradients;
- images;
- text runs, also turned by an angle;
- clipping, pushed and popped around each child.

The GUI needs no graphics intrinsics: drawing is library code over the FFI, and intrinsics stay reserved for what the compiler must understand. The WebGPU renderer passes draw lists to C as lists of C-compatible structs, which cross as `zane_span` views ([`ffi.md`](https://github.com/zane-lang/spec/blob/main/spec/ffi.md) §3.3, §3.4), so vertex and command data need neither flattening into `List[F32]` nor one foreign call per command.

### 7.1 Text that is ready for Unicode

The first version lays out text without Unicode shaping. Three rules let shaping arrive later without changing any widget:

1. The text API takes whole strings and returns a laid-out run of glyph IDs and their positions. No widget draws one character at a time, so a shaping library such as HarfBuzz can replace the simple layout code.
2. Cursor positions and selections are byte offsets into the UTF-8 string.
3. Cursor movement goes through one function, `gui$nextCursor`, with `gui$previousCursor` for the other direction. They step over whole code points now and can later step over whole grapheme clusters.

A widget whose size depends on its text measures the text with `gui$textSize(text, font, fontSize)` in its `size` method. `size` receives no renderer, so a `gui$Font` is a value that holds the advance of every character the font maps, beside its `id` in the renderer's font table:

| Name | Result |
| --- | --- |
| `gui$standardFont` | the font the package ships, a subset of Inter Regular for Latin, Greek and Cyrillic text; every renderer holds it as font 1 |
| `renderer!loadFont(file)` | the font in a TrueType or OpenType file, added to the renderer's table; `renderer` is a `gui$CpuRenderer` or a `desktop$Desktop`. It aborts when `stb_truetype` cannot read the file or the font maps no character |
| `gui$TextRun(text, font, fontSize)` | the laid-out text: its glyphs, its `size` and its cursor positions |
| `gui$TextRun(text, font, fontSize, width)` | the same in lines of at most `width`, which break after a space, or inside a word that is wider than a line |
| `run:aligned(width, align)` | the run with its lines at the left, in the centre or at the right of a wider space |
| `run:cutAt(lines, width, ellipsis)` | the byte offset at which the text has to end for an ellipsis to fit after it |
| `run:between(from, to)`, `run:lineStart(offset)`, `run:lineEnd(offset)` | the rectangles behind a selection, and the ends of a line |
| `run:cursor(offset)`, `run:offsetAt(p)` | the place of the cursor at a byte offset, and the offset nearest to a point |
| `gui$nextCursor(text, offset)`, `gui$previousCursor(text, offset)` | the cursor positions around `offset`; both step over one code point |

The simple layout places one glyph per code point from left to right, starts a new line at each line feed, and applies no kerning. A byte that starts no valid UTF-8 character draws as U+FFFD, and a font draws its glyph 0 for a character it lacks. `stb_truetype` does not check the offsets inside a font file, so a program loads only fonts it trusts.

### 7.2 The commands of `gui$Drawn`

Each command takes its geometry in the widget's own logical pixels, and a fill takes a `gui$Paint`, which a `gui$Color` converts to implicitly:

| Command | Draws |
| --- | --- |
| `rect(r, paint)`, `rect(r, radii, paint)` | a filled rectangle, with a `gui$Radii` per corner |
| `border(r, width, color)`, `border(r, radii, width, color)` | a border of `width` inside the edge of `r` |
| `shadow(r, radii, blur, color)` | a soft shadow of the rounded rectangle, blurred over `blur`; a drop shadow is a shadow of a moved rectangle, drawn before the shape |
| `ellipse(r, paint)`, `circle(center, radius, paint)` | a filled ellipse or circle |
| `arc(center, radius, start, sweep, width, color)` | an arc with round ends; angles in radians, 0 pointing right, a positive sweep running clockwise on the screen |
| `line(from, to, width, color)`, `polyline(points, width, color)` | lines with round ends |
| `dashed(points, width, dash, gap, color)` | a line through `points` in dashes; it adds one line for each dash |
| `fill(path, paint)`, `stroke(path, width, color)` | a `gui$Path`, filled or as a line; a figure inside another one is a hole |
| `area(points, baseline, paint)`, `area(points, others, paint)` | the space between the line through `points`, whose x coordinates run from left to right, and a horizontal line at `baseline`, or a second line with the y coordinates `others` |
| `image(image, r)` | a `gui$Image` stretched over `r` |
| `text(run, at, color)`, `text(text, font, fontSize, at, color)` | a laid-out text, or a string it lays out, with its top-left corner at `at` |
| `text(run, at, turn, color)` | a laid-out text turned clockwise around its top-left corner by `turn` radians |
| `add(r, child)` | a child's drawing, moved to `r` and clipped to it |

`gui$Paint.solid`, `gui$Paint.linear` and `gui$Paint.radial` make the three paints. Colours are sRGB values with straight alpha, and the renderers blend in sRGB space, as browsers do.

## 8. Rendering stack

The stack has five layers, each reached through Zane's C interface. The build uses pugl, `wgpu-native`, `stb_truetype` and the CPU renderer. FreeType, HarfBuzz and ThorVG are recommendations, not yet tried.

| Layer | Recommendation | Reason |
| --- | --- | --- |
| Window and input | pugl (C) | Built for plugins and apps: pugl embeds a child view in a host's parent window or opens a standalone window. SDL3 and GLFW assume they own the process and its loop, which breaks inside a host |
| GPU | WebGPU through `wgpu-native` (prebuilt releases, C header `webgpu.h`) | Runs on Vulkan, Metal and D3D12, and creates its surface from a native window handle, so top-level windows and plugin child views work the same |
| 2D renderer | Written for Zane, in Zane plus a little C | One shader drawing rounded rectangles with borders and shadows as instanced quads, plus textured quads for images and glyphs, covers most UI. A path is cut into strips between two edges, so it needs no shape of its own (§7.2). Skia is rejected: it is very large and has no stable C API |
| Text | FreeType plus HarfBuzz, with a glyph atlas | The robust route; the first version uses `stb_truetype` and lays out text in Zane (§7.1) |
| CPU fallback | A rasterizer for the draw list, written for Zane | Golden-image tests in CI without a GPU or a window |

The toolchain compiles only C17 from source ([`ffi.md`](https://github.com/zane-lang/spec/blob/main/spec/ffi.md) §2.2). C++ libraries such as HarfBuzz and ThorVG, and Rust libraries such as `wgpu-native`, therefore enter a build as `archive` rows of prebuilt static libraries ([`ffi.md`](https://github.com/zane-lang/spec/blob/main/spec/ffi.md) §2.3, §2.4). Code from an archive never runs at compile time, which the GUI does not need.

### 8.1 The CPU renderer

`gui$CpuRenderer` flattens a `gui$Drawn` into one list of primitives in physical pixels of the window, each with its clip rectangle, and draws each primitive except a glyph and a strip from a signed distance: a rounded rectangle, an ellipse, a stroked arc and a line segment, with gradients and images as paints over them. For each of these shapes, a pixel's coverage is the part of a one-pixel ramp across the edge that lies inside the shape. A strip is one piece of a filled area (`d!area`) or of a filled path (`d!fill`). It covers the pixel columns whose centres lie between its two ends, and each pixel as far as the pixel lies between its upper and its lower edge. A shadow is a rounded rectangle whose coverage falls off smoothly across its blur width instead, and a pixel is clipped by whether its centre lies inside the clip rectangle. The WebGPU renderer (§8.2) evaluates the same distances, so the two renderers draw the same edges.

Text gives most widgets a fractional height, so edges often lie between two pixels, where the ramp would spread a thin border over both. `d:primitives(scale)` therefore moves each edge of a rectangle and of an image to the nearest pixel edge, and rounds the width of a border to whole pixels. The edges move after the layout, so sizes stay exact, and boxes that share an edge still share it. Two boxes of one size may differ by one pixel on the screen, and a box that moves slowly advances in whole pixels, as the baselines of its text do. The renderer does not round a length of less than one pixel, and a gap of less than one pixel between two boxes may close, as in a drawing that `Zoom` shrinks. The renderer picks an image's pixels from the exact position, so a widget that shows one part of an image through a clip rectangle shows no line of the part beside it. Shadows, ellipses, arcs, lines and strips keep their exact positions, so circles stay round.

A glyph's coverage comes from `stb_truetype` instead, for a size of at most 8192 physical pixels per em; a larger glyph does not draw. The renderer moves the baseline to the nearest pixel edge, which keeps horizontal stems sharp, and moves the glyph to the nearest quarter of a pixel along the line, so the WebGPU renderer keeps at most four images of an upright glyph at one size. A slanted glyph moves to the nearest quarter of a pixel on both axes, which gives at most sixteen images for each angle.

The renderer is Zane code, so a test runs it anywhere. Golden images are PNG files, which the vendored `stb_image_write` and `stb_image` encode and decode through foreign verbs that write only the memory they allocate. A golden check allows a difference of 2 in each channel, because arcs use `sin` and `cos`, whose results may differ between platforms ([`math.md`](https://github.com/zane-lang/spec/blob/main/spec/math.md) §2.2).

### 8.2 The WebGPU renderer

`desktop$Desktop` draws the same list of primitives as the CPU renderer. Zane passes the whole list to C in one call, and one shader draws each primitive as an instanced quad. Before it draws, the runner adds each glyph that its atlas lacks, with the coverage that `gui$glyphCoverage` returns, so both renderers draw the same glyphs. The atlas has 2048 by 2048 pixels. A glyph too large for the atlas does not draw, and neither do the glyphs of one frame that find the atlas full. An image or a rendered picture has at most 8192 pixels a side.

The test package `test/desktop` draws scenes with both renderers and compares the pixels. It allows a difference of 3 in each channel, because the GPU computes in 32-bit floats and the CPU renderer in 64-bit ones. The tests need a Vulkan driver, which may be Mesa's software driver, and no window. The test package `test/embedded` plays a plugin host on X11: it opens a parent window, embeds a view in it, sends the view events, and compares the pixels of the host's window with the CPU renderer's.

The C code, the archives and the system libraries of the window and the GPU belong to `desktop`, so on Linux only a build with `desktop` needs the X11 development files.

### 8.3 The interface for renderers

A renderer outside `gui` reads a drawing through these names. `desktop` uses them for the desktop runner and for embedded views:

| Name | Gives |
| --- | --- |
| `d:primitives(scale)` | the drawing's `List[Primitive]` in paint order, in physical pixels, with the edges of boxes at pixel edges, each with its clip rectangle; a primitive whose clip rectangle is empty is left out |
| `gui$Primitive` | one primitive: its shape, coordinates, paint, clip rectangle, and its image, font and glyph numbers |
| `gui$readFont(id, file)` | the `gui$Font` of a font file, as number `id` of the renderer's table |
| `gui$standardFontFile()` | the file of `gui$standardFont`, which is font 1 in every renderer |
| `gui$glyphCoverage(file, glyph, size, x, y, turn)` | a glyph's position, size and coverage, one byte per pixel |

C code of one package cannot call the C code of another ([`ffi.md`](https://github.com/zane-lang/spec/blob/main/spec/ffi.md) §2.5), so the Zane code of a renderer with an atlas in C gets each missing glyph's coverage from `gui` and passes it to that C code.

### 8.4 Foreign capabilities

Windows, the GPU and the clipboard are foreign capabilities ([`ffi.md`](https://github.com/zane-lang/spec/blob/main/spec/ffi.md) §5.1). A frame that touches them is therefore never folded at compile time, and a reader sees which code touches the screen.

## 9. The `layout` package

The `layout` package holds optional layout helpers. They are ordinary code that anyone can replace, and `gui` never imports `layout`. Each helper works on sizes (§4.4): it takes the container's size and the children's measured sizes, and returns one `gui$Rect` per child, as `layout$Row(8):place(size, sizes)` does. Each helper also has `measure(sizes)`, which returns the size that fits the children, so a container's `size` method and its `draw` method use one helper and agree. `Flex` takes a `List[layout$FlexItem]` in place of `sizes`, in both `place` and `measure`.

| Helper | Placement |
| --- | --- |
| `Row(gap)`, `Row(gap, align)` | side by side at the measured widths |
| `Column(gap)`, `Column(gap, align)` | one below the other at the measured heights |
| `Flex.row(gap)`, `Flex.column(gap)`, each also with `align` | as a row or a column. Each child is a `layout$FlexItem`: `layout$grow(size, weight)` takes a weighted part of the leftover space, and `layout$fixed(size)` keeps its measured size |
| `Flex(axis, gap)`, `Flex(axis, gap, align)` | as a row for `gui$Axis.x` or a column for `gui$Axis.y`, for a program that chooses the axis while it runs |
| `Stack()`, `Stack(horizontal, vertical)` | on top of each other in the same space |
| `Grid(columns, gap)` | in rows of equally wide cells, each row as tall as its tallest child |
| `Tracks(columns, rows, gap)` | in cells that `layout$Cell(column, row)` names, and that may span several columns and rows. A `layout$Track` is `fixed`, as large as its `content`, or takes a weighted `share` of the leftover space |
| `Wrap(gap)`, `Wrap(gap, lineGap, align)` | side by side, continued on the next line when a line is full; `measure` takes the width too |
| `Dock(edges, gap)` | attached to the edges in order, with the last child in the space that is left |
| `Masonry(columns, gap)` | each in the shortest column |
| `Radial(radius, start, sweep)` | with their middles on an arc of a circle |

Four helpers place one child, so they take one size and return one rectangle:

| Helper | Placement |
| --- | --- |
| `Inset(margin)` | inside a margin |
| `Place()`, `Place(horizontal, vertical)` | in the middle, or aligned on each axis |
| `Aspect(ratio)` | as large as fits with the width `ratio` times the height |
| `Limit(smallest, largest)` | no smaller and no larger than two sizes; `within(c)` returns the constraints for the child |

`layout$Align` is `start`, `center`, `end` or `stretch`. `Row` and `Column` align children at the start by default, and `Flex` and `Stack` stretch them. On an unbounded axis, `place` uses the children's measured extent, so every rectangle is finite. No helper of the first table gives a child less than its measured size, also with `stretch` or in a `Grid` narrower than its measured width, except that `Dock` leaves its last child what the others leave, and `Tracks` keeps a `fixed` track at its length. A child larger than its container therefore reaches past it, and with `center` or `end` it can start before the container's edge, and `d!add` clips the child to its own rectangle, not to the container's.

## 10. Implementation order

Compiler v0.84 implements every language feature the steps rely on. `gui$Px`, `gui$Size`, `gui$Point` and `gui$Rect` arrive with step 1, because the commands of `gui$Drawn` take them (§4.2); step 2 adds constraints, input and widgets.

1. `gui$Drawn`, the draw list, the CPU rasterizer and golden-image tests. No window is needed.
2. Constraints, input, basic widgets with `size` and `draw` methods, tested headless.
3. A desktop runner with pugl and the WebGPU renderer.
4. Text: simple layout first, behind the shaping-ready API.
5. The `layout` package's helpers.
6. The embedded view (§6.2), with which host-format libraries such as `clap` run a widget inside a plugin host.

The steps rely on these language features, each of which compiler v0.84 implements:

| Feature | Needed for | Spec home |
| --- | --- | --- |
| Lists of C-compatible structs crossing as `zane_span` | Passing draw lists to the renderer in one call | [`ffi.md`](https://github.com/zane-lang/spec/blob/main/spec/ffi.md) §3.3, §3.4 |
| A foreign method's subject as the context of its callbacks | The desktop runner's loop, which calls back during a window resize | [`ffi.md`](https://github.com/zane-lang/spec/blob/main/spec/ffi.md) §3.8 |
| A foreign method generic over its context | The desktop runner's loop method over `Running[S]` | [`ffi.md`](https://github.com/zane-lang/spec/blob/main/spec/ffi.md) §3.1 |
| Veiled values | Runners generic over the type of the main widget | [`generics.md`](https://github.com/zane-lang/spec/blob/main/spec/generics.md) §3.8 |
| Plugin packages, exported lambdas and C-held objects | Every plugin host | [`packages.md`](https://github.com/zane-lang/spec/blob/main/spec/packages.md) §8 |
| Several calls on C-held objects at once | A host's main thread and audio thread calling one plugin instance | [`concurrency.md`](https://github.com/zane-lang/spec/blob/main/spec/concurrency.md) §4.7 |
| Parameterized packages | Host-format libraries written once for every plugin | [`packages.md`](https://github.com/zane-lang/spec/blob/main/spec/packages.md) §2.6 |

One need falls to the compiler's runtime rather than to the language: a runtime that starts once per loaded dynamic library. Compiler v0.84 gives each loaded library a runtime of its own, and keeps the library loaded until the process ends, so no thread of its pool outlives its code. Animation needs no clock from the runtime, because the runner puts the frame's time into the input (§5.4).
