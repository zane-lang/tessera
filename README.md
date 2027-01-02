# tessera

tessera is a widget-based, immediate-mode GUI library for [Zane](https://github.com/zane-lang). Users define every widget, layouts included. The main UI of a program is a widget too, so it runs in a window, inside another widget, or in a plugin that a host loads.

With tessera, a complete desktop app like this task list takes fewer than 400 lines of Zane:

<a href="bin/tasks"><img src="docs/tasks.png" width="460" alt="A task list window with a text field, a filter, four tasks and a progress bar"></a>

The user adds tasks, checks them off, filters them and switches between a dark and a light theme. The package [`lib/tasklist`](lib/tasklist) holds the whole UI as one widget, `TaskList`: [`tasklist.zn`](lib/tasklist/tasklist.zn) lays it out, and [`rows.zn`](lib/tasklist/rows.zn) holds the rows and `RemoveButton`, a widget that the package defines itself. [`main.zn`](bin/tasks/main.zn) runs a `TaskList` in a window. To run the app from a checkout of this repository, follow the setup in [Building and testing](#building-and-testing), then:

```sh
zane run tasks
```

Three more apps show what the library holds. `zane run` starts each of them by its name:

| App | Shows | Source |
| --- | --- | --- |
| `widgets` | Every group of widgets in the package `gui`, on five pages | [`lib/widgetbook`](lib/widgetbook) |
| `layouts` | Each layout of the package `layout`, with a gap, an alignment and a space that the user changes | [`lib/layoutbook`](lib/layoutbook) |
| `charts` | Plots of functions, live data, shares, samples and heatmaps, on five pages | [`lib/chartbook`](lib/chartbook) |

<a href="lib/widgetbook"><img src="docs/widgets.png" width="720" alt="A window with controls: buttons, a slider, text fields, a colour picker and others"></a>

<a href="lib/layoutbook"><img src="docs/layouts.png" width="720" alt="A window with a list of layouts beside six numbered tiles, which the layout Tracks places"></a>

<a href="lib/chartbook"><img src="docs/charts.png" width="720" alt="A window with a damped wave, a measurement with error bars and a plot with logarithmic axes"></a>

The apps lie in the same project as the library, so they import `gui$`. A program in a project of its own imports `tessera.gui$`, as in [Running an app in a window](#running-an-app-in-a-window), which starts from a smaller app.

## Packages

The design divides the library into six packages:

| Package | Contents |
| --- | --- |
| `gui` | The widget protocol: `gui$Drawn`, `gui$Input`, `gui$Constraints`, the length type `gui$Px`, the drawing primitives, the text API, the CPU renderer, and the interface that other renderers use |
| `desktop` | The desktop runner `desktop$Desktop`, which opens a window, runs a widget in it and draws on the GPU, and the view `desktop$Embedded`, which draws in the window of a plugin host; it imports `gui` |
| `cambrian` | The runner for the browser [Cambrian](https://github.com/TheLazyCat00/cambrian), which shows a widget as a WebAssembly app; it imports `gui` |
| `layout` | Optional layout helpers, such as `layout$Row`, that turn measured sizes into rectangles; `gui` never depends on them |
| `plot` | Plots of data, such as `plot$Plot`, with axes, series and a readout; it imports `gui` |
| `video` | Videos of widgets: `video$VideoWriter`, which saves a WebM file, `video$Recording` and `video$Encoder`; it imports `gui` and `desktop` |

[`docs/design.md`](docs/design.md) records the design, the decisions behind it and the order of implementation. The repository builds steps 1 to 6 of the design's §10: the `gui` package holds the geometry types, the draw list `gui$Drawn` with its drawing primitives, the CPU renderer `gui$CpuRenderer`, which draws a `gui$Drawn` into pixels that golden-image tests compare, `gui$Constraints`, `gui$Input`, text layout with `gui$TextRun` and `gui$standardFont`, and the widgets listed below. A widget with a style draws in the look that its style declares. The `desktop` package holds the runner `desktop$Desktop`, which opens a window and draws on the GPU, and `desktop$Embedded`, which does the same inside a host's window. The `layout` package holds the layouts, and the `plot` package the plots.

| Group | Widgets and layouts |
| --- | --- |
| Controls | `Button`, `Toggle`, `Checkbox`, `Radio`, `Segments`, `Slider`, `RangeSlider`, `Select`, `Combo`, `NumberField`, `TextField`, `TextArea`, `ColorPicker`, `DatePicker`, `Link`, `FileDrop`, `FileDialog` |
| Lists | `ListBox`, `VirtualList`, `Tree`, `Table`, `Reorder` |
| Text and display | `Text`, `RichText`, `Icon`, `Picture`, `Divider`, `Progress`, `Spinner`, `Badge`, `Breadcrumb` |
| Containers | `Scroll`, `ScrollBar`, `Pages`, `Tabs`, `Split`, `Resizable`, `Collapse`, `Accordion`, `Group`, `Toolbar`, `Zoom`, `Enabled`, and the decoration `Box` |
| Popups | `Popover`, `Dialog`, `Drawer`, `Tooltip`, `Toast`, `Menu`, `MenuBar` |
| Plots | `Plot`, `ColorBar`, `Sparkline`, `Pie` |
| Layouts | `Row`, `Column`, `Flex`, `Stack`, `Grid`, `Tracks`, `Wrap`, `Dock`, `Masonry`, `Radial`, `Inset`, `Place`, `Aspect`, `Limit` |

## Starting an app

`zane new` creates a project from the template [`templates/app`](templates/app), a window with a button that counts clicks:

```sh
zane new https://github.com/zane-lang/tessera hello
cd hello
zane run
```

The project has two GitHub Actions workflows, **Release minor** and **Release major**, which build the app for Linux, macOS and Windows and publish it as a GitHub release.

Before `zane run`, install what the app needs. If its compiler is not installed, `zane new` prints the command that installs it. On Linux, the app also links the X11 development files, which [Building and testing](#building-and-testing) installs.

## Running an app in a window

An app is a widget: a value type with a `size` method and a `draw` method. `desktop$Desktop` runs it as the main widget of a window:

```zane
package hello;

import std.core$;
import tessera.desktop$;
import tessera.gui$;

type Hello = struct {
	solo Toggle[DefaultStyle];
}

Hello(solo Toggle[DefaultStyle]) => init{ solo; }

Size size(this Hello, c Constraints) => c:fill();

Drawn draw(this Hello, size Size, input Input) mut {
	free Constraints = Constraints.loose(size);
	place Rect = Rect(Point(20, 20), this.solo:size(free));
	d Drawn();
	d!rect(Rect(0, 0, size), Color.rgb(24, 26, 32));
	d!add(place, this.solo!draw(place:size(), input:within(place)));
	return d;
}

Unit?@primitives$String main(desktop Desktop) {
	ran Unit = desktop!run(Hello(Toggle(true)), "Hello") ? reason {
		abort @primitives$String(reason);
	}
	return ran;
}
```

The runner calls `draw` with the window's size. It never calls `size`, which a parent calls when another widget holds the app ([Using an app as a widget](#using-an-app-as-a-widget)).

The imports name tessera by the key that the program's `zane.coda` gives it.

### A program that computes on the GPU or reads files

A widget is a value, so it cannot hold a capability such as the GPU. A program that needs one while its window is open keeps it in a reference type, beside its widgets. That type needs only a `draw`. `main` takes the `Windows` and makes a `Running` of it:

```zane
package heat;

import std.core$;
import std.gpu$;
import tessera.desktop$;
import tessera.gui$;

type World = #struct {
	_gpu &Gpu;
	_warmth List[F32];
	_cooler Button[DefaultStyle];
}

World(gpu &Gpu) => init{
	_gpu = gpu;
	_warmth = List.fill(64, F32(i Int) => F32.round(Float(i) / 64.0));
	_cooler = Button("Cooler");
}

Drawn draw(this World, size Size, input Input) mut {
	d Drawn();
	d!rect(Rect(0, 0, size), Color.rgb(24, 26, 32));
	place Rect = Rect(Point(8, 8), this._cooler:size(Constraints.loose(size)));
	d!add(place, this._cooler!draw(place:size(), input:within(place)));
	if(this._cooler.clicked) {
		this._warmth = this._gpu!map(this._warmth, F32(warmth F32) => warmth * 0.8);
	}
	loop(this._warmth:size()) {
		(i);
		d!rect(Rect(Px(Float(i * 4)), 60, 4, 60), Color(Float(this._warmth[i]), 0.3, 0.2, 1.0));
	}
	return d;
}

Unit?@primitives$String main(windows Windows, gpu Gpu) {
	gpu!start() ? reason {
		abort @primitives$String(reason);
	}
	running Running[World] = Running(World(gpu), windows);
	ran Unit = running!run("Heat", Size(256, 120)) ? reason {
		abort @primitives$String(reason);
	}
	return ran;
}
```

The `draw` of such a type may change its widgets before it draws them, for example to give them new data. The widgets inside it stay values, so every container can hold them.

## Running an app in Cambrian

[Cambrian](https://github.com/TheLazyCat00/cambrian) is a browser whose apps are WebAssembly components. The package `cambrian` runs a widget as such an app. Its one parameter is the widget's type, which needs a constructor without parameters. The app is a plugin package in `bin/`, and it only exports the library:

```zane
package web;

import hello;

export tessera.cambrian[hello$Hello];
```

`zane build web` writes the app to `out/wasm/web.wasm`. The package runs on WebAssembly alone, so `zane` chooses that target without a `--target`.

The same widget also runs in a window, from a program of its own in `bin/`. Cambrian shows the widget with its own boxes, texts, buttons and text fields, and draws the other shapes on a canvas.

> [!WARNING]
> This package is an experiment. It needs a compiler built from the branch `claude/jolly-edison-082771` of [`zane-lang/compiler`](https://github.com/zane-lang/compiler), and the branch of the same name of Cambrian. [Its log](docs/experiments/cambrian/README.md) describes the build and what does not work yet.

## Supported systems

The desktop runner works on Linux with X11 and on macOS, both on x86-64 and ARM64, and on Windows on x86-64.

## Rendering images and videos

`desktop!render(widget, size, scale)` draws the first frame of a widget into `gui$Pixels` without a window, and `pixels:png()` encodes them. tessera itself writes no files. The program does, with the `Filesystem` that its `main` receives:

```zane
Unit?@primitives$String main(desktop Desktop, files Filesystem) {
	image Pixels = desktop!render(Hello(Toggle(true)), Size(320, 160), 2.0) ? reason {
		abort @primitives$String(reason);
	}
	files!write("hello.png", image:png()) ? error {
		abort @primitives$String(String(error));
	}
	return Unit();
}
```

A `video$VideoWriter` saves a widget as a WebM video. `main` hands it the `Filesystem`, so the program still shows that it writes files. This program needs the import `tessera.video$` beside the others:

```zane
Unit?@primitives$String main(desktop Desktop, files Filesystem) {
	writer VideoWriter(desktop, files);
	writer!save("hello.webm", Hello(Toggle(true)), Size(320, 160), 2.0, 60.0, 5.0) ? reason {
		abort @primitives$String(reason);
	}
	return Unit();
}
```

The numbers after the size are the scale, the frames for each second and the length in seconds. The frames come at even times, however long the program takes to draw them.

A program that scripts the user's input draws the frames itself. A `Recording` returns one drawing after another, and an `Encoder` turns their images into a video. This body of `main` saves two seconds, and the user clicks the toggle at the start of the second half:

```zane
recording Recording[Hello] = Recording(Hello(Toggle(true)), Size(320, 160), 60.0);
encoder Encoder = Encoder.sized(640, 320, 60.0) ? reason {
	abort @primitives$String(reason);
}
click Click(Point(30, 30), MouseButton.left);
loop(120) {
	(i);
	events List[Event] = List(Event);
	if(i == 61) {
		events = List([Event.motion(click.at), Event.press(click), Event.release(click)]);
	}
	frame Pixels = desktop!render(recording!next(events), recording.size, 2.0) ? reason {
		abort @primitives$String(reason);
	}
	encoder!add(frame) ? reason {
		abort @primitives$String(reason);
	}
}
video String = encoder!finish() ? reason {
	abort @primitives$String(reason);
}
files!write("click.webm", video) ? error {
	abort @primitives$String(String(error));
}
return Unit();
```

Rendering needs a GPU driver but no display. A program without a GPU makes one `gui$CpuRenderer`, loads its images and fonts into it, and renders the same drawings with `renderer:render(recording!next(), size, scale)`. [`docs/design.md`](docs/design.md#63-images-and-videos) explains which step needs which capability.

## Using an app as a widget

A program holds an app in a field and draws it as every other widget. In this example, `Notebook` holds the app `TaskList` between a text field and a button. `name`, `tasks` and `save` are the rectangles that `Notebook` gives them:

```zane
d!add(name, this.name!draw(name:size(), rest:within(name)));
d!add(tasks, this.tasks!draw(tasks:size(), rest:within(tasks)));
d!add(save, this.save!draw(save:size(), rest:within(save)));
```

An app with several controls moves the keyboard focus between them when the user presses Tab. Inside another widget, the parent moves the focus for all controls, so that Tab leaves the app after its last control. The app offers two methods for this: `stops` returns whether each of its controls has the focus, and `focus(n)` gives the focus to control number `n`, or to no control when `n` is outside `stops`. The parent adds the app's stops to its own, and passes on an input without Tab:

```zane
List[Bool] stops(this Notebook) =>
	List([this.name.focused]) + this.tasks:stops() + List([this.save.focused]);

Unit focus(this Notebook, stop Int) mut {
	inner Int = this.tasks:stops():size();
	this.name.focused = stop == 1;
	this.tasks!focus(stop - 1);
	this.save.focused = stop == inner + 2;
	return Unit();
}

// At the start of `draw`:
this!focus(input:tab(this:stops()));
rest Input = input:withoutTab();
```

[`test/gui/nested.zn`](test/gui/nested.zn) holds the whole example. `Notebook` offers `stops` and `focus` itself, so another widget can hold it in the same way.

## Styling widgets

A style is a value whose type declares what the widget draws with. `gui$Button[S ButtonStyle]` holds one, and so do `gui$Toggle` and `gui$TextField`. A widget built without a style takes `gui$DefaultStyle`, so the type of `gui$Button("Play")` is `gui$Button[gui$DefaultStyle]`.

`gui$DefaultStyle` draws from a `gui$Theme`, so a program changes the colours of the default look with a theme of its own:

```zane
light DefaultStyle(Theme.light);
play Button[DefaultStyle] = Button("Play", light);
play.style = DefaultStyle(Theme.dark);     // a program may change it while it runs
```

A program changes more than the theme with a type of its own, which declares the methods of the kind `gui$ButtonStyle` and may call `DefaultStyle` for the parts it keeps:

```zane
type Danger = struct {
	base DefaultStyle;
}

Danger() => init{ base = DefaultStyle(); }

TextRun text(this Danger, text String, width Px) => this.base:text(text, width);
Color ink(this Danger, state State) => this.base:ink(state);
Color buttonInk(this Danger, state State) => this.base:buttonInk(state);

Box button(this Danger, state State) {
	box Box = this.base:button(state);
	box.fill = Paint(Color.rgb(200, 40, 40));
	return box;
}

delete Button[Danger] = Button("Delete", Danger());
```

## Drawing plots

`plot$Plot` is a widget that draws a list of series. The constructor of a series names where its data comes from: `Series.points` and `Series.samples` draw the values of a dataset, and `Series.function` draws the graph of a function. The example needs the import `tessera.plot$` beside those of the app above.

```zane
measured Series = Series.points(times, heights):named("measured"):scattered();
model Series = Series.function(Float(t Float) => 20.0 - 4.905 * t * t):named("model");
fall Plot[ChartStyle] = Plot([measured, model]);
fall.title = String("A falling ball");
fall.x.title = String("time (s)");
fall.y.title = String("height (m)");
```

A program draws the plot as every other widget, with `d!add(place, fall!draw(place:size(), input:within(place)))`. A drag moves the view, the wheel zooms, and a double-click shows all the data. `Plot.function(f, range)` makes a plot of one function, and `fall:png(size, scale)` gives the bytes of a PNG file. The app `charts` shows more plots, and [`docs/widgets.md`](docs/widgets.md#7-tessera-plots) lists the kinds of series, the axes and the interactions.

## Building and testing

tessera builds with the [`zane`](https://github.com/zane-lang/zane) command; [`.github/workflows/test.yml`](.github/workflows/test.yml) shows how CI installs it. The `zane-version` row of `zane.coda` pins the compiler, and `zane` fetches the standard library:

```sh
zane toolchain install "$(awk '$1 == "zane-version" { print $2 }' zane.coda)"
zane test
```

On Linux, a program that uses `desktop` needs the X11 development files, `test/desktop`, `test/embedded` and `test/video` need a Vulkan driver, and `test/embedded` needs an X11 display, which `xvfb-run zane test` gives it on a machine without one. On Debian and Ubuntu:

```sh
sudo apt-get install libx11-dev libxcursor-dev libxrandr-dev libxext-dev mesa-vulkan-drivers xvfb dbus
```

A build for another architecture needs that architecture's X11 files, and a C compiler that finds them in `ZANE_CC`.

[`templates/app`](templates/app) is a project of its own whose manifest names this checkout as `../..`, so `zane build` in that directory builds the template with tessera's current code. When a change here moves `std` or the compiler to another version, change the template's `zane.coda` and `zane-lock.coda` too, because tessera and the template must use the same version.

The test package `test/desktop` draws scenes on the GPU and compares them with the CPU renderer's pixels. The test package `test/embedded` embeds views in the windows of an X11 host that it plays, so it runs on Linux alone. The test package `test/layout` checks the rectangles the layouts compute. The test package `test/gui` draws scenes with the CPU renderer and compares each image with a PNG file in `test/gui/golden/`. The test package `test/plot` does the same for plots, with the images in `test/plot/golden/`, and checks their ticks, statistics and interactions. A check fails when a channel of any pixel differs by more than 2. A failing check writes the image it drew as `NAME.actual.png` beside the golden image. When the golden image is missing, the check writes it from the run and fails, so a person looks at every new image before it becomes the reference. The test package `test/video` records widgets and encodes short videos. The test package `test/examples` draws each page of the apps `widgets`, `layouts` and `charts`, and uses some of their controls. It compares no images.

## Releasing

Open **Actions → Release minor → Run workflow** and choose `main`. The workflow works out the next tag, such as `v0.10` after `v0.9`, tests tessera on Linux, macOS and Windows and packs its objects for five targets. It then adds a commit with their checksums, in `zane-artifacts.coda`, to `main`, and publishes the release with that commit tagged. **Release major** does the same for the next major, once you type its tag, such as `v1.0`, to confirm. Do not make a tag by hand: it has no prebuilt objects, and nothing checks its version. [`project-releases.md`](https://github.com/zane-lang/zane/blob/main/docs/project-releases.md) describes each step and the recovery from a failed run.

`zane` links the objects of a release into a project that pins the same compiler as the release, and compiles tessera from source for any other project. So a release of tessera pins the compiler of the `std` release it depends on.

## Writing a widget

A widget with state is a value `struct` with a `size` method and a `draw` method, and a widget without state may be a plain function:

```zane
type Knob = struct {
    value Float;
    _dragging Bool;
}

gui$Size size(this Knob, c gui$Constraints) => c:fit(gui$Size(48, 48));

gui$Drawn draw(this Knob, size gui$Size, input gui$Input) mut {
    d gui$Drawn();
    d!circle(...);
    d!arc(this.value, ...);
    return d;
}
```

Host-format libraries, such as [`clap`](https://github.com/zane-lang/clap), run a tessera widget as the UI of a plugin.

## License

tessera's own code is under the [MIT No Attribution](LICENSE) license, so a program may include it without a notice. These components keep licenses of their own, and whoever distributes a program that contains one follows that license:

| Component | Where | License |
| --- | --- | --- |
| [Inter](https://github.com/rsms/inter), the standard font | `lib/gui/vendor/inter.h`, `test/gui/fonts/` | [SIL Open Font License 1.1](lib/gui/vendor/inter-LICENSE.txt) |
| [stb](https://github.com/nothings/stb) | `lib/gui/vendor/stb_*.h`, `lib/cambrian/vendor/stb_truetype.h` | Public domain or MIT, at the user's choice; each file ends with the text |
| [libvpx](https://github.com/webmproject/libvpx) | `lib/video/vendor/libvpx/` | [BSD 3-Clause](lib/video/vendor/libvpx/LICENSE), with a [patent grant](lib/video/vendor/libvpx/PATENTS) |
| [wgpu-native](https://github.com/gfx-rs/wgpu-native) | The prebuilt libraries of a `native-N` release, `lib/desktop/vendor/webgpu/wgpu.h` | [MIT](native/licenses/wgpu-native-LICENSE.MIT.txt) or [Apache 2.0](native/licenses/wgpu-native-LICENSE.APACHE.txt), at the user's choice |
| [webgpu-headers](https://github.com/webgpu-native/webgpu-headers) | `lib/desktop/vendor/webgpu/webgpu.h` | [BSD 3-Clause](lib/desktop/vendor/webgpu/webgpu-headers-LICENSE.txt) |
| [pugl](https://github.com/lv2/pugl) | The prebuilt libraries of a `native-N` release, `lib/desktop/vendor/pugl/` | [ISC](native/licenses/pugl-COPYING.txt), with a second [copyright notice](native/licenses/pugl-NOTICE.txt) |
