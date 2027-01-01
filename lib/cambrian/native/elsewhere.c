/* The page for every target but WebAssembly, where no Cambrian runs. It shows
   nothing. `zane check` and a release compile the package for those targets too. */
#ifndef __wasm__
#include "../cambrian.h"

struct tessera_page { int unused; };
tessera_page tessera_cambrian;

void tessera_cambrian_start(tessera_page *page, zane_bytes font) { (void)page, (void)font; }
bool tessera_cambrian_frame(tessera_page *page, zane_span entries, zane_bytes texts) {
	(void)page, (void)entries, (void)texts;
	return false;
}
void tessera_cambrian_show(tessera_page *page, int32_t cursor) { (void)page, (void)cursor; }
#endif
