# Suspected defects in pugl

A review of tessera's pull request [#10](https://github.com/zane-lang/tessera/pull/10) by CodeRabbit listed these places in pugl, at the commit that [`native/pins.sh`](../../../../native/pins.sh) names. They are suspected defects: the cause could also be in tessera. Nobody working on tessera has reported them to pugl. The maintainer plans to report the list in one go, much later.

This is a running list: whoever suspects another defect in pugl adds it here, with how they reproduced it, or under "Not changed" when nobody has.

A change to `lib/desktop/native/view.c`, `window.c` or `embedded.c` that calls more of pugl can make an entry under "Not changed" matter.

## Changed by `tessera.patch`

Small C programs reproduced these four with pugl alone, not with a whole tessera app. They use the backend, the view hints and the compiler flags that tessera uses. Each one ran with the original files and with the patched ones. Nobody has run the Windows programs on Windows itself.

### Type of a drag's format list

- **Where:** `src/x11.c`, `getAtomProperty`, which `translateClientMessage` calls for the message `XdndEnter`.
- **What goes wrong:** `getAtomProperty` does not compare the property's type and format with the ones it expects. When another X11 client's list has 8-bit elements, `setClipboardFormats` reads past its end.
- **Reproduced:** a second X11 client under Xvfb set such a list and sent `XdndEnter`. AddressSanitizer reported a heap buffer overflow, and none with the patch.
- **Could tessera be the cause?** Probably not. tessera does not set `PUGL_ACCEPT_DROP` and calls neither `puglRegisterDropType` nor `puglAcceptOffer`. pugl announces drag and drop for every X11 view, and handles the message before it calls tessera.

### Empty format list

- **Where:** `src/x11.c`, `setClipboardFormats`.
- **What goes wrong:** for a list without formats, the function calls `realloc` with the size 0. glibc then frees the array and returns null, and the board keeps the old pointer. The next call frees it again.
- **Reproduced:** a second X11 client under Xvfb sent `XdndEnter` with four formats, and then without any. AddressSanitizer reported a double free, and none with the patch.
- **Could tessera be the cause?** Probably not, for the same reasons.

### Characters past U+FFFF on Windows

- **Where:** `src/win.c`, `initCharEvent` and `puglDecodeUTF16`.
- **What goes wrong:** Windows sends such a character as two `WM_CHAR` messages with one UTF-16 unit each. `initCharEvent` reads both units from one message, and `puglDecodeUTF16` reads the first unit twice. The view gets two wrong characters.
- **Reproduced:** under Wine, a program posted the two messages of U+1F600. pugl reported U+FFFD and U+DE00, and U+1F600 with the patch. No keyboard or input method took part.
- **Could tessera be the cause?** Probably not. pugl documents `character` as a Unicode character code. tessera defines `UNICODE` and `_UNICODE`, as pugl's own build does for a Unicode build.

### Mouse capture on Windows

- **Where:** `src/win.c`, `initMouseEvent`.
- **What goes wrong:** the release of any button gives up the mouse capture, also while the user holds another button. A drag that then leaves the window loses its remaining events.
- **Reproduced:** under Wine, a program sent the messages for left down, right down and right up. The window had lost the capture, and kept it with the patch. The program set the key state itself and moved no real mouse.
- **Could tessera be the cause?** Probably not. pugl's interface has no call for the capture, so tessera cannot change it. pugl may intend this behaviour, since its documentation does not describe it.

## Avoided in tessera's own code

These matter for a view embedded in a host's window. tessera's C code avoids them, so the vendored files stay as they are.

### Window class of another plugin on Windows

- **Where:** `src/win.c`, `puglWinCreateWindow`.
- **What goes wrong:** `puglRegisterWindowClass` registers the class for the DLL that holds pugl, but `CreateWindowEx` gets no module. When two plugins of a process use one class name, a window of the first can run the window procedure of the second.
- **Reproduced:** under Wine 9.0, a program loaded two DLLs with a copy of pugl each and one class name. It opened a view from the first, from the second, and from the first again. The last view ran the second DLL's window procedure. With a name of its own per DLL, each view ran its own. Nobody has run the program on Windows itself.
- **In tessera:** `tessera_view_connect` puts an address of the loaded file into the class name of an embedded view.
- **Could tessera be the cause?** Partly. pugl's documentation requires a class name that differs from any other application's, and every plugin with tessera would have the same one.

### Events of a destroyed window on X11

- **Where:** `src/x11.c`, `getCurrentConfiguration`, which the events `MapNotify` and `VisibilityNotify` reach.
- **What goes wrong:** when the host has destroyed the parent window, `XGetWindowAttributes` fails with `BadWindow` for an event that waited in the queue. Xlib's default error handler then ends the process.
- **Reproduced:** the test package `test/embedded` destroys a parent window before it closes the view. The process ended in `_XDefaultError`, called from `getCurrentConfiguration`.
- **In tessera:** `embedded.c` ignores errors on the view's own connection while pugl runs.
- **Could tessera be the cause?** Probably not, but a host that closes the view first never reaches it.

### Embedded views on macOS

Found by reading pugl's `src/mac.m` at the commit that `native/pins.sh` names. Nobody has reproduced these.

- `puglHide` and `puglShow` change only a window of pugl's own, so they do not hide or show an embedded view. `embedded.c` sends `setHidden:` to the view.
- `puglRealize` gives the draw view of an embedded view no size. `embedded.c` sets the size after it opens the view.
- pugl reports a new size or scale only when the view next draws. `embedded.c` asks for a redraw until the report arrives.
- Two plugins with a copy of pugl each define Objective-C classes with the same names, such as `PuglWrapperView` and tessera's own `TesseraMetalView`. The Objective-C runtime then logs a warning. Each copy should still use its own classes, because the compiled code refers to them directly.

### Clipboard and dropped files

Found by reading pugl's source when tessera began to copy, paste and take dropped files. Nobody has reproduced them.

- **Where:** `src/win.c`, `puglSetClipboard`. **What goes wrong:** the text on the clipboard has no terminator, and `SetClipboardData` runs without `EmptyClipboard`, so another program may paste the richer format that a third program copied before. **In tessera:** the patch converts the terminator and empties the clipboard first.
- **Where:** `src/win.c`, the message `WM_DROPFILES`. **What goes wrong:** the list of URIs grows by the count of UTF-16 units, but holds UTF-8, so a URI with a character outside ASCII loses its end. **In tessera:** the patch counts the bytes.
- **Where:** `src/x11.c`, `retrieveSelection`. **What goes wrong:** a transfer without usable data counts as a success and leaves the data of the transfer before. **In tessera:** the patch reports empty data, and tessera then adds no event.

## Not changed

CodeRabbit reported these from reading the code. Nobody has reproduced them. The last column names why tessera's window does not reach them, or why the effect is small.

| Where | Suspected defect | In tessera |
|---|---|---|
| `common.c`, `puglNewWorld`, `puglNewView` | A failure leaks what the function allocated before it | Reached without an X11 display: one small string leaks, for an embedded view at each attempt to open |
| `common.c`, `puglFreeView` | The view's strings are free before the `PUGL_UNREALIZE` event | The event function reads no view string |
| `common.c`, getters for position and size | They ignore the current hints before the first configure event | tessera sets `PUGL_DEFAULT_SIZE` before the view is real, and `PUGL_CURRENT_SIZE` after |
| `common.c`, setters for position and size | They return a failure for a valid hint before the view is real | tessera sets `PUGL_CURRENT_SIZE` only after the view is real |
| `internal.c`, `puglSetBlob` | A failed allocation leaves a pointer to freed memory | Reached only when an allocation fails, where tessera's own code aborts too |
| `internal.c`, `puglSetBlob` | Clearing the data leaks it | tessera passes no null data |
| `internal.c`, reset of the position hint | The hint becomes (0, 0) instead of unset | tessera sets no position hint and does not call `puglReconfigure`; the default of an embedded view is (0, 0) as well |
| `internal.c`, blank callback | An error from the event function leaves the backend entered | The event function always returns success |
| `win.c`, `initKeyEvent` | The view and root coordinates of a key event are swapped | tessera reads no coordinates of a key event |
| `win.c`, aspect ratio | The height comes from a multiplication instead of a division | tessera sets no aspect hint |
| `x11.c`, `puglInitViewInternals`, `appendClipboardFormat` | They use an allocation without a check | Reached only when a small allocation fails, where tessera's own code aborts too |
| `x11.c`, `puglFreeViewInternals` | The world keeps the timers of a freed view | tessera starts no timer on X11 |
| `x11.c`, `puglStartTimer` | A failed allocation leaves the timer count too high | tessera starts no timer on X11 |
| `x11.c`, reading a selection | It cannot receive a text in several parts (`INCR`), which programs use for a large one | Such a paste brings no text |
| `x11.c`, `handleViewEvent` | The check for a repeated key can drop another key's press | tessera leaves `PUGL_IGNORE_KEY_REPEAT` off |
| `x11.c`, `puglSetClipboard` | A null type does not become `text/plain` | tessera passes the type |
