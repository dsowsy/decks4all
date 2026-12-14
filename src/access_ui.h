/* decks4all -- SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef OD2_ACCESS_UI_H
#define OD2_ACCESS_UI_H

enum { ACCESS_REPEAT_NORMAL, ACCESS_REPEAT_SLOW, ACCESS_REPEAT_OFF };
enum { ACCESS_LAYER_HOLD, ACCESS_LAYER_ONESHOT, ACCESS_LAYER_LATCHED };
/* Layout rows appended after NLAYOUTROWS. */
enum { ACCESS_LAYOUT_ROWS = 9 };
extern int g_access_readable, g_access_toast_ms, g_access_repeat, g_access_layer_mode;

/* Runtime input state supplied by main.c. */
extern int g_single_stick, g_stick_focus, g_fine_scrub, g_active_layer;

/* Optional standalone Quit row follows the legacy settings rows. */
int ui_settings_rows(void);

void ui_mapping_open(void);
void ui_mapping_press(int canonical_button);
/* Call only on new physical edges, before dispatch. Returns true if consumed. */
int  ui_mapping_capture(int keyboard, int code);
/* True during modal steps: navigation repeat should not confirm an edit. */
int  ui_mapping_capturing(void);
void ui_mapping_cancel_capture(void);

#endif
