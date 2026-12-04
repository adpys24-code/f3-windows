#ifndef HEADER_GUI_ACTIONS_H
#define HEADER_GUI_ACTIONS_H

#include <wchar.h>

/* The app's five actions, in the order of the Action dropdown. */
enum action {
	ACT_CHECK,	/* Check capacity: f3probe */
	ACT_FILL,	/* Fill and verify: f3write, then f3read */
	ACT_SPEED,	/* Speed test: f3speed */
	ACT_FIX,	/* Fix capacity: f3fix, then format */
	ACT_BREW,	/* Block test: f3brew */
	ACT_COUNT
};

/* Short names, as saved in settings.ini and history.tsv. */
static inline const char *action_id(enum action a)
{
	static const char *const ids[ACT_COUNT] = {
		"check", "fill", "speed", "fix", "brew",
	};
	return (unsigned int)a < ACT_COUNT ? ids[a] : "";
}

/* Names, as in the Action dropdown. */
static inline const wchar_t *action_name(enum action a)
{
	static const wchar_t *const names[ACT_COUNT] = {
		L"Check capacity", L"Fill and verify", L"Speed test",
		L"Fix capacity", L"Block test",
	};
	return (unsigned int)a < ACT_COUNT ? names[a] : L"";
}

#endif	/* HEADER_GUI_ACTIONS_H */
