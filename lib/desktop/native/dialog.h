/* The system's dialog for opening or saving a file. It runs beside the frames
   of a view: `tessera_dialog_new` returns at once, and the view polls for the
   answer (`tessera_view_poll`). */
#ifndef TESSERA_DIALOG_H
#define TESSERA_DIALOG_H

#include <stdbool.h>
#include <stddef.h>

#include <pugl/pugl.h>

/* The numbers of `FileAction` in the package `gui`. */
enum { OPEN_FILE = 1, OPEN_FILES, OPEN_FOLDER, SAVE_FILE };

/* A question whose texts end with a 0 byte. `filters` holds one line for each
   type of file: its name, and then each ending after a tab. */
typedef struct tessera_query {
  int action;
  char *title, *name, *folder, *filters;
} tessera_query;

/* The URIs of the picked files, one per line, or the reason why the system
   showed no dialog when `failed`. The receiver releases `text`. */
typedef struct tessera_answer {
  char *text;
  bool failed;
} tessera_answer;

typedef struct tessera_dialog tessera_dialog;

/* Shows a dialog over the window of `view`. */
tessera_dialog *tessera_dialog_new(PuglWorld *world, PuglView *view, const tessera_query *query);

/* Returns whether the dialog is done, with its answer in `answer`. */
bool tessera_dialog_poll(tessera_dialog *dialog, tessera_answer *answer);

/* Closes the dialog when it is still open, and releases it. */
void tessera_dialog_free(tessera_dialog *dialog);
#endif
