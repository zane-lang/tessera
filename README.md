# tessera

tessera is a widget-based, immediate-mode GUI library for [Zane](https://github.com/zane-lang). Users define every widget, layouts included, and one app type runs both as a desktop program and as a plugin that a host loads.

The design divides the library into two packages:

| Package | Contents |
| --- | --- |
| `gui` | The widget protocol: `gui$Drawn`, `gui$Input`, `gui$Constraints`, the length type `gui$Px`, the drawing primitives, the text API, the renderers and the desktop runner |
| `layout` | Optional layout helpers, such as `layout$Row`, that turn measured sizes into rectangles; `gui` never depends on them |

[`docs/design.md`](docs/design.md) records the design, the decisions behind it and the order of implementation. The repository builds steps 1, 2, 4 and 5 of the design's §10: the `gui` package holds the geometry types, the draw list `gui$Drawn` with its drawing primitives, the CPU renderer `gui$CpuRenderer`, which draws a `gui$Drawn` into pixels that golden-image tests compare, `gui$Constraints`, `gui$Input`, text layout with `gui$TextRun` and `gui$standardFont`, and the widgets `gui$Knob`, `gui$Button`, `gui$Toggle` and `gui$TextField`. The `layout` package holds `layout$Row`, `layout$Column`, `layout$Flex`, `layout$Stack` and `layout$Grid`. The desktop runner arrives in step 3.

## Building and testing

tessera builds with the [`zane`](https://github.com/zane-lang/zane) command; [`.github/workflows/test.yml`](.github/workflows/test.yml) shows how CI installs it. The `zane-version` row of `zane.coda` pins the compiler, and `zane` fetches the standard library from source:

```sh
zane toolchain install "$(awk '$1 == "zane-version" { print $2 }' zane.coda)"
zane test
```

The test package `test/layout` checks the rectangles the layouts compute. The test package `test/gui` draws scenes with the CPU renderer and compares each image with a PNG file in `test/gui/golden/`. A check fails when a channel of any pixel differs by more than 2. A failing check writes the image it drew as `NAME.actual.png` beside the golden image. When the golden image is missing, the check writes it from the run and fails, so a person looks at every new image before it becomes the reference.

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

Host-format libraries, such as [`clap`](https://github.com/zane-lang/clap), run a tessera app inside a plugin host.

## License

tessera's own code is under the [MIT No Attribution](LICENSE) license, so a program may include it without a notice. These components keep licenses of their own, and whoever distributes a program that contains one follows that license:

| Component | Where | License |
| --- | --- | --- |
| [Inter](https://github.com/rsms/inter), the standard font | `lib/gui/vendor/inter.h`, `test/gui/fonts/` | [SIL Open Font License 1.1](lib/gui/vendor/inter-LICENSE.txt) |
| [stb](https://github.com/nothings/stb) | `lib/gui/vendor/stb_*.h` | Public domain or MIT, at the user's choice; each file ends with the text |
| [wgpu-native](https://github.com/gfx-rs/wgpu-native) | The prebuilt libraries of a `native-N` release | [MIT](native/licenses/wgpu-native-LICENSE.MIT.txt) or [Apache 2.0](native/licenses/wgpu-native-LICENSE.APACHE.txt), at the user's choice |
| [pugl](https://github.com/lv2/pugl) | The prebuilt libraries of a `native-N` release | [ISC](native/licenses/pugl-COPYING.txt), with a second [copyright notice](native/licenses/pugl-NOTICE.txt) |
