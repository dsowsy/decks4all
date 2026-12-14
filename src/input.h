/* decks4all -- Copyright (C) 2026 Kim Schultz (@kimschultz.jpg, kimschultz.com.br)
 * SPDX-License-Identifier: GPL-3.0-or-later -- see LICENSE */
#ifndef OD2_INPUT_H
#define OD2_INPUT_H

#include "od2.h"

typedef enum {
    IC_DECK, IC_BROWSE, IC_SETTINGS, IC_MAPPING, IC_AUDIO, IC_CREDITS,
    IC_GAIN, IC_STEMS, IC_LAYOUT, IC_EDITOR, IC_LINK, IC_DVS, IC_COUNT
} InputContext;

/* Menu actions encode what the legacy handler did, not the physical binding. */
#define IA_UI(layer, button) (1 + (layer) * B_COUNT + (button))
#define IA_EDITOR_HOT_CLEAR IA_UI(LAYER_START, B_L3)
enum {
    IA_FOCUS = 256, IA_SCRUB, IA_SELECT_LAYER, IA_START_LAYER, IA_QUIT,
    IA_JOG_LEFT, IA_JOG_RIGHT, IA_TEMPO_DOWN, IA_TEMPO_UP, IA_VOL_DOWN,
    IA_VOL_UP, IA_FX_DOWN, IA_FX_UP, IA_SEEK_BACK, IA_SEEK_FWD,
    IA_FX_LOCK_UP, IA_FX_LOCK_DOWN, IA_BACKSPIN, IA_COUNT
};

/* Without a keyboard override for an action, legacy keys follow the current
 * pad slots. Assigning or clearing that action on the keyboard opts it out. */
int input_lookup(InputContext ctx, int layer, int keyboard, int code);
/* The first effective binding. Layer and code may be NULL. */
int input_binding(InputContext ctx, int action, int keyboard, int *layer, int *code);
int input_default_binding(InputContext ctx, int action, int keyboard, int *layer, int *code);
const char *input_action_name(InputContext ctx, int action);
int input_action_at(InputContext ctx, int row);
/* Assignment: 1 success, 0 invalid, -1 occupied (retry with replace=1). */
int input_assign(InputContext ctx, int action, int layer, int keyboard, int code,
                 int replace, char *msg, size_t n);
int input_clear(InputContext ctx, int action, int keyboard, char *msg, size_t n);
int input_legacy_button(SDL_Keycode key);
unsigned input_revision(void);
void input_reset(void);
const char *input_label(int keyboard, int code);
/* An optional mapping.conf axis setting; otherwise return the caller's default. */
int input_axis_option(const char *name, int fallback);
int input_axis_set(const char *name, int value);
/* Deferred standalone action behind an implicit Deck/Editor START layer key. */
int input_context_start_tap(InputContext ctx, int keyboard, int code);
int input_start_tap(int keyboard, int code);
/* Grid Editor's semantic hotcue action, or -1 for other actions. */
int input_editor_hotcue_slot(int action);

void mapping_action_press(int action);
void mapping_action_release(int action);
/* MIDI learn is provisional until the Mapping screen confirms the capture. */
int mapping_midi_pending(MidiBind *binding);
int mapping_midi_commit(void);

#endif
