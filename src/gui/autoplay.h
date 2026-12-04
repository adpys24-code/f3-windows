#ifndef HEADER_GUI_AUTOPLAY_H
#define HEADER_GUI_AUTOPLAY_H

/* Explorer's prompts for the drive under test, during a run (A§During a
 * run): its "format the disk" prompt is closed and AutoPlay cancelled.
 * No Windows setting is changed.
 */

#include <stdbool.h>
#include <windows.h>

/* From now on, for the volumes on disk; hwnd is the app's window. */
void autoplay_begin(HWND hwnd, int disk);
void autoplay_end(void);

/* Explorer asks the window in front with a "QueryCancelAutoPlay"
 * message: true when msg is that, with *result the answer.
 */
bool autoplay_message(UINT msg, WPARAM wp, LRESULT *result);

/* Each text of dialog w, to fn until it returns true: -1 then, else the
 * number of texts read.
 */
int autoplay_dialog_texts(HWND w, bool (*fn)(const wchar_t *text,
	void *ctx), void *ctx);

#endif	/* HEADER_GUI_AUTOPLAY_H */
