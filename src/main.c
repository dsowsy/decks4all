/* decks4all -- Copyright (C) 2026 Kim Schultz (@kimschultz.jpg, kimschultz.com.br)
 * SPDX-License-Identifier: GPL-3.0-or-later -- see LICENSE */
/* decks4all: entry point, pad input, frame loop, offline test mode.
 *
 * Input: press() / release() get every pad button (and the keyboard, mapped
 * onto the same buttons); on the deck screen they go through the mapping
 * (mapping.c: three layers, plain / SELECT held / START held), on the other
 * screens each screen handles its buttons here (browser, settings pages,
 * editor). continuous() reads the sticks every frame.
 *
 * Frame loop: draw only when something changed or plays; idle for 2 s drops
 * to ~15 fps, 3 s more to ~4 fps (battery and heat on the handheld).
 *
 * Test mode (OD2_TEST=1, run_test): no audio device, no window; the engine is
 * rendered block by block as fast as it goes and a script drives it:
 * OD2_SCRIPT="0:A.play,5:shot=a.png". run_cmd() is the command list -- a new
 * command is one more IS("name") line there. See docs/ARCHITECTURE.md. */
#define _GNU_SOURCE
#include "od2.h"
#ifdef OD2_DRAWCOUNT
#include "../test/drawcount.h"
DrawCount g_drawcount;                          /* make drawcount: see test/drawcount.h */
#endif
#include "plat.h"
#include "input.h"
#include "access_ui.h"
#include "../third_party/stb_image_write.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

double now_seconds(void) {
#if defined(_WIN32)
    static double inv; if (!inv) inv = 1.0 / (double)SDL_GetPerformanceFrequency();
    return (double)SDL_GetPerformanceCounter() * inv;
#else
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
#endif
}

/* SDL_Delay is intentionally coarse on handheld Linux: asking it for one
 * millisecond can sleep for 2--4 ms and makes the jog/waveform frame cadence
 * visibly uneven. Sleep while there is useful work left, then finish the last
 * couple of milliseconds with a short monotonic spin. Audio remains in SDL's
 * callback thread; this only stabilizes the UI pacing deadline. */
static void pace_until(double deadline) {
    for (;;) {
        double left = deadline - now_seconds();
        if (left <= 0) return;
        if (left > 0.002) {
            Uint32 ms = (Uint32)((left - 0.001) * 1000.0);
            if (ms > 0) { SDL_Delay(ms); continue; }
        }
        /* A bounded sub-millisecond spin avoids SDL timer quantization. */
        while (now_seconds() < deadline) { }
        return;
    }
}
void od2_log(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    fprintf(stderr, "[%8.2f] ", now_seconds());
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

static int envi(const char *k, int d) { const char *v = getenv(k); return v && *v ? atoi(v) : d; }
static float envf(const char *k, float d) { const char *v = getenv(k); return v && *v ? (float)atof(v) : d; }
static const char *envs(const char *k, const char *d) { const char *v = getenv(k); return v && *v ? v : d; }

static char g_music[1024], g_data[1024], g_cache[1024];
static int  g_pending_cue[2];
static int  g_quit;

/* ---- pad ----------------------------------------------------------------- */
/* Logical buttons are named by the LABEL printed on the R36 Ultra, which is
 * Nintendo-style: A right, B bottom, X top, Y left. Physical positions come
 * from ROCKNIX's own map (DEVICE_BTN_EAST etc.), passed in by the launcher. */
const char *BNAME[B_COUNT] = { "A", "B", "X", "Y", "L1", "R1", "L2", "R2", "SELECT", "START",
                               "L3", "R3", "UP", "DOWN", "LEFT", "RIGHT" };
static int    g_map[64];
static int    g_held[B_COUNT];
static Uint32 g_down_at[B_COUNT], g_repeat_at[B_COUNT];
static int    g_axis[4];
static double g_last_input;              /* idle throttling: last button / stick activity */
static double g_start;
static float  g_inv[4];
static SDL_Joystick *g_joy;
static SDL_GameController *g_gc;          /* desktop: any standard gamepad, by position */
int g_desktop;                             /* not started by the PortMaster launcher */
static int g_pad_native;                   /* raw joystick indices (ROCKNIX map / pad.conf) */
int g_single_stick, g_stick_focus, g_fine_scrub; /* read by UI */
static int g_stick_disabled, g_stick_swap;
static float g_deadzone = 0.14f;
static unsigned g_axis_revision;
static int g_select_alone, g_select_screen, g_stick_neutral_required;
int g_active_layer;
static int g_test_clock;
static Uint32 g_test_ms;
static Uint32 input_ticks(void) { return g_test_clock ? g_test_ms : SDL_GetTicks(); }

static void stick_config(void) {
    g_single_stick = !strcmp(envs("OD2_STICK_LAYOUT", "dual"), "single");
    g_stick_disabled = envi("OD2_STICK_DISABLED", !input_axis_option("enabled", 1));
    g_stick_swap = envi("OD2_STICK_SWAP_AXES", input_axis_option("swap", 0));
    g_inv[0] = envi("OD2_INVERT_LX", input_axis_option("invert_x", 0)) ? -1 : 1;
    g_inv[1] = envi("OD2_INVERT_LY", input_axis_option("invert_y", 0)) ? -1 : 1;
    g_deadzone = fmaxf(0.f, fminf(0.95f, envf("OD2_DEADZONE", input_axis_option("deadzone", 14) / 100.f)));
    g_axis_revision = input_revision();
}
static int pad_native(void) {
    const char *p = getenv("OD2_PAD");
    if (p && !strcmp(p, "native")) return 1;
    if (p && !strcmp(p, "gc")) return 0;
    static const char *K[] = { "OD2_BTN_EAST", "OD2_BTN_SOUTH", "OD2_BTN_NORTH", "OD2_BTN_WEST", "OD2_BTN_START", "OD2_BTN_SELECT" };
    for (size_t i = 0; i < sizeof K / sizeof K[0]; i++) if (getenv(K[i]) && *getenv(K[i])) return 1;
    return 0;
}

static void pad_config(void) {
    for (int i = 0; i < 64; i++) g_map[i] = -1;
    struct { const char *env; int def; int btn; } m[] = {
        { "OD2_BTN_EAST", 1, B_A }, { "OD2_BTN_SOUTH", 0, B_B }, { "OD2_BTN_NORTH", 2, B_X }, { "OD2_BTN_WEST", 3, B_Y },
        { "OD2_BTN_L1", 4, B_L1 }, { "OD2_BTN_R1", 5, B_R1 }, { "OD2_BTN_L2", 6, B_L2 }, { "OD2_BTN_R2", 7, B_R2 },
        { "OD2_BTN_SELECT", 8, B_SELECT }, { "OD2_BTN_START", 9, B_START },
        { "OD2_BTN_L3", 11, B_L3 }, { "OD2_BTN_R3", 12, B_R3 },
        { "OD2_BTN_UP", 13, B_UP }, { "OD2_BTN_DOWN", 14, B_DOWN }, { "OD2_BTN_LEFT", 15, B_LEFT }, { "OD2_BTN_RIGHT", 16, B_RIGHT },
    };
    for (size_t i = 0; i < sizeof m / sizeof m[0]; i++) {
        int idx = envi(m[i].env, m[i].def);
        if (idx >= 0 && idx < 64) g_map[idx] = m[i].btn;
    }
    g_axis[0] = envi("OD2_AXIS_LX", 0); g_axis[1] = envi("OD2_AXIS_LY", 1);
    g_axis[2] = envi("OD2_AXIS_RX", 2); g_axis[3] = envi("OD2_AXIS_RY", 3);
    g_inv[0] = envi("OD2_INVERT_LX", 0) ? -1 : 1; g_inv[1] = envi("OD2_INVERT_LY", 0) ? -1 : 1;
    g_inv[2] = envi("OD2_INVERT_RX", 0) ? -1 : 1; g_inv[3] = envi("OD2_INVERT_RY", 0) ? -1 : 1;
}

static float g_fake_axis[4]; static int g_fake_on;   /* test mode: stickAx= etc. */
static float axis(int a) {
    float v;
    if (g_stick_disabled || (g_single_stick && a >= 2)) return 0;
    if (g_stick_swap) a ^= 1;
    if (g_fake_on) return a < 2 ? g_fake_axis[a] * g_inv[a] : g_fake_axis[a];
    if (g_gc) {
        static const SDL_GameControllerAxis ax[4] = { SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY,
                                                      SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY };
        v = SDL_GameControllerGetAxis(g_gc, ax[a]) / 32767.f;
    } else if (g_joy) v = SDL_JoystickGetAxis(g_joy, g_axis[a]) / 32767.f;
    else return 0;
    v *= g_inv[a];
    float dz = g_deadzone, av = fabsf(v);
    if (av < dz) return 0;
    v = (v < 0 ? -1 : 1) * (av - dz) / (1 - dz);
    return v > 1 ? 1 : v < -1 ? -1 : v;
}

static int stick_centered(void) { return axis(0) == 0 && axis(1) == 0; }
static int stick_screen(void) {
    return g_ui.settings ? 3 : g_ed.open ? 2 : g_ui.browser ? 1 : 0;
}

/* ---- actions ------------------------------------------------------------- */

static void browse_to(const char *dir, const char *select_path);
static void load_to(int k) {
    int reference=g_set.single==1 && k==1;
    if (layout_single_deck()) k = 0;
    if (g_lib.n == 0) return;
    if (g_lib.e[g_ui.sel].kind != LIB_TRACK) {         /* a folder: open it */
        char p[1024]; snprintf(p, sizeof p, "%s", g_lib.e[g_ui.sel].path);
        browse_to(p, NULL); return;
    }
    if (reference) {
        guide_select(g_lib.e[g_ui.sel].path,g_lib.e[g_ui.sel].title);
        g_ui.browser=0; return;
    }
    Deck *d = &g_eng.deck[k];
    if (d->playing) { ui_toast("DECK %c is playing -- pause it to load", 'A' + k); return; }
    LibEntry *e = &g_lib.e[g_ui.sel];
    Track *t = track_load(e->path, g_eng.rate, g_cache, 1);
    deck_load(d, t);
    g_pending_cue[k] = 1;
    g_ui.browser = 0;
    ui_toast("DECK %c: %s", 'A' + k, e->title);
}
static void service_remote_library_request(void) {
    if (g_set.sharing != 3 || remote_library_client()) return;
    int ix=link_remote_library_take_request(); if (ix<0) return;
    if(ix>=g_lib.n) return;
    if(g_lib.e[ix].kind!=LIB_TRACK) {
        char dir[1024];
        snprintf(dir,sizeof dir,"%s",g_lib.e[ix].path);
        browse_to(dir,NULL);
        return;
    }
    int saved=g_ui.sel, browser=g_ui.browser;
    g_ui.sel=ix; load_to(link_remote_library_request_deck());
    g_ui.sel=saved; g_ui.browser=browser;
}
void remote_grid_open(int row) {
    if (!library_host() || row<0 || row>=g_lib.n || g_lib.e[row].kind!=LIB_TRACK) return;
    editor_open(g_lib.e[row].path,g_cache);
}

/* re-sort the folder, keeping the highlighted entry under the cursor */
static void browser_sort(int mode) {
    char keep[1024] = "";
    if (g_lib.n > 0 && g_ui.sel >= 0 && g_ui.sel < g_lib.n) snprintf(keep, sizeof keep, "%s", g_lib.e[g_ui.sel].path);
    g_set.sort = mode;
    library_sort(mode);
    for (int i = 0; i < g_lib.n; i++) if (!strcmp(g_lib.e[i].path, keep)) { g_ui.sel = i; break; }
}

/* sorts by analysis results (BPM, length) settle once the folder is analysed */
static void browser_resort_when_analysed(void) {
    static int was_done = 1;
    int done = atomic_load(&g_lib.done);
    if (done && !was_done && (g_set.sort == SORT_BPM || g_set.sort == SORT_BPM_DESC || g_set.sort == SORT_LENGTH)) browser_sort(g_set.sort);
    was_done = done;
}

static void browser_press(int b, int layer) {
    if (layer == LAYER_SELECT && b == B_R2) {
        playlist_export_json(); playlist_export_rekordbox();
        ui_toast("PLAYLIST EXPORTED (JSON + REKORDBOX)");
        return;
    }
    if (remote_library_client()) {
        int n = link_remote_library_count();
        const RemoteLibEntry *entry = link_remote_library_entry(g_ui.sel);
        const RemoteLibEntry *first = link_remote_library_entry(0);
        if (b == B_START) g_ui.browser = 0;
        else if (b == B_R2) g_ui.settings = 1;
        else if (b == B_UP) g_ui.sel--;
        else if (b == B_DOWN) g_ui.sel++;
        else if (b == B_L1) g_ui.sel -= 10;
        else if (b == B_R1) g_ui.sel += 10;
        else if (b == B_L2 && entry && entry->kind == LIB_TRACK) {
            link_remote_command(LINK_CMD_GRID_OPEN, (float)g_ui.sel);
            ui_toast("OPENING HOST GRID EDITOR");
        }
        else if (b == B_LEFT && first && first->kind == LIB_UP)
            link_remote_library_request(0, assigned_deck_b());
        else if ((b == B_Y || b == B_B || b == B_RIGHT || b == B_A) && entry) {
            link_remote_library_request(g_ui.sel, assigned_deck_b());
            ui_toast(entry->kind == LIB_TRACK ? "LOADING ON HOST" : "OPENING FOLDER");
        }
        if (g_ui.sel < 0 || !n) g_ui.sel = 0;
        else if (g_ui.sel >= n) g_ui.sel = n - 1;
        return;
    }
    if (layer == LAYER_SELECT && (b == B_UP || b == B_DOWN)) {
        browser_sort((g_set.sort + (b == B_DOWN ? 1 : NSORT - 1)) % NSORT);
        ui_toast("SORT: %s", SORT_NAMES[g_set.sort]);
        settings_save();
        return;
    }
    switch (b) {
    case B_RIGHT: if (g_lib.n > 0 && g_lib.e[g_ui.sel].kind != LIB_TRACK) load_to(0); break;
    case B_LEFT:
        if (g_lib.n > 0 && g_lib.e[0].kind == LIB_UP) {   /* up a folder, keeping the one we came from selected */
            char up[1024], from[1024];
            snprintf(up, sizeof up, "%s", g_lib.e[0].path); snprintf(from, sizeof from, "%s", g_lib.root);
            browse_to(up, from);
        }
        break;
    case B_UP:    g_ui.sel--; break;
    case B_DOWN:  g_ui.sel++; break;
    case B_L1:    g_ui.sel -= 10; break;
    case B_R1:    g_ui.sel += 10; break;
    case B_Y:     load_to(0); break;
    case B_B:     load_to(1); break;
    case B_X:     deck_play(&g_eng.deck[0]); break;
    case B_A:     deck_play(&g_eng.deck[!layout_single_deck()]); break;
    case B_START: g_ui.browser = 0; break;
    case B_R2:    g_ui.settings = 1; break;
    case B_L2:
        if (g_lib.n > 0 && g_lib.e[g_ui.sel].kind == LIB_TRACK) {
            if (layer == LAYER_SELECT) { if (playlist_add(g_lib.e[g_ui.sel].path,g_lib.e[g_ui.sel].title)) ui_toast("ADDED TO QUICK PLAYLIST"); else ui_toast("ALREADY IN QUICK PLAYLIST"); }
            else editor_open(g_lib.e[g_ui.sel].path, g_cache);
        }
        break;
    }
    if (g_ui.sel < 0 || !g_lib.n) g_ui.sel = 0;
    else if (g_ui.sel >= g_lib.n) g_ui.sel = g_lib.n - 1;
}

/* ---- settings submenus ------------------------------------------------------- */
static void mapping_menu_press(int b) {
    ui_mapping_press(b);
}

static void audio_menu_press(int b) {
    switch (b) {
    case B_UP:    g_ui.sub_sel = (g_ui.sub_sel + NAUDIO - 1) % NAUDIO; break;
    case B_DOWN:  g_ui.sub_sel = (g_ui.sub_sel + 1) % NAUDIO; break;
    case B_LEFT:  audio_row_change(g_ui.sub_sel, -1); break;
    case B_RIGHT: case B_A: audio_row_change(g_ui.sub_sel, +1); break;
    case B_B: case B_START: g_ui.sub = 0; settings_save(); break;
    }
}

/* leaving Settings: save, and if the BPM range changed, re-analyse the folder
 * on screen (other folders follow when they are opened: their cached results
 * carry the old range and count as not analysed) */
static void settings_close(void) {
    g_ui.settings = 0;
    settings_save();
    if (g_ui.reanalyse) {
        g_ui.reanalyse = 0;
        char d[1024]; snprintf(d, sizeof d, "%s", g_lib.root);
        int keep = g_ui.sel;
        library_reopen(d);
        g_ui.sel = keep < g_lib.n ? keep : 0;
        int lo = atomic_load(&g_bpm_lo);
        if (lo) ui_toast("Re-analysing this folder for %d - %d BPM", lo, 2 * lo);
        else ui_toast("Re-analysing this folder (BPM range AUTO)");
    }
}

static void gain_menu_press(int b) {
    switch (b) {
    case B_UP:    g_ui.sub_sel = (g_ui.sub_sel + NGAINROWS - 1) % NGAINROWS; break;
    case B_DOWN:  g_ui.sub_sel = (g_ui.sub_sel + 1) % NGAINROWS; break;
    case B_LEFT:  gain_row_change(g_ui.sub_sel, -1); break;
    case B_RIGHT: case B_A: gain_row_change(g_ui.sub_sel, +1); break;
    case B_B: case B_START: g_ui.sub = 0; settings_save(); break;
    }
}

/* Stems and Layout: plain row pages */
static void rows_menu_press(int b, int n, void (*change)(int, int)) {
    switch (b) {
    case B_UP:    g_ui.sub_sel = (g_ui.sub_sel + n - 1) % n; break;
    case B_DOWN:  g_ui.sub_sel = (g_ui.sub_sel + 1) % n; break;
    case B_LEFT:  change(g_ui.sub_sel, -1); break;
    case B_RIGHT: case B_A: change(g_ui.sub_sel, +1); break;
    case B_B: case B_START: g_ui.sub = 0; settings_save(); break;
    }
}

static int settings_sub_rows(int sub) {
    switch (sub) {
    case 4: return NGAINROWS;
    case 5: return NSTEMROWS;
    case 6: return NLAYOUTROWS + ACCESS_LAYOUT_ROWS;
    case 7: return LINK_ROWS;
    case 8: return DVS_ROWS;
    default: return NAUDIO;
    }
}

static void settings_move(int dir) {
    int n = ui_settings_rows();
    g_ui.set_sel = (g_ui.set_sel + n + dir) % n;
}

static void settings_display_change(int dir, int confirm) {
    int setting = ui_settings_entry(g_ui.set_sel);
    if (setting == NSETTINGS) {
        if (confirm) { settings_save(); g_quit = 1; }
    } else if (setting >= 0) settings_change(setting, dir);
}

static void settings_press(int b) {
    if (g_ui.sub == 1) { mapping_menu_press(b); return; }
    if (g_ui.sub >= 5 && g_ui.sub <= 8) {
        static void (*const change[])(int, int) = { stem_row_change, layout_row_change, link_change, dvs_change };
        rows_menu_press(b, settings_sub_rows(g_ui.sub), change[g_ui.sub - 5]); return;
    }
    if (g_ui.sub == 2) { audio_menu_press(b); return; }
    if (g_ui.sub == 4) { gain_menu_press(b); return; }
    if (g_ui.sub == 3) {                               /* credits: scroll, back */
        if (b == B_UP && g_ui.sub_scroll > 0) g_ui.sub_scroll--;
        else if (b == B_DOWN) g_ui.sub_scroll++;       /* clamped when drawn */
        else if (b == B_B || b == B_START || b == B_A) g_ui.sub = 0;
        return;
    }
    switch (b) {
    case B_UP:    settings_move(-1); break;
    case B_DOWN:  settings_move(+1); break;
    case B_LEFT:  settings_display_change(-1, 0); break;
    case B_RIGHT: case B_A: settings_display_change(+1, 1); break;
    case B_B: case B_R2: case B_START: settings_close(); break;
    }
}

/* ---- grid editor input ---------------------------------------------------- */
static const float ED_ZOOMS[] = { 1, 2, 4, 8, 16 };

static void editor_bpm_step(double d) {
    Track *t = g_ed.t; if (!t) return;
    double b = t->bpm > 0 && atomic_load(&t->analysed) == 1 ? t->bpm : 120;
    editor_bpm_set(round((b + d) * 1000) / 1000);
}

static void editor_clear_hotcues(void) {
    Uint32 now = input_ticks();
    if (g_ed.hot_clear_until && !SDL_TICKS_PASSED(now, g_ed.hot_clear_until)) {
        g_ed.hot_clear_until = 0;
        editor_hotcue_clear_all();
    } else {
        g_ed.hot_clear_until = now + 2200;
        ui_toast("Press clear again to confirm");
    }
}

static void editor_seek_input(double pos) {
    if (remote_library_client()) link_remote_command(LINK_CMD_GRID_SEEK, (float)pos);
    else editor_seek(pos);
}

static void editor_press(int b, int layer) {
    if (remote_library_client()) {
        if (b == B_B && layer == LAYER_PLAIN) {
            link_remote_command(LINK_CMD_GRID_CLOSE,0); g_ed.open=0;
            g_ed.t=NULL; g_ui.browser=1; return;
        }
        link_remote_command(LINK_CMD_GRID_BUTTON, (float)(b | ((layer == LAYER_SELECT) << 8) |
                            ((layer == LAYER_START) << 9)));
        return;
    }
    if (layer == LAYER_START) {
        if (b == B_L3) editor_clear_hotcues();
        return;
    }
    if (layer == LAYER_SELECT) {
        Track *t = g_ed.t;
        int grid = t && atomic_load(&t->analysed) == 1 && t->bpm > 0;
        switch (b) {
        case B_L2: if (grid) { editor_bpm_set(t->bpm * 0.5); ui_toast("BPM HALVED"); } break;
        case B_R2: if (grid) { editor_bpm_set(t->bpm * 2.0); ui_toast("BPM DOUBLED"); } break;
        case B_A:  if (grid) { editor_round_bpm(); ui_toast("BPM ROUNDED"); } break;
        case B_B:  editor_revert(); ui_toast("GRID: back to how it was"); break;
        case B_X:  editor_auto(); break;
        case B_Y:  editor_snap_to_hit(); break;
        case B_UP: case B_DOWN: {
            int z = 2;
            for (int i = 0; i < 5; i++) if (fabsf(ED_ZOOMS[i] - g_ed.zoom) < 0.01f) z = i;
            z += b == B_UP ? -1 : 1; if (z < 0) z = 0; if (z > 4) z = 4;
            g_ed.zoom = ED_ZOOMS[z];
            break;
        }
        }
        return;
    }
    switch (b) {
    case B_START: editor_toggle_play(); break;
    case B_B:     editor_close(); break;
    case B_A:     editor_set_downbeat(); ui_toast("BEAT 1 HERE"); break;
    case B_Y:     editor_beat_here(); ui_toast("BEAT ON THE PLAYHEAD"); break;
    case B_X:     g_eng.ed_metro = !g_eng.ed_metro; ui_toast("METRONOME %s", g_eng.ed_metro ? "ON" : "OFF"); break;
    case B_LEFT:  editor_shift_ms(-1); break;
    case B_RIGHT: editor_shift_ms(+1); break;
    case B_UP:    editor_bpm_step(+0.01); break;
    case B_DOWN:  editor_bpm_step(-0.01); break;
    case B_L1:    editor_seek_beats(-4); break;
    case B_R1:    editor_seek_beats(+4); break;
    case B_L2:    editor_seek_beats(-64); break;
    case B_R2:    editor_seek_beats(+64); break;
    }
}
void remote_grid_button(int encoded) {
    if (!library_host() || !g_ed.open) return;
    int b = encoded & 255;
    if (b >= B_COUNT) return;
    editor_press(b, encoded & 256 ? LAYER_SELECT : encoded & 512 ? LAYER_START : LAYER_PLAIN);
}

/* held buttons repeat, getting faster; sticks scrub */
static void editor_continuous(float dt, const float *st) {
    Uint32 now = input_ticks();
    float x = g_single_stick && g_fine_scrub ? 0 : st[0];
    float fx = g_single_stick ? (g_fine_scrub ? st[0] : 0) : st[2];
    if (remote_library_client()) {
        for (int b = B_UP; b <= B_RIGHT; b++)
            if (g_held[b] && now - g_down_at[b] > 300 && now - g_repeat_at[b] > 90) {
                g_repeat_at[b] = now;
                editor_press(b, LAYER_PLAIN);
            }
    } else {
        for (int b = B_LEFT; b <= B_RIGHT; b++)
            if (g_held[b] && now - g_down_at[b] > 300 && now - g_repeat_at[b] > 40) {
                g_repeat_at[b] = now;
                double ms = now - g_down_at[b] > 1500 ? 4 : 1;
                editor_shift_ms(b == B_LEFT ? -ms : ms);
            }
        /* BPM: a tap is 0.01. Held, it fine-tunes in 0.01 steps every 40 ms
         * (~0.25 BPM a second) for the first 3 s; after that it runs through
         * whole BPM numbers every 100 ms (~10 a second, landing on round
         * values). Steps follow the clock, not the frame rate. */
        for (int b = B_UP; b <= B_DOWN; b++) {
            if (!g_held[b]) continue;
            Uint32 held = now - g_down_at[b];
            if (held > 3000) {
                Uint32 due0 = g_down_at[b] + 3000;
                if ((int32_t)(g_repeat_at[b] - due0) < 0) g_repeat_at[b] = due0;
                for (int k = 0; k < 3 && (int32_t)(now - g_repeat_at[b]) >= 0; k++) {
                    g_repeat_at[b] += 100;
                    Track *t = g_ed.t;
                    double cur = t && t->bpm > 0 && atomic_load(&t->analysed) == 1 ? t->bpm : 120;
                    editor_bpm_set(b == B_UP ? floor(cur + 1e-6) + 1 : ceil(cur - 1e-6) - 1);
                }
            } else if (held > 300) {
                Uint32 due0 = g_down_at[b] + 300;
                if ((int32_t)(g_repeat_at[b] - due0) < 0) g_repeat_at[b] = due0;
                for (int k = 0; k < 4 && (int32_t)(now - g_repeat_at[b]) >= 0; k++) {
                    g_repeat_at[b] += 40;
                    editor_bpm_step(b == B_UP ? 0.01 : -0.01);
                }
            }
        }
        int jb[4] = { B_L1, B_R1, B_L2, B_R2 }, jn[4] = { -4, 4, -64, 64 };
        for (int i = 0; i < 4; i++)
            if (g_held[jb[i]] && now - g_down_at[jb[i]] > 400 && now - g_repeat_at[jb[i]] > 160) {
                g_repeat_at[jb[i]] = now; editor_seek_beats(jn[i]);
            }
    }
    if (x != 0 || fx != 0) editor_seek_input(editor_pos() + (x * fabsf(x) * 6.0 + fx * fabsf(fx) * 0.25) * dt);
}


/* Stick gestures on the deck screen, made by pressing SELECT while a stick is
 * pushed:  up / down (an FX playing) -> lock the FX at that amount, or unlock
 * it;  left / right at least 75 % -> backspin (a playing deck).  That deck's
 * stick then does nothing until it is back in the centre, so the SELECT
 * layer's tempo / volume and the jog do not jump in. */
static int g_stick_used[2];
static float reach_scale(int a, float v);

static void fx_lock_toggle(int k, int dir, float amount) {
    const char *nm = dir ? "DOWN" : "UP";
    if (g_ui.fx_lock[k][dir]) {
        g_ui.fx_lock[k][dir] = 0;
        ui_toast("DECK %c  %s FX UNLOCKED", 'A' + k, nm);
    } else {
        g_ui.fx_lock[k][dir] = 1;
        g_ui.fx_lock_val[k][dir] = amount;
        ui_toast("DECK %c  %s FX LOCKED", 'A' + k, nm);
    }
}

static void backspin(int k) {
    Deck *d = &g_eng.deck[k];
    if (d->playing && d->track) {
        atomic_fetch_add(&d->spin_req, 1);
        ui_toast("DECK %c  BACKSPIN", 'A' + k);
    }
}

static void select_gestures(void) {
    if (g_stick_neutral_required) return;
    for (int k = 0; k < (layout_single_deck() ? 1 : 2); k++) {
        if (g_single_stick && k != g_stick_focus) continue;
        int ax = g_single_stick ? 0 : k * 2;
        float x = axis(ax), y = axis(ax + 1);
        if (fabsf(y) > fabsf(x) && fabsf(y) >= 0.25f) {     /* each direction locks on its own */
            float s = -reach_scale(ax + 1, y);
            fx_lock_toggle(k, s < 0, fabsf(s));
            g_stick_used[k] = 1;
        } else if (fabsf(reach_scale(ax, x)) >= 0.75f) {
            backspin(k);
            g_stick_used[k] = 1;
        }
    }
}

/* Keep the resolved action with the physical press. Layer changes, focus and
 * binding edits cannot redirect its release or its held behavior. */
typedef struct {
    int used, keyboard, code, action, layer_key, deferred, semantic_btn, deck;
    InputContext ctx;
    int edit_hot, hot_deleted, mix_button, latch_editor_start;
    Uint32 at;
} HeldInput;
static HeldInput g_inputs[64];
static int g_layer_latched, g_start_used;
static float g_digital_fx[2];
static float g_jog_pulse[2];
static Uint32 g_jog_until[2];

static InputContext input_context(void) {
    static const InputContext menus[] = { IC_SETTINGS, IC_MAPPING, IC_AUDIO, IC_CREDITS, IC_GAIN,
                                         IC_STEMS, IC_LAYOUT, IC_LINK, IC_DVS };
    if (g_ui.settings) return menus[g_ui.sub >= 0 && (size_t)g_ui.sub < sizeof menus / sizeof *menus ? g_ui.sub : 0];
    return g_ed.open ? IC_EDITOR : g_ui.browser ? IC_BROWSE : IC_DECK;
}

static int held_deck_action(const HeldInput *p) {
    return p->ctx == IC_DECK && p->action > 0 && p->action < NACT;
}

static void update_layer_hints(void) {
    g_ui.select_held = g_active_layer == LAYER_SELECT;
    g_ui.start_held = g_active_layer == LAYER_START;
}

static void clear_inputs(void) {
    int released[NACT] = {0};
    for (size_t i = 0; i < sizeof g_inputs / sizeof *g_inputs; i++) {
        HeldInput *p = &g_inputs[i];
        if (p->used && held_deck_action(p) && !released[p->action]++) mapping_action_release(p->action);
        p->action = p->deferred = p->layer_key = 0;
        p->semantic_btn = p->mix_button = -1;
        p->edit_hot = p->hot_deleted = 0;
    }
    memset(g_held, 0, sizeof g_held);
    memset(g_ui.pad_held, 0, sizeof g_ui.pad_held);
    g_jog_pulse[0] = g_jog_pulse[1] = 0;
    g_active_layer = g_layer_latched = g_select_alone = 0;
    g_stick_neutral_required = 1;
    update_layer_hints();
}

void input_mapping_profile(int single) {
    if (map_single == !!single) return;
    clear_inputs();
    mapping_midi_learn(-1);
    mapping_save();
    map_single = !!single;
    mapping_load(g_data);
}

static void sync_layout_mapping(void) {
    if (layout_single_deck()) {
        g_stick_focus = 0;
        g_pending_cue[1] = 0;
    }
    if (input_context() != IC_MAPPING && map_single != !!layout_single_deck())
        input_mapping_profile(layout_single_deck());
}

static void input_context_change(InputContext before) {
    InputContext after = input_context();
    if (before == after) return;
    clear_inputs();
    sync_layout_mapping();
    if (after == IC_MAPPING) ui_mapping_open();
}

static void cancel_inputs(void) {
    clear_inputs();
    memset(g_inputs, 0, sizeof g_inputs);
    ui_mapping_cancel_capture();
}

static void layer_update(void) {
    g_active_layer = g_layer_latched;
    if (!g_access_layer_mode)
        for (size_t i = 0; i < sizeof g_inputs / sizeof *g_inputs; i++) {
            if (g_inputs[i].layer_key == LAYER_SELECT) { g_active_layer = LAYER_SELECT; break; }
            if (g_inputs[i].layer_key == LAYER_START) g_active_layer = LAYER_START;
        }
    update_layer_hints();
}

static void focus_switch(void) {
    if (layout_single_deck()) return;
    g_stick_focus ^= 1;
    if (!stick_centered()) g_stick_neutral_required = 1;
}

static void focused_tempo(Deck *d, float delta) {
    if (remote_library_client()) link_remote_command(LINK_CMD_TEMPO, delta);
    else deck_tempo_nudge(d, delta);
}

static void focused_volume(Deck *d, float delta) {
    if (layout_single_deck()) {
        int i = assigned_deck_b() ? 9 : 4;
        mixer_set(i, mixer_value(i) + delta);
    } else d->volume = fmaxf(0, fminf(1, d->volume + delta));
}

static void perform_input(InputContext ctx, int a) {
    Deck *d = &g_eng.deck[g_stick_focus];
    switch (a) {
    case IA_FOCUS: focus_switch(); return;
    case IA_SCRUB:
        g_fine_scrub ^= 1;
        if (!stick_centered()) g_stick_neutral_required = 1;
        return;
    case IA_QUIT: if (g_ui.settings) { mapping_save(); settings_save(); } g_quit = 1; return;
    case IA_JOG_LEFT: case IA_JOG_RIGHT:
        g_jog_pulse[g_stick_focus] = a == IA_JOG_LEFT ? -.45f : .45f;
        g_jog_until[g_stick_focus] = input_ticks() + 80;
        return;
    case IA_TEMPO_DOWN: case IA_TEMPO_UP: focused_tempo(d, a == IA_TEMPO_UP ? .001f : -.001f); return;
    case IA_VOL_DOWN: case IA_VOL_UP: focused_volume(d, a == IA_VOL_UP ? .05f : -.05f); return;
    case IA_FX_DOWN: case IA_FX_UP:
        g_digital_fx[g_stick_focus] = fmaxf(-1, fminf(1, g_digital_fx[g_stick_focus] + (a == IA_FX_UP ? .1f : -.1f)));
        if (fabsf(g_digital_fx[g_stick_focus]) < .001f) g_digital_fx[g_stick_focus] = 0;
        return;
    case IA_FX_LOCK_UP: case IA_FX_LOCK_DOWN: {
        int dir = a == IA_FX_LOCK_DOWN;
        fx_lock_toggle(g_stick_focus, dir, d->fx_amt[dir] > .01f ? d->fx_amt[dir] : 1.f);
        return;
    }
    case IA_BACKSPIN: backspin(g_stick_focus); return;
    case IA_SEEK_BACK: case IA_SEEK_FWD:
        if (ctx == IC_EDITOR) editor_seek_input(editor_pos() + (a == IA_SEEK_FWD ? 1 : -1) * (g_fine_scrub ? .025 : .5));
        return;
    }
    if (ctx == IC_DECK) {
        if (a > 0 && a < NACT) mapping_action_press(a);
    } else if (a >= IA_UI(LAYER_PLAIN, 0) && a <= IA_UI(NLAYERS - 1, B_COUNT - 1)) {
        int b = (a - 1) % B_COUNT, l = (a - 1) / B_COUNT;
        if (ctx == IC_BROWSE) browser_press(b, l);
        else if (ctx == IC_EDITOR) editor_press(b, l);
        else settings_press(b);
    }
}

static int emergency_key(int keyboard, int code) {
    return keyboard ? input_legacy_button(code) : code;
}

static int mixer_button(int a) {
    switch (a) {
    case ACT_XF_LEFT: return B_LEFT; case ACT_XF_RIGHT: return B_RIGHT;
    case ACT_ZOOM_IN: return B_UP; case ACT_ZOOM_OUT: return B_DOWN;
    default: return -1;
    }
}

static void mixer_direction(int b) {
    if (b == B_LEFT || b == B_RIGHT) {
        int count = mixer_count();
        g_ui.mix_sel = (g_ui.mix_sel + count + (b == B_LEFT ? -1 : 1)) % count;
    } else {
        int i = g_ui.mix_sel;
        mixer_set(i, mixer_value(i) + (b == B_UP ? .025f : -.025f));
    }
}

static void input_event(int keyboard, int code, int down) {
    HeldInput *p = NULL, *free_slot = NULL;
    int held_select = 0, held_start = 0, other = 0, key = emergency_key(keyboard, code);
    InputContext ctx = input_context();
    g_last_input = now_seconds();
    if (down) g_ui.kb_hints = keyboard;
    if (keyboard && code == SDLK_ESCAPE) {
        if (down) {
            if (ctx == IC_MAPPING && ui_mapping_capturing()) ui_mapping_cancel_capture();
            else perform_input(ctx, IA_QUIT);
        }
        return;
    }
    for (size_t i = 0; i < sizeof g_inputs / sizeof *g_inputs; i++) {
        HeldInput *q = &g_inputs[i];
        if (!q->used) { if (!free_slot) free_slot = q; continue; }
        if (q->keyboard == keyboard && q->code == code) p = q;
        else {
            other = 1;
            int k = emergency_key(q->keyboard, q->code);
            held_select |= k == B_SELECT; held_start |= k == B_START;
        }
    }
    if (!down) {
        if (!p) return;
        HeldInput old = *p;
        p->used = p->layer_key = 0;
        if (old.semantic_btn >= 0) {
            g_held[old.semantic_btn] = 0;
            for (size_t i = 0; i < sizeof g_inputs / sizeof *g_inputs; i++)
                if (g_inputs[i].used && g_inputs[i].semantic_btn == old.semantic_btn) g_held[old.semantic_btn] = 1;
        }
        if (held_deck_action(&old)) {
            int still_held = 0;
            for (size_t i = 0; i < sizeof g_inputs / sizeof *g_inputs; i++)
                still_held |= g_inputs[i].used && held_deck_action(&g_inputs[i]) && g_inputs[i].action == old.action;
            if (!still_held) mapping_action_release(old.action);
        }
        if (ctx == IC_EDITOR && old.ctx == IC_EDITOR &&
            old.action >= IA_UI(LAYER_START, 0) && old.action <= IA_UI(LAYER_START, B_COUNT - 1)) {
            int b = (old.action - 1) % B_COUNT;
            int slot = old.edit_hot - 1;
            int still_held = 0;
            for (size_t i = 0; i < sizeof g_inputs / sizeof *g_inputs; i++)
                still_held |= g_inputs[i].used && g_inputs[i].ctx == IC_EDITOR && g_inputs[i].action == old.action;
            g_ui.pad_held[b] = still_held;
            if (!still_held && slot >= 0) {
                if (remote_library_client()) link_remote_command(
                    input_ticks() - old.at >= 650 ? LINK_CMD_GRID_HOT_DELETE : LINK_CMD_GRID_HOT_SET, (float)slot);
                else if (!old.hot_deleted) {
                    if (input_ticks() - old.at >= 650 && (g_ed.cues.mask & (1u << slot)))
                        editor_hotcue_delete(slot);
                    else editor_hotcue(slot);
                }
            }
        }
        if (old.layer_key == LAYER_SELECT && !g_access_layer_mode) {
            if (g_select_alone && g_select_screen == stick_screen() && stick_centered()) {
                if (ctx == IC_DECK) focus_switch();
                else if (ctx == IC_EDITOR) g_fine_scrub ^= 1;
            }
            g_select_alone = 0;
        }
        layer_update();
        if (old.deferred && !g_start_used && ctx == old.ctx) {
            if (input_ticks() - old.at < 300) {
                perform_input(ctx, old.deferred);
                if (ctx == IC_DECK && old.deferred < NACT) mapping_action_release(old.deferred);
            } else if (old.latch_editor_start) {
                g_layer_latched = g_layer_latched == LAYER_START ? LAYER_PLAIN : LAYER_START;
                layer_update();
            }
        }
        input_context_change(ctx);
        return;
    }
    if (p || !free_slot) return;
    p = free_slot;
    *p = (HeldInput){ .used = 1, .keyboard = keyboard, .code = code, .semantic_btn = -1,
                      .ctx = ctx, .deck = g_stick_focus, .mix_button = -1, .at = input_ticks() };
    if ((key == B_START && held_select) || (key == B_SELECT && held_start)) {
        perform_input(ctx, IA_QUIT);
        return;
    }
    if (ctx == IC_MAPPING && ui_mapping_capture(keyboard, code)) return;
    if (ctx == IC_MAPPING && keyboard && ui_mapping_capturing() && code == SDLK_RETURN) {
        ui_mapping_press(B_A);
        return;
    }
    int b = code;
    if (!keyboard && g_single_stick && b == B_L3 && ctx == IC_DECK &&
        !layout_single_deck() && g_stick_focus) b = B_R3;
    int a = input_lookup(ctx, g_active_layer, keyboard, b);
    int plain = input_lookup(ctx, LAYER_PLAIN, keyboard, b);
    if (plain == IA_SELECT_LAYER || plain == IA_START_LAYER) a = plain;
    int start_tap = (!g_active_layer || a == IA_START_LAYER ||
                     (ctx == IC_EDITOR && a == IA_UI(LAYER_PLAIN, B_START))) ?
                    input_context_start_tap(ctx, keyboard, b) : 0;
    if (start_tap && ctx == IC_EDITOR && g_access_layer_mode) {
        /* Keep START tap as preview. In one-shot/latch, hold and release
         * START to arm hotcues for a subsequent, separate button press. */
        p->deferred = start_tap;
        p->latch_editor_start = 1;
        g_start_used = g_select_alone = 0;
        return;
    }
    if (start_tap && !g_access_layer_mode) a = IA_START_LAYER;
    if (start_tap && g_access_layer_mode) a = start_tap;
    if (a == IA_START_LAYER || a == IA_SELECT_LAYER) {
        int layer = a == IA_SELECT_LAYER ? LAYER_SELECT : LAYER_START;
        if (g_access_layer_mode) {
            g_layer_latched = g_layer_latched == layer ? LAYER_PLAIN : layer;
            g_select_alone = 0;
        } else {
            p->layer_key = layer;
            if (layer == LAYER_START) {
                p->deferred = start_tap;
                g_start_used = 0;
            } else {
                g_start_used = 1;
                g_select_screen = stick_screen();
                g_select_alone = g_single_stick && !other && (ctx == IC_DECK || ctx == IC_EDITOR) &&
                                 stick_centered() && !input_binding(ctx, ctx == IC_DECK ? IA_FOCUS : IA_SCRUB, keyboard, NULL, NULL);
                if (ctx == IC_DECK) select_gestures();
            }
        }
        layer_update();
        return;
    }
    g_select_alone = 0;
    g_start_used = 1;
    if (!a) return;
    int layer = g_active_layer;
    if (g_access_layer_mode == ACCESS_LAYER_ONESHOT && g_layer_latched) {
        g_layer_latched = 0;
        layer_update();
    }
    if (ctx != IC_DECK && a >= IA_UI(LAYER_PLAIN, 0) && a <= IA_UI(LAYER_PLAIN, B_COUNT - 1)) {
        int n = (a - 1) % B_COUNT;
        p->semantic_btn = n;
        g_held[n] = 1; g_down_at[n] = g_repeat_at[n] = p->at;
    }
    if (ctx == IC_DECK && layer == LAYER_PLAIN && g_ui.mixer_open && layout_single_deck() && !g_set.hide_mixer) {
        p->mix_button = mixer_button(a);
        if (p->mix_button >= 0) { mixer_direction(p->mix_button); return; }
    }
    p->action = a;
    if (ctx == IC_EDITOR && a >= IA_UI(LAYER_START, 0) && a <= IA_UI(LAYER_START, B_COUNT - 1)) {
        int n = (a - 1) % B_COUNT;
        g_ui.pad_held[n] = 1;
        p->edit_hot = input_editor_hotcue_slot(a) + 1;
        if (p->edit_hot) return;
    }
    int cue_already_held = 0;
    if (ctx == IC_DECK && (a == ACT_A_CUE || a == ACT_B_CUE))
        for (size_t i = 0; i < sizeof g_inputs / sizeof *g_inputs; i++)
            cue_already_held |= &g_inputs[i] != p && g_inputs[i].used && held_deck_action(&g_inputs[i]) && g_inputs[i].action == a;
    if (!cue_already_held) perform_input(ctx, a);
    input_context_change(ctx);
}

static void press(int b) { input_event(0, b, 1); }
static void release(int b) { input_event(0, b, 0); }

/* Handheld sticks rarely reach full scale (the R36 Ultra tops out near 80 %).
 * The FX amount is scaled by the furthest the stick has been seen to go, so
 * a full push always means full effect -- a full filter cut, for example. */
static float g_reach[4] = { 0.72f, 0.72f, 0.72f, 0.72f };
static float reach_scale(int a, float v) {
    float av = fabsf(v);
    if (av > g_reach[a]) g_reach[a] = av > 1 ? 1 : av;
    float r = v / g_reach[a];
    return r > 1 ? 1 : r < -1 ? -1 : r;
}

/* continuous controls, every frame */
static void continuous(float dt) {
    Uint32 now = input_ticks();
    if (g_axis_revision != input_revision()) stick_config();
    float st[4] = { axis(0), axis(1), axis(2), axis(3) };
    if (st[0] != 0 || st[1] != 0 || st[2] != 0 || st[3] != 0) g_last_input = now_seconds();
    if (g_single_stick) {
        static int screen = -1;
        int current = stick_screen();
        if (st[0] != 0 || st[1] != 0) {
            g_select_alone = 0;
            if (screen >= 0 && current != screen) g_stick_neutral_required = 1;
        } else {
            g_stick_neutral_required = 0;
            g_stick_used[0] = g_stick_used[1] = 0;
        }
        screen = current;
        if (g_stick_neutral_required) st[0] = st[1] = 0;
    } else if (g_stick_neutral_required) {
        if (st[0] == 0 && st[1] == 0 && st[2] == 0 && st[3] == 0) g_stick_neutral_required = 0;
        else memset(st, 0, sizeof st);
    }
    for (int k = 0; k < 2; k++) {
        Deck *d = &g_eng.deck[k];
        if (k && layout_single_deck()) continue;
        float x = st[k * 2], y = st[k * 2 + 1];
        if (g_single_stick && stick_screen() == 0) {
            x = k == g_stick_focus ? st[0] : 0;
            y = k == g_stick_focus ? st[1] : 0;
        }
        float ftarget = 0;                             /* stick FX: + up effect, - down effect */
        if (g_stick_used[k]) {                         /* a gesture was made: wait for the centre */
            if (fabsf(x) < 0.15f && fabsf(y) < 0.15f) g_stick_used[k] = 0;
            else x = y = 0;
        }
        if (g_ui.settings || g_ed.open) { d->jog = 0; }
        else if (g_ui.browser) {
            d->jog = 0;
            if (k == 0 && fabsf(y) > 0.2f) {
                static float acc; acc += y * dt * 14;
                while (acc >= 1) { g_ui.sel++; acc -= 1; }
                while (acc <= -1) { g_ui.sel--; acc += 1; }
            }
        } else if (g_active_layer == LAYER_SELECT && (!layout_single_deck() || g_single_stick)) {
            d->jog = 0;
            if (x != 0) focused_tempo(d, .04f * (d->range / .16f) * x * x * x * dt);
            if (y != 0) focused_volume(d, -y * .9f * dt);
        } else {
            if (layout_single_deck()) {
                float rx=st[2], ry=st[3];
                if (fabsf(rx)>fabsf(ry)) {
                    focused_tempo(d, .04f * (d->range / .16f) * rx * rx * rx * dt);
                } else if (ry) focused_volume(d, -ry * .9f * dt);
            }
            if (fabsf(x) >= fabsf(y)) { d->jog = x; }
            else { d->jog = 0; ftarget = -reach_scale(g_single_stick ? 1 : k * 2 + 1, y); }
            if (!d->jog) d->jog = mapping_jog(k);
            if (ftarget == 0) ftarget = g_digital_fx[k] != 0 ? g_digital_fx[k] : g_midi_fx[k];
        }
        if (!stick_screen() && g_jog_pulse[k] && !SDL_TICKS_PASSED(now, g_jog_until[k]))
            d->jog = g_jog_pulse[k];
        if (!stick_screen()) for (size_t i = 0; i < sizeof g_inputs / sizeof *g_inputs; i++) {
            HeldInput *p = &g_inputs[i];
            if (!p->used || p->deck != k) continue;
            if (p->action == IA_JOG_LEFT) d->jog = -.45f;
            if (p->action == IA_JOG_RIGHT) d->jog = .45f;
        }
        /* the two effects are independent: a locked one holds (everywhere), the
         * other still follows the stick */
        float tg[2] = { ftarget > 0 ? ftarget : 0, ftarget < 0 ? -ftarget : 0 };
        for (int i = 0; i < 2; i++) if (g_ui.fx_lock[k][i]) tg[i] = g_ui.fx_lock_val[k][i];
        float jog=d->jog;
        link_sticks(k,&jog,tg);
        d->jog=jog;
        float a = dt * 18; if (a > 1) a = 1;
        for (int i = 0; i < 2; i++) {
            d->fx_amt[i] += (tg[i] - d->fx_amt[i]) * a;
            if (d->fx_amt[i] < 0.002f) d->fx_amt[i] = 0;
        }
        d->filter = d->fx_amt[0] - d->fx_amt[1];
        /* VU decay */
        float v = d->vu; d->vu = 0;
        g_ui.vu[k] = fmaxf(v, g_ui.vu[k] * powf(0.05f, dt));
    }
    if (g_ed.open && !g_ui.settings) {
        editor_continuous(dt, st);
        for (size_t i = 0; i < sizeof g_inputs / sizeof *g_inputs; i++) {
            HeldInput *p = &g_inputs[i];
            if (!p->used || p->ctx != IC_EDITOR) continue;
            if ((p->action == IA_SEEK_BACK || p->action == IA_SEEK_FWD) && now - p->at > 300)
                editor_seek_input(editor_pos() + (p->action == IA_SEEK_FWD ? 1 : -1) * (g_fine_scrub ? .25 : 6) * dt);
            if (p->edit_hot && !p->hot_deleted && !remote_library_client() && now - p->at >= 650) {
                int slot = p->edit_hot - 1;
                if (g_ed.cues.mask & (1u << slot)) {
                    editor_hotcue_delete(slot);
                    for (size_t j = 0; j < sizeof g_inputs / sizeof *g_inputs; j++)
                        if (g_inputs[j].used && g_inputs[j].ctx == IC_EDITOR && g_inputs[j].edit_hot == p->edit_hot)
                            g_inputs[j].hot_deleted = 1;
                }
            }
        }
    }
    else if (g_ui.settings && g_ui.sub) {
        if (!ui_mapping_capturing() && mapping_midi_learning() <= 0 && g_access_repeat != ACCESS_REPEAT_OFF)
            for (int b = B_UP; b <= B_RIGHT; b++)
                if (g_held[b] && now - g_down_at[b] > (g_access_repeat ? 600u : 350u) && now - g_repeat_at[b] > (g_access_repeat ? 220u : 90u)) {
                    g_repeat_at[b] = now;
                    if (g_ui.sub == 1) { ui_mapping_press(b); continue; }
                    int n = settings_sub_rows(g_ui.sub);
                    if (g_ui.sub == 3) { if (b <= B_DOWN) settings_press(b); continue; }
                    if (b <= B_DOWN) g_ui.sub_sel = (g_ui.sub_sel + (b == B_UP ? n - 1 : 1)) % n;
                    else if (g_ui.sub == 2 && (g_ui.sub_sel == 5 || g_ui.sub_sel == 6)) audio_row_change(g_ui.sub_sel, b == B_LEFT ? -1 : 1);
                    else if (g_ui.sub == 4) gain_row_change(g_ui.sub_sel, b == B_LEFT ? -1 : 1);
                }
    } else if (g_ui.settings) {
        for (int b = B_UP; g_access_repeat != ACCESS_REPEAT_OFF && b <= B_RIGHT; b++)
            if (g_held[b] && now - g_down_at[b] > (g_access_repeat ? 600u : 350u) && now - g_repeat_at[b] > (g_access_repeat ? 240u : 120u)) {
                g_repeat_at[b] = now;
                if (b <= B_DOWN) settings_move(b == B_UP ? -1 : 1);
                else settings_display_change(b == B_LEFT ? -1 : 1, 0);
            }
    } else if (g_ui.browser) {
        for (int b = B_UP; g_access_repeat != ACCESS_REPEAT_OFF && b <= B_DOWN; b++)
            if (g_held[b] && now - g_down_at[b] > (g_access_repeat ? 550u : 300u) && now - g_repeat_at[b] > (g_access_repeat ? 180u : 55u)) {
                g_repeat_at[b] = now; g_ui.sel += b == B_UP ? -1 : 1;
            }
        int bn = (remote_library_client()) ? link_remote_library_count() : g_lib.n;
        if (g_ui.sel < 0 || !bn) g_ui.sel = 0;
        else if (g_ui.sel >= bn) g_ui.sel = bn - 1;
    } else {
        for (size_t i = 0; i < sizeof g_inputs / sizeof *g_inputs; i++) {
            HeldInput *p = &g_inputs[i];                /* crossfader buttons slide while held */
            if (!p->used || p->ctx != IC_DECK) continue;
            if (g_ui.mixer_open && layout_single_deck() && !g_set.hide_mixer &&
                (p->mix_button == B_UP || p->mix_button == B_DOWN) && now - p->at > 250) {
                int i = g_ui.mix_sel;
                mixer_set(i, mixer_value(i) + (p->mix_button == B_UP ? dt : -dt) * .75f);
            }
            if (now - p->at <= 180) continue;
            int a = p->action;
            if (a == ACT_XF_LEFT)  { g_eng.xfade -= 1.2f * dt; if (g_eng.xfade < 0) g_eng.xfade = 0; }
            if (a == ACT_XF_RIGHT) { g_eng.xfade += 1.2f * dt; if (g_eng.xfade > 1) g_eng.xfade = 1; }
        }
    }
}

/* once analysis is known, park a freshly loaded deck on its auto cue */
static void apply_pending_cues(void) {
    for (int k = 0; k < 2; k++) {
        Deck *d = &g_eng.deck[k];
        if (!g_pending_cue[k] || !d->track) continue;
        int an = atomic_load(&d->track->analysed);
        if (an == 0) continue;
        double cs = an == 1 ? d->track->default_cue : d->track->audio_start;
        engine_lock();
        if (!d->playing && d->pos < 1 && d->cue < 1) { d->cue = cs * d->track->rate; d->pos = d->cue; }
        engine_unlock();
        g_pending_cue[k] = 0;
    }
}

/* Handheld (PortMaster): the launcher sets OD2_MUSIC and OD2_DATA.
 * Desktop: settings in the per-user app folder; music from the command line,
 * else OD2_MUSIC, else the last folder dropped on the window, else ~/Music. */
static void save_music_dir(void) {
    char p[1100]; snprintf(p, sizeof p, "%s/music_dir.txt", g_data);
    FILE *f = fopen(p, "w"); if (f) { fprintf(f, "%s\n", g_music); fclose(f); }
}
static void setup_paths(const char *arg_music) {
    if (!g_desktop) {
        snprintf(g_music, sizeof g_music, "%s", envs("OD2_MUSIC", "/roms/music"));
        snprintf(g_data, sizeof g_data, "%s", envs("OD2_DATA", "./data"));
        if (!getenv("OD2_TEST")) {                     /* the folder browsed last time, if it is still there */
            char p[1100], d[1024] = ""; snprintf(p, sizeof p, "%s/music_dir.txt", g_data);
            FILE *f = fopen(p, "r");
            if (f) { if (fgets(d, sizeof d, f)) d[strcspn(d, "\r\n")] = 0; fclose(f); }
            struct stat st;
            if (d[0] && stat(d, &st) == 0 && S_ISDIR(st.st_mode)) snprintf(g_music, sizeof g_music, "%s", d);
        }
    } else {
        const char *d = getenv("OD2_DATA");
        if (d && *d) snprintf(g_data, sizeof g_data, "%s", d); else plat_data_dir(g_data, sizeof g_data);
        g_music[0] = 0;
        if (arg_music) snprintf(g_music, sizeof g_music, "%s", arg_music);
        else if (getenv("OD2_MUSIC") && *getenv("OD2_MUSIC")) snprintf(g_music, sizeof g_music, "%s", getenv("OD2_MUSIC"));
        else {
            char p[1100]; snprintf(p, sizeof p, "%s/music_dir.txt", g_data);
            FILE *f = fopen(p, "r");
            if (f) { if (fgets(g_music, sizeof g_music, f)) g_music[strcspn(g_music, "\r\n")] = 0; fclose(f); }
        }
        if (!g_music[0]) plat_music_dir(g_music, sizeof g_music);
    }
    snprintf(g_cache, sizeof g_cache, "%s/cache", g_data);
    plat_mkdir(g_data); plat_mkdir(g_cache);
}

/* the browser moves to another folder (remembered for next time) */
static void browse_to(const char *dir, const char *select_path) {
    library_reopen(dir);
    snprintf(g_music, sizeof g_music, "%s", dir);
    if (!getenv("OD2_TEST")) save_music_dir();
    g_ui.sel = 0; g_ui.scroll = 0;
    if (select_path) {
        for (int i = 0; i < g_lib.n; i++) if (!strcmp(g_lib.e[i].path, select_path)) { g_ui.sel = i; break; }
    } else if (g_lib.n > 1 && g_lib.e[0].kind == LIB_UP) g_ui.sel = 1;  /* the first thing inside */
}

/* desktop: a folder (or a track in it) dropped on the window becomes the music folder */
static void drop_path(const char *p) {
    char dir[1024]; snprintf(dir, sizeof dir, "%s", p);
    struct stat st;
    if (stat(dir, &st) != 0) return;
    if (!S_ISDIR(st.st_mode)) {                       /* a file: use its folder */
        char *s1 = strrchr(dir, '/'), *s2 = strrchr(dir, '\\');
        char *s = s1 > s2 ? s1 : s2; if (!s) return; *s = 0;
    }
    browse_to(dir, NULL);
    g_ui.browser = 1;
    ui_toast("Music folder: %d tracks", g_lib.ntracks);
}
static void load_settings(void) { settings_load(g_data); map_single = !!layout_single_deck(); }

/* ---- offline test mode ----------------------------------------------------
 * OD2_TEST=1 OD2_LOAD_A=file OD2_LOAD_B=file OD2_SECONDS=20
 * OD2_SCRIPT="0:A.play,0:B.play,2:B.sync,19:shot=/tmp/a.png" OD2_WAV=/tmp/o.wav
 */
static SDL_Renderer *g_shot_r; static SDL_Surface *g_shot_s;

/* ---- screen size ------------------------------------------------------------
 * Logical size from the physical one. 720x720 stays 720x720 (1:1). Very
 * short screens (under 400 lines, e.g. 480x320) are drawn at 480 lines with
 * the compact layout; short ones at 600 logical lines and scaled down (640x480 -> 800x600),
 * very tall ones at 720 and scaled up (1920x1080 -> 1280x720), so text keeps a
 * sensible size; the width always follows the screen's shape. */
int g_sw = 720, g_sh = 720;
void screen_pick(int w, int h) {
    if (w < 64 || h < 64) { w = 720; h = 720; }
    /* Keep the shared layout bounded on desktop and handheld alike. */
    double lh = h < 400 ? 480 : h < 600 ? 600 : (h > 900 ? 720 : h), lw = w * lh / h;   /* 480x320 -> 720x480 (compact) */
    if (lw < 640) { lh = lh * 640 / lw; lw = 640; }
    if (lw > 1920) { lh = lh * 1920 / lw; lw = 1920; }
    if (lh > 1200) lh = 1200;
    g_sw = (int)(lw + 0.5); g_sh = (int)(lh + 0.5);
}
static int env_res(int *w, int *h) {
    const char *e = getenv("OD2_RES");
    return e && sscanf(e, "%dx%d", w, h) == 2;
}

static void desktop_resize(SDL_Window *win, SDL_Renderer *r, int w, int h) {
    if (!g_desktop || w < 64 || h < 64) return;
    screen_pick(w, h);
    SDL_RenderSetLogicalSize(r, SCREEN_W, SCREEN_H);
    ui_init(r);                         /* rebuild size-dependent wave caches */
    od2_log("window resize: %dx%d -> logical %dx%d", w, h, SCREEN_W, SCREEN_H);
    (void)win;
}

static void screenshot(const char *path) {
    if (!g_shot_s) {
        g_shot_s = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ABGR8888);
        g_shot_r = SDL_CreateSoftwareRenderer(g_shot_s);
        if (ui_init(g_shot_r) != 0) { od2_log("test: ui_init failed"); return; }
    }
    ui_draw(g_shot_r);
    SDL_RenderPresent(g_shot_r);
    stbi_write_png(path, SCREEN_W, SCREEN_H, 4, g_shot_s->pixels, g_shot_s->pitch);
    od2_log("test: screenshot %s", path);
}

static void run_cmd(const char *c) {
    Deck *d = NULL;
    if (c[0] == 'A' && c[1] == '.') { d = &g_eng.deck[0]; c += 2; }
    else if (c[0] == 'B' && c[1] == '.') { d = &g_eng.deck[1]; c += 2; }
    const char *eq = strchr(c, '='); double v = eq ? atof(eq + 1) : 0;
    #define IS(s) (!strncmp(c, s, strlen(s)) && (c[strlen(s)] == 0 || c[strlen(s)] == '='))
    if (d) {
        if (IS("play")) deck_play(d);
        else if (IS("cue")) deck_cue_down(d);
        else if (IS("cueup")) deck_cue_up(d);
        else if (IS("sync")) deck_sync_toggle(d);
        else if (IS("loop")) deck_loop_toggle(d);
        else if (IS("hot")) deck_hot(d,(int)v);
        else if (IS("mem")) deck_perform(d,ACT_MEM_SAVE,1);
        else if (IS("prev")) deck_perform(d,ACT_MEM_PREV,1);
        else if (IS("shift")) {
            int steps=(int)fmax(-12,fmin(12,v));
            deck_perform(d,ACT_SHIFT_RESET,1);
            for (int i=0;i<abs(steps);i++) deck_perform(d,steps>0?ACT_SHIFT_UP:ACT_SHIFT_DOWN,1);
        }
        else if (IS("rev")) deck_perform(d,ACT_REV_TOGGLE,1);
        else if (IS("sliprev")) deck_perform(d,ACT_SLIP_REV,v!=0);
        else if (IS("slip")) deck_perform(d,ACT_SLIP,1);
        else if (IS("roll")) deck_perform(d,ACT_ROLL,1);
        else if (IS("rollup")) deck_perform(d,ACT_ROLL,0);
        else if (IS("in")) deck_perform(d,ACT_LOOP_IN,1);
        else if (IS("out")) deck_perform(d,ACT_LOOP_OUT,1);
        else if (IS("keylock")) deck_keylock_toggle(d);
        else if (IS("tempo")) deck_tempo_nudge(d, v - d->tempo);
        else if (IS("jog")) d->jog = (float)v;
        else if (IS("filter")) { d->filter = (float)v; d->fx_amt[0] = v > 0 ? (float)v : 0; d->fx_amt[1] = v < 0 ? (float)-v : 0; }
        else if (IS("vol")) d->volume = (float)v;
        else if (IS("seek")) deck_seek_seconds(d, v);
        else if (IS("jump")) deck_beat_jump(d, (int)v);
        else if (IS("loopx")) deck_loop_scale(d, (float)v);
        else if (IS("eqhi")) d->eq[0] = (float)v;
        else if (IS("eqmid")) d->eq[1] = (float)v;
        else if (IS("eqlow")) d->eq[2] = (float)v;
        else if (IS("killhi")) d->eq_kill[0] = (int)v;
        else if (IS("killmid")) d->eq_kill[1] = (int)v;
        else if (IS("killlow")) d->eq_kill[2] = (int)v;
        else if (IS("gain")) deck_trim(d, (float)v);
        else if (IS("mute")) { int q = (int)v; if (q >= 0 && q < NSTEMS) d->stem_mute[q] = !d->stem_mute[q]; }
        else if (IS("stemvol")) { int q = (int)v; if (q >= 0 && q < NSTEMS) d->stem_vol[q] = (float)(v - q); }   /* "2.5" = stem 2 at 0.5 */
    } else if (IS("xfade")) g_eng.xfade = (float)v;
    else if (IS("click")) { int x=(int)v/10000, y=(int)v%10000; player_click(x,y,1); player_click(x,y,0); }
    else if (IS("tags") && g_eng.deck[0].track) {
        const Track *t=g_eng.deck[0].track;
        od2_log("Deck tags %s / %s / %s",t->title,t->artist,t->key);
    }
    else if (IS("bankstate")) {
        Deck *a=g_eng.deck;
        od2_log("mask=%u memory=%d bpm=%.2f grid=%.3f loop=%d slip=%d pos=%.3f",a->cues.mask,a->cues.count,
            deck_bpm(a),a->track?a->track->first_beat:0,a->loop_on,!!a->slipping,deck_seconds(a));
    }
    else if (IS("browser")) g_ui.browser = (int)v;
    else if (IS("select")) g_ui.select_held = (int)v;
    else if (IS("start")) g_ui.start_held = (int)v;
    else if (IS("zoom")) g_ui.zoom = (float)v;
    else if (IS("sel")) g_ui.sel = (int)v;
    else if (IS("settings")) { if (!v && g_ui.settings) settings_close(); else g_ui.settings = (int)v; }
    else if (IS("waitlib")) { for (int i = 0; i < 1500 && !atomic_load(&g_lib.done); i++) SDL_Delay(20); }
    else if (IS("bpmrange")) { folder_range_set(g_lib.root, (int)v); g_ui.reanalyse = 1; }
    else if (IS("sort")) browser_sort((int)v);
    else if (IS("played")) { for (int i = 0, c = 0; i < g_lib.n; i++) if (g_lib.e[i].kind == LIB_TRACK && c++ == (int)v) library_mark_played(g_lib.e[i].path); }
    else if (IS("setsel")) g_ui.set_sel = (int)v;
    else if (IS("xcurve")) { g_set.xcurve = (int)v; g_eng.xcurve = (int)v; }
    else if (IS("pq")) { g_set.play_quant = (int)v; g_eng.play_quant = (int)v; }
    else if (IS("outmode")) { g_set.out_mode = (int)v; audio_apply_routing(); }
    else if (IS("pflA")) g_eng.pfl[0] = (int)v;
    else if (IS("pflB")) g_eng.pfl[1] = (int)v;
    else if (IS("kbhints")) g_ui.kb_hints = (int)v;
    else if (IS("stickAx") || IS("stickAy") || IS("stickBx") || IS("stickBy")) {
        g_fake_on = 1; g_fake_axis[(c[5] == 'B') * 2 + (c[6] == 'y')] = (float)v;
        if (g_single_stick && !stick_centered()) g_select_alone = 0;
    }
    else if (IS("map")) {                              /* map=LAYER*100+BUTTON*... test helper: see docs */
        int layer = (int)v / 10000, b = ((int)v / 100) % 100, a = (int)v % 100;
        if (layer >= 0 && layer < 2 && b >= 0 && b < B_COUNT && a >= 0 && a < NACT) g_pad_map[layer][b] = a;
    }
    else if (IS("hpauto")) { g_set.hp_auto = (int)v; g_eng.hp_auto = (int)v; }
    else if (IS("cuemix")) { g_set.cue_mix = (int)v; g_eng.cue_mix = v / 100.f; }
    else if (IS("cuelvl")) { g_set.cue_level = (int)v; g_eng.cue_level = v / 100.f; }
    else if (IS("mono")) { g_set.master_mono = (int)v; g_eng.master_mono = (int)v; }
    else if (IS("subsel")) g_ui.sub_sel = (int)v;
    else if (IS("sub")) { g_ui.sub = (int)v; g_ui.sub_sel = 0; }
    else if (!strncmp(c, "midi=", 5)) {               /* midi=90 24 64: raw bytes in hex */
        uint8_t mb[64]; int mn = 0; const char *p = c + 5;
        while (*p && mn < 64) { char *e2; long x = strtol(p, &e2, 16); if (e2 == p) break; mb[mn++] = (uint8_t)x; p = e2; while (*p == ' ' || *p == '_') p++; }
        mapping_midi_inject(mb, mn);
    }
    else if (IS("autogain")) { g_set.ag_on = (int)v; g_eng.ag_on = (int)v; }
    else if (IS("mautogain")) { g_set.mg_on = (int)v; g_eng.mg_on = (int)v; }
    else if (IS("mgain")) master_manual((float)v);
    else if (IS("master")) od2_log("master: short-term %.2f LUFS (before gain), auto %+.2f dB, manual %+.2f dB", g_eng.mg_lufs, g_eng.mg_auto, g_eng.master_db);
    else if (IS("gains")) od2_log("gains: A auto %+.2f total %+.2f (lufs %.2f loud %.2f ok %d) | B auto %+.2f total %+.2f (lufs %.2f loud %.2f ok %d)",
        g_eng.deck[0].ag_ui, g_eng.deck[0].gain_ui, g_eng.deck[0].track ? g_eng.deck[0].track->lufs : 0, g_eng.deck[0].track ? g_eng.deck[0].track->lufs_loud : 0, g_eng.deck[0].track ? atomic_load(&g_eng.deck[0].track->loud_ok) : 0,
        g_eng.deck[1].ag_ui, g_eng.deck[1].gain_ui, g_eng.deck[1].track ? g_eng.deck[1].track->lufs : 0, g_eng.deck[1].track ? g_eng.deck[1].track->lufs_loud : 0, g_eng.deck[1].track ? atomic_load(&g_eng.deck[1].track->loud_ok) : 0);
    else if (IS("controlstate")) od2_log("controls: jog %.2f midi %.2f tempo %.3f level %.2f mixer %d",
        g_eng.deck[0].jog,mapping_jog(0),g_eng.deck[0].tempo,g_eng.deck[0].volume,g_ui.mixer_open);
    else if (IS("vols")) od2_log("vols: A %.3f B %.3f xfade %.3f midi_fx %.2f %.2f", g_eng.deck[0].volume, g_eng.deck[1].volume, g_eng.xfade, g_midi_fx[0], g_midi_fx[1]);
    else if (IS("fxstate")) od2_log("fxstate: A up %.2f dn %.2f lock %d/%d | B up %.2f dn %.2f lock %d/%d",
        g_eng.deck[0].fx_amt[0], g_eng.deck[0].fx_amt[1], g_ui.fx_lock[0][0], g_ui.fx_lock[0][1],
        g_eng.deck[1].fx_amt[0], g_eng.deck[1].fx_amt[1], g_ui.fx_lock[1][0], g_ui.fx_lock[1][1]);
    else if (IS("state")) od2_log("state: A play %d keylock %d hpf %d sync %d loop %d | B play %d keylock %d sync %d | xfade %.2f zoom %g quant %d | browser %d pfl %d",
                                  g_eng.deck[0].playing, g_eng.deck[0].keylock, g_eng.deck[0].hpf_lock, g_eng.deck[0].sync, g_eng.deck[0].loop_on,
                                  g_eng.deck[1].playing, g_eng.deck[1].keylock, g_eng.deck[1].sync, g_eng.xfade, g_ui.zoom, g_eng.quantize, g_ui.browser, g_eng.pfl[0]);
    else if (IS("inputstate")) od2_log("input: context %d layer %d focus %c scrub %s jog %.2f/%.2f tempo %.4f/%.4f volume %.3f/%.3f select %d tracks %d/%d quit %d",
                                      input_context(), g_active_layer, 'A' + g_stick_focus, g_fine_scrub ? "fine" : "coarse",
                                      g_eng.deck[0].jog, g_eng.deck[1].jog, g_eng.deck[0].tempo, g_eng.deck[1].tempo,
                                      g_eng.deck[0].volume, g_eng.deck[1].volume, g_ui.sel,
                                      !!g_eng.deck[0].track, !!g_eng.deck[1].track, g_quit);
    else if (IS("range")) { g_set.range_pct = (int)v; for (int k = 0; k < 2; k++) g_eng.deck[k].range = v / 100.0; }
    else if (IS("skin")) { ui_legacy_skin((int)v, &g_set.skin, &g_set.palette); ui_apply_look(); }   /* 1.1 numbers */
    else if (IS("look")) { g_set.skin = (int)v; ui_apply_look(); }
    else if (IS("pal")) { g_set.palette = (int)v; ui_apply_look(); }
    else if (IS("wave")) { g_set.wave = (int)v; ui_apply_look(); }
    else if (IS("bg")) g_set.backdrop = (int)v;                    /* FRUTIGER AERO background, BACKDROP_* */
    else if (IS("fxAu")) g_eng.fx_type[0][0] = g_set.fx[0][0] = (int)v;
    else if (IS("fxAd")) g_eng.fx_type[0][1] = g_set.fx[0][1] = (int)v;
    else if (IS("fxBu")) g_eng.fx_type[1][0] = g_set.fx[1][0] = (int)v;
    else if (IS("fxBd")) g_eng.fx_type[1][1] = g_set.fx[1][1] = (int)v;
    else if (IS("hpfA")) deck_hpf_toggle(&g_eng.deck[0]);
    else if (IS("hpfB")) deck_hpf_toggle(&g_eng.deck[1]);
    else if (IS("bench")) {
        /* draw N frames as fast as possible; report ms per frame. Needs a
         * shot= earlier in the script (it creates the offscreen renderer). */
        if (!g_shot_r) { od2_log("bench: put a shot= before bench= (no renderer yet)"); return; }
        int nf = (int)v; double t0 = now_seconds();
        static float bb[1470 * 2];
#ifdef OD2_DRAWCOUNT
        memset(&g_drawcount, 0, sizeof g_drawcount);
#endif
        for (int i = 0; i < nf; i++) { engine_render(bb, 1470); ui_draw(g_shot_r); SDL_RenderPresent(g_shot_r); }
        od2_log("bench: %d frames, %.3f ms/frame", nf, (now_seconds() - t0) * 1000 / nf);
#ifdef OD2_DRAWCOUNT
        double scr = (double)SCREEN_W * SCREEN_H * nf;
        od2_log("drawcount: per frame %.0f calls (%.0f fills, %.0f blended fills, %.0f textures, %.0f geometry) -- "
                "%.2f screens of pixels (fills %.2f, blended %.2f, textures %.2f, geometry %.2f)",
                g_drawcount.calls / (double)nf, g_drawcount.fills / (double)nf, g_drawcount.blends / (double)nf, g_drawcount.copies / (double)nf, g_drawcount.geoms / (double)nf,
                (g_drawcount.px_fill + g_drawcount.px_blend + g_drawcount.px_copy + g_drawcount.px_geom) / scr, g_drawcount.px_fill / scr, g_drawcount.px_blend / scr, g_drawcount.px_copy / scr, g_drawcount.px_geom / scr);
#endif
    }
    else if (IS("resize") && eq && g_shot_r) {
        /* Reuse the output surface for smaller logical windows. */
        int w,h;
        if (sscanf(eq+1,"%dx%d",&w,&h)==2 && w>=640 && h>=600 &&
            w<=g_shot_s->w && h<=g_shot_s->h)
            desktop_resize(NULL,g_shot_r,w,h);
    }
    else if (IS("shot")) screenshot(eq + 1);
    else if (IS("shotB")) {
        static SDL_Renderer *r2;
        static SDL_Surface *s2;
        SDL_Renderer *r1=g_shot_r; SDL_Surface *s1=g_shot_s;
        g_shot_r=r2; g_shot_s=s2; ui_screen(1);
        screenshot(eq+1);
        r2=g_shot_r; s2=g_shot_s;
        g_shot_r=r1; g_shot_s=s1; ui_screen(0);
    }
    else if (IS("editor")) { int ti = -1; for (int i = 0, c = 0; i < g_lib.n; i++) if (g_lib.e[i].kind == LIB_TRACK && c++ == (int)v) { ti = i; break; }
        if (ti >= 0) { editor_open(g_lib.e[ti].path, g_cache); for (int i = 0; i < 400 && atomic_load(&g_ed.t->decode_state) == 0; i++) SDL_Delay(20); editor_poll(); } }
    else if (IS("edclose")) editor_close();
    else if (IS("edshift")) editor_shift_ms(v);
    else if (IS("edbpm")) editor_bpm_set(v);
    else if (IS("edbeat")) editor_seek_beats((int)v);
    else if (IS("edlog")) { if (g_ed.t) od2_log("edlog: bpm %.4f first_beat %.4f pos %.4f", g_ed.t->bpm, g_ed.t->first_beat, editor_pos()); }
    else if (IS("edseek")) editor_seek(v);
    else if (IS("edzoom")) g_ed.zoom = (float)v;
    else if (!strncmp(c, "press=", 6) || !strncmp(c, "release=", 8)) {
        const char *nm = strchr(c, '=') + 1;
        for (int i = 0; i < B_COUNT; i++) if (!strcmp(BNAME[i], nm)) { if (c[0] == 'p') press(i); else release(i); }
    }
    else if (!strncmp(c, "keydown=", 8) || !strncmp(c, "keyup=", 6)) {
        SDL_Keycode key = SDL_GetKeyFromName(strchr(c, '=') + 1);
        if (key != SDLK_UNKNOWN) input_event(1, key, c[3] == 'd');
    }
    const char *m = deck_message(); if (m) { od2_log("msg: %s", m); ui_toast("%s", m); }
}

/* per-folder data (BPM ranges, played marks); a 1.0 global BPM range becomes the music folder's */
static void library_setup(void) {
    library_data_dir(g_data);
    playlist_init(g_data);
    if (g_set.bpm_range && !folder_range(g_music, NULL, 0)) folder_range_set(g_music, g_set.bpm_range);
    g_set.bpm_range = 0;
}

/* the manual deck GAIN, remembered per track: written 1 s after the last change */
static void gain_persist(void) {
    static const Track *t0[2]; static float saved[2], last[2]; static double changed_at[2];
    if (g_eng.ag_trim_mode != TRIM_PER_TRACK) return;
    double now = now_seconds();
    for (int k = 0; k < 2; k++) {
        Deck *d = &g_eng.deck[k];
        if (d->track != t0[k]) { t0[k] = d->track; saved[k] = last[k] = d->trim_db; continue; }
        if (!d->track) continue;
        if (d->trim_db != last[k]) { last[k] = d->trim_db; changed_at[k] = now; }
        if (last[k] != saved[k] && now - changed_at[k] > 1.0) { gain_override_save(g_cache, d->track->path, last[k]); saved[k] = last[k]; }
    }
}

/* played this set: 30 s on the master (deck playing, fader and crossfader open) */
static void played_update(float dt) {
    static const Track *seen[2]; static float aired[2]; static int marked[2];
    float pa, pb; xfade_gains(g_eng.xcurve, g_eng.xfade, &pa, &pb);
    if (layout_single_deck()) { pa = 1; pb = 0; }
    for (int k = 0; k < 2; k++) {
        Deck *d = &g_eng.deck[k];
        if (d->track != seen[k]) { seen[k] = d->track; aired[k] = 0; marked[k] = 0; }
        if (!d->track || marked[k] || !d->playing) continue;
        if (d->volume * d->volume * (k ? pb : pa) < 0.1f) continue;
        aired[k] += dt;
        if (aired[k] >= 30) { marked[k] = 1; library_mark_played(d->track->path); }
    }
}

static int run_test(void) {
    SDL_Init(0);
    g_test_clock = 1;
    { int w = 720, h = 720; env_res(&w, &h); screen_pick(w, h); }
    setup_paths(NULL);
    engine_open(envi("OD2_RATE", 44100), 512, 1);
    if (envi("OD2_TEST_DESKTOP", 0)) {
        int w = 1280, h = 800;
        env_res(&w, &h);
        g_desktop = g_ui.kb_hints = 1;
        screen_pick(w, h);
    }
    load_settings();
    if (getenv("OD2_SKIN")) ui_legacy_skin(envi("OD2_SKIN", 0), &g_set.skin, &g_set.palette);   /* 1.1 numbers */
    if (getenv("OD2_LOOK")) g_set.skin = envi("OD2_LOOK", 0);
    if (getenv("OD2_PAL")) g_set.palette = envi("OD2_PAL", 0);
    if (getenv("OD2_WAVE")) g_set.wave = envi("OD2_WAVE", 0);
    if (getenv("OD2_BACKDROP")) g_set.backdrop = envi("OD2_BACKDROP", 0);
    ui_apply_look();
    mapping_load(g_data);
    stick_config();
    library_setup();
    library_open(g_music, g_cache, g_eng.rate);
    if (envi("OD2_WAIT_LIBRARY", 0)) while (!atomic_load(&g_lib.done)) SDL_Delay(50);
    const char *la = getenv("OD2_LOAD_A"), *lb = getenv("OD2_LOAD_B");
    if (la) { deck_load(&g_eng.deck[0], track_load(la, g_eng.rate, g_cache, 1)); g_pending_cue[0] = 1; }
    if (lb && g_set.single==1) guide_select(lb,strrchr(lb,'/')?strrchr(lb,'/')+1:lb);
    if (lb && g_set.single==2 && getenv("OD2_TEST_GUIDE")) {
        AnalysisResult r={0};
        if (!cache_load(g_cache,lb,&r) && r.wave_cols>0) {
            peer_guide.valid=1; peer_guide.detected_key=r.key; peer_guide.bpm=r.bpm; peer_guide.phase=(16-r.first_beat)*r.bpm/60;
            library_tags(lb,peer_guide.title,sizeof peer_guide.title,peer_guide.artist,sizeof peer_guide.artist,peer_guide.key,sizeof peer_guide.key);
            cover_load(&peer_guide.cover,lb);
            for (int k=0;k<GUIDE_BINS;k++) {
                int j=(int)((k/50.+8)*WAVE_CPS);
                for (int band=0;band<NBANDS && j<r.wave_cols;band++)
                    if (r.wave[j*NBANDS+band]>peer_guide.wave[k]) peer_guide.wave[k]=r.wave[j*NBANDS+band];
            }
            free(r.wave);
        }
    }
    if (lb && !layout_single_deck()) { deck_load(&g_eng.deck[1], track_load(lb, g_eng.rate, g_cache, 1)); g_pending_cue[1] = 1; }
    for (int i = 0; i < 2000; i++) {
        int busy = 0;
        for (int k = 0; k < 2; k++) if (g_eng.deck[k].track && atomic_load(&g_eng.deck[k].track->decode_state) == 0) busy = 1;
        if (!busy) break;
        SDL_Delay(20);
    }
    if (envi("OD2_WAIT_ANALYSIS", 0))                  /* screenshots of finished decks: wait for BPM / grid / waveform (2 min at most) */
        for (int i = 0; i < 6000; i++) {
            int busy = 0;
            for (int k = 0; k < 2; k++) { Track *t = g_eng.deck[k].track; if (t && atomic_load(&t->decode_state) >= 0 && !atomic_load(&t->analysed)) busy = 1; }
            if (!busy) break;
            SDL_Delay(20);
        }
    apply_pending_cues();

    char script[4096]; snprintf(script, sizeof script, "%s", envs("OD2_SCRIPT", ""));
    struct { double t; char c[256]; } cmds[128]; int nc = 0;
    for (char *tok = strtok(script, ","); tok && nc < 128; tok = strtok(NULL, ",")) {
        char *col = strchr(tok, ':'); if (!col) continue;
        *col = 0; cmds[nc].t = atof(tok); snprintf(cmds[nc].c, sizeof cmds[nc].c, "%s", col + 1); nc++;
    }
    double dur = envf("OD2_SECONDS", 10);
    FILE *wav = getenv("OD2_WAV") ? fopen(getenv("OD2_WAV"), "wb") : NULL;
    if (wav) { char h[44] = {0}; fwrite(h, 1, 44, wav); }
    int arr_ch = envi("OD2_ARR_CH", 2);
    FILE *arr = getenv("OD2_WAV_ARR") ? fopen(getenv("OD2_WAV_ARR"), "wb") : NULL;
    if (arr) { char h[44] = {0}; fwrite(h, 1, 44, arr); }
    float buf[512 * 2]; int16_t s16[512 * 2];
    double t = 0, next_log = 0; int ci = 0; long frames_out = 0; int silent_blocks = 0, playing_blocks = 0;
    while (t < dur) {
        g_test_ms = (Uint32)(t * 1000);
        while (ci < nc && cmds[ci].t <= t) {
            InputContext before = input_context();
            run_cmd(cmds[ci++].c);
            input_context_change(before);
        }
        if (!remote_library_client()) editor_poll();
        mapping_midi_poll();
        sync_layout_mapping();
        static int was_playing[2];
        engine_render(buf, 512);
        for (int k = 0; k < 2; k++) {              /* phase at the moment a deck starts */
            Deck *d = &g_eng.deck[k], *o = &g_eng.deck[!k];
            if (d->playing && !was_playing[k] && o->playing && deck_bpm(d) > 0 && deck_bpm(o) > 0) {
                double e = deck_beat_phase(o) - deck_beat_phase(d); e -= floor(e + 0.5);
                od2_log("start: deck %c starts %+.1f ms off deck %c's beat", 'A' + k, e * 60000 / deck_bpm(o), 'A' + !k);
            }
            was_playing[k] = d->playing;
        }
        float pk = 0;
        for (int i = 0; i < 1024; i++) { float v = buf[i]; if (fabsf(v) > pk) pk = fabsf(v); s16[i] = (int16_t)lrintf(v * 32767); }
        if (g_eng.deck[0].playing || g_eng.deck[1].playing) { playing_blocks++; if (pk < 1e-4f) silent_blocks++; }
        if (wav) fwrite(s16, 2, 1024, wav);
        if (arr) {                                    /* the device-arranged output, OD2_WAV_ARR channels */
            static float ab[512 * 8]; static int16_t a16[512 * 8];
            engine_arrange(ab, buf, engine_cue_buffer(), 512, arr_ch);
            for (int i = 0; i < 512 * arr_ch; i++) a16[i] = (int16_t)lrintf(fmaxf(-1.f, fminf(1.f, ab[i])) * 32767);
            fwrite(a16, 2, (size_t)512 * arr_ch, arr);
        }
        frames_out += 512;
        t += 512.0 / g_eng.rate;
        if (g_fake_on || envi("OD2_TEST_INPUT", 0)) continuous((float)(512.0 / g_eng.rate));
        played_update((float)(512.0 / g_eng.rate));
        if (t >= next_log) {
            next_log += 1;
            Deck *A = &g_eng.deck[0], *B = &g_eng.deck[1];
            double e = deck_beat_phase(B) - deck_beat_phase(A); e -= floor(e + 0.5);
            od2_log("t=%5.1f  A %6.2fs %6.2f BPM %s%s | B %6.2fs %6.2f BPM %s%s | B-A %+6.1f ms  pll %.4f",
                    t, deck_seconds(A), deck_bpm(A), A->playing ? "PLAY" : "    ", A->keylock ? " MT" : "",
                    deck_seconds(B), deck_bpm(B), B->playing ? "PLAY" : "    ", B->sync ? " SYNC" : "",
                    deck_bpm(A) > 0 ? e * 60000 / deck_bpm(A) : 0, B->pll);
        }
        for (int k = 0; k < 2; k++) { g_ui.vu[k] = fmaxf(g_eng.deck[k].vu, g_ui.vu[k] * 0.9f); g_eng.deck[k].vu = 0; }
    }
    g_test_ms = (Uint32)(t * 1000);
    while (ci < nc) {
        InputContext before = input_context();
        run_cmd(cmds[ci++].c);
        input_context_change(before);
    }
    od2_log("test: %d playing blocks, %d silent (dropouts)", playing_blocks, silent_blocks);
    if (wav) {
        uint32_t data = frames_out * 4, riff = 36 + data, sr = g_eng.rate, br = sr * 4, fmtlen = 16;
        uint16_t pcm = 1, ch = 2, ba = 4, bits = 16;
        fseek(wav, 0, SEEK_SET);
        fwrite("RIFF", 1, 4, wav); fwrite(&riff, 4, 1, wav); fwrite("WAVEfmt ", 1, 8, wav);
        fwrite(&fmtlen, 4, 1, wav); fwrite(&pcm, 2, 1, wav); fwrite(&ch, 2, 1, wav); fwrite(&sr, 4, 1, wav);
        fwrite(&br, 4, 1, wav); fwrite(&ba, 2, 1, wav); fwrite(&bits, 2, 1, wav); fwrite("data", 1, 4, wav); fwrite(&data, 4, 1, wav);
        fclose(wav);
    }
    if (arr) {
        uint32_t data = frames_out * 2 * arr_ch, riff = 36 + data, sr = g_eng.rate, br = sr * 2 * arr_ch, fmtlen = 16;
        uint16_t pcm = 1, ch = (uint16_t)arr_ch, ba = (uint16_t)(2 * arr_ch), bits = 16;
        fseek(arr, 0, SEEK_SET);
        fwrite("RIFF", 1, 4, arr); fwrite(&riff, 4, 1, arr); fwrite("WAVEfmt ", 1, 8, arr);
        fwrite(&fmtlen, 4, 1, arr); fwrite(&pcm, 2, 1, arr); fwrite(&ch, 2, 1, arr); fwrite(&sr, 4, 1, arr);
        fwrite(&br, 4, 1, arr); fwrite(&ba, 2, 1, arr); fwrite(&bits, 2, 1, arr); fwrite("data", 1, 4, arr); fwrite(&data, 4, 1, arr);
        fclose(arr);
    }
    library_close();
    guide_clear();
    engine_close();
    return 0;
}

/* ---- device -------------------------------------------------------------- */

#ifdef __ANDROID__
#include "../platform/android/screen.inc"
#endif
static SDL_Window *secondary;
static SDL_Renderer *second_renderer;

static void close_second(void) {
    if (second_renderer) {
        SDL_DestroyRenderer(second_renderer);
        second_renderer=NULL;
        ui_drop_second();
    }
#ifdef __ANDROID__
    if (frame_b) { presentation_show(0); SDL_FreeSurface(frame_b); frame_b=NULL; }
#endif
    if (secondary) { SDL_DestroyWindow(secondary); secondary=NULL; }
}

static void update_second(int pw,int ph) {
    if (!g_set.dual) { close_second(); return; }
    if (second_renderer) return;
#ifdef __ANDROID__
    if (!presentation_show(1)) { g_set.dual=0; ui_toast("No secondary display detected"); return; }
    frame_b=SDL_CreateRGBSurfaceWithFormat(0,SCREEN_W,SCREEN_H,32,SDL_PIXELFORMAT_RGBA32);
    if (frame_b) second_renderer=SDL_CreateSoftwareRenderer(frame_b);
#else
    int displays=SDL_GetNumVideoDisplays();
    if (!g_desktop && displays<2) {
        g_set.dual=0; ui_toast("No secondary display detected"); return;
    }
    int pos=SDL_WINDOWPOS_CENTERED_DISPLAY(displays>1?1:0);
    Uint32 flags=g_desktop ? SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI : SDL_WINDOW_FULLSCREEN_DESKTOP;
    secondary=SDL_CreateWindow("decks4all - Screen B",pos,pos,pw,ph,flags);
    if (secondary) second_renderer=SDL_CreateRenderer(secondary,-1,0);
#endif
    if (second_renderer) {
        SDL_RenderSetLogicalSize(second_renderer,SCREEN_W,SCREEN_H);
        ui_screen(1);
        int ok=ui_init(second_renderer)==0;
        ui_screen(0);
        if (ok) { od2_log("Screen B initialized, layout %d",g_set.dual); return; }
    }
    od2_log("Screen B: %s",SDL_GetError());
    close_second(); g_set.dual=0; ui_toast("Cannot open screen B");
}

int main(int argc, char **argv) {
    if (getenv("OD2_TEST")) return run_test();
    /* command line (desktop): [--size WxH] [--fullscreen] [music folder] */
    const char *arg_music = NULL, *arg_size = NULL; int arg_full = -1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--size") && i + 1 < argc) arg_size = argv[++i];
        else if (!strcmp(argv[i], "--fullscreen")) arg_full = 1;
        else if (!strcmp(argv[i], "--window")) arg_full = 0;
        else if (!strncmp(argv[i], "-psn", 4)) continue;   /* macOS Finder adds this */
        else if (argv[i][0] != '-') arg_music = argv[i];
    }
    g_desktop = plat_desktop();
    if (g_desktop) {                               /* log next to the settings, not the terminal */
        char d[1024], p[1100];
        const char *e = getenv("OD2_DATA");
        if (e && *e) snprintf(d, sizeof d, "%s", e); else plat_data_dir(d, sizeof d);
        plat_mkdir(d); snprintf(p, sizeof p, "%s/log.txt", d);
        if (!getenv("OD2_LOG_STDERR")) freopen(p, "w", stderr);
        setvbuf(stderr, NULL, _IOLBF, 0);
    }
    od2_log("decks4all %s (%s)", OD2_VERSION, g_desktop ? "desktop" : "handheld");
    g_start = now_seconds();
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_RENDER_BATCHING, "1");
    SDL_SetHint(SDL_HINT_VIDEO_DOUBLE_BUFFER, "1");
    /* Pad: on ROCKNIX the launcher passes the firmware's own button map
     * (OD2_BTN_*), read natively. Everywhere else (Knulli, muOS, ArkOS,
     * AmberELEC, CrossMix, ... and desktops) the pad is opened as an SDL game
     * controller with PortMaster's mapping for the device
     * (SDL_GAMECONTROLLERCONFIG), which names buttons by POSITION -- so the
     * layout is right on the first try on any handheld PortMaster knows.
     * OD2_PAD=native / gc in pad.conf forces one or the other. */
    g_pad_native = pad_native();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK | SDL_INIT_EVENTS
                 | (g_pad_native ? 0 : SDL_INIT_GAMECONTROLLER)) != 0) {
        od2_log("SDL_Init: %s", SDL_GetError()); return 1;
    }
    setup_paths(arg_music);
    od2_log("paths: music %s, data %s", g_music, g_data);
    pad_config();
    int audio_ok = engine_open(envi("OD2_RATE", 44100), envi("OD2_BLOCK", 512), 0) == 0;
    if (!audio_ok) g_eng.rate = 44100;
#ifdef __ANDROID__
    g_set.single=1;
#endif
    load_settings();
    mapping_load(g_data);
    stick_config();
    od2_log("stick: %s%s", g_single_stick ? "single" : "dual", g_stick_disabled ? " (disabled)" : "");
    if (audio_ok && (g_set.out_mode != OUT_STEREO || g_set.out_dev[0] || g_set.cue_dev[0])) audio_apply_routing();
    library_setup();
    library_open(g_music, g_cache, g_eng.rate);

    int pw = 720, ph = 720;                         /* physical screen (handheld) / window (desktop) */
    SDL_DisplayMode dm;
    int have_dm = SDL_GetDesktopDisplayMode(0, &dm) == 0 && dm.w > 0 && dm.h > 0
                  && strcmp(SDL_GetCurrentVideoDriver(), "dummy");
    int full = g_desktop ? (arg_full >= 0 ? arg_full : envi("OD2_FULLSCREEN", 0)) : envi("OD2_FULLSCREEN", 1);
    if (arg_size && sscanf(arg_size, "%dx%d", &pw, &ph) == 2) {}
    else if (env_res(&pw, &ph)) {}
    else if (g_desktop && !full) {                  /* a 720x720 window, smaller on short desktops */
        if (have_dm && dm.h < 820) pw = ph = dm.h * 85 / 100;
    } else if (have_dm) { pw = dm.w; ph = dm.h; }
    screen_pick(pw, ph);
    od2_log("screen: %dx%d, layout %dx%d", pw, ph, SCREEN_W, SCREEN_H);
    if (SCREEN_W != pw || SCREEN_H != ph || g_desktop) SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    Uint32 wf = SDL_WINDOW_SHOWN | (full ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0)
              | (g_desktop ? SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI : 0);
    SDL_Window *win = SDL_CreateWindow("decks4all", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, pw, ph, wf);
    if (!win) { od2_log("window: %s", SDL_GetError()); return 1; }
    SDL_Renderer *r = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!r) r = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!r) { od2_log("renderer: %s", SDL_GetError()); return 1; }
    SDL_RendererInfo ri; SDL_GetRendererInfo(r, &ri);
    int ow, oh; SDL_GetRendererOutputSize(r, &ow, &oh);
    od2_log("video: driver %s, renderer %s, output %dx%d", SDL_GetCurrentVideoDriver(), ri.name, ow, oh);
    SDL_RenderSetLogicalSize(r, SCREEN_W, SCREEN_H);
    SDL_ShowCursor(g_desktop ? SDL_ENABLE : SDL_DISABLE);
    if (g_desktop) SDL_SetWindowMinimumSize(win, 360, 300);
    if (ui_init(r) != 0) { od2_log("ui init failed"); return 1; }

    if (!g_pad_native) {
        for (int i = 0; i < SDL_NumJoysticks() && !g_gc; i++)
            if (SDL_IsGameController(i)) g_gc = SDL_GameControllerOpen(i);
        if (g_gc) {
            char *m = SDL_GameControllerMapping(g_gc);
            od2_log("pad: %s (game controller, by position)  mapping: %s", SDL_GameControllerName(g_gc), m ? m : "?");
            SDL_free(m);
        }
    }
    if (!g_gc && SDL_NumJoysticks() > 0) {
        g_joy = SDL_JoystickOpen(0);
        if (g_joy) od2_log("pad: %s, %d buttons, %d axes, %d hats (native%s)", SDL_JoystickName(g_joy),
                           SDL_JoystickNumButtons(g_joy), SDL_JoystickNumAxes(g_joy), SDL_JoystickNumHats(g_joy),
                           g_pad_native ? ", firmware map" : ", no SDL mapping: default indices -- see pad.conf");
    } else if (!g_gc) od2_log("pad: none found");
    g_ui.show_pad_debug = envi("OD2_PAD_DEBUG", 0);
    g_ui.kb_hints = g_desktop && !g_gc && !g_joy;  /* a computer with no gamepad: key names */
    if (!audio_ok) ui_toast("NO AUDIO DEVICE -- check log.txt");
    g_ui.browser = 1;
    if (g_lib.n > 1 && g_lib.e[0].kind == LIB_UP) g_ui.sel = 1;   /* start on the first thing in the folder */

    int vsync = (ri.flags & SDL_RENDERER_PRESENTVSYNC) != 0;
    int refresh = 60;
    { SDL_DisplayMode dm; if (SDL_GetCurrentDisplayMode(0, &dm) == 0 && dm.refresh_rate > 20) refresh = dm.refresh_rate; }
    od2_log("video: vsync %s, refresh %d Hz, target %d fps", vsync ? "on" : "off", refresh, g_set.fps);
    double last = now_seconds(), fps_t = last, next_frame = last; int frames = 0;
    double work_acc = 0; int work_n = 0;
    double next_mem = last + 15;
    int triggers[2] = { 0 };
    Uint8 hat = 0;
    while (!g_quit) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_QUIT: g_quit = 1; break;
            case SDL_WINDOWEVENT:
                if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                    cancel_inputs(); triggers[0] = triggers[1] = 0; hat = 0;
                } else if (e.window.event==SDL_WINDOWEVENT_SIZE_CHANGED && g_desktop && e.window.windowID==SDL_GetWindowID(win)) {
                    desktop_resize(win, r, e.window.data1, e.window.data2);
                } else if (e.window.event==SDL_WINDOWEVENT_CLOSE) {
                    if (secondary && e.window.windowID==SDL_GetWindowID(secondary)) {
                        g_set.dual=0; close_second(); settings_save();
                    } else if (e.window.windowID==SDL_GetWindowID(win)) g_quit=1;
                }
                break;
            case SDL_RENDER_TARGETS_RESET: case SDL_RENDER_DEVICE_RESET: ui_backdrop_lost(); break;
            case SDL_JOYAXISMOTION:
                if (g_joy && e.jaxis.which == SDL_JoystickInstanceID(g_joy) &&
                    (e.jaxis.axis == g_axis[0] || e.jaxis.axis == g_axis[1]) &&
                    !g_stick_disabled && abs(e.jaxis.value) > g_deadzone * 32767)
                    g_select_alone = 0;
                break;
            case SDL_JOYBUTTONDOWN:
            case SDL_JOYBUTTONUP: {
                if (!g_joy || e.jbutton.which != SDL_JoystickInstanceID(g_joy)) break;
                g_ui.kb_hints = 0;                     /* hint bar: show pad buttons */
                int idx = e.jbutton.button;
                int b = idx < 64 ? g_map[idx] : -1;
                snprintf(g_ui.pad_debug, sizeof g_ui.pad_debug, "button %d %s -> %s", idx,
                         e.type == SDL_JOYBUTTONDOWN ? "down" : "up", b >= 0 ? BNAME[b] : "unmapped");
                if (b < 0) break;
                if (e.type == SDL_JOYBUTTONDOWN) press(b); else release(b);
                break;
            }
            case SDL_AUDIODEVICEADDED:
            case SDL_AUDIODEVICEREMOVED: {
                if (e.adevice.iscapture || now_seconds() - g_start < 3.0) break;   /* startup enumeration */
                if (e.type == SDL_AUDIODEVICEADDED) {
                    const char *nm = SDL_GetAudioDeviceName((int)e.adevice.which, 0);
                    od2_log("audio: device added: %s", nm ? nm : "?");
                    int want_m = g_set.out_dev[0] && nm && !strcmp(nm, g_set.out_dev) && strcmp(g_eng.dev_name, g_set.out_dev);
                    int want_c = g_set.out_mode == OUT_TWO && g_set.cue_dev[0] && nm && !strcmp(nm, g_set.cue_dev) && strcmp(g_eng.cue_name, g_set.cue_dev);
                    if (want_m || want_c) { audio_apply_routing(); ui_toast("AUDIO: %s connected", nm); }
                    else if (nm) ui_toast("New audio output: %s -- pick it in SETTINGS > Audio routing", nm);
                } else if (e.adevice.which == g_eng.dev || (g_eng.cue_dev && e.adevice.which == g_eng.cue_dev)) {
                    od2_log("audio: our output device went away -- reopening");
                    audio_apply_routing();
                    ui_toast("AUDIO: output unplugged -- using what is available");
                }
                break;
            }
            case SDL_CONTROLLERBUTTONDOWN:
            case SDL_CONTROLLERBUTTONUP: {
                /* by position, like the handheld: right = A, bottom = B, top = X, left = Y */
                static const int8_t cb[SDL_CONTROLLER_BUTTON_MAX] = {
                    [SDL_CONTROLLER_BUTTON_A] = B_B + 1, [SDL_CONTROLLER_BUTTON_B] = B_A + 1,
                    [SDL_CONTROLLER_BUTTON_X] = B_Y + 1, [SDL_CONTROLLER_BUTTON_Y] = B_X + 1,
                    [SDL_CONTROLLER_BUTTON_BACK] = B_SELECT + 1, [SDL_CONTROLLER_BUTTON_START] = B_START + 1,
                    [SDL_CONTROLLER_BUTTON_LEFTSTICK] = B_L3 + 1, [SDL_CONTROLLER_BUTTON_RIGHTSTICK] = B_R3 + 1,
                    [SDL_CONTROLLER_BUTTON_LEFTSHOULDER] = B_L1 + 1, [SDL_CONTROLLER_BUTTON_RIGHTSHOULDER] = B_R1 + 1,
                    [SDL_CONTROLLER_BUTTON_DPAD_UP] = B_UP + 1, [SDL_CONTROLLER_BUTTON_DPAD_DOWN] = B_DOWN + 1,
                    [SDL_CONTROLLER_BUTTON_DPAD_LEFT] = B_LEFT + 1, [SDL_CONTROLLER_BUTTON_DPAD_RIGHT] = B_RIGHT + 1 };
                if (!g_gc || e.cbutton.which != SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_gc))) break;
                g_ui.kb_hints = 0;
                int b = e.cbutton.button < SDL_CONTROLLER_BUTTON_MAX ? cb[e.cbutton.button] - 1 : -1;
                if (b < 0) break;
                if (e.type == SDL_CONTROLLERBUTTONDOWN) press(b); else release(b);
                break;
            }
            case SDL_CONTROLLERAXISMOTION: {           /* analog triggers act as L2 / R2 */
                if (!g_gc || e.caxis.which != SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_gc))) break;
                if ((e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX || e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) &&
                    !g_stick_disabled && abs(e.caxis.value) > g_deadzone * 32767)
                    g_select_alone = 0;
                int k = e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT ? 0 : e.caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT ? 1 : -1;
                if (k < 0) break;
                int on = triggers[k] ? e.caxis.value > 8000 : e.caxis.value > 16000;
                if (on != triggers[k]) { triggers[k] = on; if (on) press(k ? B_R2 : B_L2); else release(k ? B_R2 : B_L2); }
                break;
            }
            case SDL_CONTROLLERDEVICEADDED:
                if (!g_pad_native && !g_gc) {
                    g_gc = SDL_GameControllerOpen(e.cdevice.which);
                    if (g_gc) {
                        if (g_joy) { cancel_inputs(); SDL_JoystickClose(g_joy); g_joy = NULL; }
                        ui_toast("Gamepad: %s", SDL_GameControllerName(g_gc));
                    }
                }
                break;
            case SDL_CONTROLLERDEVICEREMOVED:
                if (g_gc && e.cdevice.which == SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_gc))) {
                    cancel_inputs(); triggers[0] = triggers[1] = 0;
                    SDL_GameControllerClose(g_gc); g_gc = NULL; ui_toast("Gamepad disconnected");
                }
                break;
            case SDL_JOYDEVICEADDED:
                if (g_pad_native && !g_joy) { g_joy = SDL_JoystickOpen(e.jdevice.which); hat = 0; }
                break;
            case SDL_JOYDEVICEREMOVED:
                if (g_joy && e.jdevice.which == SDL_JoystickInstanceID(g_joy)) {
                    cancel_inputs(); hat = 0;
                    SDL_JoystickClose(g_joy); g_joy = NULL;
                    ui_toast("Gamepad disconnected");
                }
                break;
            case SDL_DROPFILE: {
                InputContext before = input_context();
                if (e.drop.file) { drop_path(e.drop.file); SDL_free(e.drop.file); }
                input_context_change(before);
                break;
            }
            case SDL_JOYHATMOTION: {
                if (!g_joy || e.jhat.which != SDL_JoystickInstanceID(g_joy)) break;
                g_ui.kb_hints = 0;
                Uint8 v = e.jhat.value;
                int bits[4] = { SDL_HAT_UP, SDL_HAT_DOWN, SDL_HAT_LEFT, SDL_HAT_RIGHT };
                for (int i = 0; i < 4; i++) {
                    if ((v & bits[i]) && !(hat & bits[i])) press(B_UP + i);
                    if (!(v & bits[i]) && (hat & bits[i])) release(B_UP + i);
                }
                hat = v;
                break;
            }
            case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
                if (e.button.button == SDL_BUTTON_LEFT) {
                    InputContext before = input_context();
                    int second=e.button.windowID==0xf0de || (secondary && e.button.windowID==SDL_GetWindowID(secondary));
                    ui_screen(second);
                    int x=e.button.x,y=e.button.y,down=e.type==SDL_MOUSEBUTTONDOWN;
                    if (!second && g_ui.settings && down) {
                        int sub=g_ui.sub;
                        if (y<54) settings_press(B_B);
                        else if (y>SCREEN_H-48) settings_press(x<SCREEN_W/2?B_UP:B_DOWN);
                        else if (!sub) {
                            int i=ui_settings_row_at(y);
                            if (i>=0) { g_ui.set_sel=i; settings_press(x<SCREEN_W/4?B_LEFT:B_A); }
                        } else if (sub>=5 && sub<=8) {
                            int i = ui_settings_sub_row_at(y);
                            if (i>=0) { g_ui.sub_sel=i; settings_press(x<SCREEN_W/2?B_LEFT:B_A); }
                        } else settings_press(x<SCREEN_W/2?B_LEFT:B_A);
                    } else if (down && ui_editor_hotcue_row_visible() && y >= SCREEN_H - 58) {
                        /* Desktop mouse/touch equivalent of the editor's
                         * START-held hotcue row. Android delivers touches as
                         * mouse events through platform/android/screen.inc. */
                        int slot = x * 9 / SCREEN_W;
                        if (slot >= 8) editor_press(B_L3, LAYER_START);
                        else if (slot >= 0) {
                            if (remote_library_client()) link_remote_command(LINK_CMD_GRID_HOT_SET, (float)slot);
                            else editor_hotcue(slot);
                        }
                    } else if (((!second && g_ui.browser) || (second && g_set.dual==2)) && !g_ed.open && down) {
                        int i = ui_browser_row_at(y);
                        if (y<52) browser_press(x>SCREEN_W/2?B_R2:B_START, LAYER_PLAIN);
                        else if (y>=SCREEN_H-46) browser_press(x<SCREEN_W/2?B_L1:B_R1, LAYER_PLAIN);
                        else if (i >= 0) {
                            g_ui.sel = i;
                            if (remote_library_client()) {
                                int deck = x >= SCREEN_W * 3 / 4;
                                if (g_set.wifi_topology >= 2) deck = assigned_deck_b();
                                link_remote_library_request(i, deck);
                            } else {
                                load_to(x >= SCREEN_W * 3 / 4);
                            }
                        }
                    } else player_click(x,y,down);
                    ui_screen(0);
                    input_context_change(before);
                    g_last_input = now_seconds();
                }
                break;
            case SDL_MOUSEMOTION:
                if (e.motion.windowID == SDL_GetWindowID(win) && g_ui.settings && !g_ui.sub)
                    ui_settings_hover(e.motion.y);
                break;
            case SDL_MOUSEWHEEL:
                if (g_ui.settings && e.wheel.y && !ui_mapping_capturing()) {
                    settings_press(e.wheel.y > 0 ? B_UP : B_DOWN);
                    g_last_input = now_seconds();
                }
                break;
            case SDL_KEYDOWN:
            case SDL_KEYUP: {
                if (e.key.repeat) break;
                if (e.type == SDL_KEYDOWN) g_ui.kb_hints = 1;  /* hint bar: show keys */
                SDL_Keycode key = e.key.keysym.sym;
                if (key == SDLK_F11) {                 /* desktop: fullscreen on / off */
                    if (g_desktop && e.type == SDL_KEYDOWN)
                        SDL_SetWindowFullscreen(win, (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN_DESKTOP) ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
                } else input_event(1, key, e.type == SDL_KEYDOWN);
                break;
            }
            }
        }
        double now = now_seconds();
        float dt = (float)(now - last); last = now;
        if (dt > 0.1f) dt = 0.1f;
        InputContext before_frame = input_context();
        continuous(dt);
        link_tick(now);
        service_remote_library_request();
        input_context_change(before_frame);
        sync_layout_mapping();
        played_update(dt);
        gain_persist();
        browser_resort_when_analysed();
        InputContext before_midi = input_context();
        if (mapping_midi_poll() > 0) g_last_input = now_seconds();
        input_context_change(before_midi);
        apply_pending_cues();
        if (!remote_library_client()) editor_poll();
        const char *m = deck_message(); if (m) ui_toast("%s", m);

        update_second(pw,ph);
        if (second_renderer) {
            ui_screen(1);
            ui_draw(second_renderer);
            SDL_RenderPresent(second_renderer);
#ifdef __ANDROID__
            presentation_draw();
#endif
            ui_screen(0);
        }
        ui_draw(r);
        double drawn = now_seconds();
        work_acc += drawn - now; work_n++;
        SDL_RenderPresent(r);
        frames++;
        if (now - fps_t >= 1) { g_ui.fps = frames / (float)(now - fps_t); frames = 0; fps_t = now; }
        if (now >= next_mem) {
            next_mem = now + 15;
            od2_log("status: A %s %.1fs | B %s %.1fs | dsp %.0f%% | %.0f fps | cpu %.2f ms/frame",
                    g_eng.deck[0].playing ? "play" : "stop", deck_seconds(&g_eng.deck[0]),
                    g_eng.deck[1].playing ? "play" : "stop", deck_seconds(&g_eng.deck[1]),
                    g_eng.cb_load * 100, g_ui.fps, work_n ? work_acc * 1000 / work_n : 0);
            work_acc = 0; work_n = 0;
        }
        /* Idle: nothing playing, loading or being touched for 2 s -> draw at
         * ~15 fps and sleep in the event queue, which wakes at once on input.
         * Keeps the handheld cool, so it never throttles when it matters. */
        {
            int busy = link_active() || g_eng.ed_playing || now - g_last_input < 2.0 || SDL_GetTicks() < g_ui.toast_until + 300;
            for (int k = 0; k < 2 && !busy; k++) {
                Deck *d = &g_eng.deck[k];
                if (d->playing || d->cue_preview || g_ui.vu[k] > 0.002f || d->fx_amt[0] > 0.002f || d->fx_amt[1] > 0.002f) busy = 1;
                if (d->track && atomic_load(&d->track->decode_state) == 0) busy = 1;
            }
            if (!busy && g_ed.t && atomic_load(&g_ed.t->decode_state) == 0) busy = 1;
            if (!busy && g_ui.browser && !atomic_load(&g_lib.done)) busy = 1;
            /* Deep idle after 3 more quiet seconds: ~4 redraws a second. Any SDL
             * event (button, stick, key, USB) still wakes at once. MIDI is polled,
             * not an event, so with a controller connected we stay at ~15 fps. */
            static double idle_since;
            if (!busy) {
                if (idle_since == 0) idle_since = now;
                int deep = now - idle_since > 3.0 && !mapping_midi_device();
                SDL_WaitEventTimeout(NULL, deep ? 250 : 60);
                continue;
            }
            idle_since = 0;
        }
        /* Pacing. With vsync the present already lands on a display refresh;
         * for a rate below the refresh we sleep until a bit before the target
         * refresh so the next present catches it exactly (no 33/50 ms wobble). */
        double t = now_seconds(), period = 1.0 / g_set.fps;
        if (vsync) {
            if (g_set.fps < refresh - 2) {
                double wake = t + period - 0.6 / refresh;
                pace_until(wake);
            }
        } else {
            next_frame += period;
            if (next_frame < t - period) next_frame = t;
            pace_until(next_frame);
        }
    }
    dvs_quit();
    link_stop();
    od2_log("quit");
    if (g_ui.sub == 1) mapping_save();
    editor_close();
    library_close();
    guide_clear();
    engine_close();
    if (g_joy) SDL_JoystickClose(g_joy);
    if (g_gc) SDL_GameControllerClose(g_gc);
    plat_midi_close();
    close_second();
    SDL_DestroyRenderer(r); SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
