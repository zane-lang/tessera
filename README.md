# tessera

tessera is a widget-based, immediate-mode GUI library for [Zane](https://github.com/zane-lang). Users define every widget, layouts included, and one app type runs both as a desktop program and as a plugin that a host loads.

The repository holds two library packages:

| Package | Contents |
| --- | --- |
| `gui` | The widget protocol: `gui$Drawn`, `gui$Input`, `gui$Constraints`, the length type `gui$Px`, the drawing primitives, the text API, the renderers and the desktop runner |
| `layout` | Optional layout helpers, such as `layout$Row`, that turn measured sizes into rectangles; `gui` never depends on them |

tessera is in the design stage: the repository holds its design and no code yet. [`docs/design.md`](docs/design.md) records the design, the decisions behind it and the order of implementation.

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
