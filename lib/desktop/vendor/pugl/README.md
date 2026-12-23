# pugl

`include/` and `src/` hold the files of [pugl](https://github.com/lv2/pugl) that `desktop` compiles on Linux and Windows, at the commit that [`native/pins.sh`](../../../../native/pins.sh) names. [`tessera.patch`](tessera.patch) lists tessera's changes to them. Each one works around a suspected defect that a running window can reach:

- **`x11.c`, type of a list:** another X11 client offers a drag whose list of formats has 8-bit elements. pugl read past the end of the list.
- **`x11.c`, empty list:** another X11 client offers a drag with no formats after one with formats. pugl freed its arrays twice.
- **`win.c`, characters past U+FFFF:** Windows sends such a character, for example an emoji, as two messages. pugl reported two wrong characters.
- **`win.c`, mouse capture:** the user releases one of two pressed mouse buttons. pugl gave up the capture, so a drag outside the window ended without its release.
- **`win.c`, dropped files:** the user drops a file whose path has a character outside ASCII. pugl counted characters as bytes, so it cut the end of the path off.
- **`win.c`, copied text:** pugl left out the 0 that ends the text, and kept the other formats of the program that copied before.
- **`x11.c`, large paste:** another program sends a text in several parts, which pugl does not support. pugl reported the text of the paste before.

[`ISSUES.md`](ISSUES.md) describes how each one was reproduced, and lists the suspected defects that tessera leaves alone.

To move to another commit, copy the files from it and run `git apply --directory=lib/desktop/vendor/pugl lib/desktop/vendor/pugl/tessera.patch` in tessera's root. Drop a change that pugl has made itself.
