#ifndef HEADER_GUI_DRIVES_H
#define HEADER_GUI_DRIVES_H

/* The drives Windows has, and the Drive dropdown. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <windows.h>

#include "drivelist.h"

/* Every disk with media, by disk number; or, after drives_set_fake(), the
 * drives in that file.
 */
size_t drives_enumerate(struct drive *out, size_t max);

/* --fake-drives <file>; NULL goes back to the real drives. */
void drives_set_fake(const wchar_t *path);

/* Whether folder is on disk, following mount points and subst drives to
 * the volume that holds it.
 */
bool folder_on_disk(const wchar_t *folder, int disk);

/* Whether the volume at letter: lies on disk. */
bool drives_letter_on(wchar_t letter, int disk);

/* Fills the dropdown with the drives listed, each with its tag from the
 * history, and selects keep's drive if it's still there; with no keep,
 * the first enabled one. map[i] is the index in d of item i. Returns the
 * item selected, or -1.
 */
int drives_fill(HWND drop, const struct drive *d, size_t n, bool show_all,
	const struct drive *keep, int64_t now, int *map);

#endif	/* HEADER_GUI_DRIVES_H */
