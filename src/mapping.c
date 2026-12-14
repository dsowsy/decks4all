/* decks4all -- Copyright (C) 2026 Kim Schultz (@kimschultz.jpg, kimschultz.com.br)
 * SPDX-License-Identifier: GPL-3.0-or-later -- see LICENSE */
/* Bindings for pad buttons, keyboard keys and Deck MIDI.
 *
 * MIDI bytes come from the platform backend in plat.c (ALSA raw MIDI on
 * Linux, WinMM on Windows, CoreMIDI on macOS) and are parsed here, once per
 * frame, without blocking. Plugging a controller in or out is noticed within
 * two seconds.
 */
#define _GNU_SOURCE
#include "input.h"
#include "plat.h"
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int      g_pad_map[NLAYERS][B_COUNT];
const char *LAYER_PREFIX[NLAYERS] = { "", "SELECT + ", "START + " };
MidiBind g_midi_map[NACT];
float    g_midi_fx[2];
static uint8_t g_midi_held[NACT];
static uint8_t g_input_held[NACT], g_pointer_held[NACT];
int map_single;
static char g_path[1100];
static int g_safe_bindings;
static void midi_release_all(void);
static void midi_release_action(int a);

/* ---- MIDI Clock receive ------------------------------------------------- */
#define CLOCK_HISTORY 48
static struct {
    uint32_t times[CLOCK_HISTORY];
    int idx, count;
    double bpm;
    int running;
    uint32_t last;
    int pulses;
} g_mclock;

double midi_clock_bpm(void) {
    return (g_mclock.running && SDL_GetTicks() - g_mclock.last < 500) ? g_mclock.bpm : 0;
}
int midi_clock_running(void) {
    return g_mclock.running && SDL_GetTicks() - g_mclock.last < 500;
}
void midi_clock_reset(void) { memset(&g_mclock, 0, sizeof g_mclock); }

static void mclock_pulse(void) {
    uint32_t now = SDL_GetTicks();
    g_mclock.times[g_mclock.idx % CLOCK_HISTORY] = now;
    g_mclock.idx++;
    g_mclock.count++;
    g_mclock.pulses++;
    g_mclock.last = now;
    if (g_mclock.count >= 24) {
        uint32_t prev = g_mclock.times[(g_mclock.idx - 24) % CLOCK_HISTORY];
        uint32_t interval = now - prev;
        if (interval > 10 && interval < 5000) {
            double new_bpm = 60000.0 / (double)interval;
            if (new_bpm >= 20 && new_bpm <= 400)
                g_mclock.bpm = g_mclock.bpm > 0 ?
                    0.7 * g_mclock.bpm + 0.3 * new_bpm : new_bpm;
        }
    }
}

/* ---- MIDI Clock send ---------------------------------------------------- */
static struct { double next_pulse; int playing, open; char name[160]; } g_mclk_out;

void midi_clock_send_open(void) {
    if (g_mclk_out.open) return;
    g_mclk_out.open = plat_midi_out_open(g_mclk_out.name, sizeof g_mclk_out.name);
    if (g_mclk_out.open) od2_log("midi clock: opened %s", g_mclk_out.name);
}
void midi_clock_send_close(void) {
    if (!g_mclk_out.open) return;
    plat_midi_out_close();
    g_mclk_out.open = g_mclk_out.playing = 0;
}
void midi_clock_send_tick(double now) {
    if (!g_mclk_out.open) return;
    Deck *d = &g_eng.deck[0];
    double bpm = deck_bpm(d);
    if (bpm <= 0) return;
    int playing = d->playing && !d->cue_preview;
    if (playing && !g_mclk_out.playing) {
        uint8_t b = 0xFA;
        plat_midi_out_write(&b, 1);
        g_mclk_out.next_pulse = now;
    } else if (!playing && g_mclk_out.playing) {
        uint8_t b = 0xFC;
        plat_midi_out_write(&b, 1);
    }
    g_mclk_out.playing = playing;
    if (!playing) return;
    double pulse_interval = 60.0 / (bpm * 24.0);
    int sent = 0;
    while (g_mclk_out.next_pulse <= now && sent < 48) {
        uint8_t b = 0xF8;
        plat_midi_out_write(&b, 1);
        g_mclk_out.next_pulse += pulse_interval;
        sent++;
    }
    if (g_mclk_out.next_pulse < now - 0.1) g_mclk_out.next_pulse = now;
}

static const struct { const char *key, *name; int deck, cont; } ACT[NACT] = {
    [ACT_JUMP_SMALL] = {"JUMP_SMALL","Beat jump size /2",0,0},
    [ACT_JUMP_BIG] = {"JUMP_BIG","Beat jump size x2",0,0},
    [ACT_SLIP] = {"SLIP","Slip mode",0,0},
    [ACT_VINYL] = {"VINYL","Vinyl jog",0,0},
    [ACT_ROLL] = {"ROLL","Beat roll (hold)",0,0},
    [ACT_SHIFT_DOWN] = {"KEY_DOWN","Key shift -1 semitone",0,0},
    [ACT_SHIFT_UP] = {"KEY_UP","Key shift +1 semitone",0,0},
    [ACT_SHIFT_RESET] = {"KEY_RESET","Reset key shift",0,0},
    [ACT_REV_TOGGLE] = {"REV_TOGGLE","Reverse on / off",0,0},
    [ACT_SLIP_REV] = {"SLIP_REV","Slip reverse (hold)",0,0},
    [ACT_REVERSE] = {"REVERSE","Reverse (hold)",0,0},
    [ACT_LOOP_IN] = {"LOOP_IN","Loop in",0,0},
    [ACT_LOOP_OUT] = {"LOOP_OUT","Loop out",0,0},
    [ACT_MEM_SAVE] = {"MEM_SAVE","Memory cue / loop",0,0},
    [ACT_MEM_PREV] = {"MEM_PREV","Previous memory",0,0},
    [ACT_MEM_NEXT] = {"MEM_NEXT","Next memory",0,0},
    [ACT_MEM_DELETE] = {"MEM_DELETE","Delete memory",0,0},
    [ACT_HOT_CLEAR] = {"HOT_CLEAR","Delete last hot cue",0,0},
    [ACT_SYNC_MASTER] = {"SYNC_MASTER","Switch beat master",-1,0},
    [ACT_RELOOP] = {"RELOOP","Reloop / exit",0,0},
    [ACT_MIXER] = {"MIXER","Show mixer", -1,0},
    [ACT_BANK] = {"BANK","Hot cue bank",0,0},
    [ACT_HOT1] = {"HOT1","Hot cue A / E",0,0},
    [ACT_HOT2] = {"HOT2","Hot cue B / F",0,0},
    [ACT_HOT3] = {"HOT3","Hot cue C / G",0,0},
    [ACT_HOT4] = {"HOT4","Hot cue D / H",0,0},
    [ACT_HOT5] = {"HOT5","Hot cue 5 / E",0,0},
    [ACT_HOT6] = {"HOT6","Hot cue 6 / F",0,0},
    [ACT_HOT7] = {"HOT7","Hot cue 7 / G",0,0},
    [ACT_HOT8] = {"HOT8","Hot cue 8 / H",0,0},
    [ACT_PITCH_DOWN] = {"PITCH_DOWN","Tempo -",0,0},
    [ACT_PITCH_UP] = {"PITCH_UP","Tempo +",0,0},
    [ACT_NONE]         = { "NONE", "--", -1, 0 },
    [ACT_A_CUE]        = { "A_CUE", "Deck A  CUE", 0, 0 },
    [ACT_A_PLAY]       = { "A_PLAY", "Deck A  PLAY / PAUSE", 0, 0 },
    [ACT_A_SYNC]       = { "A_SYNC", "Deck A  SYNC", 0, 0 },
    [ACT_A_LOOP]       = { "A_LOOP", "Deck A  Auto beat loop", 0, 0 },
    [ACT_A_LOOP_X2]    = { "A_LOOP_X2", "Deck A  loop x2", 0, 0 },
    [ACT_A_LOOP_HALF]  = { "A_LOOP_HALF", "Deck A  loop \xC3\xB7" "2", 0, 0 },
    [ACT_A_KEYLOCK]    = { "A_KEYLOCK", "Deck A  KEY LOCK", 0, 0 },
    [ACT_A_HPF]        = { "A_HPF", "Deck A  HPF LOCK", 0, 0 },
    [ACT_A_TEMPO0]     = { "A_TEMPO0", "Deck A  tempo to 0", 0, 0 },
    [ACT_A_JUMP_FWD]   = { "A_JUMP_FWD", "Deck A  beat jump forward", 0, 0 },
    [ACT_A_JUMP_BACK]  = { "A_JUMP_BACK", "Deck A  beat jump back", 0, 0 },
    [ACT_A_PFL]        = { "A_PFL", "Deck A  headphone cue", 0, 0 },
    [ACT_A_KILL_HI]    = { "A_KILL_HI", "Deck A  EQ HI kill", 0, 0 },
    [ACT_A_KILL_MID]   = { "A_KILL_MID", "Deck A  EQ MID kill", 0, 0 },
    [ACT_A_KILL_LOW]   = { "A_KILL_LOW", "Deck A  EQ LOW kill", 0, 0 },
    [ACT_A_EQ_RESET]   = { "A_EQ_RESET", "Deck A  EQ reset (flat)", 0, 0 },
    [ACT_A_GAIN_UP]    = { "A_GAIN_UP", "Deck A  GAIN +1 dB", 0, 0 },
    [ACT_A_GAIN_DOWN]  = { "A_GAIN_DOWN", "Deck A  GAIN -1 dB", 0, 0 },
    [ACT_A_GAIN_RESET] = { "A_GAIN_RESET", "Deck A  GAIN back to auto (0 dB)", 0, 0 },
    [ACT_B_CUE]        = { "B_CUE", "Deck B  CUE", 1, 0 },
    [ACT_B_PLAY]       = { "B_PLAY", "Deck B  PLAY / PAUSE", 1, 0 },
    [ACT_B_SYNC]       = { "B_SYNC", "Deck B  SYNC", 1, 0 },
    [ACT_B_LOOP]       = { "B_LOOP", "Deck B  LOOP on / off", 1, 0 },
    [ACT_B_LOOP_X2]    = { "B_LOOP_X2", "Deck B  loop x2", 1, 0 },
    [ACT_B_LOOP_HALF]  = { "B_LOOP_HALF", "Deck B  loop \xC3\xB7" "2", 1, 0 },
    [ACT_B_KEYLOCK]    = { "B_KEYLOCK", "Deck B  KEY LOCK", 1, 0 },
    [ACT_B_HPF]        = { "B_HPF", "Deck B  HPF LOCK", 1, 0 },
    [ACT_B_TEMPO0]     = { "B_TEMPO0", "Deck B  tempo to 0", 1, 0 },
    [ACT_B_JUMP_FWD]   = { "B_JUMP_FWD", "Deck B  beat jump +16", 1, 0 },
    [ACT_B_JUMP_BACK]  = { "B_JUMP_BACK", "Deck B  beat jump -16", 1, 0 },
    [ACT_B_PFL]        = { "B_PFL", "Deck B  headphone cue", 1, 0 },
    [ACT_B_KILL_HI]    = { "B_KILL_HI", "Deck B  EQ HI kill", 1, 0 },
    [ACT_B_KILL_MID]   = { "B_KILL_MID", "Deck B  EQ MID kill", 1, 0 },
    [ACT_B_KILL_LOW]   = { "B_KILL_LOW", "Deck B  EQ LOW kill", 1, 0 },
    [ACT_B_EQ_RESET]   = { "B_EQ_RESET", "Deck B  EQ reset (flat)", 1, 0 },
    [ACT_B_GAIN_UP]    = { "B_GAIN_UP", "Deck B  GAIN +1 dB", 1, 0 },
    [ACT_B_GAIN_DOWN]  = { "B_GAIN_DOWN", "Deck B  GAIN -1 dB", 1, 0 },
    [ACT_B_GAIN_RESET] = { "B_GAIN_RESET", "Deck B  GAIN back to auto (0 dB)", 1, 0 },
    [ACT_XF_LEFT]      = { "XF_LEFT", "Crossfader towards A (hold slides)", -1, 0 },
    [ACT_XF_RIGHT]     = { "XF_RIGHT", "Crossfader towards B (hold slides)", -1, 0 },
    [ACT_XF_A]         = { "XF_A", "Crossfader hard A", -1, 0 },
    [ACT_XF_B]         = { "XF_B", "Crossfader hard B", -1, 0 },
    [ACT_XF_CENTRE]    = { "XF_CENTRE", "Crossfader centre", -1, 0 },
    [ACT_ZOOM_IN]      = { "ZOOM_IN", "Waveform zoom in", -1, 0 },
    [ACT_ZOOM_OUT]     = { "ZOOM_OUT", "Waveform zoom out", -1, 0 },
    [ACT_QUANTIZE]     = { "QUANTIZE", "Quantize on / off", -1, 0 },
    [ACT_BROWSER]      = { "BROWSER", "Open BROWSE", -1, 0 },
    [ACT_MASTER_UP]    = { "MASTER_UP", "Master gain +1 dB", -1, 0 },
    [ACT_MASTER_DOWN]  = { "MASTER_DOWN", "Master gain -1 dB", -1, 0 },
    [ACT_MASTER_RESET] = { "MASTER_RESET", "Master gain back to 0 dB", -1, 0 },
    [ACT_A_JOG] = { "A_JOG", "Deck A  jog wheel CC (+1 / 127)", 0, 1 },
    [ACT_B_JOG] = { "B_JOG", "Deck B  jog wheel CC (+1 / 127)", 1, 1 },
    [ACT_A_JOG64] = { "A_JOG64", "Deck A  jog wheel CC (65 / 63)", 0, 1 },
    [ACT_B_JOG64] = { "B_JOG64", "Deck B  jog wheel CC (65 / 63)", 1, 1 },
    [ACT_XFADER]       = { "XFADER", "Crossfader (MIDI fader)", -1, 1 },
    [ACT_A_VOL]        = { "A_VOL", "Deck A  volume (MIDI fader)", 0, 1 },
    [ACT_B_VOL]        = { "B_VOL", "Deck B  volume (MIDI fader)", 1, 1 },
    [ACT_A_FX]         = { "A_FX", "Deck A  stick FX amount (MIDI knob)", 0, 1 },
    [ACT_B_FX]         = { "B_FX", "Deck B  stick FX amount (MIDI knob)", 1, 1 },
    [ACT_A_TEMPO]      = { "A_TEMPO", "Deck A  tempo (MIDI fader)", 0, 1 },
    [ACT_B_TEMPO]      = { "B_TEMPO", "Deck B  tempo (MIDI fader)", 1, 1 },
    [ACT_CUE_MIX]      = { "CUE_MIX", "Headphone cue / master mix (MIDI knob)", -1, 1 },
    [ACT_CUE_VOL]      = { "CUE_VOL", "Headphone level (MIDI knob)", -1, 1 },
    [ACT_A_EQ_HI]      = { "A_EQ_HI", "Deck A  EQ HI (MIDI knob)", 0, 1 },
    [ACT_A_EQ_MID]     = { "A_EQ_MID", "Deck A  EQ MID (MIDI knob)", 0, 1 },
    [ACT_A_EQ_LOW]     = { "A_EQ_LOW", "Deck A  EQ LOW (MIDI knob)", 0, 1 },
    [ACT_B_EQ_HI]      = { "B_EQ_HI", "Deck B  EQ HI (MIDI knob)", 1, 1 },
    [ACT_B_EQ_MID]     = { "B_EQ_MID", "Deck B  EQ MID (MIDI knob)", 1, 1 },
    [ACT_B_EQ_LOW]     = { "B_EQ_LOW", "Deck B  EQ LOW (MIDI knob)", 1, 1 },
    [ACT_A_GAIN]       = { "A_GAIN", "Deck A  GAIN +-12 dB (MIDI knob)", 0, 1 },
    [ACT_B_GAIN]       = { "B_GAIN", "Deck B  GAIN +-12 dB (MIDI knob)", 1, 1 },
    [ACT_MASTER_GAIN]  = { "MASTER_GAIN", "Master gain -12..+6 dB (MIDI knob)", -1, 1 },
    [ACT_A_STEM_VOC]   = { "A_STEM_VOC", "Deck A  stem VOCALS mute", 0, 0 },
    [ACT_A_STEM_DRM]   = { "A_STEM_DRM", "Deck A  stem DRUMS mute", 0, 0 },
    [ACT_A_STEM_BAS]   = { "A_STEM_BAS", "Deck A  stem BASS mute", 0, 0 },
    [ACT_A_STEM_INS]   = { "A_STEM_INS", "Deck A  stem OTHER (INS) mute", 0, 0 },
    [ACT_A_STEMS_ALL]  = { "A_STEMS_ALL", "Deck A  all stems back on", 0, 0 },
    [ACT_B_STEM_VOC]   = { "B_STEM_VOC", "Deck B  stem VOCALS mute", 1, 0 },
    [ACT_B_STEM_DRM]   = { "B_STEM_DRM", "Deck B  stem DRUMS mute", 1, 0 },
    [ACT_B_STEM_BAS]   = { "B_STEM_BAS", "Deck B  stem BASS mute", 1, 0 },
    [ACT_B_STEM_INS]   = { "B_STEM_INS", "Deck B  stem OTHER (INS) mute", 1, 0 },
    [ACT_B_STEMS_ALL]  = { "B_STEMS_ALL", "Deck B  all stems back on", 1, 0 },
    [ACT_A_STEM_VOC_VOL] = { "A_STEM_VOC_VOL", "Deck A  stem VOCALS level (MIDI fader)", 0, 1 },
    [ACT_A_STEM_DRM_VOL] = { "A_STEM_DRM_VOL", "Deck A  stem DRUMS level (MIDI fader)", 0, 1 },
    [ACT_A_STEM_BAS_VOL] = { "A_STEM_BAS_VOL", "Deck A  stem BASS level (MIDI fader)", 0, 1 },
    [ACT_A_STEM_INS_VOL] = { "A_STEM_INS_VOL", "Deck A  stem OTHER level (MIDI fader)", 0, 1 },
    [ACT_B_STEM_VOC_VOL] = { "B_STEM_VOC_VOL", "Deck B  stem VOCALS level (MIDI fader)", 1, 1 },
    [ACT_B_STEM_DRM_VOL] = { "B_STEM_DRM_VOL", "Deck B  stem DRUMS level (MIDI fader)", 1, 1 },
    [ACT_B_STEM_BAS_VOL] = { "B_STEM_BAS_VOL", "Deck B  stem BASS level (MIDI fader)", 1, 1 },
    [ACT_B_STEM_INS_VOL] = { "B_STEM_INS_VOL", "Deck B  stem OTHER level (MIDI fader)", 1, 1 },
};

const char *action_name(int a) { return a > 0 && a < NACT ? ACT[a].name : "--"; }
int action_deck(int a) { return a > 0 && a < NACT ? ACT[a].deck : -1; }
int action_continuous(int a) { return a > 0 && a < NACT ? ACT[a].cont : 0; }

static const char *LAYERS[NLAYERS] = { "plain", "select", "start" };
static const char *CONTEXTS[IC_COUNT] = {
    "deck", "browse", "settings", "mapping", "audio", "credits",
    "gain", "stems", "layout", "editor", "link", "dvs"
};
static const SDL_Keycode LEGACY_KEYS[B_COUNT] = {
    [B_A] = SDLK_l, [B_B] = SDLK_k, [B_X] = SDLK_s, [B_Y] = SDLK_a,
    [B_L1] = SDLK_q, [B_R1] = SDLK_o, [B_L2] = SDLK_w, [B_R2] = SDLK_p,
    [B_SELECT] = SDLK_LSHIFT, [B_START] = SDLK_RETURN, [B_L3] = SDLK_z, [B_R3] = SDLK_m,
    [B_UP] = SDLK_UP, [B_DOWN] = SDLK_DOWN, [B_LEFT] = SDLK_LEFT, [B_RIGHT] = SDLK_RIGHT
};
static const struct { const char *key, *name; } EXTRA[IA_COUNT - IA_FOCUS] = {
    [IA_FOCUS - IA_FOCUS] = { "FOCUS", "Switch stick focus" },
    [IA_SCRUB - IA_FOCUS] = { "SCRUB", "Toggle coarse/fine scrub" },
    [IA_SELECT_LAYER - IA_FOCUS] = { "SELECT_LAYER", "Activate SELECT layer" },
    [IA_START_LAYER - IA_FOCUS] = { "START_LAYER", "Activate START layer" },
    [IA_QUIT - IA_FOCUS] = { "QUIT", "Quit decks4all" },
    [IA_JOG_LEFT - IA_FOCUS] = { "JOG_LEFT", "Focused deck: jog left" },
    [IA_JOG_RIGHT - IA_FOCUS] = { "JOG_RIGHT", "Focused deck: jog right" },
    [IA_TEMPO_DOWN - IA_FOCUS] = { "TEMPO_DOWN", "Focused deck: tempo down" },
    [IA_TEMPO_UP - IA_FOCUS] = { "TEMPO_UP", "Focused deck: tempo up" },
    [IA_VOL_DOWN - IA_FOCUS] = { "VOL_DOWN", "Focused deck: volume down" },
    [IA_VOL_UP - IA_FOCUS] = { "VOL_UP", "Focused deck: volume up" },
    [IA_FX_DOWN - IA_FOCUS] = { "FX_DOWN", "Focused deck: FX down" },
    [IA_FX_UP - IA_FOCUS] = { "FX_UP", "Focused deck: FX up" },
    [IA_SEEK_BACK - IA_FOCUS] = { "SEEK_BACK", "Scrub step backward" },
    [IA_SEEK_FWD - IA_FOCUS] = { "SEEK_FWD", "Scrub step forward" },
    [IA_FX_LOCK_UP - IA_FOCUS] = { "FX_LOCK_UP", "Focused deck: toggle up FX lock" },
    [IA_FX_LOCK_DOWN - IA_FOCUS] = { "FX_LOCK_DOWN", "Focused deck: toggle down FX lock" },
    [IA_BACKSPIN - IA_FOCUS] = { "BACKSPIN", "Focused deck: backspin" },
};

typedef struct { int action; const char *name; } MenuAction;
#define P(button, name) { IA_UI(LAYER_PLAIN, B_##button), name }
#define S(button, name) { IA_UI(LAYER_SELECT, B_##button), name }
#define T(button, name) { IA_UI(LAYER_START, B_##button), name }
#define NAV_ROWS P(UP, "Previous row"), P(DOWN, "Next row")
#define ROWS_NAV NAV_ROWS, P(LEFT, "Previous value"), P(RIGHT, "Next value"), P(A, "Confirm"), \
                 P(B, "Back"), P(START, "Back (alternate)")
#define MODIFIERS { IA_SELECT_LAYER, NULL }, { IA_START_LAYER, NULL }
static const MenuAction BROWSE[] = {
    NAV_ROWS, P(L1, "Page up"), P(R1, "Page down"), P(LEFT, "Parent folder"), P(RIGHT, "Enter folder"),
    P(Y, "Load Deck A / enter folder"), P(B, "Load Deck B / enter folder"),
    P(X, "Play/pause Deck A"), P(A, "Play/pause Deck B"), P(R2, "Open Settings"),
    P(L2, "Open Grid Editor"), P(START, "Return to Decks"),
    S(UP, "Previous sort order"), S(DOWN, "Next sort order"),
    S(L2, "Add to Quick Playlist"), S(R2, "Export playlist"), MODIFIERS, { 0, NULL }
};
static const MenuAction SETTINGS[] = {
    ROWS_NAV, P(R2, "Back to Browse (alternate)"), MODIFIERS, { IA_QUIT, NULL }, { 0, NULL }
};
static const MenuAction MAPPING[] = {
    NAV_ROWS, P(L1, "Page up"), P(R1, "Page down"), P(LEFT, "Previous context"),
    P(RIGHT, "Next context"), P(A, "Learn / confirm"), P(X, "MIDI learn"),
    P(Y, "Choose device / clear"), P(B, "Cancel / back"), P(START, "Cancel / back (alternate)"),
    MODIFIERS, { 0, NULL }
};
static const MenuAction ROWS[] = { ROWS_NAV, MODIFIERS, { 0, NULL } };
static const MenuAction CREDITS[] = {
    P(UP, "Scroll up"), P(DOWN, "Scroll down"), P(B, "Back"),
    P(A, "Back (alternate)"), P(START, "Back (alternate)"), MODIFIERS, { 0, NULL }
};
static const MenuAction EDITOR[] = {
    P(START, "Play / pause preview"), P(B, "Close Grid Editor"), P(A, "Set downbeat"),
    P(Y, "Beat at playhead"), P(X, "Toggle metronome"), P(LEFT, "Shift grid earlier"),
    P(RIGHT, "Shift grid later"), P(UP, "Raise BPM"), P(DOWN, "Lower BPM"),
    P(L1, "Seek back 4 beats"), P(R1, "Seek forward 4 beats"),
    P(L2, "Seek back 64 beats"), P(R2, "Seek forward 64 beats"),
    S(L2, "Halve BPM"), S(R2, "Double BPM"), S(A, "Round BPM"),
    S(B, "Revert grid"), S(X, "Automatic grid"), S(Y, "Snap to hit"),
    S(UP, "Zoom in"), S(DOWN, "Zoom out"),
    T(LEFT, "Set or recall hot cue 1"), T(UP, "Set or recall hot cue 2"),
    T(DOWN, "Set or recall hot cue 3"), T(RIGHT, "Set or recall hot cue 4"),
    T(Y, "Set or recall hot cue 5"), T(X, "Set or recall hot cue 6"),
    T(B, "Set or recall hot cue 7"), T(A, "Set or recall hot cue 8"),
    T(L3, "Clear all hot cues"),
    MODIFIERS, { IA_SCRUB, NULL }, { IA_SEEK_BACK, NULL }, { IA_SEEK_FWD, NULL },
    { 0, NULL }
};
#undef MODIFIERS
#undef ROWS_NAV
#undef NAV_ROWS
#undef P
#undef S
#undef T

static const MenuAction *const MENU[IC_COUNT] = {
    [IC_BROWSE] = BROWSE, [IC_SETTINGS] = SETTINGS, [IC_MAPPING] = MAPPING,
    [IC_AUDIO] = ROWS, [IC_CREDITS] = CREDITS, [IC_GAIN] = ROWS,
    [IC_STEMS] = ROWS, [IC_LAYOUT] = ROWS, [IC_EDITOR] = EDITOR,
    [IC_LINK] = ROWS, [IC_DVS] = ROWS
};

typedef struct { int layer, code; } KeyBinding;  /* code 0 = inherit; -1 = explicitly clear */
static KeyBinding g_key[IC_COUNT][IA_COUNT];
static int g_menu_pad[IC_COUNT][NLAYERS][B_COUNT];
enum { AXIS_DEADZONE = 3 };
static const char *AXIS_NAMES[] = { "swap", "invert_x", "invert_y", "deadzone", "enabled" };
static int g_axis[] = { -1, -1, -1, -1, -1 };         /* unset: inherit pad.conf / environment */
#define AXIS_COUNT ((int)(sizeof g_axis / sizeof *g_axis))
/* Deck and Editor keep START's tap behavior while it doubles as a layer key. */
static int g_default_select, g_default_start, g_default_editor_start;
static unsigned g_input_revision;

static int valid_context(InputContext ctx) { return ctx >= IC_DECK && ctx < IC_COUNT; }
static int valid_layer(int layer) { return layer >= LAYER_PLAIN && layer < NLAYERS; }
static int valid_button(int code) { return code >= 0 && code < B_COUNT; }
static int valid_key(int code) { return code > SDLK_UNKNOWN && code != SDLK_ESCAPE && code != SDLK_F11; }
static int ui_action(int action) { return action > 0 && action <= NLAYERS * B_COUNT; }

static int deck_action(int action) {
    return (action > 0 && action < NACT && !action_continuous(action)) ||
           action == IA_FOCUS || (action >= IA_SELECT_LAYER && action <= IA_FX_UP) ||
           (action >= IA_FX_LOCK_UP && action <= IA_BACKSPIN);
}

static const MenuAction *menu_action(InputContext ctx, int action) {
    if (!valid_context(ctx) || ctx == IC_DECK || !action) return NULL;
    for (const MenuAction *r = MENU[ctx]; r->action; r++)
        if (r->action == action) return r;
    return NULL;
}

static int valid_action(InputContext ctx, int action) {
    return ctx == IC_DECK ? deck_action(action) : menu_action(ctx, action) != NULL;
}

const char *input_action_name(InputContext ctx, int action) {
    if (!valid_action(ctx, action)) return "--";
    if (action >= IA_FOCUS) return EXTRA[action - IA_FOCUS].name;
    return ctx == IC_DECK ? action_name(action) : menu_action(ctx, action)->name;
}

int input_action_at(InputContext ctx, int row) {
    if (!valid_context(ctx) || row < 0) return 0;
    if (ctx == IC_DECK) {
        for (int a = 1; a < IA_COUNT; a++)
            if (deck_action(a) && row-- == 0) return a;
    } else {
        for (const MenuAction *r = MENU[ctx]; r->action; r++)
            if (row-- == 0) return r->action;
    }
    return 0;
}

static void menu_defaults(int table[IC_COUNT][NLAYERS][B_COUNT]) {
    memset(table, 0, sizeof g_menu_pad);
    for (int c = IC_BROWSE; c < IC_COUNT; c++)
        for (const MenuAction *r = MENU[c]; r->action; r++)
            if (ui_action(r->action)) {
                int slot = r->action - 1;
                table[c][slot / B_COUNT][slot % B_COUNT] = r->action;
            }
    table[IC_BROWSE][LAYER_PLAIN][B_SELECT] = IA_SELECT_LAYER;
    table[IC_EDITOR][LAYER_PLAIN][B_SELECT] = IA_SELECT_LAYER;
}

static void stem_layer_defaults(int *t) {
    t[B_Y] = ACT_A_STEM_VOC; t[B_X] = ACT_A_STEM_DRM; t[B_L1] = ACT_A_STEM_BAS; t[B_L2] = ACT_A_STEM_INS;
    t[B_B] = ACT_B_STEM_VOC; t[B_A] = ACT_B_STEM_DRM; t[B_R1] = ACT_B_STEM_BAS; t[B_R2] = ACT_B_STEM_INS;
    t[B_L3] = ACT_A_STEMS_ALL; t[B_R3] = ACT_B_STEMS_ALL;
}

static const int HOTCUE_BUTTONS[] = { B_LEFT, B_UP, B_DOWN, B_RIGHT, B_Y, B_X, B_B, B_A };

static void hotcue_layer_defaults(int *t) {
    for (int i = 0; i < (int)(sizeof HOTCUE_BUTTONS / sizeof *HOTCUE_BUTTONS); i++)
        t[HOTCUE_BUTTONS[i]] = ACT_HOT1 + i;
}

static void deck_defaults(int table[NLAYERS][B_COUNT]) {
    memset(table, 0, sizeof g_pad_map);
    int *p = table[LAYER_PLAIN], *s = table[LAYER_SELECT], *t = table[LAYER_START];
    p[B_LEFT] = ACT_XF_LEFT; p[B_RIGHT] = ACT_XF_RIGHT; p[B_UP] = ACT_ZOOM_IN; p[B_DOWN] = ACT_ZOOM_OUT;
    s[B_LEFT] = ACT_XF_A; s[B_RIGHT] = ACT_XF_B; s[B_DOWN] = ACT_XF_CENTRE; s[B_UP] = ACT_QUANTIZE;
    hotcue_layer_defaults(t);
    if (map_single) {
        p[B_A] = ACT_A_PLAY; p[B_B] = ACT_A_CUE; p[B_X] = ACT_A_KEYLOCK; p[B_Y] = ACT_MIXER;
        p[B_L1] = ACT_A_JUMP_BACK; p[B_R1] = ACT_A_JUMP_FWD;
        p[B_L2] = ACT_A_LOOP_HALF; p[B_R2] = ACT_A_LOOP_X2;
        p[B_START] = ACT_BROWSER;
        p[B_R3] = ACT_A_SYNC; p[B_L3] = ACT_A_PFL;
        s[B_R3] = ACT_A_TEMPO0;
        s[B_L1] = ACT_JUMP_SMALL; s[B_R1] = ACT_JUMP_BIG;
        s[B_X] = ACT_A_HPF; s[B_Y] = ACT_A_LOOP;
        s[B_A] = ACT_A_PFL; s[B_B] = ACT_MIXER;
        t[B_L1] = ACT_BANK; t[B_R1] = ACT_SYNC_MASTER;
        t[B_L2] = ACT_LOOP_IN; t[B_R2] = ACT_LOOP_OUT;
        t[B_L3] = ACT_SLIP; t[B_R3] = ACT_VINYL;
        return;
    }
    /* Double Deck keeps the shoulder stem controls alongside the hotcues. */
    int stems[B_COUNT] = {0};
    stem_layer_defaults(stems);
    for (int b = 0; b < B_COUNT; b++) if (!t[b]) t[b] = stems[b];
    p[B_Y] = ACT_A_CUE;  p[B_X] = ACT_A_PLAY;  p[B_B] = ACT_B_CUE;  p[B_A] = ACT_B_PLAY;
    p[B_L1] = ACT_A_SYNC; p[B_R1] = ACT_B_SYNC; p[B_L2] = ACT_A_LOOP; p[B_R2] = ACT_B_LOOP;
    p[B_START] = ACT_BROWSER; p[B_L3] = ACT_A_JUMP_FWD; p[B_R3] = ACT_B_JUMP_FWD;
    s[B_Y] = ACT_A_KEYLOCK; s[B_X] = ACT_A_HPF; s[B_B] = ACT_B_KEYLOCK; s[B_A] = ACT_B_HPF;
    s[B_L1] = ACT_A_LOOP_X2; s[B_L2] = ACT_A_LOOP_HALF; s[B_R1] = ACT_B_LOOP_X2; s[B_R2] = ACT_B_LOOP_HALF;
    s[B_L3] = ACT_A_TEMPO0; s[B_R3] = ACT_B_TEMPO0;
}

void input_reset(void) {
    deck_defaults(g_pad_map);
    g_default_select = g_default_start = g_default_editor_start = 1;
    menu_defaults(g_menu_pad);
    memset(g_key, 0, sizeof g_key);
    for (int i = 0; i < AXIS_COUNT; i++) g_axis[i] = -1;
    g_input_revision++;
}

unsigned input_revision(void) { return g_input_revision; }

void mapping_defaults(void) {
    input_reset();
    midi_release_all();
    memset(g_midi_map, 0, sizeof g_midi_map);
    mapping_midi_learn(-1);
}

int input_legacy_button(SDL_Keycode key) {
    for (int b = 0; b < B_COUNT; b++) if (LEGACY_KEYS[b] == key) return b;
    return -1;
}

const char *input_label(int keyboard, int code) {
    if (!keyboard) return valid_button(code) ? BNAME[code] : "--";
    const char *name = valid_key(code) ? SDL_GetKeyName((SDL_Keycode)code) : "";
    return *name ? name : "--";
}

static int *pad_slot(InputContext ctx, int layer, int code) {
    return ctx == IC_DECK ? &g_pad_map[layer][code] : &g_menu_pad[ctx][layer][code];
}

static int pad_exact(InputContext ctx, int layer, int code) {
    int action = *pad_slot(ctx, layer, code);
    if (layer == LAYER_PLAIN) {
        if (ctx == IC_DECK && code == B_SELECT && g_default_select) return IA_SELECT_LAYER;
        if (code == B_START && !action &&
            ((ctx == IC_DECK && g_default_start) ||
             (ctx == IC_EDITOR && g_default_editor_start))) return IA_START_LAYER;
    }
    return action;
}

static int key_explicit(InputContext ctx, int layer, int code) {
    for (int action = 1; action < IA_COUNT; action++)
        if (g_key[ctx][action].code == code && g_key[ctx][action].layer == layer) return action;
    return 0;
}

static int binding_exact(InputContext ctx, int layer, int keyboard, int code) {
    if (!keyboard) return pad_exact(ctx, layer, code);
    int action = key_explicit(ctx, layer, code);
    if (action) return action;
    int b = input_legacy_button((SDL_Keycode)code);
    if (b < 0) return 0;
    action = pad_exact(ctx, layer, b);
    if (action && g_key[ctx][action].code == 0) return action;
    if (layer == LAYER_PLAIN && b == B_START &&
        ((ctx == IC_DECK && g_default_start) ||
         (ctx == IC_EDITOR && g_default_editor_start &&
          action == IA_UI(LAYER_PLAIN, B_START))) &&
        g_key[ctx][IA_START_LAYER].code == 0) return IA_START_LAYER;
    return 0;
}

int input_lookup(InputContext ctx, int layer, int keyboard, int code) {
    if (!valid_context(ctx) || !valid_layer(layer) ||
        !(keyboard ? valid_key(code) : valid_button(code))) return 0;
    int action = binding_exact(ctx, layer, keyboard, code);
    if (!action && layer != LAYER_PLAIN && ctx != IC_DECK &&
        !(ctx == IC_EDITOR && layer == LAYER_SELECT))
        action = binding_exact(ctx, LAYER_PLAIN, keyboard, code);
    return action;
}

static int default_start_key(InputContext ctx, int keyboard, int code) {
    if (ctx == IC_DECK ? !g_default_start :
        ctx != IC_EDITOR || !g_default_editor_start) return 0;
    if (ctx == IC_EDITOR) {
        int a = g_menu_pad[IC_EDITOR][LAYER_PLAIN][B_START];
        if (a && a != IA_UI(LAYER_PLAIN, B_START)) return 0;
    }
    if (!keyboard) return code == B_START;
    return code == LEGACY_KEYS[B_START] && g_key[ctx][IA_START_LAYER].code == 0 &&
           !key_explicit(ctx, LAYER_PLAIN, code);
}

int input_context_start_tap(InputContext ctx, int keyboard, int code) {
    if (!default_start_key(ctx, keyboard, code)) return 0;
    int a = *pad_slot(ctx, LAYER_PLAIN, B_START);
    return keyboard && g_key[ctx][a].code != 0 ? 0 : a;
}

int input_start_tap(int keyboard, int code) { return input_context_start_tap(IC_DECK, keyboard, code); }

static int slot_has_action(InputContext ctx, int layer, int keyboard, int code, int action) {
    return binding_exact(ctx, layer, keyboard, code) == action ||
           (layer == LAYER_PLAIN && action == IA_START_LAYER &&
            default_start_key(ctx, keyboard, code));
}

static int action_layer(int layer) {
    return layer == LAYER_SELECT ? IA_SELECT_LAYER : IA_START_LAYER;
}

int input_binding(InputContext ctx, int action, int keyboard, int *layer, int *code) {
    if (!valid_action(ctx, action)) return 0;
    if (keyboard && g_key[ctx][action].code) {
        KeyBinding k = g_key[ctx][action];
        if (k.code < 0) return 0;
        if (layer) *layer = k.layer;
        if (code) *code = k.code;
        return 1;
    }
    for (int l = 0; l < NLAYERS; l++)
        for (int b = 0; b < B_COUNT; b++) {
            int k = keyboard ? LEGACY_KEYS[b] : b;
            if (!slot_has_action(ctx, l, keyboard, k, action)) continue;
            if (layer) *layer = l;
            if (code) *code = k;
            return 1;
        }
    return 0;
}

int input_default_binding(InputContext ctx, int action, int keyboard, int *layer, int *code) {
    if (!valid_action(ctx, action)) return 0;
    int l = LAYER_PLAIN, b = -1;
    if (ctx == IC_DECK) {
        if (action == IA_SELECT_LAYER) b = B_SELECT;
        else if (action == IA_START_LAYER) b = B_START;
        else {
            int defaults[NLAYERS][B_COUNT];
            deck_defaults(defaults);
            for (int i = 0; i < NLAYERS && b < 0; i++)
                for (int j = 0; j < B_COUNT; j++)
                    if (defaults[i][j] == action) { l = i; b = j; break; }
        }
    } else if (ctx == IC_EDITOR && action == IA_START_LAYER) {
        b = B_START;
    } else if (ui_action(action)) {
        l = (action - 1) / B_COUNT;
        b = (action - 1) % B_COUNT;
    } else if (action == IA_SELECT_LAYER && (ctx == IC_BROWSE || ctx == IC_EDITOR)) {
        b = B_SELECT;
    }
    if (b < 0) return 0;
    if (layer) *layer = l;
    if (code) *code = keyboard ? LEGACY_KEYS[b] : b;
    return 1;
}

/* Check whether the player can actually invoke a binding, including its
 * layer activator. Main handles those keys first, so a layered assignment
 * to its own activator does not count as a usable route. */
static int available_input(InputContext ctx, int kb, int code) {
    if (kb || ctx == IC_DECK || code != B_R3) return 1;
    /* R3 is virtual and only selectable in Decks on the single-stick layout. */
    const char *layout = getenv("OD2_STICK_LAYOUT");
    return !layout || strcmp(layout, "single");
}

static int reachable_slot(InputContext ctx, int layer, int kb, int code) {
    if (!available_input(ctx, kb, code)) return 0;
    if (layer == LAYER_PLAIN) return 1;
    int activator;
    if (!input_binding(ctx, action_layer(layer), kb, NULL, &activator) ||
        !available_input(ctx, kb, activator)) return 0;
    int a = kb ? input_legacy_button(activator) : activator;
    int b = kb ? input_legacy_button(code) : code;
    if ((a == B_SELECT && b == B_START) || (a == B_START && b == B_SELECT)) return 0;
    return code != activator &&
           !slot_has_action(ctx, LAYER_PLAIN, kb, code, IA_SELECT_LAYER) &&
           !slot_has_action(ctx, LAYER_PLAIN, kb, code, IA_START_LAYER);
}

static int reachable(InputContext ctx, int action, int kb) {
    if (kb && g_key[ctx][action].code) {
        KeyBinding k = g_key[ctx][action];
        return k.code > 0 && reachable_slot(ctx, k.layer, kb, k.code);
    }
    for (int l = 0; l < NLAYERS; l++)
        for (int b = 0; b < B_COUNT; b++) {
            int k = kb ? LEGACY_KEYS[b] : b;
            if (slot_has_action(ctx, l, kb, k, action) && reachable_slot(ctx, l, kb, k)) return 1;
        }
    return 0;
}

#define P(button) IA_UI(LAYER_PLAIN, B_##button)
static int has_route(InputContext ctx, int kb) {
    switch (ctx) {
    case IC_DECK: return reachable(ctx, ACT_BROWSER, kb);
    case IC_BROWSE:
        return reachable(ctx, P(R2), kb) && reachable(ctx, P(START), kb) &&
               reachable(ctx, P(UP), kb) && reachable(ctx, P(DOWN), kb) &&
               (reachable(ctx, P(Y), kb) || reachable(ctx, P(B), kb));
    case IC_SETTINGS:
        return (reachable(ctx, P(UP), kb) || reachable(ctx, P(DOWN), kb)) &&
               (reachable(ctx, P(A), kb) || reachable(ctx, P(RIGHT), kb)) &&
               (reachable(ctx, P(B), kb) || reachable(ctx, P(R2), kb) || reachable(ctx, P(START), kb));
    case IC_MAPPING:
        return (reachable(ctx, P(UP), kb) || reachable(ctx, P(DOWN), kb)) &&
               (reachable(ctx, P(LEFT), kb) || reachable(ctx, P(RIGHT), kb)) &&
               reachable(ctx, P(A), kb) && (reachable(ctx, P(B), kb) || reachable(ctx, P(START), kb));
    case IC_CREDITS:
        return reachable(ctx, P(A), kb) || reachable(ctx, P(B), kb) || reachable(ctx, P(START), kb);
    case IC_AUDIO: case IC_GAIN: case IC_STEMS: case IC_LAYOUT: case IC_LINK: case IC_DVS:
        return reachable(ctx, P(B), kb) || reachable(ctx, P(START), kb);
    case IC_EDITOR:
        return reachable(ctx, P(B), kb);
    default: return 0;
    }
}
#undef P

static int (*context_pad(InputContext ctx))[B_COUNT] {
    return ctx == IC_DECK ? g_pad_map : g_menu_pad[ctx];
}

static void clear_pad(InputContext ctx, int action) {
    if (ctx == IC_DECK) {
        if (action == IA_SELECT_LAYER) g_default_select = 0;
        if (action == IA_START_LAYER) g_default_start = 0;
    }
    if (ctx == IC_EDITOR && action == IA_START_LAYER) g_default_editor_start = 0;
    for (int l = 0; l < NLAYERS; l++)
        for (int b = 0; b < B_COUNT; b++)
            if (*pad_slot(ctx, l, b) == action) *pad_slot(ctx, l, b) = 0;
}

/* Edits are checked after all affected slots are updated. Restore the
 * exact previous state if the edit would cut off the recovery route. */
typedef struct {
    int pad[NLAYERS][B_COUNT];
    KeyBinding key[IA_COUNT];
    int select, start, editor_start;
} BindingEdit;

static BindingEdit save_edit(InputContext ctx) {
    BindingEdit old;
    memcpy(old.pad, context_pad(ctx), sizeof old.pad);
    memcpy(old.key, g_key[ctx], sizeof old.key);
    old.select = g_default_select; old.start = g_default_start;
    old.editor_start = g_default_editor_start;
    return old;
}

static int accept_edit(InputContext ctx, const BindingEdit *old, char *msg, size_t n) {
    int pad = has_route(ctx, 0), kb = has_route(ctx, 1);
    if (pad && kb) { g_input_revision++; return 1; }
    memcpy(context_pad(ctx), old->pad, sizeof old->pad);
    memcpy(g_key[ctx], old->key, sizeof old->key);
    g_default_select = old->select; g_default_start = old->start;
    g_default_editor_start = old->editor_start;
    snprintf(msg, n, "Keep a %s route to Browse and Mapping, with confirm and back", pad ? "keyboard" : "pad");
    return 0;
}

int input_assign(InputContext ctx, int action, int layer, int keyboard, int code,
                 int replace, char *msg, size_t n) {
    if (!valid_action(ctx, action) || !valid_layer(layer) ||
        !(keyboard ? valid_key(code) : valid_button(code))) {
        snprintf(msg, n, "That action, layer, or input is not available");
        return 0;
    }
    int is_modifier = action == IA_SELECT_LAYER || action == IA_START_LAYER;
    if (layer != LAYER_PLAIN && (is_modifier || !reachable_slot(ctx, layer, keyboard, code))) {
        snprintf(msg, n, "Use a different input or bind the layer key first");
        return 0;
    }
    if (layer == LAYER_PLAIN && default_start_key(ctx, keyboard, code) &&
        slot_has_action(ctx, layer, keyboard, code, action)) {
        snprintf(msg, n, "%s -> %s", input_label(keyboard, code), input_action_name(ctx, action));
        return 1;  /* preserve the implicit dual-role default */
    }
    int prev = binding_exact(ctx, layer, keyboard, code);
    if (prev && prev != action && !replace) {
        snprintf(msg, n, "%s%s is bound to %s. Replace?", LAYER_PREFIX[layer],
                 input_label(keyboard, code), input_action_name(ctx, prev));
        return -1;
    }
    BindingEdit old = save_edit(ctx);
    if (keyboard) {
        if (prev && prev != action) g_key[ctx][prev] = (KeyBinding){ .code = -1 };
        if (layer == LAYER_PLAIN && default_start_key(ctx, 1, code) && action != IA_START_LAYER)
            g_key[ctx][IA_START_LAYER] = (KeyBinding){ .code = -1 };
        g_key[ctx][action] = (KeyBinding){ layer, code };
    } else {
        clear_pad(ctx, action);
        if (ctx == IC_DECK && layer == LAYER_PLAIN) {
            if (code == B_SELECT) g_default_select = 0;
            if (code == B_START) g_default_start = 0;
        }
        if (ctx == IC_EDITOR && layer == LAYER_PLAIN && code == B_START)
            g_default_editor_start = 0;
        *pad_slot(ctx, layer, code) = action;
    }
    if (!accept_edit(ctx, &old, msg, n)) return 0;
    snprintf(msg, n, "%s%s -> %s", LAYER_PREFIX[layer], input_label(keyboard, code), input_action_name(ctx, action));
    return 1;
}

int input_clear(InputContext ctx, int action, int keyboard, char *msg, size_t n) {
    if (!valid_action(ctx, action)) {
        snprintf(msg, n, "That action is not available");
        return 0;
    }
    BindingEdit old = save_edit(ctx);
    if (keyboard) g_key[ctx][action] = (KeyBinding){ .code = -1 };
    else clear_pad(ctx, action);
    if (!accept_edit(ctx, &old, msg, n)) return 0;
    snprintf(msg, n, "%s binding cleared", input_action_name(ctx, action));
    return 1;
}

/* ---- doing things -------------------------------------------------------- */
static const float ZOOMS[] = { 2, 3, 4, 6, 8, 12, 16 };

static void zoom_step(int dir) {
    int z = 3;
    for (int i = 0; i < 7; i++) if (fabsf(ZOOMS[i] - g_ui.zoom) < 0.01f) z = i;
    z += dir; if (z < 0) z = 0; if (z > 6) z = 6;
    g_ui.zoom = ZOOMS[z];
    ui_toast("ZOOM %g s", g_ui.zoom);
}

static void pfl_toggle(int k) {
    g_eng.pfl[k] = !g_eng.pfl[k];
    ui_toast("DECK %c HEADPHONE CUE %s", 'A' + k, g_eng.pfl[k] ? "ON" : "OFF");
}

static const char *BAND[3] = { "HI", "MID", "LOW" };
static void eq_kill(int k, int band) {
    Deck *d = &g_eng.deck[k];
    d->eq_kill[band] = !d->eq_kill[band];
    ui_toast("DECK %c  %s %s", 'A' + k, BAND[band], d->eq_kill[band] ? "KILLED" : "BACK");
}
static void eq_reset(int k) {
    Deck *d = &g_eng.deck[k];
    for (int b = 0; b < 3; b++) { d->eq[b] = 0.5f; d->eq_kill[b] = 0; }
    ui_toast("DECK %c  EQ FLAT", 'A' + k);
}

static void stem_toggle(int k, int st) {
    Deck *d = &g_eng.deck[k];
    if (!deck_stem_mode(k)) { ui_toast("DECK %c: no stems on this track", 'A' + k); return; }
    d->stem_mute[st] = !d->stem_mute[st];
    ui_toast("DECK %c  %s %s", 'A' + k, STEM_SHORT[st], d->stem_mute[st] ? "MUTED" : "ON");
}
static void stems_all(int k) {
    Deck *d = &g_eng.deck[k];
    for (int s = 0; s < NSTEMS; s++) { d->stem_mute[s] = 0; d->stem_vol[s] = 1.f; }
    if (deck_stem_mode(k)) ui_toast("DECK %c  ALL STEMS ON", 'A' + k);
}

static void gain_step(int k, float step) {
    Deck *d = &g_eng.deck[k];
    deck_trim(d, step == 0 ? 0 : roundf(d->trim_db + step));
    float au = autogain_db(d->track);
    if (g_eng.ag_on) ui_toast("DECK %c  GAIN %+.0f dB  (auto %+.1f dB)", 'A' + k, d->trim_db, au);
    else ui_toast("DECK %c  GAIN %+.0f dB", 'A' + k, d->trim_db);
}

static void action_down(int a) {
    Deck *A = &g_eng.deck[0], *B = &g_eng.deck[1];
    if (remote_library_client()) {
        if (a == ACT_A_PLAY || a == ACT_B_PLAY) { link_remote_command(LINK_CMD_PLAY,0); return; }
        if (a == ACT_A_CUE || a == ACT_B_CUE) { link_remote_command(LINK_CMD_CUE_DOWN,0); return; }
        if (a>=ACT_HOT1 && a<=ACT_HOT8) {
            link_remote_command(LINK_CMD_HOT,a-ACT_HOT1); return;
        }
        switch(a) {
        case ACT_A_JUMP_FWD: link_remote_command(LINK_CMD_JUMP,g_set.jump_beats); return;
        case ACT_A_JUMP_BACK: link_remote_command(LINK_CMD_JUMP,-g_set.jump_beats); return;
        case ACT_A_TEMPO0: link_remote_command(LINK_CMD_RESET,0); return;
        case ACT_A_SYNC: link_remote_command(LINK_CMD_SYNC,0); return;
        case ACT_A_PFL: link_remote_command(LINK_CMD_PFL,0); return;
        case ACT_A_KEYLOCK: link_remote_command(LINK_CMD_MT,0); return;
        case ACT_A_HPF: link_remote_command(LINK_CMD_HPF,0); return;
        case ACT_A_LOOP: link_remote_command(LINK_CMD_LOOP,0); return;
        case ACT_A_LOOP_HALF: link_remote_command(LINK_CMD_SCALE,.5f); return;
        case ACT_A_LOOP_X2: link_remote_command(LINK_CMD_SCALE,2); return;
        case ACT_PITCH_UP: case ACT_PITCH_DOWN: link_remote_command(LINK_CMD_TEMPO,a==ACT_PITCH_UP?.0005f:-.0005f); return;
        case ACT_QUANTIZE: link_remote_command(LINK_CMD_QUANTIZE,0); return;
        }
    }
    if (layout_single_deck() && action_deck(a) == 1) return;
    if (a>=ACT_SLIP && a<=ACT_SLIP_REV) { deck_perform(A,a,1); return; }
    switch (a) {
    case ACT_JUMP_SMALL: case ACT_JUMP_BIG:
        g_set.jump_beats = fminf(128, fmaxf(.5f,g_set.jump_beats*(a == ACT_JUMP_BIG ? 2.f : .5f)));
        ui_toast("Jump %g beats",g_set.jump_beats); break;
    case ACT_SYNC_MASTER: link_toggle_master(); break;
    case ACT_RELOOP: deck_reloop(A); break;
    case ACT_PITCH_DOWN: case ACT_PITCH_UP: deck_tempo_nudge(A,a == ACT_PITCH_UP ? .0005 : -.0005); break;
    case ACT_BANK: g_ui.bank ^= 1; ui_toast("Hot cues %s",g_ui.bank ? "E-H" : "A-D"); break;
    case ACT_HOT1: case ACT_HOT2: case ACT_HOT3: case ACT_HOT4:
    case ACT_HOT5: case ACT_HOT6: case ACT_HOT7: case ACT_HOT8:
        deck_hot(A, a - ACT_HOT1 + (a <= ACT_HOT4 ? 4 * g_ui.bank : 0)); break;
    case ACT_MIXER:
        if (layout_single_deck()) { g_ui.hot_open = 0; g_ui.mixer_open ^= 1; }
        else g_set.hide_mixer ^= 1;
        break;
    case ACT_A_CUE: deck_cue_down(A); break;          case ACT_B_CUE: deck_cue_down(B); break;
    case ACT_A_PLAY: deck_play(A); break;             case ACT_B_PLAY: deck_play(B); break;
    case ACT_A_SYNC: deck_sync_toggle(A); break;      case ACT_B_SYNC: deck_sync_toggle(B); break;
    case ACT_A_LOOP: deck_loop_toggle(A); break;      case ACT_B_LOOP: deck_loop_toggle(B); break;
    case ACT_A_LOOP_X2: deck_loop_scale(A, 2.f); break;   case ACT_B_LOOP_X2: deck_loop_scale(B, 2.f); break;
    case ACT_A_LOOP_HALF: deck_loop_scale(A, .5f); break; case ACT_B_LOOP_HALF: deck_loop_scale(B, .5f); break;
    case ACT_A_KEYLOCK: deck_keylock_toggle(A); break; case ACT_B_KEYLOCK: deck_keylock_toggle(B); break;
    case ACT_A_HPF: deck_hpf_toggle(A); break;        case ACT_B_HPF: deck_hpf_toggle(B); break;
    case ACT_A_TEMPO0: deck_tempo_reset(A); break;    case ACT_B_TEMPO0: deck_tempo_reset(B); break;
    case ACT_A_JUMP_FWD: deck_beat_jump(A, layout_single_deck() ? g_set.jump_beats : 16); break; case ACT_B_JUMP_FWD: deck_beat_jump(B, 16); break;
    case ACT_A_JUMP_BACK: deck_beat_jump(A, layout_single_deck() ? -g_set.jump_beats : -16); break; case ACT_B_JUMP_BACK: deck_beat_jump(B, -16); break;
    case ACT_A_PFL: pfl_toggle(0); break;             case ACT_B_PFL: pfl_toggle(1); break;
    case ACT_A_KILL_HI: eq_kill(0, 0); break;         case ACT_B_KILL_HI: eq_kill(1, 0); break;
    case ACT_A_KILL_MID: eq_kill(0, 1); break;        case ACT_B_KILL_MID: eq_kill(1, 1); break;
    case ACT_A_KILL_LOW: eq_kill(0, 2); break;        case ACT_B_KILL_LOW: eq_kill(1, 2); break;
    case ACT_A_EQ_RESET: eq_reset(0); break;          case ACT_B_EQ_RESET: eq_reset(1); break;
    case ACT_A_GAIN_UP: gain_step(0, 1); break;       case ACT_B_GAIN_UP: gain_step(1, 1); break;
    case ACT_A_GAIN_DOWN: gain_step(0, -1); break;    case ACT_B_GAIN_DOWN: gain_step(1, -1); break;
    case ACT_A_GAIN_RESET: gain_step(0, 0); break;    case ACT_B_GAIN_RESET: gain_step(1, 0); break;
    case ACT_XF_LEFT:  g_eng.xfade -= 0.05f; if (g_eng.xfade < 0) g_eng.xfade = 0; break;
    case ACT_XF_RIGHT: g_eng.xfade += 0.05f; if (g_eng.xfade > 1) g_eng.xfade = 1; break;
    case ACT_XF_A: g_eng.xfade = 0.f; ui_toast("CROSSFADER: A"); break;
    case ACT_XF_B: g_eng.xfade = 1.f; ui_toast("CROSSFADER: B"); break;
    case ACT_XF_CENTRE: g_eng.xfade = .5f; ui_toast("CROSSFADER: centre"); break;
    case ACT_A_STEM_VOC: case ACT_A_STEM_DRM: case ACT_A_STEM_BAS: case ACT_A_STEM_INS: stem_toggle(0, a - ACT_A_STEM_VOC); break;
    case ACT_B_STEM_VOC: case ACT_B_STEM_DRM: case ACT_B_STEM_BAS: case ACT_B_STEM_INS: stem_toggle(1, a - ACT_B_STEM_VOC); break;
    case ACT_A_STEMS_ALL: stems_all(0); break;
    case ACT_B_STEMS_ALL: stems_all(1); break;
    case ACT_ZOOM_IN: zoom_step(-1); break;
    case ACT_ZOOM_OUT: zoom_step(+1); break;
    case ACT_QUANTIZE: g_eng.quantize = !g_eng.quantize; g_set.quantize = g_eng.quantize; ui_toast("QUANTIZE %s", g_eng.quantize ? "ON" : "OFF"); break;
    case ACT_BROWSER: g_ui.browser = 1; break;
    case ACT_MASTER_UP: case ACT_MASTER_DOWN: case ACT_MASTER_RESET:
        master_manual(a == ACT_MASTER_RESET ? 0 : roundf(g_eng.master_db) + (a == ACT_MASTER_UP ? 1 : -1));
        g_set.headroom_db = (int)lroundf(g_eng.master_db);
        if (g_eng.mg_on) ui_toast("MASTER %+.0f dB  (auto %+.1f dB)", g_eng.master_db, g_eng.mg_auto);
        else ui_toast("MASTER %+.0f dB", g_eng.master_db);
        break;
    }
}

static void action_up(int a) {
    if (remote_library_client() && (a == ACT_A_CUE || a == ACT_B_CUE)) {
        link_remote_command(LINK_CMD_CUE_UP,0);
        return;
    }
    if (a >= ACT_HOT1 && a <= ACT_HOT8)
        deck_perform(&g_eng.deck[0], ACT_HOT1 + (a - ACT_HOT1) % 4, 0);
    if (a >= ACT_SLIP && a <= ACT_SLIP_REV)
        deck_perform(&g_eng.deck[0],a,0);
    if (a == ACT_A_CUE) deck_cue_up(&g_eng.deck[0]);
    else if (a == ACT_B_CUE) deck_cue_up(&g_eng.deck[1]);
}

static void release_action(int a) {
    if (!mapping_action_held(a)) action_up(a);
}

void mapping_action_press(int a) {
    if (a <= 0 || a >= NACT) return;
    g_input_held[a] = 1;
    action_down(a);
}
void mapping_action_release(int a) {
    if (a <= 0 || a >= NACT) return;
    g_input_held[a] = 0;
    release_action(a);
}

/* Touch performance controls are a different source from resolved inputs. */
void mapping_action(int a, int down) {
    if (a <= 0 || a >= NACT) return;
    g_pointer_held[a] = !!down;
    if (down) action_down(a); else release_action(a);
}

/* faders and knobs: v 0..127 */
static float wheel[2];
static Uint32 wheel_at[2];
float mapping_jog(int k) {
    return SDL_GetTicks()-wheel_at[k]<80 ? wheel[k] : 0;
}
static void action_value(int a, int v) {
    if (a>=ACT_A_JOG && a<=ACT_B_JOG64) {
        int k=action_deck(a);
        if (k && layout_single_deck()) return;
        int delta=a>=ACT_A_JOG64 ? v-64 : v<64 ? v : v-128;
        wheel[k]=fmaxf(-1,fminf(1,delta*.16f));
        wheel_at[k]=SDL_GetTicks();
        return;
    }
    if (g_set.single==2) {
        int i = -1;
        if (a==ACT_A_VOL || a==ACT_B_VOL) i=a==ACT_A_VOL?4:9;
        if (a==ACT_A_GAIN || a==ACT_B_GAIN) i=a==ACT_A_GAIN?0:5;
        if (a>=ACT_A_EQ_HI && a<=ACT_B_EQ_LOW)
            i=a>=ACT_B_EQ_HI ? 6+a-ACT_B_EQ_HI : 1+a-ACT_A_EQ_HI;
        if (i>=0) {
            float f=(i%5==4) ? v/127.f : abs(v-64)<=1 ? .5f : (v-1)/126.f;
            mixer_set(i,f); return;
        }
    }
    if (layout_single_deck() && action_deck(a) == 1) return;
    float x = v / 127.f;
    switch (a) {
    case ACT_XFADER: g_eng.xfade = x; break;
    case ACT_A_VOL: g_eng.deck[0].volume = x; break;
    case ACT_B_VOL: g_eng.deck[1].volume = x; break;
    case ACT_A_FX: case ACT_B_FX: {                  /* centre detent = off */
        float f = (v - 64) / 63.f; if (fabsf(f) < 0.03f) f = 0; if (f < -1) f = -1;
        g_midi_fx[a == ACT_B_FX] = f; break;
    }
    case ACT_A_TEMPO: case ACT_B_TEMPO: {
        Deck *d = &g_eng.deck[a == ACT_B_TEMPO];
        float f = (v - 64) / 63.f; if (abs(v - 64) <= 1) f = 0; if (f < -1) f = -1;
        deck_tempo_nudge(d, f * d->range - d->tempo); break;
    }
    case ACT_A_EQ_HI: case ACT_A_EQ_MID: case ACT_A_EQ_LOW:
    case ACT_B_EQ_HI: case ACT_B_EQ_MID: case ACT_B_EQ_LOW: {
        int k = a >= ACT_B_EQ_HI, band = (a - (k ? ACT_B_EQ_HI : ACT_A_EQ_HI));
        g_eng.deck[k].eq[band] = abs(v - 64) <= 1 ? 0.5f : x;      /* centre detent = 0 dB */
        break;
    }
    case ACT_A_GAIN: case ACT_B_GAIN:                   /* centre detent = 0 dB */
        deck_trim(&g_eng.deck[a == ACT_B_GAIN], abs(v - 64) <= 1 ? 0.f : (v - 64) / 63.f * 12.f); break;
    case ACT_MASTER_GAIN:                              /* centre detent = 0 dB; -12 .. +6 */
        master_manual(abs(v - 64) <= 1 ? 0.f : v < 64 ? (v - 64) / 64.f * 12.f : (v - 64) / 63.f * 6.f);
        g_set.headroom_db = (int)lroundf(g_eng.master_db); break;
    case ACT_A_STEM_VOC_VOL: case ACT_A_STEM_DRM_VOL: case ACT_A_STEM_BAS_VOL: case ACT_A_STEM_INS_VOL:
        g_eng.deck[0].stem_vol[a - ACT_A_STEM_VOC_VOL] = x; break;
    case ACT_B_STEM_VOC_VOL: case ACT_B_STEM_DRM_VOL: case ACT_B_STEM_BAS_VOL: case ACT_B_STEM_INS_VOL:
        g_eng.deck[1].stem_vol[a - ACT_B_STEM_VOC_VOL] = x; break;
    case ACT_CUE_MIX: g_eng.cue_mix = x; g_set.cue_mix = (int)lroundf(x * 100); break;
    case ACT_CUE_VOL: g_eng.cue_level = x; g_set.cue_level = (int)lroundf(x * 100); break;
    }
}

/* ---- pad --------------------------------------------------------------------- */
static int g_held_act[B_COUNT];

void mapping_pad_press(int btn, int layer) {
    if (!valid_button(btn)) return;
    int a = g_pad_map[valid_layer(layer) ? layer : LAYER_PLAIN][btn];
    if (a <= 0 || a >= NACT) return;
    g_held_act[btn] = a;
    action_down(a);
}
void mapping_pad_release(int btn) {
    if (!valid_button(btn)) return;
    int a = g_held_act[btn];
    g_held_act[btn] = 0;
    if (a) release_action(a);
}
int mapping_held_action(int btn) { return valid_button(btn) ? g_held_act[btn] : 0; }
int mapping_action_held(int act) {
    if (act <= 0 || act >= NACT) return 0;
    if (g_midi_held[act] || g_input_held[act] || g_pointer_held[act]) return 1;
    for (int b = 0; b < B_COUNT; b++) if (g_held_act[b] == act) return 1;
    return 0;
}

int mapping_pad_of(int act, int *layer, int *btn) {
    return input_binding(IC_DECK, act, 0, layer, btn);
}
int mapping_layer_used(int layer) {
    if (!valid_layer(layer)) return 0;
    for (int b = 0; b < B_COUNT; b++) if (g_pad_map[layer][b]) return 1;
    return 0;
}

int mapping_hotcue_slot(int layer, int btn) {
    if (layer < 0 || layer >= NLAYERS || btn < 0 || btn >= B_COUNT) return -1;
    int a=g_pad_map[layer][btn];
    return a>=ACT_HOT1 && a<=ACT_HOT8 ? a-ACT_HOT1 : -1;
}

int input_editor_hotcue_slot(int action) {
    for (int i = 0; i < (int)(sizeof HOTCUE_BUTTONS / sizeof *HOTCUE_BUTTONS); i++)
        if (action == IA_UI(LAYER_START, HOTCUE_BUTTONS[i])) return i;
    return -1;
}

static int pad_count(int act) {
    int n = 0;
    for (int l = 0; l < NLAYERS; l++) for (int b = 0; b < B_COUNT; b++) n += g_pad_map[l][b] == act;
    return n;
}

int mapping_assign_pad(int act, int layer, int btn, char *msg, size_t n) {
    if (act <= 0 || act >= NACT || !valid_layer(layer) || !valid_button(btn)) {
        snprintf(msg, n, "That action, layer, or input is not available");
        return 0;
    }
    if (action_continuous(act)) { snprintf(msg, n, "This one is for a MIDI fader or knob"); return 0; }
    if (btn == B_SELECT) { snprintf(msg, n, "SELECT is the layer key -- pick another button"); return 0; }
    if (btn == B_START && layer != LAYER_PLAIN) {
        snprintf(msg, n, "START is a layer key -- pick another button"); return 0;
    }
    if (btn == B_START && g_default_start) {
        /* The legacy menu assigns the tap, leaving the layer key intact. */
        BindingEdit old = save_edit(IC_DECK);
        clear_pad(IC_DECK, act);
        g_pad_map[layer][btn] = act;
        if (!accept_edit(IC_DECK, &old, msg, n)) return 0;
        snprintf(msg, n, "%s -> %s", BNAME[btn], action_name(act));
        return 1;
    }
    return input_assign(IC_DECK, act, layer, 0, btn, 1, msg, n);
}

void mapping_clear(int act, char *msg, size_t n) {
    if (n) msg[0] = 0;
    if (act <= 0 || act >= NACT) return;
    if (act == ACT_BROWSER) snprintf(msg, n, "BROWSE keeps its button (MIDI cleared)");
    else if (!action_continuous(act)) input_clear(IC_DECK, act, 0, msg, n);
    midi_release_action(act);
    memset(&g_midi_map[act], 0, sizeof g_midi_map[act]);
}

void midi_bind_text(const MidiBind *m, char *b, size_t n) {
    if (m->type == 1) snprintf(b, n, "NOTE %d  ch %d", m->num, m->ch + 1);
    else if (m->type == 2) snprintf(b, n, "CC %d  ch %d", m->num, m->ch + 1);
    else snprintf(b, n, "--");
}

/* ---- save / load ------------------------------------------------------------- */
static int act_by_key(const char *k) {
    for (int a = 1; a < NACT; a++) if (!strcmp(ACT[a].key, k)) return a;
    return 0;
}
static int btn_by_name(const char *k) {
    for (int b = 0; b < B_COUNT; b++) if (!strcmp(BNAME[b], k)) return b;
    return -1;
}

static int name_index(const char *name, const char *const *names, int count) {
    for (int i = 0; i < count; i++) if (!strcmp(name, names[i])) return i;
    return -1;
}

int input_axis_option(const char *name, int fallback) {
    int i = name ? name_index(name, AXIS_NAMES, AXIS_COUNT) : -1;
    return i >= 0 && g_axis[i] >= 0 ? g_axis[i] : fallback;
}

int input_axis_set(const char *name, int value) {
    int i = name ? name_index(name, AXIS_NAMES, AXIS_COUNT) : -1;
    if (i < 0 || g_safe_bindings || value < 0 || value > (i == AXIS_DEADZONE ? 95 : 1)) return 0;
    g_axis[i] = value;
    g_input_revision++;
    return 1;
}

static int parse_int(const char *text, int *out) {
    char *end;
    errno = 0;
    long val = strtol(text, &end, 10);
    if (end == text || *end || errno == ERANGE || val < INT_MIN || val > INT_MAX) return 0;
    *out = (int)val;
    return 1;
}

static const char *input_action_key(InputContext ctx, int a, char key[32]) {
    if (!a) return "NONE";
    if (a >= IA_FOCUS) return EXTRA[a - IA_FOCUS].key;
    if (ctx == IC_DECK) return ACT[a].key;
    int slot = a - 1;
    snprintf(key, 32, "UI_%s_%s", LAYERS[slot / B_COUNT], BNAME[slot % B_COUNT]);
    return key;
}

static int input_action_by_key(InputContext ctx, const char *key) {
    if (!strcmp(key, "NONE")) return 0;
    for (int i = 0, a; (a = input_action_at(ctx, i)); i++) {
        char tmp[32];
        if (!strcmp(key, input_action_key(ctx, a, tmp))) return a;
    }
    return -1;
}

static int legacy_slot(int layer, int b, int a) {
    return a > 0 && a < NACT && !action_continuous(a) &&
           b != B_SELECT && !(b == B_START && layer != LAYER_PLAIN);
}

void mapping_save(void) {
    if (!g_path[0] || g_safe_bindings) return;
    char tmp[1200]; snprintf(tmp, sizeof tmp, "%s.tmp", g_path);
    FILE *f = fopen(tmp, "w");
    if (!f) { od2_log("mapping: cannot write %s", g_path); return; }
    fprintf(f, "# decks4all pad, keyboard & MIDI mapping. Edit in Settings > Mapping.\n");
    fprintf(f, "# OD2_SAFE_BINDINGS=1 uses defaults without changing this file.\n");
    for (int l = 0; l < NLAYERS; l++)
        for (int b = 0; b < B_COUNT; b++)
            if (legacy_slot(l, b, g_pad_map[l][b]))
                fprintf(f, "pad %s %s %s\n", LAYERS[l], BNAME[b], ACT[g_pad_map[l][b]].key);
    fprintf(f, "start_layer_saved 1\n");
    if (map_single) fprintf(f,"performance_layer_saved 1\nsingle_controls 2\n");
    for (int a = 1; a < NACT; a++) {
        MidiBind *m = &g_midi_map[a];
        if (m->type) fprintf(f, "midi %s %d %d %s\n", m->type == 1 ? "note" : "cc", m->ch + 1, m->num, ACT[a].key);
    }
    if (!g_default_select) fprintf(f, "dual select 0\n");
    if (!g_default_start) fprintf(f, "dual start 0\n");
    if (!g_default_editor_start) fprintf(f, "dual editor_start 0\n");
    for (int i = 0; i < AXIS_COUNT; i++)
        if (g_axis[i] >= 0) fprintf(f, "axis %s %d\n", AXIS_NAMES[i], g_axis[i]);
    int defaults[IC_COUNT][NLAYERS][B_COUNT];
    menu_defaults(defaults);
    for (int c = IC_DECK; c < IC_COUNT; c++) {
        for (int l = 0; l < NLAYERS; l++)
            for (int b = 0; b < B_COUNT; b++) {
                int a = *pad_slot(c, l, b);
                if (c == IC_DECK ? (!a || legacy_slot(l, b, a)) : a == defaults[c][l][b]) continue;
                char key[32];
                fprintf(f, "bind %s %s %s %s\n", CONTEXTS[c], LAYERS[l], BNAME[b], input_action_key(c, a, key));
            }
        for (int a = 1; a < IA_COUNT; a++) {
            KeyBinding k = g_key[c][a];
            if (!k.code) continue;
            char key[32];
            fprintf(f, "key %s %s %d %s\n", CONTEXTS[c], LAYERS[k.layer], k.code, input_action_key(c, a, key));
        }
    }
    int ok = !ferror(f);
    if (fclose(f) != 0) ok = 0;
    if (ok && plat_replace_file(tmp, g_path) == 0) {
        od2_log("mapping: saved");
    } else {
        remove(tmp);
        od2_log("mapping: cannot replace %s", g_path);
    }
}

void mapping_load(const char *data_dir) {
    snprintf(g_path, sizeof g_path, "%s/%s", data_dir, map_single ? "mapping-single.conf" : "mapping.conf");
    mapping_defaults();
    const char *safe = getenv("OD2_SAFE_BINDINGS");
    g_safe_bindings = safe && !strcmp(safe, "1");
    if (g_safe_bindings) {
        od2_log("mapping: safe bindings, ignoring %s", g_path);
        return;
    }
    FILE *f = fopen(g_path, "r");
    if (!f) return;
    int legacy[NLAYERS][B_COUNT] = {{0}};
    int extended[IC_COUNT][NLAYERS][B_COUNT];
    for (int c = 0; c < IC_COUNT; c++)
        for (int l = 0; l < NLAYERS; l++)
            for (int b = 0; b < B_COUNT; b++) extended[c][l][b] = -1;
    char line[256];
    int start_saved = 0, perf_saved = 0, single_controls = 0, have_legacy_pad = 0;
    int keep_select = 1, keep_start = 1, keep_editor_start = 1;
    while (fgets(line, sizeof line, f)) {
        char w1[32], w2[16], w3[32], w4[32], w5[32]; int ch, num;
        if (sscanf(line, " %31s", w1) != 1 || w1[0] == '#') continue;
        if (!strcmp(w1, "start_layer_saved")) { start_saved = 1; continue; }
        if (!strcmp(w1, "performance_layer_saved")) { perf_saved = 1; continue; }
        if (!strcmp(w1, "single_controls")) {
            if (sscanf(line, " %*s %31s", w3) == 1) parse_int(w3, &single_controls);
            continue;
        }
        if (!strcmp(w1, "pad") && sscanf(line, " %*s %15s %15s %31s", w2, w3, w4) == 3) {
            int b = btn_by_name(w3), a = act_by_key(w4), l = name_index(w2, LAYERS, NLAYERS);
            if (b >= 0 && l >= 0 && legacy_slot(l, b, a)) {
                legacy[l][b] = a;
                have_legacy_pad = 1;
            }
        } else if (!strcmp(w1, "midi") && sscanf(line, " %*s %15s %31s %31s %31s", w2, w3, w4, w5) == 4) {
            int a = act_by_key(w5);
            int type = !strcmp(w2, "note") ? 1 : !strcmp(w2, "cc") ? 2 : 0;
            if (a && type && parse_int(w3, &ch) && parse_int(w4, &num) &&
                ch >= 1 && ch <= 16 && num >= 0 && num <= 127) {
                g_midi_map[a].type = (uint8_t)type;
                g_midi_map[a].ch = (uint8_t)(ch - 1); g_midi_map[a].num = (uint8_t)num;
            }
        } else if (!strcmp(w1, "dual") && sscanf(line, " %*s %15s %15s", w2, w3) == 2 && !strcmp(w3, "0")) {
            if (!strcmp(w2, "select")) keep_select = 0;
            else if (!strcmp(w2, "start")) keep_start = 0;
            else if (!strcmp(w2, "editor_start")) keep_editor_start = 0;
        } else if (!strcmp(w1, "axis") && sscanf(line, " %*s %15s %31s", w2, w3) == 2) {
            int i = name_index(w2, AXIS_NAMES, AXIS_COUNT), value;
            if (i >= 0 && parse_int(w3, &value) && value >= 0 &&
                value <= (i == AXIS_DEADZONE ? 95 : 1)) g_axis[i] = value;
        } else if ((!strcmp(w1, "bind") || !strcmp(w1, "key")) &&
                   sscanf(line, " %*s %15s %15s %31s %31s", w2, w3, w4, w5) == 4) {
            int c = name_index(w2, CONTEXTS, IC_COUNT), l = name_index(w3, LAYERS, NLAYERS);
            if (c < 0 || l < 0) continue;
            int a = input_action_by_key(c, w5);
            if (a < 0 || (l != LAYER_PLAIN && (a == IA_SELECT_LAYER || a == IA_START_LAYER))) continue;
            if (!strcmp(w1, "bind")) {
                int b = btn_by_name(w4);
                if (b >= 0) extended[c][l][b] = a;
            } else if (a) {
                int code;
                if (!parse_int(w4, &code) || (code != -1 && !valid_key(code))) continue;
                int prev = code > 0 ? key_explicit(c, l, code) : 0;
                if (prev && prev != a) g_key[c][prev] = (KeyBinding){ .code = -1 };
                g_key[c][a] = (KeyBinding){ l, code };
            }
        }
    }
    int read_ok = !ferror(f);
    fclose(f);
    if (!read_ok) {
        mapping_defaults();
        od2_log("mapping: cannot read %s", g_path);
        return;
    }
    if (have_legacy_pad || start_saved || perf_saved) {
        int start_defaults[B_COUNT];
        memcpy(start_defaults, g_pad_map[LAYER_START], sizeof start_defaults);
        memcpy(g_pad_map, legacy, sizeof legacy);
        /* Match the 1.3 stock groups as a unit. Extended records can
         * explicitly replace or clear any of these positions. */
        int *p = g_pad_map[LAYER_PLAIN], *s = g_pad_map[LAYER_SELECT];
        const int *ep = extended[IC_DECK][LAYER_PLAIN], *es = extended[IC_DECK][LAYER_SELECT];
        if (map_single && single_controls < 2) {
            if (p[B_X] == ACT_A_LOOP && p[B_Y] == ACT_A_SYNC && p[B_R3] == ACT_MIXER &&
                p[B_L3] == ACT_BANK && !s[B_R3] && s[B_Y] == ACT_A_KEYLOCK &&
                ep[B_X] < 0 && ep[B_Y] < 0 && ep[B_R3] < 0 && ep[B_L3] < 0 &&
                es[B_R3] < 0 && es[B_Y] < 0) {
                p[B_X] = ACT_A_KEYLOCK; p[B_Y] = ACT_MIXER; p[B_R3] = ACT_A_SYNC;
                p[B_L3] = ACT_A_PFL; s[B_R3] = ACT_A_TEMPO0; s[B_Y] = ACT_A_LOOP;
            }
            if (p[B_LEFT] == ACT_PITCH_DOWN && p[B_RIGHT] == ACT_PITCH_UP &&
                s[B_UP] == ACT_A_GAIN_UP && s[B_DOWN] == ACT_A_GAIN_DOWN &&
                s[B_LEFT] == ACT_A_TEMPO0 && s[B_RIGHT] == ACT_QUANTIZE &&
                ep[B_LEFT] < 0 && ep[B_RIGHT] < 0 && es[B_UP] < 0 && es[B_DOWN] < 0 &&
                es[B_LEFT] < 0 && es[B_RIGHT] < 0) {
                p[B_LEFT] = ACT_XF_LEFT; p[B_RIGHT] = ACT_XF_RIGHT;
                s[B_LEFT] = ACT_XF_A; s[B_RIGHT] = ACT_XF_B;
                s[B_DOWN] = ACT_XF_CENTRE; s[B_UP] = ACT_QUANTIZE;
            }
        }
        if (map_single ? !perf_saved : !start_saved) {
            if (!map_single) stem_layer_defaults(start_defaults); /* Legacy 1.1 fallback. */
            for (int b = 0; b < B_COUNT; b++) {
                int a = start_defaults[b];
                if ((map_single ? a >= ACT_SYNC_MASTER : a != 0) &&
                    !g_pad_map[LAYER_START][b] && extended[IC_DECK][LAYER_START][b] < 0 &&
                    !pad_count(a)) g_pad_map[LAYER_START][b] = a;
            }
        }
    }
    /* A legacy file must still have a recovery binding should newer records
     * prove invalid. Do this repair only for the legacy baseline. */
    int baseline[NLAYERS][B_COUNT];
    memcpy(baseline, g_pad_map, sizeof baseline);
    if (!pad_count(ACT_BROWSER)) {
        int b = baseline[LAYER_PLAIN][B_START] ? -1 : B_START;
        for (int i = 0; i < B_COUNT && b < 0; i++)
            if (i != B_SELECT && !baseline[LAYER_PLAIN][i]) b = i;
        baseline[LAYER_PLAIN][b < 0 ? B_START : b] = ACT_BROWSER;
    }
    g_default_select = keep_select; g_default_start = keep_start;
    g_default_editor_start = keep_editor_start;
    for (int c = IC_DECK; c < IC_COUNT; c++) {
        int before[NLAYERS][B_COUNT];
        memcpy(before, c == IC_DECK ? baseline : context_pad(c), sizeof before);
        for (int l = 0; l < NLAYERS; l++)
            for (int b = 0; b < B_COUNT; b++)
                if (extended[c][l][b] >= 0) *pad_slot(c, l, b) = extended[c][l][b];
        if (!has_route(c, 0)) {
            memcpy(context_pad(c), before, sizeof before);
            if (c == IC_DECK) g_default_select = g_default_start = 1;
            if (c == IC_EDITOR) g_default_editor_start = 1;
            od2_log("mapping: repaired the %s pad recovery route", CONTEXTS[c]);
        }
        if (!has_route(c, 1)) {
            memset(g_key[c], 0, sizeof g_key[c]);
            od2_log("mapping: repaired the %s keyboard recovery route", CONTEXTS[c]);
        }
    }
    od2_log("mapping: loaded %s", g_path);
}

/* ---- MIDI input ---------------------------------------------------------------- */
static int    g_mfd = -1;
static char   g_mname[160];
static double g_mscan;
static int    g_learn = -1;
static MidiBind g_pending_midi;
static uint8_t g_st, g_d[2]; static int g_need, g_have, g_sysex;
static uint8_t g_ccbtn[16][128];                      /* last CC value, for CC used as a button */

static void midi_release_action(int a) {
    if (!g_midi_held[a]) return;
    g_midi_held[a] = 0;
    release_action(a);
}

static void midi_release_all(void) {
    for (int a = 1; a < NACT; a++) midi_release_action(a);
    memset(g_ccbtn, 0, sizeof g_ccbtn);
    memset(wheel, 0, sizeof wheel);
    memset(g_midi_fx, 0, sizeof g_midi_fx);
}

const char *mapping_midi_device(void) { return g_mfd >= 0 ? g_mname : NULL; }
void mapping_midi_learn(int act) {
    g_learn = act > 0 && act < NACT ? act : -1;
    g_pending_midi = (MidiBind){0};
}
int  mapping_midi_learning(void) { return g_learn; }

int mapping_midi_pending(MidiBind *binding) {
    if (g_learn < 0 || !g_pending_midi.type) return 0;
    if (binding) *binding = g_pending_midi;
    return 1;
}

int mapping_midi_commit(void) {
    MidiBind m;
    if (!mapping_midi_pending(&m)) return 0;
    for (int a = 1; a < NACT; a++) {
        if (g_midi_map[a].type == m.type && g_midi_map[a].ch == m.ch && g_midi_map[a].num == m.num) {
            midi_release_action(a);
            g_midi_map[a] = (MidiBind){0};
        }
    }
    midi_release_action(g_learn);
    g_midi_map[g_learn] = m;
    mapping_midi_learn(-1);
    g_input_revision++;
    return 1;
}

static void midi_open(void) {
    if (plat_midi_open(g_mname, sizeof g_mname)) {
        g_mfd = 1;
        g_st = 0; g_have = 0; g_sysex = 0;
        od2_log("midi: opened %s", g_mname);
        ui_toast("MIDI: %s connected", g_mname);
    }
}

static void midi_message(int type, int ch, int num, int val) {
    /* type 1 note on, 0 note off, 2 CC */
    int learning = g_learn > 0;
    int cc_only = g_learn >= ACT_A_JOG && g_learn <= ACT_B_JOG64;
    if (learning && !g_pending_midi.type && (type == 2 || (type == 1 && !cc_only)))
        g_pending_midi = (MidiBind){ (uint8_t)type, (uint8_t)ch, (uint8_t)num };
    int t = type == 2 ? 2 : 1;
    for (int a = 1; a < NACT; a++) {
        MidiBind *m = &g_midi_map[a];
        if (m->type != t || m->ch != ch || m->num != num) continue;
        if (learning) {
            /* Capture never presses a mapped action, but allow a release. */
            if (type == 0 || (type == 2 && val < 64)) midi_release_action(a);
            continue;
        }
        if (action_continuous(a)) action_value(a, type == 0 ? 0 : val);
        else if (t == 1) {
            if (type == 1) { g_midi_held[a] = 1; action_down(a); }
            else midi_release_action(a);
        }
        else {                                        /* CC as a button: crossing 64 */
            int was = g_ccbtn[ch][num] >= 64, now = val >= 64;
            if (now && !was) { g_midi_held[a] = 1; action_down(a); }
            else if (!now && was) midi_release_action(a);
        }
    }
    if (type == 2) g_ccbtn[ch][num] = (uint8_t)val;
}

static void midi_bytes(const uint8_t *buf, int r) {
    for (int i = 0; i < r; i++) {
        uint8_t b = buf[i];
        if (b >= 0xF8) {
            if (b == 0xF8) mclock_pulse();
            else if (b == 0xFA) { g_mclock.running = 1; g_mclock.pulses = 0; }
            else if (b == 0xFB) g_mclock.running = 1;
            else if (b == 0xFC) { g_mclock.running = 0; g_mclock.count = 0; }
            continue;
        }
        if (b >= 0xF0) { g_st = 0; g_sysex = b == 0xF0; continue; }
        if (g_sysex) continue;
        if (b & 0x80) { g_st = b; g_have = 0; g_need = (b & 0xE0) == 0xC0 ? 1 : 2; continue; }
        if (!g_st) continue;
        g_d[g_have++] = b;
        if (g_have < g_need) continue;
        g_have = 0;                                   /* running status keeps g_st */
        int hi = g_st & 0xF0, ch = g_st & 0x0F;
        if (hi == 0x90) midi_message(g_d[1] ? 1 : 0, ch, g_d[0], g_d[1]);
        else if (hi == 0x80) midi_message(0, ch, g_d[0], 0);
        else if (hi == 0xB0) midi_message(2, ch, g_d[0], g_d[1]);
    }
}
void mapping_midi_inject(const uint8_t *b, int n) { midi_bytes(b, n); }

/* returns the number of MIDI bytes handled (the main loop treats them as input) */
int mapping_midi_poll(void) {
    double now = now_seconds();
    if (g_mfd < 0) {
        if (now - g_mscan > 2.0) { g_mscan = now; midi_open(); }
        return 0;
    }
    uint8_t buf[512];
    int total = 0;
    for (int guard = 0; guard < 8; guard++) {
        int r = plat_midi_read(buf, sizeof buf);
        if (r < 0) {
            od2_log("midi: %s gone", g_mname);
            ui_toast("MIDI: %s disconnected", g_mname);
            midi_release_all();
            plat_midi_close(); g_mfd = -1; g_mscan = now;
            return total;
        }
        midi_bytes(buf, r); total += r;
        if (r < (int)sizeof buf) break;
    }
    return total;
}
