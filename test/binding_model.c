/* decks4all -- Copyright (C) 2026 Kim Schultz (@kimschultz.jpg, kimschultz.com.br)
 * SPDX-License-Identifier: GPL-3.0-or-later -- see LICENSE */
/* Linux test, from the repository root:
 * cc -std=gnu11 $(sdl2-config --cflags) -Dmain=decks4all_main -c src/main.c -o /tmp/binding-app.o
 * src=$(make -s print-src)
 * cc -std=gnu11 test/binding_model.c /tmp/binding-app.o ${src#src/main.c } \
 *   $(sdl2-config --cflags --libs) -lm -lpthread -o /tmp/binding-model && /tmp/binding-model
 */
#include "../src/input.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define P(b) IA_UI(LAYER_PLAIN, B_##b)
#define S(b) IA_UI(LAYER_SELECT, B_##b)
static char msg[160];

static void check_binding(InputContext c, int a, int keyboard, int want_layer, int want_code) {
    int l, b;
    assert(input_binding(c, a, keyboard, &l, &b));
    assert(l == want_layer && b == want_code);
}

static void defaults(void) {
    mapping_defaults();
    assert(input_lookup(IC_DECK, LAYER_PLAIN, 0, B_START) == ACT_BROWSER);
    check_binding(IC_DECK, IA_START_LAYER, 0, LAYER_PLAIN, B_START);
    check_binding(IC_DECK, ACT_BROWSER, 1, LAYER_PLAIN, SDLK_RETURN);
    assert(input_start_tap(0, B_START) == ACT_BROWSER && input_start_tap(1, SDLK_RETURN) == ACT_BROWSER);
    assert(input_lookup(IC_BROWSE, LAYER_SELECT, 0, B_DOWN) == S(DOWN));
    assert(input_lookup(IC_BROWSE, LAYER_SELECT, 0, B_RIGHT) == P(RIGHT));
    assert(input_lookup(IC_EDITOR, LAYER_SELECT, 0, B_RIGHT) == 0);
    assert(input_lookup(IC_EDITOR, LAYER_SELECT, 0, B_B) == S(B));
    assert(input_lookup(IC_EDITOR, LAYER_PLAIN, 1, SDLK_LSHIFT) == IA_SELECT_LAYER);
    assert(input_lookup(IC_SETTINGS, LAYER_PLAIN, 1, SDLK_RETURN) == P(START));
    assert(!input_binding(IC_DECK, IA_JOG_LEFT, 0, NULL, NULL));
    check_binding(IC_DECK, ACT_HOT5, 0, LAYER_START, B_Y);
    check_binding(IC_DECK, ACT_A_STEM_BAS, 0, LAYER_START, B_L1);
    for (int c = IC_DECK; c < IC_COUNT; c++) {
        int rows = 0;
        for (int a; (a = input_action_at(c, rows)); rows++) {
            assert(strcmp(input_action_name(c, a), "--"));
            if (c == IC_DECK && a < NACT) assert(!action_continuous(a));
        }
        assert(rows > 0 && rows < IA_COUNT);
    }
}

static void edits(void) {
    unsigned rev = input_revision();
    assert(input_assign(IC_DECK, ACT_A_VOL, LAYER_PLAIN, 0, B_A, 1, msg, sizeof msg) == 0);
    assert(input_assign(IC_DECK, ACT_A_PLAY, LAYER_PLAIN, 1, SDLK_ESCAPE, 1, msg, sizeof msg) == 0);
    assert(input_assign(IC_DECK, ACT_A_PLAY, LAYER_PLAIN, 0, B_R1, 0, msg, sizeof msg) == -1);
    assert(input_revision() == rev);
    assert(input_assign(IC_DECK, ACT_A_PLAY, LAYER_PLAIN, 0, B_R1, 1, msg, sizeof msg) == 1);
    assert(input_revision() != rev);
    assert(input_lookup(IC_DECK, LAYER_PLAIN, 1, SDLK_o) == ACT_A_PLAY);
    assert(input_assign(IC_DECK, ACT_A_PLAY, LAYER_PLAIN, 1, SDLK_F2, 0, msg, sizeof msg) == 1);
    assert(input_lookup(IC_DECK, LAYER_PLAIN, 1, SDLK_o) == 0);
    assert(input_lookup(IC_DECK, LAYER_PLAIN, 0, B_R1) == ACT_A_PLAY);
    assert(input_lookup(IC_DECK, LAYER_PLAIN, 1, SDLK_F2) == ACT_A_PLAY);
    assert(!input_clear(IC_DECK, ACT_BROWSER, 0, msg, sizeof msg));
    assert(!input_clear(IC_DECK, ACT_BROWSER, 1, msg, sizeof msg));
    assert(!input_clear(IC_BROWSE, P(R2), 0, msg, sizeof msg));
    assert(input_clear(IC_SETTINGS, P(B), 0, msg, sizeof msg));
    assert(input_clear(IC_SETTINGS, P(START), 0, msg, sizeof msg));
    assert(!input_clear(IC_SETTINGS, P(R2), 0, msg, sizeof msg));
    assert(!input_clear(IC_EDITOR, P(B), 1, msg, sizeof msg));
    assert(setenv("OD2_STICK_LAYOUT", "single", 1) == 0);
    assert(!input_assign(IC_BROWSE, P(R2), LAYER_PLAIN, 0, B_R3, 0, msg, sizeof msg));
    assert(input_lookup(IC_BROWSE, LAYER_PLAIN, 0, B_R2) == P(R2));
    assert(unsetenv("OD2_STICK_LAYOUT") == 0);
    assert(input_assign(IC_DECK, ACT_BROWSER, LAYER_PLAIN, 1, SDLK_b, 0, msg, sizeof msg) == 1);
    assert(input_lookup(IC_DECK, LAYER_PLAIN, 1, SDLK_RETURN) == IA_START_LAYER);
    assert(!input_start_tap(1, SDLK_RETURN));
    assert(input_start_tap(0, B_START) == ACT_BROWSER);
    assert(input_assign(IC_EDITOR, IA_START_LAYER, LAYER_PLAIN, 0, B_L3, 0, msg, sizeof msg) == 1);
    assert(!input_assign(IC_EDITOR, IA_SEEK_FWD, LAYER_SELECT, 0, B_START, 1, msg, sizeof msg));
    assert(input_assign(IC_EDITOR, IA_SEEK_FWD, LAYER_START, 0, B_R3, 0, msg, sizeof msg) == 1);
    assert(input_lookup(IC_EDITOR, LAYER_START, 0, B_R3) == IA_SEEK_FWD);
    assert(input_lookup(IC_EDITOR, LAYER_START, 0, B_L1) == P(L1));
    assert(input_assign(IC_EDITOR, IA_SEEK_BACK, LAYER_PLAIN, 1, SDLK_F3, 0, msg, sizeof msg) == 1);
    assert(input_clear(IC_BROWSE, P(A), 1, msg, sizeof msg));
    assert(input_lookup(IC_BROWSE, LAYER_PLAIN, 1, SDLK_l) == 0);
    assert(input_lookup(IC_BROWSE, LAYER_PLAIN, 0, B_A) == P(A));
    int l, b;
    assert(input_default_binding(IC_DECK, ACT_A_PLAY, 0, &l, &b) && l == LAYER_PLAIN && b == B_X);
    assert(input_default_binding(IC_DECK, IA_START_LAYER, 1, &l, &b) && l == LAYER_PLAIN && b == SDLK_RETURN);
    assert(!input_default_binding(IC_DECK, IA_BACKSPIN, 0, NULL, NULL));
}

static void midi_review(void) {
    uint8_t note[] = { 0x92, 60, 127, 61, 127 };
    uint8_t cc[] = { 0xB0, 17, 127 };
    MidiBind captured;
    g_midi_map[ACT_A_CUE] = (MidiBind){ 1, 2, 60 };
    mapping_midi_learn(ACT_B_CUE);
    assert(!mapping_midi_pending(NULL) && !mapping_midi_commit());
    mapping_midi_inject(note, sizeof note);
    assert(mapping_midi_pending(&captured) && captured.type == 1 && captured.ch == 2 && captured.num == 60);
    assert(g_midi_map[ACT_A_CUE].type == 1 && g_midi_map[ACT_B_CUE].type == 0);
    mapping_midi_learn(-1);
    assert(!mapping_midi_pending(NULL) && !mapping_midi_commit());
    assert(g_midi_map[ACT_A_CUE].type == 1 && g_midi_map[ACT_B_CUE].type == 0);
    mapping_midi_learn(ACT_B_CUE);
    mapping_midi_inject(note, sizeof note);
    assert(mapping_midi_commit());
    assert(g_midi_map[ACT_A_CUE].type == 0 && g_midi_map[ACT_B_CUE].num == 60);
    assert(!mapping_midi_pending(NULL));
    g_midi_map[ACT_XFADER] = (MidiBind){ 2, 0, 17 };
    mapping_midi_inject(cc, sizeof cc);
    assert(g_eng.xfade == 1.0f);
    mapping_action_press(ACT_XF_LEFT);
    mapping_action_release(ACT_XF_LEFT);
    assert(g_eng.xfade < 1.0f);

    mapping_midi_learn(ACT_A_CUE);
    mapping_midi_inject(note, sizeof note);
    assert(mapping_midi_pending(NULL));
    mapping_defaults();
    assert(!mapping_midi_pending(NULL));
}

static void write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    assert(f && fputs(text, f) >= 0);
    assert(fclose(f) == 0);
}

static void read_file(const char *path, char *out, size_t n) {
    FILE *f = fopen(path, "rb");
    assert(f);
    size_t read = fread(out, 1, n - 1, f);
    assert(!ferror(f) && feof(f));
    out[read] = 0;
    assert(fclose(f) == 0);
}

int main(void) {
    char dir[] = "/tmp/od2-binding-model-XXXXXX";
    assert(mkdtemp(dir));
    char path[128], before[8192], after[8192];
    snprintf(path, sizeof path, "%s/mapping.conf", dir);
    assert(unsetenv("OD2_SAFE_BINDINGS") == 0);
    mapping_load(dir);
    defaults();
    midi_review();
    edits();
    g_midi_map[ACT_A_CUE] = (MidiBind){ 1, 2, 60 };
    mapping_save();
    mapping_load(dir);
    check_binding(IC_DECK, ACT_A_PLAY, 0, LAYER_PLAIN, B_R1);
    check_binding(IC_DECK, ACT_A_PLAY, 1, LAYER_PLAIN, SDLK_F2);
    check_binding(IC_DECK, ACT_BROWSER, 1, LAYER_PLAIN, SDLK_b);
    check_binding(IC_EDITOR, IA_SEEK_FWD, 0, LAYER_START, B_R3);
    check_binding(IC_EDITOR, IA_SEEK_BACK, 1, LAYER_PLAIN, SDLK_F3);
    assert(!input_binding(IC_BROWSE, P(A), 1, NULL, NULL));
    assert(g_midi_map[ACT_A_CUE].type == 1 && g_midi_map[ACT_A_CUE].ch == 2 && g_midi_map[ACT_A_CUE].num == 60);
    read_file(path, before, sizeof before);
    assert(setenv("OD2_SAFE_BINDINGS", "1", 1) == 0);
    mapping_load(dir);
    check_binding(IC_DECK, ACT_A_PLAY, 0, LAYER_PLAIN, B_X);
    assert(!g_midi_map[ACT_A_CUE].type);
    assert(input_axis_option("deadzone", 10) == 10);
    mapping_save();
    read_file(path, after, sizeof after);
    assert(!strcmp(before, after));

    assert(unsetenv("OD2_SAFE_BINDINGS") == 0);
    write_file(path, "pad plain START BROWSER\npad plain B A_STEM_VOC\n"
                     "pad select Y A_PLAY\nmidi cc 16 127 B_EQ_MID\n"
                     "axis enabled 0\naxis deadzone 25\naxis deadzone 100\naxis swap 1\n");
    mapping_load(dir);
    assert(input_lookup(IC_DECK, LAYER_START, 0, B_Y) == 0); /* don't duplicate the moved stem */
    assert(input_lookup(IC_DECK, LAYER_START, 0, B_X) == ACT_A_STEM_DRM);
    assert(input_lookup(IC_DECK, LAYER_SELECT, 1, SDLK_a) == ACT_A_PLAY);
    assert(g_midi_map[ACT_B_EQ_MID].type == 2 && g_midi_map[ACT_B_EQ_MID].ch == 15 &&
           g_midi_map[ACT_B_EQ_MID].num == 127);
    assert(input_axis_option("enabled", 1) == 0 && input_axis_option("deadzone", 12) == 25);
    assert(input_axis_option("invert_x", 1) == 1 && input_axis_option("swap", 0) == 1);
    assert(!input_axis_set("deadzone", 96));
    assert(input_axis_set("invert_y", 1));
    assert(input_assign(IC_DECK, ACT_BROWSER, LAYER_PLAIN, 0, B_R1, 0, msg, sizeof msg) == 1);
    assert(input_assign(IC_DECK, IA_START_LAYER, LAYER_PLAIN, 0, B_R3, 0, msg, sizeof msg) == 1);
    assert(input_assign(IC_DECK, ACT_A_PLAY, LAYER_PLAIN, 0, B_START, 0, msg, sizeof msg) == 1);
    assert(input_assign(IC_DECK, IA_BACKSPIN, LAYER_PLAIN, 0, B_SELECT, 1, msg, sizeof msg) == 1);
    mapping_save();
    mapping_load(dir);
    check_binding(IC_DECK, ACT_BROWSER, 0, LAYER_PLAIN, B_R1);
    check_binding(IC_DECK, IA_START_LAYER, 0, LAYER_PLAIN, B_R3);
    assert(input_lookup(IC_DECK, LAYER_PLAIN, 0, B_START) == ACT_A_PLAY);
    assert(input_lookup(IC_DECK, LAYER_PLAIN, 0, B_SELECT) == IA_BACKSPIN);
    assert(!input_start_tap(0, B_START));
    assert(input_axis_option("deadzone", 12) == 25 && input_axis_option("enabled", 1) == 0);
    assert(input_axis_option("invert_y", 0) == 1);
    read_file(path, before, sizeof before);
    assert(setenv("OD2_SAFE_BINDINGS", "1", 1) == 0);
    mapping_load(dir);
    assert(input_axis_option("deadzone", 12) == 12 && input_axis_option("enabled", 1) == 1);
    assert(!input_axis_set("swap", 1));
    mapping_save();
    read_file(path, after, sizeof after);
    assert(!strcmp(before, after));

    /* A saved 1.2 layout can still use the face buttons for stems. The 1.34
     * Single Deck profile has different defaults and must not edit that file. */
    assert(unsetenv("OD2_SAFE_BINDINGS") == 0);
    write_file(path, "start_layer_saved 1\npad plain START BROWSER\npad start Y A_STEM_VOC\n");
    mapping_load(dir);
    assert(input_lookup(IC_DECK, LAYER_START, 0, B_Y) == ACT_A_STEM_VOC);
    read_file(path, before, sizeof before);
    map_single = 1;
    mapping_load(dir);
    check_binding(IC_DECK, ACT_HOT5, 0, LAYER_START, B_Y);
    check_binding(IC_DECK, ACT_A_PLAY, 0, LAYER_PLAIN, B_A);
    assert(input_assign(IC_DECK, ACT_A_PLAY, LAYER_PLAIN, 1, SDLK_F4, 0, msg, sizeof msg) == 1);
    mapping_save();
    mapping_load(dir);
    check_binding(IC_DECK, ACT_A_PLAY, 1, LAYER_PLAIN, SDLK_F4);
    read_file(path, after, sizeof after);
    assert(!strcmp(before, after));
    map_single = 0;
    mapping_load(dir);
    assert(input_lookup(IC_DECK, LAYER_START, 0, B_Y) == ACT_A_STEM_VOC);
    assert(input_lookup(IC_DECK, LAYER_PLAIN, 1, SDLK_F4) != ACT_A_PLAY);
    char single[128];
    snprintf(single, sizeof single, "%s/mapping-single.conf", dir);
    assert(unlink(single) == 0);

    assert(unlink(path) == 0 && rmdir(dir) == 0);
    puts("binding model: ok");
    return 0;
}
