/* decks4all -- Copyright (C) 2026 Kim Schultz (@kimschultz.jpg, kimschultz.com.br)
 * SPDX-License-Identifier: GPL-3.0-or-later -- see LICENSE */
/* Drawing: the 720x720 two-deck screen and the browser.
 *
 *   0  .. 74   deck A header      title, artist, pills, time, BPM, tempo
 *   76 .. 108  deck A overview    whole track
 *   112.. 262  deck A waveform    scrolling, beat grid, cue, loop
 *   264.. 290  phase meter        beat-in-bar for both, phase offset
 *   292.. 442  deck B waveform
 *   446.. 478  deck B overview
 *   480.. 554  deck B header
 *   558.. 674  mixer              volumes, VU, filters, crossfader
 *   676.. 720  hints              change while SELECT is held
 */
#include "od2.h"
#include "access_ui.h"
#include "input.h"
#include "../third_party/stb_truetype.h"
#include "../third_party/stb_image.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

UiState g_ui;
static SDL_Texture *g_splash_tex;
static SDL_Renderer *g_splash_renderer;
static int g_splash_w, g_splash_h;

static unsigned char *splash_file(const char *path, int *size) {
    SDL_RWops *rw = SDL_RWFromFile(path, "rb"); if (!rw) return NULL;
    Sint64 n = SDL_RWsize(rw);
    if (n <= 0 || n > 32 * 1024 * 1024) { SDL_RWclose(rw); return NULL; }
    unsigned char *p = malloc((size_t)n);
    if (!p || SDL_RWread(rw, p, 1, (size_t)n) != (size_t)n) { free(p); p = NULL; }
    SDL_RWclose(rw); if (p) *size = (int)n; return p;
}

static void splash_load(SDL_Renderer *r) {
    if (g_splash_renderer == r && g_splash_tex) return;
    if (g_splash_tex) SDL_DestroyTexture(g_splash_tex);
    g_splash_tex = NULL; g_splash_renderer = r; g_splash_w = g_splash_h = 0;
    char base_asset[1024]; const char *base = SDL_GetBasePath();
    if (base) { snprintf(base_asset, sizeof base_asset, "%s../Resources/decks4all-splash.png", base); SDL_free((void *)base); }
    else base_asset[0] = 0;
    const char *paths[] = { "assets/decks4all-splash.png", "decks4all-splash.png", base_asset, NULL };
    unsigned char *pix = NULL; int w = 0, h = 0, n = 0;
    for (int i = 0; paths[i] && !pix; i++) {
        int bytes = 0; unsigned char *file = splash_file(paths[i], &bytes);
        if (file) { pix = stbi_load_from_memory(file, bytes, &w, &h, &n, 4); free(file); }
    }
    if (!pix) return;
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(pix, w, h, 32, w * 4, SDL_PIXELFORMAT_RGBA32);
    if (s) {
        g_splash_tex = SDL_CreateTextureFromSurface(r, s);
        SDL_FreeSurface(s);
    }
    stbi_image_free(pix);
    if (g_splash_tex) { g_splash_w = w; g_splash_h = h; SDL_SetTextureBlendMode(g_splash_tex, SDL_BLENDMODE_BLEND); }
}

static int draw_splash(void) {
    if (!g_ui.splash_until || SDL_GetTicks() >= g_ui.splash_until) return 0;
    SDL_SetRenderDrawColor(g_splash_renderer, 0, 0, 0, 255); SDL_RenderClear(g_splash_renderer);
    if (g_splash_tex && g_splash_w > 0 && g_splash_h > 0) {
        float scale = fminf((float)SCREEN_W / g_splash_w, (float)SCREEN_H / g_splash_h);
        int w = (int)(g_splash_w * scale), h = (int)(g_splash_h * scale);
        SDL_Rect d = { (SCREEN_W - w) / 2, (SCREEN_H - h) / 2, w, h };
        SDL_RenderCopy(g_splash_renderer, g_splash_tex, NULL, &d);
    }
    return 1;
}

extern const unsigned char font_semibold[], font_bold[];
extern const size_t font_semibold_len, font_bold_len;

/* ---- palette ----------------------------------------------------------- */
typedef struct { Uint8 r, g, b, a; } Col;
typedef struct {
    Col bg, panel, line, text, dim, faint, deck[2], wlow, wmid, whigh, cue, loop, bar, good, mt, sel, hpf;
    int style;                    /* STYLE_FLAT, STYLE_GLOSS (glass panels, sky), STYLE_BEVEL (3D desktop) */
} Skin;
enum { STYLE_FLAT, STYLE_GLOSS, STYLE_BEVEL };
#define C(r, g, b) { r, g, b, 255 }
#define NPAL 17
static const Skin PAL[NPAL] = {
    /* CLASSIC: the XDJ night look */
    { C(5,6,9), C(14,17,23), C(34,40,51), C(242,244,246), C(139,149,163), C(74,82,96),
      { C(47,143,255), C(255,138,31) }, C(31,99,255), C(255,161,26), C(245,245,245),
      C(255,140,0), C(255,210,63), C(255,59,59), C(60,200,80), C(224,48,48), C(27,42,68), C(0,200,170) },
    /* NEON: club blacklight, magenta / cyan RGB waveform */
    { C(0,0,4), C(10,8,22), C(38,30,70), C(240,244,255), C(150,140,200), C(80,70,120),
      { C(0,225,255), C(255,40,170) }, C(255,0,120), C(0,200,255), C(255,255,255),
      C(255,120,0), C(255,235,0), C(255,30,90), C(0,255,150), C(255,40,90), C(40,20,80), C(120,255,60) },
    /* Waveform bands are always three clearly different hues (low / mid /
     * high): eyes follow hue changes far better than shades of one colour.
     * DAYLIGHT: high-contrast light theme for outdoor gigs */
    { C(232,234,238), C(250,251,252), C(196,202,212), C(16,20,28), C(84,92,108), C(150,158,172),
      { C(0,96,220), C(225,92,0) }, C(10,70,200), C(230,110,0), C(0,140,90),
      C(232,104,0), C(210,150,0), C(214,30,30), C(10,150,60), C(205,30,40), C(200,216,244), C(0,150,130) },
    /* CANDY: plum night, hot pink and lavender decks, pastel waveform */
    { C(24,8,24), C(44,14,42), C(92,40,84), C(255,236,248), C(232,168,214), C(146,86,132),
      { C(255,105,185), C(185,135,255) }, C(255,60,160), C(80,220,230), C(255,240,140),
      C(255,140,205), C(255,214,120), C(255,60,140), C(140,250,200), C(220,60,160), C(92,32,84), C(150,220,255) },
    /* RETRO: warm amber hi-fi, teal second deck, brown chrome */
    { C(20,14,8), C(38,28,16), C(82,62,32), C(255,222,152), C(204,164,96), C(122,92,52),
      { C(255,170,40), C(80,200,180) }, C(40,160,150), C(255,170,40), C(255,245,225),
      C(255,120,40), C(240,220,90), C(230,70,40), C(150,210,90), C(210,70,40), C(72,52,26), C(80,200,180) },
    /* BOOTH: club-player look -- black chrome, 3-band blue / amber / white waveform */
    { C(0,0,0), C(18,18,20), C(52,52,56), C(255,255,255), C(172,172,178), C(92,92,98),
      { C(40,130,255), C(255,150,0) }, C(0,96,255), C(255,166,0), C(255,255,255),
      C(255,140,0), C(255,205,0), C(255,0,0), C(0,220,90), C(255,60,60), C(44,44,50), C(0,200,255) },
    /* SAKURA: light blush theme, plum text, hot pink / violet decks, raspberry-pink-lilac waveform */
    { C(250,240,244), C(255,250,252), C(236,204,220), C(52,18,40), C(128,84,108), C(196,156,178),
      { C(226,46,134), C(132,84,214) }, C(170,20,100), C(60,160,70), C(60,140,230),
      C(236,96,40), C(204,136,0), C(214,28,92), C(18,150,92), C(206,36,112), C(250,212,230), C(0,140,150) },
    /* SKY GLASS: the mid-2000s "Frutiger Aero" look -- sky gradient, glossy
     * glass panels, aqua and grass-green decks, water-blue waveform */
    { C(150,206,240), C(228,243,252), C(150,196,226), C(8,36,70), C(46,92,136), C(110,150,186),
      { C(0,122,216), C(52,164,38) }, C(0,70,190), C(60,170,30), C(240,130,0),
      C(255,140,0), C(240,180,0), C(220,40,40), C(30,150,40), C(214,40,60), C(176,224,250), C(0,150,170),
      STYLE_GLOSS },
    /* DESKTOP 95: 90s desktop -- teal desk, raised grey panels, navy and
     * maroon decks, navy / yellow / white waveform */
    { C(0,128,128), C(192,192,192), C(128,128,128), C(0,0,0), C(64,64,64), C(112,112,112),
      { C(0,0,160), C(128,0,0) }, C(0,0,128), C(255,255,0), C(255,255,255),
      C(255,128,0), C(128,128,0), C(255,0,0), C(0,128,0), C(160,0,0), C(255,255,255), C(0,96,96),
      STYLE_BEVEL },
    /* ---- added with the skin / palette split (the nine above keep their
     * places: a 1.1 "skin = n" setting maps straight onto them) ---- */
    /* DESKTOP 95 PLUM: plum desk, mauve-grey windows, purple and teal decks */
    { C(72,30,80), C(204,188,200), C(140,120,136), C(0,0,0), C(70,48,66), C(124,104,120),
      { C(112,0,112), C(0,110,110) }, C(255,110,210), C(110,230,255), C(255,255,255),
      C(255,128,0), C(150,120,0), C(230,0,0), C(0,128,0), C(170,0,40), C(240,228,240), C(110,0,110),
      STYLE_BEVEL },
    /* DESKTOP 95 SLATE: blue-grey desk, cool grey windows, blue and rust decks */
    { C(46,62,80), C(180,188,198), C(112,120,136), C(0,0,0), C(52,60,72), C(104,112,128),
      { C(0,64,170), C(176,64,0) }, C(70,150,255), C(255,170,30), C(240,240,240),
      C(255,128,0), C(140,140,0), C(220,0,0), C(0,128,0), C(170,0,0), C(236,240,246), C(0,96,112),
      STYLE_BEVEL },
    /* DESKTOP 95 NEON: dark windows on a black-violet desk, NEON's colours */
    { C(8,0,26), C(38,30,64), C(90,70,140), C(240,244,255), C(170,160,220), C(100,90,150),
      { C(0,225,255), C(255,40,170) }, C(255,0,120), C(0,200,255), C(255,255,255),
      C(255,120,0), C(255,235,0), C(255,30,90), C(0,255,150), C(255,40,90), C(70,40,130), C(120,255,60),
      STYLE_BEVEL },
    /* DESKTOP 95 CANDY: plum desk, bubblegum windows, CANDY's waveform */
    { C(64,16,64), C(255,214,236), C(214,150,190), C(60,10,50), C(130,60,110), C(190,130,170),
      { C(220,40,140), C(120,80,220) }, C(255,60,160), C(80,220,230), C(255,240,140),
      C(255,120,40), C(200,140,0), C(230,30,110), C(20,150,100), C(210,30,130), C(255,190,225), C(0,140,170),
      STYLE_BEVEL },
    /* FRUTIGER AERO OCEAN: shallow-water aqua, deep blue and teal decks, coral highs */
    { C(110,198,224), C(214,238,248), C(120,180,214), C(4,30,60), C(36,80,120), C(96,136,172),
      { C(0,96,200), C(0,150,140) }, C(0,60,170), C(0,140,110), C(240,100,50),
      C(255,140,0), C(230,170,0), C(220,40,40), C(20,150,60), C(214,40,60), C(166,222,244), C(0,120,160),
      STYLE_GLOSS },
    /* FRUTIGER AERO MEADOW: spring green and sky, grass and sky-blue decks */
    { C(164,216,150), C(236,248,228), C(156,198,146), C(14,46,14), C(56,96,48), C(116,156,106),
      { C(40,140,20), C(0,116,200) }, C(0,70,180), C(220,100,0), C(170,20,120),
      C(255,140,0), C(200,160,0), C(210,40,40), C(20,140,30), C(200,40,50), C(200,240,180), C(0,140,120),
      STYLE_GLOSS },
    /* FRUTIGER AERO NEON NIGHT: dark glass over a violet night, NEON's colours */
    { C(18,8,48), C(46,32,96), C(92,72,164), C(240,244,255), C(176,166,226), C(104,94,156),
      { C(0,225,255), C(255,40,170) }, C(255,0,120), C(0,200,255), C(255,255,255),
      C(255,120,0), C(255,235,0), C(255,30,90), C(0,255,150), C(255,40,90), C(84,44,156), C(120,255,60),
      STYLE_GLOSS },
    /* FRUTIGER AERO CANDY BUBBLE: bubblegum sky, pink glass, raspberry / aqua / violet waveform */
    { C(255,176,218), C(255,234,246), C(240,170,210), C(70,10,60), C(140,60,120), C(196,136,176),
      { C(226,40,150), C(140,80,230) }, C(200,0,120), C(0,140,180), C(120,60,220),
      C(255,120,0), C(214,150,0), C(220,30,90), C(20,150,100), C(210,30,120), C(255,204,234), C(0,140,170),
      STYLE_GLOSS },
};
static const char *PAL_NAMES[NPAL] = { "CLASSIC", "NEON", "DAYLIGHT", "CANDY", "RETRO", "BOOTH", "SAKURA", "SKY", "TEAL",
                                       "PLUM", "SLATE", "NEON", "CANDY", "OCEAN", "MEADOW", "NEON NIGHT", "CANDY BUBBLE" };
/* each skin's palettes, in Settings order (-1 ends a list) */
static const int SKIN_PAL[NSKINS][8] = {
    { 0, 1, 2, 3, 4, 5, 6, -1 },          /* REGULAR: the flat ones */
    { 8, 9, 10, 11, 12, -1 },             /* DESKTOP 95 */
    { 7, 13, 14, 15, 16, -1 },            /* FRUTIGER AERO */
};
const char *SKIN_NAMES[NSKINS] = { "REGULAR", "DESKTOP 95", "FRUTIGER AERO" };
/* waveform colour sets, chosen apart from the palette: always three
 * clearly different hues for low / mid / high. MATCH = the palette's own. */
typedef struct { const char *name; Col low, mid, high; } WaveSet;
static const WaveSet WAVES[NWAVESETS] = {
    { "MATCH THE COLOURS", C(0,0,0), C(0,0,0), C(0,0,0) },
    { "BLUE / AMBER / WHITE", C(0,96,255), C(255,166,0), C(255,255,255) },
    { "NEON", C(255,0,120), C(0,200,255), C(255,255,255) },
    { "CANDY", C(255,60,160), C(80,220,230), C(255,240,140) },
    { "RGB", C(255,40,40), C(40,220,60), C(60,140,255) },
    { "OCEAN", C(0,80,220), C(0,200,170), C(255,140,60) },
    { "SUNSET", C(150,50,230), C(255,90,40), C(255,220,60) },
    { "FIRE & ICE", C(235,30,40), C(255,255,255), C(0,190,255) },
};
#undef C
int ui_palette_count(int skin) {
    int n = 0;
    if (skin < 0 || skin >= NSKINS) return 1;
    while (n < 8 && SKIN_PAL[skin][n] >= 0) n++;
    return n;
}
const char *ui_palette_name(int skin, int p) {
    if (skin < 0 || skin >= NSKINS || p < 0 || p >= ui_palette_count(skin)) return "";
    return PAL_NAMES[SKIN_PAL[skin][p]];
}
const char *ui_wave_name(int w) { return w >= 0 && w < NWAVESETS ? WAVES[w].name : ""; }
/* 1.1's single "skin = n" <-> skin + palette */
void ui_legacy_skin(int old, int *skin, int *pal) {
    if (old == 7) { *skin = 2; *pal = 0; }
    else if (old == 8) { *skin = 1; *pal = 0; }
    else { *skin = 0; *pal = old >= 0 && old <= 6 ? old : 0; }
}
int ui_legacy_index(int skin, int pal) {
    if (skin < 0 || skin >= NSKINS || pal < 0 || pal >= ui_palette_count(skin)) return 0;
    int k = SKIN_PAL[skin][pal];
    return k <= 8 ? k : -1;
}
/* switching skin keeps a palette of the same first word (NEON -> NEON NIGHT, CANDY -> CANDY BUBBLE) */
int ui_palette_follow(int from_skin, int from_pal, int to_skin) {
    const char *a = ui_palette_name(from_skin, from_pal);
    size_t la = strcspn(a, " ");
    for (int p = 0; p < ui_palette_count(to_skin); p++) {
        const char *b = ui_palette_name(to_skin, p);
        if (strcspn(b, " ") == la && la && !strncmp(a, b, la)) return p;
    }
    return 0;
}
static Col BG, PANEL, LINE, TEXT, DIM, FAINT, DECKC[2], W_LOW, W_MID, W_HIGH, CUEC, LOOPC, BARC, GOOD, MTC, SELC, HPFC;
static int STYLE;
static int g_skin = -1, g_skin_gen;

static float lum(Col c) { return (0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b) / 255.f; }
static Col mixc(Col a, Col b, float t);
static const Col WHITE_, BLACK_;
/* a waveform set's colour made readable on this palette's background:
 * on a light one a white band turns into the text colour and bright bands
 * get darker; on a dark one very dark bands get lighter */
static Col wave_fit(Col c) {
    float bl = lum(BG);
    int mx = c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b);
    int mn = c.r < c.g ? (c.r < c.b ? c.r : c.b) : (c.g < c.b ? c.g : c.b);
    if (bl > 0.55f) {
        if (mx - mn < 48 && lum(c) > 0.8f) return TEXT;
        float l = lum(c);
        if (l > 0.55f && mx > mn) {                   /* full saturation first (pastels stay clean, not muddy), then darker */
            float k = (float)mx / (mx - mn);
            Col o = { (Uint8)((c.r - mn) * k), (Uint8)((c.g - mn) * k), (Uint8)((c.b - mn) * k), 255 };
            c = o; l = lum(c);
        }
        if (l > 0.5f) { float f = 0.5f / l; c.r = (Uint8)(c.r * f); c.g = (Uint8)(c.g * f); c.b = (Uint8)(c.b * f); }
    } else if (bl < 0.3f) {
        for (int i = 0; i < 8 && lum(c) < 0.2f; i++) c = mixc(c, WHITE_, 0.2f);
    }
    return c;
}

/* g_set.skin / palette / wave -> the colours (clamped, written back) */
void ui_apply_look(void) {
    if (g_set.skin < 0 || g_set.skin >= NSKINS) g_set.skin = 0;
    if (g_set.palette < 0 || g_set.palette >= ui_palette_count(g_set.skin)) g_set.palette = 0;
    if (g_set.wave < 0 || g_set.wave >= NWAVESETS) g_set.wave = 0;
    int k = (g_set.skin * 16 + g_set.palette) * 16 + g_set.wave;
    if (k == g_skin) return;
    const Skin *s = &PAL[SKIN_PAL[g_set.skin][g_set.palette]];
    BG = s->bg; PANEL = s->panel; LINE = s->line; TEXT = s->text; DIM = s->dim; FAINT = s->faint;
    DECKC[0] = s->deck[0]; DECKC[1] = s->deck[1]; W_LOW = s->wlow; W_MID = s->wmid; W_HIGH = s->whigh;
    CUEC = s->cue; LOOPC = s->loop; BARC = s->bar; GOOD = s->good; MTC = s->mt; SELC = s->sel; HPFC = s->hpf;
    STYLE = s->style;
    if (g_set.wave > 0) {
        const WaveSet *w = &WAVES[g_set.wave];
        W_LOW = wave_fit(w->low); W_MID = wave_fit(w->mid); W_HIGH = wave_fit(w->high);
    }
    g_skin = k; g_skin_gen++;
}
static double g_disp[2];               /* smoothed display position, seconds */
static inline Uint32 argb(Col c) { return 0xFF000000u | (Uint32)c.r << 16 | (Uint32)c.g << 8 | c.b; }

static SDL_Renderer *R;
static int screen_index;
void ui_screen(int screen) { screen_index=screen; }
static int mixer_visible(void) {
    return g_set.dual ? !(g_set.placement & (1<<screen_index)) : !g_set.hide_mixer;
}
static void col(Col c) { SDL_SetRenderDrawColor(R, c.r, c.g, c.b, c.a); }
static void cola(Col c, Uint8 a) { SDL_SetRenderDrawColor(R, c.r, c.g, c.b, a); }
static void fill(int x, int y, int w, int h) { SDL_Rect r = { x, y, w, h }; SDL_RenderFillRect(R, &r); }
static void frame(int x, int y, int w, int h) { SDL_Rect r = { x, y, w, h }; SDL_RenderDrawRect(R, &r); }
static void vline(int x, int y0, int y1) { SDL_RenderDrawLine(R, x, y0, x, y1); }

static void tri(float x0, float y0, float x1, float y1, float x2, float y2, Col c) {
    SDL_Vertex v[3] = {
        { { x0, y0 }, { c.r, c.g, c.b, c.a }, { 0, 0 } },
        { { x1, y1 }, { c.r, c.g, c.b, c.a }, { 0, 0 } },
        { { x2, y2 }, { c.r, c.g, c.b, c.a }, { 0, 0 } },
    };
    SDL_RenderGeometry(R, NULL, v, 3, NULL, 0);
}

/* ---- skin styles: panels, selection bars, backgrounds ---------------------
 * Flat skins fill; SKY GLASS draws glass (a vertical gradient with a shine on
 * the upper half); DESKTOP 95 draws raised / sunken 3D bevels. Everything is
 * a handful of rectangles or one 4-vertex gradient: no textures, no cost. */
static Col mixc(Col a, Col b, float t) {
    Col c = { (Uint8)(a.r + (b.r - a.r) * t), (Uint8)(a.g + (b.g - a.g) * t), (Uint8)(a.b + (b.b - a.b) * t), (Uint8)(a.a + (b.a - a.a) * t) };
    return c;
}
static void grad(int x, int y, int w, int h, Col top, Col bot) {
    if (w <= 0 || h <= 0) return;
    SDL_Vertex v[4] = {
        { { (float)x, (float)y }, { top.r, top.g, top.b, top.a }, { 0, 0 } },
        { { (float)(x + w), (float)y }, { top.r, top.g, top.b, top.a }, { 0, 0 } },
        { { (float)(x + w), (float)(y + h) }, { bot.r, bot.g, bot.b, bot.a }, { 0, 0 } },
        { { (float)x, (float)(y + h) }, { bot.r, bot.g, bot.b, bot.a }, { 0, 0 } },
    };
    static const int idx[6] = { 0, 1, 2, 0, 2, 3 };
    SDL_RenderGeometry(R, NULL, v, 4, idx, 6);
}
static const Col WHITE_ = { 255, 255, 255, 255 }, BLACK_ = { 0, 0, 0, 255 }, GREY_ = { 128, 128, 128, 255 };
static void bevel(int x, int y, int w, int h, int raised) {
    Col hi = raised ? WHITE_ : GREY_, lo = raised ? GREY_ : WHITE_;
    col(hi); fill(x, y, w, 1); fill(x, y, 1, h);
    col(lo); fill(x, y + h - 1, w, 1); fill(x + w - 1, y, 1, h);
    if (raised && h > 6 && w > 6) { col(BLACK_); fill(x + 1, y + h - 1, w - 1, 1); fill(x + w - 1, y + 1, 1, h - 1); col(GREY_); fill(x + 1, y + h - 2, w - 2, 1); fill(x + w - 2, y + 1, 1, h - 2); }
}
static void glass(int x, int y, int w, int h, Col base) {
    int dark = lum(base) < 0.3f;                                    /* dark glass (NEON NIGHT): a dimmer shine keeps light text readable */
    Col top = mixc(base, WHITE_, dark ? 0.16f : 0.55f), bot = base;
    grad(x, y, w, h, top, bot);
    Col s0 = { 255, 255, 255, dark ? 44 : 120 }, s1 = { 255, 255, 255, dark ? 6 : 25 };
    grad(x, y, w, h / 2, s0, s1);                                   /* the shine */
    cola(WHITE_, dark ? 110 : 200); fill(x, y, w, 1);
    Col edge = mixc(base, BLACK_, 0.25f); col(edge); fill(x, y + h - 1, w, 1);
}
/* a panel area */
static void surface(int x, int y, int w, int h) {
    if (STYLE == STYLE_GLOSS && h > 3) glass(x, y, w, h, PANEL);
    else if (STYLE == STYLE_BEVEL && h > 3) { col(PANEL); fill(x, y, w, h); bevel(x, y, w, h, 1); }
    else { col(PANEL); fill(x, y, w, h); }
}
/* the highlighted row */
static void selbar(int x, int y, int w, int h) {
    if (STYLE == STYLE_GLOSS) glass(x, y, w, h, SELC);
    else if (STYLE == STYLE_BEVEL) { col(SELC); fill(x, y, w, h); bevel(x, y, w, h, 0); }
    else { col(SELC); fill(x, y, w, h); }
}
/* A two-tone capsule pill (FRUTIGER AERO backdrop): one half in colour c,
 * the other white, a glossy shine along its upper side. Each half is one
 * closed triangle fan (16 vertices); a pill is 4 fans (2 halves + shine),
 * so the 7 pills are 28 tiny geometry calls -- nothing on the GPU. */
static void capsule_half(float cx, float cy, float dx, float dy, float h, float r, int end, Col c) {
    /* end -1: the half towards -d, +1: towards +d. n is d turned 90 degrees. */
    float nx = -dy, ny = dx, ex = cx + end * dx * h, ey = cy + end * dy * h;
    SDL_Vertex v[17]; int idx[45], nv = 0, ni = 0;
    SDL_Color cc = { c.r, c.g, c.b, c.a };
    v[nv++] = (SDL_Vertex){ { (cx + ex) / 2, (cy + ey) / 2 }, cc, { 0, 0 } };      /* fan centre */
    v[nv++] = (SDL_Vertex){ { cx + nx * r * end, cy + ny * r * end }, cc, { 0, 0 } };
    for (int i = 0; i <= 12; i++) {                     /* the round end, from +n*end through d*end to -n*end */
        float t = (float)(i * M_PI / 12), cs = cosf(t), sn = sinf(t);
        v[nv++] = (SDL_Vertex){ { ex + r * (end * nx * cs + end * dx * sn), ey + r * (end * ny * cs + end * dy * sn) }, cc, { 0, 0 } };
    }
    v[nv++] = (SDL_Vertex){ { cx - nx * r * end, cy - ny * r * end }, cc, { 0, 0 } };
    for (int i = 1; i < nv - 1; i++) { idx[ni++] = 0; idx[ni++] = i; idx[ni++] = i + 1; }
    idx[ni++] = 0; idx[ni++] = nv - 1; idx[ni++] = 1;  /* close the fan along the middle line */
    SDL_RenderGeometry(R, NULL, v, nv, idx, ni);
}
static void capsule(float cx, float cy, float len, float r, float ang, Col c, int dark) {
    float dx = cosf(ang), dy = sinf(ang), h = len / 2 - r;
    Col a = c; a.a = dark ? 95 : 115;                   /* soft: it is a backdrop, text sits on top */
    Col w = WHITE_; w.a = dark ? 55 : 140;
    capsule_half(cx, cy, dx, dy, h, r, -1, a);
    capsule_half(cx, cy, dx, dy, h, r, +1, w);
    /* shine: a thin pill on the upper side (the side whose normal points up on screen) */
    float nx = -dy, ny = dx; if (ny > 0) { nx = -nx; ny = -ny; }
    Col s = WHITE_; s.a = dark ? 45 : 110;
    float sr = r * 0.22f, off = r * 0.5f;
    capsule_half(cx + nx * off, cy + ny * off, dx, dy, h * 0.8f, sr, -1, s);
    capsule_half(cx + nx * off, cy + ny * off, dx, dy, h * 0.8f, sr, +1, s);
}

/* ---- backgrounds (FRUTIGER AERO: Settings > Background) -----------------
 * GRADIENT, BUBBLES, PILLS, BEACH, UNDERWATER, SMILEY. Every scene is
 * vector shapes in code (no image files), painted ONCE into a texture the
 * size of the screen when the look or the screen changes; after that a
 * frame costs one opaque copy, however detailed the scene. If the GPU has
 * no render targets the scene is painted straight every frame (still cheap).
 * Nothing moves on purpose: a still screen lets the app idle down to 4 fps.
 *
 * Add a scene: a BACKDROP_ name (od2.h, before NBACKDROPS), its label in
 * BACKDROP_NAMES (settings.c), a scene_*() below, a case in backdrop_paint().
 * Draw in screen coordinates: X(f) / Y(f) for 0..1 of the width / height,
 * U for sizes (1 at 720 lines) so shapes stay round on wide screens.
 * The helpers, all one SDL_RenderGeometry call each:
 *   fan(cx, cy, pts, n, c0, c1)   any convex shape: centre colour c0, edge c1
 *                                 (an off-centre c0 = a cheap 3D sphere look)
 *   ball(cx, cy, rx, ry, hx, hy, c0, c1)   a shaded ellipse, light at hx, hy
 *   blob(x0, y0, x1, y1, r, c0, c1)        a shaded capsule (fingers, pills)
 *   ribbon(path, widths, n, c0, c1)        a strip along a path (trunks,
 *                                          leaves, seaweed, smiles), c0 -> c1
 * BEACH, UNDERWATER and SMILEY are fixed-colour scenes built from the
 * "Aero kit" further down (glow, sun, flare, sparkle, aero_bubble, cloud,
 * hill, fish ...); a veil of the palette's background goes on top (tint())
 * so the palette's text stays readable. */
#define X(f) ((float)(f) * SCREEN_W)
#define Y(f) ((float)(f) * SCREEN_H)
#define U ((float)SCREEN_H / 720.f)
#define MAXPTS 96
typedef struct { float x, y; } P2;
static SDL_Color scol(Col c) { SDL_Color o = { c.r, c.g, c.b, c.a }; return o; }
static Col rgba(int r, int g, int b, int a) { Col c = { (Uint8)r, (Uint8)g, (Uint8)b, (Uint8)a }; return c; }
static void fan(float cx, float cy, const P2 *p, int n, Col c0, Col c1) {
    SDL_Vertex v[MAXPTS + 1]; int idx[MAXPTS * 3], ni = 0;
    if (n > MAXPTS) n = MAXPTS;
    v[0] = (SDL_Vertex){ { cx, cy }, scol(c0), { 0, 0 } };
    for (int i = 0; i < n; i++) v[i + 1] = (SDL_Vertex){ { p[i].x, p[i].y }, scol(c1), { 0, 0 } };
    for (int i = 0; i < n; i++) { idx[ni++] = 0; idx[ni++] = 1 + i; idx[ni++] = 1 + (i + 1) % n; }
    SDL_RenderGeometry(R, NULL, v, n + 1, idx, ni);
}
static int ellipse_pts(P2 *p, float cx, float cy, float rx, float ry, float rot, int n) {
    float cr = cosf(rot), sr = sinf(rot);
    for (int i = 0; i < n; i++) {
        float a = (float)(i * 2 * M_PI / n), x = rx * cosf(a), y = ry * sinf(a);
        p[i].x = cx + x * cr - y * sr; p[i].y = cy + x * sr + y * cr;
    }
    return n;
}
static void ball(float cx, float cy, float rx, float ry, float hx, float hy, Col c0, Col c1) {
    P2 p[48]; ellipse_pts(p, cx, cy, rx, ry, 0, 48);
    fan(cx + hx * rx, cy + hy * ry, p, 48, c0, c1);
}
static void rball(float cx, float cy, float rx, float ry, float rot, Col c0, Col c1) {   /* turned, lit in the middle */
    P2 p[40]; ellipse_pts(p, cx, cy, rx, ry, rot, 40); fan(cx, cy, p, 40, c0, c1);
}
/* the outline of a capsule from (x0, y0) to (x1, y1), radius r */
static int capsule_pts(P2 *p, float x0, float y0, float x1, float y1, float r, int seg) {
    float dx = x1 - x0, dy = y1 - y0, L = sqrtf(dx * dx + dy * dy);
    if (L < 1e-3f) { dx = 1; dy = 0; } else { dx /= L; dy /= L; }
    float nx = -dy, ny = dx; int k = 0;
    for (int i = 0; i <= seg; i++) { float t = (float)(i * M_PI / seg), c = cosf(t), sn = sinf(t); p[k].x = x1 + r * (nx * c + dx * sn); p[k].y = y1 + r * (ny * c + dy * sn); k++; }
    for (int i = 0; i <= seg; i++) { float t = (float)(i * M_PI / seg), c = cosf(t), sn = sinf(t); p[k].x = x0 - r * (nx * c + dx * sn); p[k].y = y0 - r * (ny * c + dy * sn); k++; }
    return k;
}
static void blob(float x0, float y0, float x1, float y1, float r, Col c0, Col c1) {
    P2 p[34]; int n = capsule_pts(p, x0, y0, x1, y1, r, 16);
    fan((x0 + x1) / 2 - r * 0.25f, (y0 + y1) / 2 - r * 0.35f, p, n, c0, c1);   /* lit from the top left */
}
static void ribbon(const P2 *pt, const float *w, int n, Col c0, Col c1) {
    SDL_Vertex v[2 * MAXPTS]; int idx[6 * MAXPTS], ni = 0;
    if (n > MAXPTS) n = MAXPTS;
    for (int i = 0; i < n; i++) {
        int a = i ? i - 1 : i, b = i < n - 1 ? i + 1 : i;
        float dx = pt[b].x - pt[a].x, dy = pt[b].y - pt[a].y, L = sqrtf(dx * dx + dy * dy);
        if (L < 1e-4f) L = 1;
        float nx = -dy / L * w[i] / 2, ny = dx / L * w[i] / 2;
        SDL_Color c = scol(mixc(c0, c1, n > 1 ? (float)i / (n - 1) : 0));
        v[2 * i]     = (SDL_Vertex){ { pt[i].x + nx, pt[i].y + ny }, c, { 0, 0 } };
        v[2 * i + 1] = (SDL_Vertex){ { pt[i].x - nx, pt[i].y - ny }, c, { 0, 0 } };
        if (i) { int q = 2 * (i - 1); idx[ni++] = q; idx[ni++] = q + 1; idx[ni++] = q + 2; idx[ni++] = q + 1; idx[ni++] = q + 3; idx[ni++] = q + 2; }
    }
    SDL_RenderGeometry(R, NULL, v, 2 * n, idx, ni);
}
static void line2(float x0, float y0, float x1, float y1, float w, Col c) {   /* a straight ribbon */
    P2 p[2] = { { x0, y0 }, { x1, y1 } }; float ww[2] = { w, w }; ribbon(p, ww, 2, c, c);
}

/* GRADIENT: the palette's sky (top darker, bottom lighter; a dark palette
 * glows at the horizon in deck B's colour) */
static void scene_gradient(void) {
    int dark = lum(BG) < 0.3f;
    Col top = mixc(BG, BLACK_, dark ? 0.3f : 0.18f), bot = dark ? mixc(BG, DECKC[1], 0.28f) : mixc(BG, WHITE_, 0.55f);
    grad(0, 0, SCREEN_W, SCREEN_H, top, bot);
}
/* BUBBLES: 1.1's SKY GLASS look -- a few soft bubbles, fixed places */
static void scene_bubbles(void) {
    scene_gradient();
    static const float BX[6] = { 0.08f, 0.9f, 0.82f, 0.15f, 0.5f, 0.68f }, BY[6] = { 0.85f, 0.15f, 0.78f, 0.3f, 0.92f, 0.45f }, BR[6] = { 40, 28, 54, 18, 24, 14 };
    for (int b = 0; b < 6; b++) {
        float cx = BX[b] * SCREEN_W, cy = BY[b] * SCREEN_H, r = BR[b] * SCREEN_H / 720.f;
        SDL_Vertex v[26]; int idx[72], ni = 0;
        v[0] = (SDL_Vertex){ { cx - r * 0.3f, cy - r * 0.3f }, { 255, 255, 255, 70 }, { 0, 0 } };
        for (int i = 0; i <= 24; i++) {
            float a = (float)(i * 2 * M_PI / 24);
            v[i + 1] = (SDL_Vertex){ { cx + r * cosf(a), cy + r * sinf(a) }, { 255, 255, 255, 14 }, { 0, 0 } };
            if (i < 24) { idx[ni++] = 0; idx[ni++] = i + 1; idx[ni++] = i + 2; }
        }
        SDL_RenderGeometry(R, NULL, v, 26, idx, ni);
    }
}
/* PILLS: two-tone capsules (deck colour + white) with a shine, fixed places and angles */
static void scene_pills(void) {
    scene_gradient();
    int dark = lum(BG) < 0.3f;
    static const float PX[7] = { 0.09f, 0.88f, 0.80f, 0.17f, 0.52f, 0.66f, 0.34f },
                       PY[7] = { 0.84f, 0.14f, 0.77f, 0.29f, 0.93f, 0.45f, 0.62f },
                       PL[7] = { 92, 60, 110, 46, 64, 40, 54 },          /* length at 720 lines */
                       PA[7] = { -0.5f, 0.7f, 0.25f, -1.1f, 1.35f, -0.2f, 2.4f };   /* radians */
    for (int b = 0; b < 7; b++) {
        float len = PL[b] * U;
        capsule(PX[b] * SCREEN_W, PY[b] * SCREEN_H, len, len * 0.21f, PA[b], DECKC[b & 1], dark);
    }
}
/* ---- the Aero kit: what makes BEACH, UNDERWATER and SMILEY read as
 * FRUTIGER AERO. Drawn after the style's references (the Consumer
 * Aesthetics Research Institute, which named it, the Aesthetics Wiki, and
 * the wallpapers and MSN-era emoticons of 2005-2012): saturated sky blue,
 * turquoise and grass green; light that blooms (sun glow, lens flare, god
 * rays, sparkles); glass bubbles with a hard white highlight; glossy "jelly"
 * shapes lit from above. All of it is original vector drawing, no pictures.
 * Light is painted additively (add_on): it adds up as it does on a lens. */
static void add_on(int on) { SDL_SetRenderDrawBlendMode(R, on ? SDL_BLENDMODE_ADD : SDL_BLENDMODE_BLEND); }

/* a radial gradient with stops: ring k at t[k] (t[0] = 0, the centre, ..
 * 1, the edge) in colour c[k]; up to 8 stops. With alpha going to 0 at the
 * edge it is a soft glow, with a bright last-but-one ring a glass rim. */
#define RSEG 48
static void radial(float cx, float cy, float rx, float ry, float rot, const float *t, const Col *c, int ns) {
    static SDL_Vertex v[1 + 7 * RSEG]; static int idx[3 * RSEG + 6 * 6 * RSEG];
    if (ns > 8) ns = 8;
    float cr = cosf(rot), sr = sinf(rot); int nv = 0, ni = 0;
    v[nv++] = (SDL_Vertex){ { cx, cy }, scol(c[0]), { 0, 0 } };
    for (int k = 1; k < ns; k++)
        for (int i = 0; i < RSEG; i++) {
            float a = (float)(i * 2 * M_PI / RSEG), x = rx * t[k] * cosf(a), y = ry * t[k] * sinf(a);
            v[nv++] = (SDL_Vertex){ { cx + x * cr - y * sr, cy + x * sr + y * cr }, scol(c[k]), { 0, 0 } };
        }
    for (int i = 0; i < RSEG; i++) { idx[ni++] = 0; idx[ni++] = 1 + i; idx[ni++] = 1 + (i + 1) % RSEG; }
    for (int k = 1; k + 1 < ns; k++)
        for (int i = 0; i < RSEG; i++) {
            int a = 1 + (k - 1) * RSEG, b = a + RSEG, i1 = (i + 1) % RSEG;
            idx[ni++] = a + i; idx[ni++] = b + i; idx[ni++] = b + i1;
            idx[ni++] = a + i; idx[ni++] = b + i1; idx[ni++] = a + i1;
        }
    SDL_RenderGeometry(R, NULL, v, nv, idx, ni);
}
static void glow(float cx, float cy, float rx, float ry, Col c) {      /* soft: alpha falls as (1 - t)^2 */
    static const float t[6] = { 0, 0.2f, 0.4f, 0.6f, 0.8f, 1 };
    Col s[6];
    for (int k = 0; k < 6; k++) { s[k] = c; s[k].a = (Uint8)(c.a * (1 - t[k]) * (1 - t[k])); }
    radial(cx, cy, rx, ry, 0, t, s, 6);
}
static void puff(float cx, float cy, float rx, float ry, Col c0, Col c1) {   /* a disc c0 -> c1 with a soft rim */
    static const float t[4] = { 0, 0.72f, 0.9f, 1 };
    Col s[4] = { c0, mixc(c0, c1, 0.7f), c1, c1 }; s[3].a = 0;
    radial(cx, cy, rx, ry, 0, t, s, 4);
}
/* an ellipse filled top to bottom: the glossy cap of jelly shapes, hills */
static void vellipse(float cx, float cy, float rx, float ry, Col top, Col bot) {
    SDL_Vertex v[50]; int idx[144], ni = 0;
    for (int k = 0; k < 25; k++) {
        float ct = cosf((float)M_PI * k / 24.f), y = cy - ry * ct, hw = rx * sqrtf(fmaxf(0.f, 1 - ct * ct));
        SDL_Color c = scol(mixc(top, bot, (1 - ct) / 2));
        v[2 * k] = (SDL_Vertex){ { cx - hw, y }, c, { 0, 0 } }; v[2 * k + 1] = (SDL_Vertex){ { cx + hw, y }, c, { 0, 0 } };
        if (k) { int q = 2 * (k - 1); idx[ni++] = q; idx[ni++] = q + 1; idx[ni++] = q + 3; idx[ni++] = q; idx[ni++] = q + 3; idx[ni++] = q + 2; }
    }
    SDL_RenderGeometry(R, NULL, v, 50, idx, ni);
}
/* a crescent along an ellipse's rim, angles a0 .. a1, widest in the middle */
static void crescent(float cx, float cy, float rx, float ry, float a0, float a1, float w, Col c0, Col c1) {
    P2 p[24]; float ww[24];
    for (int i = 0; i < 24; i++) {
        float s = i / 23.f, a = a0 + (a1 - a0) * s;
        p[i].x = cx + cosf(a) * rx; p[i].y = cy + sinf(a) * ry; ww[i] = w * fmaxf(0.f, sinf((float)M_PI * s));
    }
    ribbon(p, ww, 24, c0, c1);
}
/* sun rays: n thin wedges out of (cx, cy), lengths r0 .. r1, fading out */
static void rays(float cx, float cy, int n, float r0, float r1, float w, Col c) {
    SDL_Color z = { c.r, c.g, c.b, 0 };
    for (int i = 0; i < n; i++) {
        float a = (float)(i * 2 * M_PI / n) + 0.12f * sinf(i * 2.7f), dx = cosf(a), dy = sinf(a);
        float L = r0 + (r1 - r0) * (0.5f + 0.5f * sinf(i * 1.9f + 0.7f)), hw = w * (0.6f + 0.4f * cosf(i * 3.1f));
        SDL_Vertex v[3] = { { { cx, cy }, scol(c), { 0, 0 } },
                            { { cx + dx * L - dy * hw, cy + dy * L + dx * hw }, z, { 0, 0 } },
                            { { cx + dx * L + dy * hw, cy + dy * L - dx * hw }, z, { 0, 0 } } };
        SDL_RenderGeometry(R, NULL, v, 3, NULL, 0);
    }
}
/* the Aero sun: a wide bloom, rays, a white-hot core */
static void sun(float cx, float cy, float s) {
    add_on(1);
    glow(cx, cy, 340 * s, 340 * s, rgba(255, 236, 170, 120));
    rays(cx, cy, 24, 170 * s, 430 * s, 9 * s, rgba(255, 255, 225, 60));
    glow(cx, cy, 120 * s, 120 * s, rgba(255, 255, 230, 210));
    add_on(0);
    puff(cx, cy, 40 * s, 40 * s, rgba(255, 255, 255, 255), rgba(255, 252, 225, 255));
}
/* a lens flare: faint discs, one hexagon (the iris), on the line from the
 * sun through the middle of the screen, as a camera lens makes them */
static void flare(float sx, float sy) {
    static const float FT[7] = { 0.2f, 0.36f, 0.48f, 0.64f, 0.78f, 0.94f, 1.1f }, FR[7] = { 14, 30, 7, 46, 18, 70, 32 };
    static const Uint8 FC[7][4] = { { 140, 255, 170, 70 }, { 90, 200, 255, 45 }, { 255, 255, 255, 120 }, { 255, 130, 230, 30 },
                                    { 160, 255, 230, 55 }, { 110, 170, 255, 26 }, { 255, 230, 120, 40 } };
    static const float t[4] = { 0, 0.75f, 0.92f, 1 };
    float dx = 2 * (X(0.5f) - sx), dy = 2 * (Y(0.5f) - sy);
    add_on(1);
    for (int k = 0; k < 7; k++) {
        float x = sx + dx * FT[k], y = sy + dy * FT[k], r = FR[k] * U;
        Col c = rgba(FC[k][0], FC[k][1], FC[k][2], FC[k][3]), e = c;
        e.a = (Uint8)fminf(255.f, c.a * 1.8f);
        Col s[4] = { c, c, e, c }; s[0].a /= 2; s[3].a = 0;
        if (k == 3) {
            P2 h[6];
            for (int i = 0; i < 6; i++) { float a = (float)(i * M_PI / 3) + 0.3f; h[i].x = x + r * cosf(a); h[i].y = y + r * sinf(a); }
            fan(x, y, h, 6, s[0], e);
        } else radial(x, y, r, r, 0, t, s, 4);
    }
    add_on(0);
}
static void sparkle(float x, float y, float s, Uint8 a) {               /* a four-point twinkle */
    Col c = rgba(255, 255, 255, a), z = rgba(255, 255, 255, 0);
    P2 h[4] = { { x - s, y }, { x, y - s * 0.07f }, { x + s, y }, { x, y + s * 0.07f } };
    P2 v[4] = { { x, y - s }, { x + s * 0.07f, y }, { x, y + s }, { x - s * 0.07f, y } };
    add_on(1); fan(x, y, h, 4, c, z); fan(x, y, v, 4, c, z); glow(x, y, s * 0.45f, s * 0.45f, c); add_on(0);
}
/* a glass bubble, THE Aero motif: a see-through body, a bright rim, a hard
 * white crescent at the top left and a small glint at the bottom right */
static void aero_bubble(float cx, float cy, float r, Col tint) {
    static const float t[5] = { 0, 0.6f, 0.86f, 0.97f, 1 };
    Col c[5] = { tint, tint, tint, rgba(255, 255, 255, 170), rgba(255, 255, 255, 70) };
    c[0].a = 12; c[1].a = 26; c[2].a = 80;
    radial(cx, cy, r, r, 0, t, c, 5);
    crescent(cx, cy, r * 0.72f, r * 0.72f, (float)M_PI * 1.05f, (float)M_PI * 1.62f, r * 0.2f, rgba(255, 255, 255, 240), rgba(255, 255, 255, 210));
    add_on(1); glow(cx + r * 0.48f, cy + r * 0.5f, r * 0.2f, r * 0.14f, rgba(255, 255, 255, 190)); add_on(0);
}
/* a cumulus cloud: a cool underside, white puffs on top, a soft glow */
static void cloud(float cx, float cy, float s) {
    static const float PF[9][3] = { { -96, 14, 32 }, { -60, -8, 44 }, { -14, -32, 56 }, { 36, -22, 50 }, { 80, 0, 40 },
                                    { 112, 16, 26 }, { -34, 14, 38 }, { 16, 12, 44 }, { 62, 18, 34 } };
    add_on(1); glow(cx, cy - 10 * s, 210 * s, 120 * s, rgba(255, 255, 255, 70)); add_on(0);
    puff(cx + 8 * s, cy + 30 * s, 128 * s, 22 * s, rgba(196, 214, 240, 255), rgba(186, 206, 236, 255));
    for (int k = 0; k < 9; k++)
        puff(cx + PF[k][0] * s, cy + (PF[k][1] + 9) * s, PF[k][2] * s, PF[k][2] * s, rgba(214, 228, 246, 255), rgba(188, 208, 238, 255));
    for (int k = 0; k < 9; k++)
        puff(cx + (PF[k][0] - 4) * s, cy + (PF[k][1] - 5) * s, PF[k][2] * 0.88f * s, PF[k][2] * 0.88f * s, rgba(255, 255, 255, 255), rgba(248, 251, 255, 255));
}
/* a glossy grass hill (green hill, blue sky: the era's desktop): a
 * gradient, a shine along the crest, blades of grass on the skyline */
static void hill(float cx, float cy, float rx, float ry, Col top, Col low, int blades) {
    vellipse(cx, cy, rx, ry, top, low);
    crescent(cx, cy, rx * 0.99f, ry * 0.95f, (float)M_PI * 1.08f, (float)M_PI * 1.92f, ry * 0.06f, rgba(255, 255, 255, 70), rgba(255, 255, 255, 70));
    static SDL_Vertex v[3 * 400]; int nv = 0;
    SDL_Color base = scol(top), tipa = scol(mixc(top, rgba(240, 255, 170, 255), 0.5f)), tipb = scol(mixc(top, low, 0.25f));
    for (int i = 0; i < blades && nv + 3 <= 3 * 400; i++) {
        float a = (float)M_PI * (1.0f + (i + 0.5f) / blades), ca = cosf(a), sa = sinf(a);
        float bx = cx + ca * rx, by = cy + sa * ry;
        if (bx < -20 || bx > SCREEN_W + 20 || by > SCREEN_H) continue;
        float nx = ca / rx, ny = sa / ry, L = sqrtf(nx * nx + ny * ny); nx /= L; ny /= L;   /* outward normal */
        float tx = -ny, ty = nx, h = 0.5f + 0.5f * sinf(i * 12.9898f) * sinf(i * 4.1414f);     /* h: a fixed pseudo-random 0..1 */
        float len = (7 + 15 * h) * U, bw = 2.4f * U, lean = (h - 0.5f) * 12 * U;
        v[nv++] = (SDL_Vertex){ { bx - tx * bw + nx * 2 * U, by - ty * bw + ny * 2 * U }, base, { 0, 0 } };
        v[nv++] = (SDL_Vertex){ { bx + tx * bw + nx * 2 * U, by + ty * bw + ny * 2 * U }, base, { 0, 0 } };
        v[nv++] = (SDL_Vertex){ { bx + nx * len + tx * lean, by + ny * len + ty * lean }, (i & 1) ? tipa : tipb, { 0, 0 } };
    }
    SDL_RenderGeometry(R, NULL, v, nv, NULL, 0);
}
/* tropical fish, glossy: kind 0 clownfish, 1 blue tang, 2 yellow tang;
 * dir +1 swims right, -1 left */
static void fish(float cx, float cy, float s, float dir, int kind) {
    static const Uint8 FB[3][3][3] = { { { 255, 176, 70 }, { 236, 88, 0 }, { 255, 120, 10 } },
                                       { { 80, 160, 255 }, { 10, 48, 170 }, { 255, 214, 0 } },
                                       { { 255, 248, 130 }, { 238, 176, 0 }, { 255, 222, 40 } } };
    Col b0 = rgba(FB[kind][0][0], FB[kind][0][1], FB[kind][0][2], 255), b1 = rgba(FB[kind][1][0], FB[kind][1][1], FB[kind][1][2], 255),
        fin = rgba(FB[kind][2][0], FB[kind][2][1], FB[kind][2][2], 255), find = mixc(fin, BLACK_, 0.3f);
    float rx = (kind == 2 ? 30 : 40) * s, ry = (kind == 2 ? 27 : 21) * s;
    P2 t[3] = { { cx - dir * rx * 0.75f, cy }, { cx - dir * (rx + 24 * s), cy - 18 * s }, { cx - dir * (rx + 24 * s), cy + 18 * s } };
    fan(cx - dir * (rx + 6 * s), cy, t, 3, fin, find);                                   /* tail */
    P2 d[3] = { { cx - dir * rx * 0.55f, cy - ry * 0.7f }, { cx + dir * rx * 0.35f, cy - ry * 0.85f }, { cx - dir * rx * 0.45f, cy - ry - 13 * s } };
    fan(cx - dir * rx * 0.2f, cy - ry * 0.9f, d, 3, fin, find);                          /* back fin */
    P2 e[3] = { { cx - dir * rx * 0.5f, cy + ry * 0.7f }, { cx + dir * rx * 0.1f, cy + ry * 0.85f }, { cx - dir * rx * 0.4f, cy + ry + 9 * s } };
    fan(cx - dir * rx * 0.25f, cy + ry * 0.9f, e, 3, fin, find);                         /* belly fin */
    ball(cx, cy, rx, ry, dir * 0.15f, -0.45f, b0, b1);
    if (kind == 0)                                                                       /* clownfish bands */
        for (int k = 0; k < 3; k++) {
            float ox = (k == 0 ? 0.45f : k == 1 ? -0.05f : -0.62f) * rx, h = ry * sqrtf(fmaxf(0.f, 1 - (ox / rx) * (ox / rx))) * 0.97f;
            rball(cx + dir * ox, cy, 6.5f * s, h, 0, rgba(20, 16, 20, 255), rgba(20, 16, 20, 255));
            rball(cx + dir * ox, cy, 4.2f * s, h * 0.93f, 0, rgba(255, 255, 255, 255), rgba(236, 240, 246, 255));
        }
    else if (kind == 1) {                                                                /* the tang's dark sweep */
        P2 p[10]; float w[10];
        for (int i = 0; i < 10; i++) { float u = i / 9.f; p[i].x = cx + dir * (0.5f - u) * rx * 1.5f; p[i].y = cy - ry * 0.3f + sinf(u * 3.1f) * ry * 0.35f; w[i] = ry * 0.28f * sinf((float)M_PI * fminf(1.f, u * 1.1f)); }
        ribbon(p, w, 10, rgba(10, 14, 40, 210), rgba(10, 14, 40, 160));
    }
    vellipse(cx + dir * rx * 0.05f, cy - ry * 0.5f, rx * 0.68f, ry * 0.36f, rgba(255, 255, 255, 170), rgba(255, 255, 255, 0));   /* gloss */
    float ex = cx + dir * rx * 0.6f, ey = cy - ry * 0.2f;
    ball(ex, ey, 5.5f * s, 5.5f * s, 0, 0, rgba(255, 255, 255, 255), rgba(225, 228, 236, 255));
    ball(ex + dir * 0.8f * s, ey, 3.2f * s, 3.2f * s, 0, 0, rgba(12, 12, 24, 255), rgba(12, 12, 24, 255));
    ball(ex + dir * 0.2f * s, ey - 1.3f * s, 1.2f * s, 1.2f * s, 0, 0, rgba(255, 255, 255, 255), rgba(255, 255, 255, 255));
}
/* a dolphin seen from the side, dir +1 swims right: a body thick in the
 * middle, a pale belly, a shine along the back, fins and flukes */
static void dolphin(float cx, float cy, float s, float dir) {
    enum { N = 26 };
    static const float T[9] = { 0, 0.04f, 0.1f, 0.2f, 0.36f, 0.52f, 0.7f, 0.86f, 1 },
                       WD[9] = { 0.1f, 0.13f, 0.32f, 0.45f, 0.48f, 0.42f, 0.26f, 0.12f, 0.08f };
    P2 p[N], q[N]; float w[N], wq[N], nx[N], ny[N];
    for (int i = 0; i < N; i++) {
        float t = i / (N - 1.f); int k = 0;
        p[i].x = cx + dir * (0.5f - t) * 205 * s;
        p[i].y = cy - sinf((float)M_PI * t) * 20 * s + t * t * 26 * s;                 /* an arched back, the tail a little low */
        while (k < 7 && t > T[k + 1]) k++;
        float f = (t - T[k]) / (T[k + 1] - T[k]);
        w[i] = (WD[k] + (WD[k + 1] - WD[k]) * (0.5f - 0.5f * cosf((float)M_PI * f))) * 118 * s;
    }
    for (int i = 0; i < N; i++) {                                                        /* the normal towards the belly */
        int a = i ? i - 1 : i, b = i < N - 1 ? i + 1 : i;
        float dx = p[b].x - p[a].x, dy = p[b].y - p[a].y, L = sqrtf(dx * dx + dy * dy);
        nx[i] = -dy / L; ny[i] = dx / L; if (ny[i] < 0) { nx[i] = -nx[i]; ny[i] = -ny[i]; }
    }
    Col back = rgba(62, 112, 178, 255), mid = rgba(104, 156, 214, 255), belly = rgba(228, 240, 250, 255);
    /* back fin, behind the body: curved back like a hook */
    { float bx = p[15].x - p[14].x, by = p[15].y - p[14].y, L = sqrtf(bx * bx + by * by); bx /= L; by /= L;
      #define UPB(i, up, bk) { p[i].x - nx[i] * (w[i] * 0.5f + (up) * s) + bx * (bk) * s, p[i].y - ny[i] * (w[i] * 0.5f + (up) * s) + by * (bk) * s }
      P2 f[6] = { UPB(10, -6, 0), UPB(11, 12, 0), UPB(13, 26, 4), UPB(15, 34, 18), UPB(15, 14, 4), UPB(16, -6, 0) };
      #undef UPB
      fan((f[0].x + f[5].x) / 2, (f[0].y + f[5].y) / 2, f, 6, back, mixc(back, BLACK_, 0.25f)); }
    /* flukes */
    { float ex = p[N - 1].x, ey = p[N - 1].y, bx = ex - p[N - 2].x, by = ey - p[N - 2].y, L = sqrtf(bx * bx + by * by); bx /= L; by /= L;
      float mx = -by, my = bx;
      P2 f[5] = { { ex + mx * 4 * s, ey + my * 4 * s }, { ex + bx * 32 * s + mx * 30 * s, ey + by * 32 * s + my * 30 * s },
                  { ex + bx * 16 * s, ey + by * 16 * s },
                  { ex + bx * 32 * s - mx * 30 * s, ey + by * 32 * s - my * 30 * s }, { ex - mx * 4 * s, ey - my * 4 * s } };
      fan(ex + bx * 8 * s, ey + by * 8 * s, f, 5, mid, back); }
    ribbon(p, w, N, mid, back);                                                          /* body */
    ball(p[0].x, p[0].y, w[0] * 0.5f, w[0] * 0.5f, 0, 0, mid, mid);                     /* a round nose */
    for (int i = 0; i < N; i++) { q[i].x = p[i].x + nx[i] * w[i] * 0.22f; q[i].y = p[i].y + ny[i] * w[i] * 0.22f; wq[i] = w[i] * 0.52f; }
    ribbon(q, wq, N, belly, rgba(186, 208, 232, 255));                                   /* belly */
    for (int i = 0; i < N; i++) { q[i].x = p[i].x - nx[i] * w[i] * 0.3f; q[i].y = p[i].y - ny[i] * w[i] * 0.3f; wq[i] = w[i] * 0.1f; }
    ribbon(q, wq, N, rgba(255, 255, 255, 150), rgba(255, 255, 255, 30));                 /* shine along the back */
    /* the flipper, in front */
    { P2 f[3] = { { p[7].x + nx[7] * w[7] * 0.15f, p[7].y + ny[7] * w[7] * 0.15f },
                  { p[11].x + nx[11] * (w[11] * 0.5f + 24 * s), p[11].y + ny[11] * (w[11] * 0.5f + 24 * s) },
                  { p[9].x + nx[9] * w[9] * 0.2f, p[9].y + ny[9] * w[9] * 0.2f } };
      fan(p[8].x + nx[8] * w[8] * 0.3f, p[8].y + ny[8] * w[8] * 0.3f, f, 3, mid, back); }
    ball(p[3].x - nx[3] * w[3] * 0.08f, p[3].y - ny[3] * w[3] * 0.08f, 3.4f * s, 3.4f * s, 0, 0, rgba(16, 24, 40, 255), rgba(16, 24, 40, 255));   /* eye */
    line2(p[0].x + nx[0] * w[0] * 0.15f, p[0].y + ny[0] * w[0] * 0.15f, p[2].x + nx[2] * w[2] * 0.2f, p[2].y + ny[2] * w[2] * 0.2f, 1.6f * s, rgba(40, 70, 110, 150));   /* mouth */
}
/* branching coral: rounded fingers from one root */
static void coral(float x, float y, float s, Col c) {
    static const float A[6] = { -2.45f, -2.05f, -1.72f, -1.4f, -1.05f, -0.7f }, L[6] = { 46, 68, 82, 74, 60, 42 };
    Col hi = mixc(c, WHITE_, 0.45f), lo = mixc(c, BLACK_, 0.28f);
    for (int k = 0; k < 6; k++) {
        float x1 = x + cosf(A[k]) * L[k] * s, y1 = y + sinf(A[k]) * L[k] * s;
        blob(x, y, x1, y1, 8 * s, hi, lo);
        ball(x1, y1, 9.5f * s, 9.5f * s, -0.3f, -0.45f, hi, c);
    }
}
/* the palette's veil over a fixed-colour scene. A light palette: a faint
 * frost of its background. A dark one (NEON NIGHT): night falls -- the scene
 * is multiplied by the palette's hue (so it keeps its contrast and colour,
 * where a dark veil would only grey it), then a light veil. */
static void tint(void) {
    if (lum(BG) < 0.3f) {
        int m = BG.r > BG.g ? BG.r : BG.g; if (BG.b > m) m = BG.b; if (m < 1) m = 1;
        float k = 150.f / m;                                             /* the hue at full strength, then 40 % white */
        col(mixc(rgba((int)(BG.r * k), (int)(BG.g * k), (int)(BG.b * k), 255), WHITE_, 0.4f));
        SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_MOD); fill(0, 0, SCREEN_W, SCREEN_H);
        SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
        cola(BG, 70);
    } else cola(BG, 45);
    fill(0, 0, SCREEN_W, SCREEN_H);
}

/* BEACH: a tropical lagoon -- deep blue sky, a sun with a lens flare,
 * clouds, a turquoise sea glittering, white sand, a palm, glass bubbles */
static void scene_beach(void) {
    const float W = SCREEN_W, H = SCREEN_H, hz = H * 0.5f, shore = H * 0.75f, sx = X(0.8f), sy = Y(0.14f);
    grad(0, 0, (int)W, (int)(hz * 0.55f) + 1, rgba(0, 78, 210, 255), rgba(24, 146, 246, 255));
    grad(0, (int)(hz * 0.55f), (int)W, (int)(hz * 0.45f) + 1, rgba(24, 146, 246, 255), rgba(196, 238, 255, 255));
    sun(sx, sy, U);
    cloud(X(0.2f), Y(0.17f), 0.95f * U); cloud(X(0.52f), Y(0.38f), 0.55f * U); cloud(X(1.0f), Y(0.4f), 0.5f * U);
    /* a green island on the horizon */
    vellipse(X(0.12f), hz + 4 * U, 150 * U, 34 * U, rgba(90, 190, 70, 255), rgba(20, 100, 40, 255));
    /* the sea: deep blue at the horizon, turquoise, then the lagoon over the sand */
    grad(0, (int)hz, (int)W, (int)((shore - hz) * 0.55f) + 1, rgba(0, 92, 196, 255), rgba(0, 176, 214, 255));
    grad(0, (int)(hz + (shore - hz) * 0.55f), (int)W, (int)((shore - hz) * 0.45f) + 1, rgba(0, 176, 214, 255), rgba(70, 232, 222, 255));
    grad(0, (int)hz, (int)W, (int)(6 * U), rgba(220, 245, 255, 200), rgba(220, 245, 255, 0));    /* haze on the horizon */
    add_on(1);
    glow(sx, hz + 40 * U, 150 * U, 40 * U, rgba(255, 255, 220, 120));                            /* the sun on the water */
    add_on(0);
    for (int i = 0; i < 12; i++) {
        float y = hz + (8 + i * i * 1.6f) * U, x = sx + ((i * 53) % 37 - 18) * 3 * U;
        sparkle(x, y, (10 + (i % 4) * 5) * U, 200);
    }
    /* sand, a wet band, the foam line with a glow */
    grad(0, (int)shore, (int)W, (int)(H - shore) + 1, rgba(255, 246, 216, 255), rgba(246, 224, 172, 255));
    grad(0, (int)shore, (int)W, (int)(16 * U), rgba(150, 210, 200, 170), rgba(150, 210, 200, 0));
    {
        P2 f[MAXPTS]; float fw[MAXPTS]; int n = 48;
        for (int i = 0; i < n; i++) { f[i].x = W * i / (n - 1); f[i].y = shore + 2 * U + sinf(i * 0.9f) * 3 * U; fw[i] = (7 + 3 * sinf(i * 1.7f)) * U; }
        add_on(1); glow(X(0.5f), shore, W * 0.7f, 22 * U, rgba(255, 255, 255, 90)); add_on(0);
        ribbon(f, fw, n, rgba(255, 255, 255, 240), rgba(255, 255, 255, 240));
    }
    /* palm: a curved trunk with rings, glossy fronds, coconuts */
    float bx = W * 0.1f, by = H * 1.0f, tx = 0, ty = 0;
    {
        P2 t[14]; float tw[14];
        for (int i = 0; i < 14; i++) { float s = i / 13.f; t[i].x = bx + s * s * 120 * U + s * 20 * U; t[i].y = by - s * H * 0.56f; tw[i] = (34 - 16 * s) * U; }
        ribbon(t, tw, 14, rgba(150, 104, 58, 255), rgba(196, 150, 94, 255));
        for (int i = 1; i < 13; i++) {
            float dx = t[i + 1].x - t[i - 1].x, dy = t[i + 1].y - t[i - 1].y, L = sqrtf(dx * dx + dy * dy), nx = -dy / L * tw[i] / 2, ny = dx / L * tw[i] / 2;
            line2(t[i].x - nx, t[i].y - ny, t[i].x + nx, t[i].y + ny, 2.5f * U, rgba(110, 72, 38, 140));
        }
        for (int i = 0; i < 14; i++) { t[i].x -= tw[i] * 0.22f; tw[i] *= 0.18f; }
        ribbon(t, tw, 14, rgba(255, 230, 180, 90), rgba(255, 240, 200, 120));          /* the lit side */
        tx = t[13].x + 3 * U; ty = t[13].y;
    }
    static const float FA[7] = { -2.9f, -2.3f, -1.75f, -1.2f, -0.6f, -0.05f, 0.45f }, FL[7] = { 150, 170, 120, 140, 175, 160, 120 };
    for (int k = 0; k < 7; k++) {
        P2 l[16]; float lw[16], mw[16]; float L = FL[k] * U;
        for (int j = 0; j < 16; j++) {
            float s = j / 15.f;
            l[j].x = tx + cosf(FA[k]) * L * s; l[j].y = ty + sinf(FA[k]) * L * s + 70 * U * s * s;
            lw[j] = 36 * U * powf(fmaxf(0.f, sinf((float)M_PI * (0.08f + 0.92f * s))), 0.7f);   /* fmaxf: sinf(pi) is a hair below 0 -> NaN */
            mw[j] = 3 * U * (1 - s);
        }
        ribbon(l, lw, 16, rgba(20, 140, 52, 255), rgba(130, 226, 70, 255));
        ribbon(l, mw, 16, rgba(220, 255, 150, 200), rgba(220, 255, 150, 60));            /* the shiny midrib */
    }
    for (int k = 0; k < 3; k++) ball(tx + (k - 1) * 14 * U, ty + (10 + (k & 1) * 8) * U, 11 * U, 11 * U, -0.3f, -0.45f, rgba(176, 124, 70, 255), rgba(92, 56, 26, 255));
    /* glass bubbles drifting over the sea */
    static const float BX[8] = { 0.6f, 0.68f, 0.9f, 0.47f, 0.82f, 0.4f, 0.95f, 0.74f }, BY[8] = { 0.62f, 0.5f, 0.6f, 0.8f, 0.86f, 0.24f, 0.28f, 0.71f },
                       BR[8] = { 34, 16, 48, 22, 30, 14, 20, 12 };
    for (int b = 0; b < 8; b++) aero_bubble(X(BX[b]), Y(BY[b]), BR[b] * U, rgba(150, 236, 255, 255));
    flare(sx, sy);
    tint();
}
/* UNDERWATER: a bright reef -- the surface glowing above, god rays, white
 * sand with caustics, coral, sea grass, tropical fish, a dolphin, bubbles */
static void scene_underwater(void) {
    const float W = SCREEN_W, H = SCREEN_H, sx = X(0.62f);
    grad(0, 0, (int)W, (int)(H * 0.45f) + 1, rgba(60, 222, 250, 255), rgba(0, 150, 226, 255));
    grad(0, (int)(H * 0.45f), (int)W, (int)(H * 0.55f) + 1, rgba(0, 150, 226, 255), rgba(0, 62, 170, 255));
    /* the surface seen from below: bright and rippled */
    grad(0, 0, (int)W, (int)(56 * U), rgba(235, 255, 255, 230), rgba(150, 240, 255, 0));
    for (int k = 0; k < 4; k++) {
        P2 f[MAXPTS]; float fw[MAXPTS]; int n = 48;
        for (int i = 0; i < n; i++) { f[i].x = W * i / (n - 1); f[i].y = (6 + k * 12) * U + sinf(i * 0.6f + k * 2.1f) * 4 * U; fw[i] = (3.5f - k * 0.7f) * U * (0.6f + 0.4f * sinf(i * 1.3f + k)); }
        ribbon(f, fw, n, rgba(255, 255, 255, 150 - 30 * k), rgba(255, 255, 255, 150 - 30 * k));
    }
    /* the sun through the surface, and its rays fanning down */
    add_on(1);
    glow(sx, 0, 400 * U, 260 * U, rgba(255, 255, 225, 150));
    for (int i = 0; i < 9; i++) {
        float f = (i - 4) / 4.f, w0 = (14 + 12 * (i % 3)) * U, xb = sx + f * W * 0.75f, w1 = w0 * 3;
        SDL_Vertex v[4] = { { { sx + f * 40 * U - w0, 0 }, { 255, 255, 240, 70 }, { 0, 0 } }, { { sx + f * 40 * U + w0, 0 }, { 255, 255, 240, 70 }, { 0, 0 } },
                            { { xb + w1, H * 0.92f }, { 255, 255, 240, 0 }, { 0, 0 } }, { { xb - w1, H * 0.92f }, { 255, 255, 240, 0 }, { 0, 0 } } };
        static const int id[6] = { 0, 1, 2, 0, 2, 3 };
        SDL_RenderGeometry(R, NULL, v, 4, id, 6);
    }
    add_on(0);
    /* white sand: two dunes, light caustics on them */
    vellipse(W * 0.25f, H * 1.07f, 440 * U, 130 * U, rgba(255, 248, 214, 255), rgba(150, 140, 110, 255));
    vellipse(W * 0.86f, H * 1.09f, 340 * U, 118 * U, rgba(250, 240, 204, 255), rgba(146, 136, 106, 255));
    add_on(1);
    for (int k = 0; k < 6; k++) {
        P2 f[MAXPTS]; float fw[MAXPTS]; int n = 40;
        for (int i = 0; i < n; i++) { f[i].x = W * i / (n - 1); f[i].y = H * (0.9f + k * 0.018f) + sinf(i * 0.9f + k * 1.7f) * 6 * U; fw[i] = 2.2f * U * fmaxf(0.f, sinf(i * 0.45f + k)); }
        ribbon(f, fw, n, rgba(255, 255, 230, 70), rgba(255, 255, 230, 70));
    }
    add_on(0);
    /* sea grass, coral */
    static const float SX[7] = { 0.04f, 0.08f, 0.13f, 0.66f, 0.9f, 0.94f, 0.98f }, SH[7] = { 0.4f, 0.3f, 0.22f, 0.2f, 0.34f, 0.42f, 0.28f };
    for (int k = 0; k < 7; k++) {
        P2 q[18]; float qw[18];
        for (int j = 0; j < 18; j++) { float s = j / 17.f; q[j].x = X(SX[k]) + sinf(s * 5 + k * 1.3f) * 16 * U * s; q[j].y = H * 1.0f - s * H * SH[k]; qw[j] = (15 - 10 * s) * U; }
        ribbon(q, qw, 18, rgba(20, 130, 60, 255), rgba(150, 236, 80, 255));
    }
    coral(X(0.22f), Y(0.95f), 1.1f * U, rgba(255, 96, 150, 255));
    coral(X(0.78f), Y(0.96f), 0.9f * U, rgba(255, 140, 50, 255));
    coral(X(0.36f), Y(0.98f), 0.6f * U, rgba(176, 100, 236, 255));
    ball(X(0.56f), Y(0.97f), 46 * U, 30 * U, -0.2f, -0.6f, rgba(255, 220, 120, 255), rgba(214, 120, 40, 255));   /* a round sponge */
    /* fish and a dolphin */
    dolphin(X(0.42f), Y(0.36f), 1.15f * U, 1);
    fish(X(0.8f), Y(0.56f), 1.0f * U, -1, 0);
    fish(X(0.2f), Y(0.6f), 0.9f * U, 1, 1);
    fish(X(0.6f), Y(0.74f), 0.75f * U, -1, 2);
    fish(X(0.88f), Y(0.3f), 0.6f * U, -1, 2);
    /* glass bubbles rising in streams */
    static const float BCX[3] = { 0.12f, 0.5f, 0.9f };
    for (int c = 0; c < 3; c++)
        for (int i = 0; i < 6; i++) {
            float r = (26 - i * 3.2f) * U * (c == 1 ? 0.8f : 1), x = X(BCX[c]) + sinf(i * 1.9f + c) * 14 * U, y = H * (0.86f - i * 0.13f) - c * 24 * U;
            aero_bubble(x, y, r, rgba(170, 240, 255, 255));
        }
    tint();
}
/* SMILEY: a glossy smiley in sunglasses giving a thumbs up, on a green hill
 * under a deep blue sky with a sun, a lens flare, clouds and bubbles */
static void scene_smiley(void) {
    const float W = SCREEN_W, H = SCREEN_H, sx = X(0.14f), sy = Y(0.12f);
    grad(0, 0, (int)W, (int)(H * 0.38f) + 1, rgba(0, 80, 212, 255), rgba(30, 152, 246, 255));
    grad(0, (int)(H * 0.38f), (int)W, (int)(H * 0.4f) + 1, rgba(30, 152, 246, 255), rgba(200, 240, 255, 255));
    sun(sx, sy, 0.9f * U);
    cloud(X(0.5f), Y(0.18f), 0.8f * U); cloud(X(0.95f), Y(0.1f), 0.55f * U); cloud(X(0.14f), Y(0.5f), 0.5f * U);
    hill(X(0.12f), Y(0.86f) + 330 * U, 640 * U, 330 * U, rgba(120, 214, 60, 255), rgba(10, 90, 20, 255), 160);
    hill(X(0.82f), Y(0.74f) + 420 * U, 700 * U, 420 * U, rgba(150, 232, 66, 255), rgba(14, 100, 22, 255), 200);
    static const float BX[6] = { 0.32f, 0.4f, 0.25f, 0.92f, 0.46f, 0.06f }, BY[6] = { 0.34f, 0.5f, 0.68f, 0.34f, 0.26f, 0.3f }, BR[6] = { 30, 16, 22, 18, 10, 14 };
    for (int b = 0; b < 6; b++) aero_bubble(X(BX[b]), Y(BY[b]), BR[b] * U, rgba(170, 236, 255, 255));
    /* the smiley: jelly yellow, lit from above, a glossy cap */
    const float r = 150 * U, cx = X(0.68f), cy = Y(0.5f);
    P2 p[MAXPTS];
    puff(cx + 0.05f * r, cy + 1.0f * r, 0.85f * r, 0.13f * r, rgba(0, 60, 0, 130), rgba(0, 60, 0, 60));      /* shadow on the grass */
    ball(cx, cy, r, r, 0, -0.35f, rgba(255, 240, 80, 255), rgba(246, 146, 0, 255));
    { static const float t[3] = { 0, 0.82f, 1 }; Col c[3] = { rgba(200, 90, 0, 0), rgba(200, 90, 0, 0), rgba(200, 90, 0, 120) }; radial(cx, cy, r, r, 0, t, c, 3); }
    crescent(cx, cy, 0.9f * r, 0.9f * r, (float)M_PI * 0.2f, (float)M_PI * 0.8f, 0.1f * r, rgba(255, 240, 150, 80), rgba(255, 240, 150, 80));   /* light bouncing up */
    ball(cx - 0.6f * r, cy + 0.2f * r, 0.17f * r, 0.11f * r, 0, 0, rgba(255, 110, 80, 120), rgba(255, 110, 80, 0));   /* cheeks */
    ball(cx + 0.6f * r, cy + 0.2f * r, 0.17f * r, 0.11f * r, 0, 0, rgba(255, 110, 80, 120), rgba(255, 110, 80, 0));
    vellipse(cx, cy - 0.68f * r, 0.56f * r, 0.25f * r, rgba(255, 255, 255, 215), rgba(255, 255, 255, 0));   /* the gloss */
    {   /* the grin: an open mouth, teeth, a tongue */
        float mx = cx, my = cy + 0.08f * r, rx = 0.55f * r, ry = 0.48f * r; int n = 0;
        for (int i = 0; i <= 30; i++) { float a = 0.2f + (float)(M_PI - 0.4) * i / 30; p[n].x = mx + rx * cosf(a); p[n].y = my + ry * sinf(a); n++; }
        fan(mx, my + 0.3f * r, p, n, rgba(150, 40, 30, 255), rgba(90, 20, 14, 255));
        float ax = rx * cosf(0.2f), ay = my + ry * sinf(0.2f), bx2 = rx * cosf(0.48f), by2 = ay + 0.11f * r;
        P2 t[4] = { { mx - ax, ay }, { mx + ax, ay }, { mx + bx2, by2 }, { mx - bx2, by2 } };
        fan(mx, (ay + by2) / 2, t, 4, rgba(255, 255, 255, 255), rgba(225, 225, 230, 255));
        ball(mx, my + 0.4f * r, 0.2f * r, 0.08f * r, 0, -0.3f, rgba(255, 130, 140, 255), rgba(210, 70, 80, 255));
    }
    /* sunglasses: glossy black with the sky in them */
    for (int s = -1; s <= 1; s += 2) {
        float lx = cx + s * 0.36f * r, ly = cy - 0.2f * r;
        rball(lx, ly, 0.37f * r, 0.26f * r, s * 0.1f, rgba(24, 24, 30, 255), rgba(6, 6, 10, 255));
        P2 q[40]; ellipse_pts(q, lx, ly, 0.32f * r, 0.21f * r, s * 0.1f, 40);
        fan(lx, ly + 0.08f * r, q, 40, rgba(30, 40, 70, 255), rgba(8, 10, 20, 255));
        vellipse(lx, ly - 0.08f * r, 0.27f * r, 0.12f * r, rgba(140, 200, 255, 200), rgba(40, 90, 200, 20));   /* the sky, reflected */
        line2(lx - 0.2f * r, ly + 0.08f * r, lx - 0.06f * r, ly - 0.14f * r, 0.05f * r, rgba(255, 255, 255, 170));
        line2(lx - 0.07f * r, ly + 0.11f * r, lx + 0.02f * r, ly - 0.01f * r, 0.03f * r, rgba(255, 255, 255, 120));
        line2(cx + s * 0.7f * r, cy - 0.3f * r, cx + s * 0.97f * r, cy - 0.2f * r, 0.06f * r, rgba(14, 14, 20, 255));   /* arm */
    }
    {
        P2 b[9]; float bw[9];
        for (int i = 0; i < 9; i++) { float s2 = i / 8.f; b[i].x = cx - 0.72f * r + 1.44f * r * s2; b[i].y = cy - 0.42f * r - sinf((float)M_PI * s2) * 0.04f * r; bw[i] = 0.07f * r; }
        ribbon(b, bw, 9, rgba(14, 14, 20, 255), rgba(14, 14, 20, 255));
        for (int i = 0; i < 9; i++) { b[i].y -= 0.012f * r; bw[i] = 0.018f * r; }
        ribbon(b, bw, 9, rgba(255, 255, 255, 90), rgba(255, 255, 255, 30));              /* shine on the frame */
    }
    /* thumbs up, the same jelly: a fist, four curled fingers, the thumb, a white cuff */
    {
        const float h = 0.62f * r, hx = cx - 0.98f * r, hy = cy + 0.5f * r;
        Col sk0 = rgba(255, 238, 96, 255), sk1 = rgba(236, 146, 8, 255), ln = rgba(196, 110, 0, 255);
        ball(hx, hy, 0.44f * h, 0.38f * h, -0.3f, -0.45f, sk0, sk1);
        for (int k = 0; k < 4; k++) {
            float fy = hy - 0.21f * h + k * 0.17f * h;
            blob(hx - 0.02f * h, fy, hx + 0.36f * h, fy, 0.1f * h, ln, ln);
            blob(hx - 0.02f * h, fy, hx + 0.36f * h, fy, 0.085f * h, sk0, sk1);
            line2(hx + 0.04f * h, fy - 0.04f * h, hx + 0.28f * h, fy - 0.04f * h, 0.03f * h, rgba(255, 255, 255, 140));   /* shine */
        }
        blob(hx - 0.16f * h, hy - 0.22f * h, hx - 0.1f * h, hy - 0.86f * h, 0.155f * h, ln, ln);
        blob(hx - 0.16f * h, hy - 0.22f * h, hx - 0.1f * h, hy - 0.86f * h, 0.14f * h, sk0, sk1);
        line2(hx - 0.2f * h, hy - 0.32f * h, hx - 0.16f * h, hy - 0.8f * h, 0.045f * h, rgba(255, 255, 255, 150));   /* shine */
        rball(hx - 0.1f * h, hy - 0.88f * h, 0.07f * h, 0.05f * h, -0.1f, rgba(255, 246, 200, 220), rgba(255, 246, 200, 60));   /* thumbnail */
        blob(hx - 0.32f * h, hy + 0.42f * h, hx + 0.26f * h, hy + 0.42f * h, 0.14f * h, rgba(255, 255, 255, 255), rgba(200, 210, 224, 255));   /* cuff */
    }
    sparkle(cx + 0.62f * r, cy - 0.72f * r, 34 * U, 230);
    sparkle(cx - 0.9f * r, cy - 0.5f * r, 20 * U, 200);
    flare(sx, sy);
    tint();
}

static void backdrop_paint(void) {
    switch (g_set.backdrop) {
    case BACKDROP_GRADIENT:   scene_gradient(); break;
    case BACKDROP_BUBBLES:    scene_bubbles(); break;
    case BACKDROP_BEACH:      scene_beach(); break;
    case BACKDROP_UNDERWATER: scene_underwater(); break;
    case BACKDROP_SMILEY:     scene_smiley(); break;
    default:                  scene_pills(); break;
    }
}
static struct {
    SDL_Texture *texture;
    SDL_Renderer *renderer;
    int key,w,h,failed;
} backgrounds[2];
#define g_bd_tex backgrounds[screen_index].texture
#define g_bd_r backgrounds[screen_index].renderer
#define g_bd_key backgrounds[screen_index].key
#define g_bd_w backgrounds[screen_index].w
#define g_bd_h backgrounds[screen_index].h
#define g_bd_fail backgrounds[screen_index].failed
            /* the painted background, SCREEN_W x SCREEN_H */


void ui_backdrop_lost(void) { g_bd_key = -1; }   /* SDL_RENDER_TARGETS_RESET: paint it again */

static int g_halo;                       /* text gets a halo this frame (see text()) */

/* a whole-screen background */
static void backdrop(void) {
    g_halo = STYLE == STYLE_GLOSS && g_set.backdrop >= BACKDROP_BEACH;    /* the busy scenes: text gets a halo */
    if (STYLE == STYLE_GLOSS) {
        int key = g_skin_gen * NBACKDROPS + g_set.backdrop;
        if (g_bd_r != R || g_bd_w != SCREEN_W || g_bd_h != SCREEN_H) {      /* new renderer or size: a new texture */
            if (g_bd_tex && g_bd_r == R) SDL_DestroyTexture(g_bd_tex);   /* (another renderer's texture died with it) */
            g_bd_tex = NULL; g_bd_r = R; g_bd_w = SCREEN_W; g_bd_h = SCREEN_H; g_bd_key = -1; g_bd_fail = 0;
        }
        if (!g_bd_tex && !g_bd_fail) {
            g_bd_tex = SDL_RenderTargetSupported(R) ? SDL_CreateTexture(R, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, SCREEN_W, SCREEN_H) : NULL;
            if (g_bd_tex) SDL_SetTextureBlendMode(g_bd_tex, SDL_BLENDMODE_NONE);   /* opaque: the cheapest copy */
            else g_bd_fail = 1;
        }
        if (!g_bd_tex) { backdrop_paint(); return; }                    /* no render targets: paint every frame */
        if (key != g_bd_key) {
            SDL_Texture *was = SDL_GetRenderTarget(R);
            if (SDL_SetRenderTarget(R, g_bd_tex) == 0) {
                col(BG); SDL_RenderClear(R);
                backdrop_paint();
                SDL_SetRenderTarget(R, was);
                g_bd_key = key;
            } else { SDL_DestroyTexture(g_bd_tex); g_bd_tex = NULL; g_bd_fail = 1; backdrop_paint(); return; }
        }
        SDL_RenderCopy(R, g_bd_tex, NULL, NULL);
    } else if (STYLE == STYLE_BEVEL) { col(PANEL); fill(0, 0, SCREEN_W, SCREEN_H); }   /* a window face; the desk shows behind the waveforms */
    else { col(BG); fill(0, 0, SCREEN_W, SCREEN_H); }
}

/* ---- fonts ------------------------------------------------------------- */
enum { F_SEMI, F_BOLD, NFONTS };
#define NSIZES 6
static const int SIZES[NSIZES] = { 13, 15, 17, 20, 24, 30 };
#define ATLAS 1024

typedef struct {
    stbtt_packedchar latin[224];    /* 32..255 */
    stbtt_packedchar ell[1];        /* U+2026 */
    stbtt_packedchar arrows[6];     /* U+2190..2195 */
    stbtt_packedchar shapes[15];    /* U+25B2..25C0 */
    float ascent;
    int   has_arrows, has_shapes;
} FontSize;

static FontSize    g_fs[NFONTS][NSIZES];
static SDL_Texture *atlases[2];
#define g_atlas atlases[screen_index]

/* layout sizes that follow the screen (set in ui_init) */
#define RING_MAX 4096           /* wide layouts: 2 x width + 3 columns at +100 % */
static int g_ring = 2048, wave_heights[2], editor_wave_heights[2], g_dw = 228;
/* Compact layout for short screens (480x320 and alike, drawn at 720x480):
 * slimmer deck headers and mixer, no hint lines on the deck screen (hold
 * SELECT to see them), no drift check in the grid editor. */
static int g_compact, g_hints_on = 1;
static int hint_height(void) { return g_access_readable ? 84 : 44; }
static int editor_visible(void) {
    return g_ed.open && (screen_index ? g_set.dual == 2 : !g_ui.settings && g_set.dual != 2);
}
int ui_editor_hotcue_row_visible(void) {
    return editor_visible() && (g_ui.start_held || g_active_layer == LAYER_START || g_desktop);
}
static int editor_wave_height(void) {
    int footer = hint_height();
    if (ui_editor_hotcue_row_visible() && footer < 58) footer = 58;
    return g_compact ? SCREEN_H - 112 - footer - 46 : 270 + SCREEN_H - 720 - (footer - 44);
}
#define HDR_H   (g_compact ? 56 : 74)
#define MIX_H   (g_compact ? 92 : 116)
#define RING      g_ring
#define g_wave_h wave_heights[screen_index]
#define g_edwave_h editor_wave_heights[screen_index]
#define WAVE_H    g_wave_h       /* deck waveforms: (height - 420) / 2, 150 at 720 */
#define ED_WAVE_H g_edwave_h     /* grid editor: 270 + (height - 720) */
#define OVMAX 1904               /* overview strips are width - 16 (704 at 720) */
#define OVW   (SCREEN_W - 16)

static int size_idx(int px) {
    for (int i = 0; i < NSIZES; i++) if (SIZES[i] >= px) return i;
    return NSIZES - 1;
}

static void textures_reset(void);

int ui_init(SDL_Renderer *r) {
    R = r;
    splash_load(r);
    if (!getenv("OD2_TEST") && !g_ui.splash_until) g_ui.splash_until = SDL_GetTicks() + 3000;
    g_ring = SCREEN_W * 2 + 3 <= 2048 ? 2048 : RING_MAX;
    g_compact = SCREEN_H < 560;
    /* fixed rows: 2 headers, 2 overviews, phase row, mixer, hint bar */
    g_hints_on = g_set.lay_hints;
    g_wave_h = (SCREEN_H - (HDR_H + 2) - 36 - 2 - 28 - 4 - 34 - (HDR_H + 4) - MIX_H - (g_hints_on ? hint_height() + 2 : 0)) / 2;
    g_edwave_h = editor_wave_height();
    g_dw = (SCREEN_W - 36) / 3;
    if (g_ui.zoom <= 0) g_ui.zoom = 6.f;
    if (g_skin < 0) ui_apply_look();
    textures_reset();
    /* Font sizes are independent of the window dimensions. */
    if (g_atlas) return 0;
    unsigned char *bmp = calloc(ATLAS * ATLAS, 1);
    stbtt_pack_context pc;
    if (!stbtt_PackBegin(&pc, bmp, ATLAS, ATLAS, 0, 1, NULL)) return -1;
    stbtt_PackSetOversampling(&pc, 2, 1);
    const unsigned char *data[NFONTS] = { font_semibold, font_bold };
    for (int f = 0; f < NFONTS; f++) {
        stbtt_fontinfo info;
        stbtt_InitFont(&info, data[f], stbtt_GetFontOffsetForIndex(data[f], 0));
        int asc, desc, gap; stbtt_GetFontVMetrics(&info, &asc, &desc, &gap);
        for (int s = 0; s < NSIZES; s++) {
            FontSize *fs = &g_fs[f][s];
            fs->ascent = asc * stbtt_ScaleForPixelHeight(&info, SIZES[s]);
            fs->has_arrows = stbtt_FindGlyphIndex(&info, 0x2190) != 0;
            fs->has_shapes = stbtt_FindGlyphIndex(&info, 0x25B2) != 0;
            stbtt_pack_range rg[4] = {
                { (float)SIZES[s], 32, NULL, 224, fs->latin, 0, 0 },
                { (float)SIZES[s], 0x2026, NULL, 1, fs->ell, 0, 0 },
                { (float)SIZES[s], 0x2190, NULL, 6, fs->arrows, 0, 0 },
                { (float)SIZES[s], 0x25B2, NULL, 15, fs->shapes, 0, 0 },
            };
            if (!stbtt_PackFontRanges(&pc, data[f], 0, rg, 4)) od2_log("ui: atlas full at font %d size %d", f, SIZES[s]);
        }
    }
    stbtt_PackEnd(&pc);
    Uint32 *px = malloc(ATLAS * ATLAS * 4);
    for (int i = 0; i < ATLAS * ATLAS; i++) px[i] = ((Uint32)bmp[i] << 24) | 0xFFFFFF;
    free(bmp);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    g_atlas = SDL_CreateTexture(R, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, ATLAS, ATLAS);
    if (!g_atlas) { free(px); return -1; }
    SDL_UpdateTexture(g_atlas, NULL, px, ATLAS * 4);
    SDL_SetTextureBlendMode(g_atlas, SDL_BLENDMODE_BLEND);
    free(px);
    SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
    return 0;
}

static unsigned utf8_next(const char **s) {
    const unsigned char *p = (const unsigned char *)*s;
    unsigned c = *p++;
    if (c >= 0xF0 && p[0] && p[1] && p[2]) { c = (c & 7) << 18 | (p[0] & 63) << 12 | (p[1] & 63) << 6 | (p[2] & 63); p += 3; }
    else if (c >= 0xE0 && p[0] && p[1]) { c = (c & 15) << 12 | (p[0] & 63) << 6 | (p[1] & 63); p += 2; }
    else if (c >= 0xC0 && p[0]) { c = (c & 31) << 6 | (p[0] & 63); p += 1; }
    *s = (const char *)p;
    return c;
}

static stbtt_packedchar *glyph(FontSize *fs, unsigned cp) {
    if (cp >= 32 && cp < 256) return &fs->latin[cp - 32];
    if (cp == 0x2026) return &fs->ell[0];
    if (cp >= 0x2190 && cp <= 0x2195 && fs->has_arrows) return &fs->arrows[cp - 0x2190];
    if (cp >= 0x25B2 && cp <= 0x25C0 && fs->has_shapes) return &fs->shapes[cp - 0x25B2];
    return &fs->latin['?' - 32];
}

static float text_w(int font, int px, const char *s) {
    FontSize *fs = &g_fs[font][size_idx(px)];
    float w = 0;
    while (*s) w += glyph(fs, utf8_next(&s))->xadvance;
    return w;
}

/* ---- batched text ------------------------------------------------------
 * Every glyph of a frame goes into one vertex buffer (colour per vertex) and
 * is drawn with a single SDL_RenderGeometry call: ~400 glyphs become one GPU
 * draw instead of ~60 colour-state changes interleaved with fills. Text is
 * always the top layer, so drawing it last changes nothing on screen; the
 * one overlay drawn above text (the toast) flushes the batch first. */
#define TQ_MAX 2048
static SDL_Vertex g_tv[TQ_MAX * 4];
static int        g_ti[TQ_MAX * 6];
static int        g_tn;

static void text_flush(void) {
    if (!g_tn) return;
    if (!g_ti[5]) for (int i = 0; i < TQ_MAX; i++) {
        int v = i * 4, *ix = g_ti + i * 6;
        ix[0] = v; ix[1] = v + 1; ix[2] = v + 2; ix[3] = v + 2; ix[4] = v + 1; ix[5] = v + 3;
    }
    SDL_RenderGeometry(R, g_atlas, g_tv, g_tn * 4, g_ti, g_tn * 6);
    g_tn = 0;
}

/* draws s with its top-left at (x, y); returns the advance */
static float text_quads(int font, int px, float x, float y, Col c, const char *s) {
    FontSize *fs = &g_fs[font][size_idx(px)];
    float x0 = x, base = y + fs->ascent;
    const float ia = 1.f / ATLAS;
    SDL_Color vc = { c.r, c.g, c.b, c.a };
    while (*s) {
        stbtt_packedchar *g = glyph(fs, utf8_next(&s));
        if (g->x1 > g->x0 && g->y1 > g->y0) {
            if (g_tn == TQ_MAX) text_flush();
            SDL_Vertex *v = g_tv + g_tn * 4;
            float l = x + g->xoff, t = base + g->yoff, r = x + g->xoff2, b = base + g->yoff2;
            float u0 = g->x0 * ia, v0 = g->y0 * ia, u1 = g->x1 * ia, v1 = g->y1 * ia;
            v[0] = (SDL_Vertex){ { l, t }, vc, { u0, v0 } };
            v[1] = (SDL_Vertex){ { r, t }, vc, { u1, v0 } };
            v[2] = (SDL_Vertex){ { l, b }, vc, { u0, v1 } };
            v[3] = (SDL_Vertex){ { r, b }, vc, { u1, v1 } };
            g_tn++;
        }
        x += g->xadvance;
    }
    return x - x0;
}

/* Text over a busy background (BEACH, UNDERWATER, SMILEY: backdrop() turns
 * g_halo on) gets a soft halo of the palette's background, as Vista put a
 * glow behind title text on glass: four offset copies queued in the same
 * batch, so no extra draw calls. */
static float text(int font, int px, float x, float y, Col c, const char *s) {
    if (g_halo) {
        static const float O[4][2] = { { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };
        Col h = BG; h.a = (Uint8)(150 * c.a / 255);
        for (int k = 0; k < 4; k++) text_quads(font, px, x + O[k][0], y + O[k][1], h, s);
    }
    return text_quads(font, px, x, y, c, s);
}
static void text_r(int font, int px, float xr, float y, Col c, const char *s) { text(font, px, xr - text_w(font, px, s), y, c, s); }
static void text_c(int font, int px, float xc, float y, Col c, const char *s) { text(font, px, xc - text_w(font, px, s) / 2, y, c, s); }

/* fit to max width with an ellipsis */
/* one pass: measure as we go and cut where the text plus an ellipsis fits */
static void text_fit(int font, int px, float x, float y, float maxw, Col c, const char *s) {
    FontSize *fs = &g_fs[font][size_idx(px)];
    float ell = glyph(fs, 0x2026)->xadvance, w = 0;
    const char *q = s, *cut = NULL;
    while (*q) {
        const char *at = q;
        float a = glyph(fs, utf8_next(&q))->xadvance;
        if (!cut && w + a + ell > maxw) cut = at;     /* last place an ellipsis still fits */
        w += a;
        if (w > maxw && cut) break;
    }
    if (w <= maxw || !cut) { text(font, px, x, y, c, s); return; }
    char buf[512]; size_t n = (size_t)(cut - s); if (n > 500) n = 500;
    memcpy(buf, s, n); memcpy(buf + n, "\xE2\x80\xA6", 4);
    text(font, px, x, y, c, buf);
}

static float pill(float x, float y, const char *s, Col bg, Col fg) {
    float w = text_w(F_SEMI, 13, s) + 12;
    col(bg); fill((int)x, (int)y, (int)w, 17);
    text(F_SEMI, 13, x + 6, y + 1, fg, s);
    return w + 5;
}

static int nav_size(int px) { return g_access_readable ? px + 4 : px; }
static Col nav_fg(Col usual) { return g_access_readable ? WHITE_ : usual; }
static void nav_backdrop(void) {
    if (g_access_readable) { col(BLACK_); fill(0, 0, SCREEN_W, SCREEN_H); g_halo = 0; }
    else backdrop();
}
static void nav_head(int h) {
    if (!g_access_readable) surface(0, 0, SCREEN_W, h);
}
static void nav_select(int x, int y, int w, int h) {
    if (g_access_readable) { col(WHITE_); frame(x, y, w, h); }
    else selbar(x, y, w, h);
}
static void access_status(int x, int y, int focus_deck, int scrub) {
    char b[112] = "";
    size_t n = 0;
    if (g_single_stick && focus_deck >= 0) n = (size_t)snprintf(b, sizeof b, "STICK: DECK %c", 'A' + focus_deck);
    if (g_single_stick && scrub) n = (size_t)snprintf(b, sizeof b, "SCRUB: %s", g_fine_scrub ? "FINE" : "COARSE");
    if (g_access_layer_mode != ACCESS_LAYER_HOLD)
        snprintf(b + n, sizeof b - n, "%s%s: %s", n ? "   |   " : "",
                 g_access_layer_mode == ACCESS_LAYER_ONESHOT ? "ONE-SHOT" : "LATCHED",
                 g_active_layer == LAYER_START ? "START" : g_active_layer == LAYER_SELECT ? "SELECT" : "PLAIN");
    if (!b[0]) return;
    int fs = g_access_readable ? 20 : 17;
    int w = (int)text_w(F_BOLD, fs, b) + 16, h = fs + 6;
    col(BLACK_); fill(x, y, w, h);
    col(WHITE_); frame(x, y, w, h);
    text(F_BOLD, fs, x + 8, y + 2, WHITE_, b);
}

void ui_toast(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    vsnprintf(g_ui.toast, sizeof g_ui.toast, fmt, ap);
    va_end(ap);
    g_ui.toast_until = SDL_GetTicks() + (Uint32)g_access_toast_ms;
}

static void fmt_time(char *b, size_t n, double s, int sign) {
    if (s < 0) s = 0;
    int m = (int)(s / 60); double r = s - m * 60;
    snprintf(b, n, "%s%02d:%04.1f", sign ? "-" : "", m, r);
}

/* ---- waveform helpers --------------------------------------------------- */

static const float BANDG[NBANDS] = { 1.0f, 0.8f, 0.55f };
static int band_h(uint8_t v, float gain, int half) {
    float h = v / 255.f * gain;
    if (h > 1) h = 1;
    return (int)(h * half);
}

/* One waveform column into a pixel buffer: bands centred on cy, high on top.
 * Same picture the old per-frame rectangles drew, built once. */
static void wave_column(Uint32 *p, int pitch, int h, int cy, int half, const uint8_t m[NBANDS], float gain) {
    int hl = band_h(m[0], gain * BANDG[0], half), hm = band_h(m[1], gain * BANDG[1], half), hh = band_h(m[2], gain * BANDG[2], half);
    Uint32 cb = argb(BG), cl = argb(LINE), c0 = argb(W_LOW), c1 = argb(W_MID), c2 = argb(W_HIGH);
    for (int y = 0; y < h; y++) {
        int d = y > cy ? y - cy : cy - y;
        Uint32 c = d <= hh ? c2 : d <= hm ? c1 : d <= hl ? c0 : (d == 0 ? cl : cb);
        p[y * pitch] = c;
    }
}

/* Stem lanes: the waveform split in four rows, top to bottom vocals, drums,
 * bass, other -- each row its stem's level, mirrored around the row's centre.
 * Colours come from the skin: bass the low band's, drums the mid's, vocals
 * the high's, other the HPF colour. A muted stem's row turns grey. */
static Col lane_col(int st) { return st == STEM_VOC ? W_HIGH : st == STEM_DRM ? W_MID : st == STEM_BAS ? W_LOW : HPFC; }
static void lane_column(Uint32 *p, int pitch, int h, const uint8_t lv[NSTEMS], int muted) {
    Uint32 cb = argb(BG), cl = argb(LINE);
    for (int st = 0; st < NSTEMS; st++) {
        int y0 = h * st / NSTEMS, y1 = h * (st + 1) / NSTEMS, lh = y1 - y0, cy = y0 + lh / 2;
        int half = lh / 2 - 1; if (half < 1) half = 1;
        int a = lv[st] * half / 255;
        Uint32 c = (muted >> st & 1) ? cl : argb(lane_col(st));
        for (int y = y0; y < y1; y++) {
            int d = y > cy ? y - cy : cy - y;
            p[y * pitch] = d <= a && lv[st] > 6 ? c : (y == y0 && st ? cl : cb);
        }
    }
}

/* ---- GPU caches ---------------------------------------------------------
 * The scrolling waveforms live in a ring texture per deck, indexed by
 * absolute pixel column at the current zoom. A frame only computes the few
 * columns that scrolled in and uploads them; drawing is two textured quads
 * at a sub-pixel offset, so the scroll is perfectly even. */
/* 2048 slots: enough for a full screen even at +100 % tempo, where the
 * waveform is drawn squeezed to half width (see ring_draw). */

typedef struct {
    SDL_Texture *tex;
    Uint32  *px;                 /* h rows x RING columns */
    int      h, stride;
    int64_t tag[RING_MAX];
    int     comp[RING_MAX];      /* wave columns available when computed */
    uint8_t dirty[RING_MAX];
    const Track *t; float zoom; int gen;
    int lanes;                   /* -1 the 3-band waveform, else stem lanes (bits: muted stems) */
} WaveRing;
static WaveRing rings[2][3];
#define g_wr rings[screen_index]         /* deck A, deck B, grid editor */

typedef struct {
    SDL_Texture *tex;
    Uint32 px[32 * OVMAX];
    const Track *t; int cols, key, gen; Uint32 at;
} OvTex;
static OvTex strips[2][3];
typedef struct { SDL_Texture *texture; CoverArt last; } CoverTexture;
static CoverTexture covers[2][2];
#define g_ovt strips[screen_index]

/* SDL destroys renderer-owned textures when the second window closes. */
static void clear_second_drift(void);
void ui_drop_second(void) {
    clear_second_drift();
    for (int k=0;k<3;k++) free(rings[1][k].px);
    memset(rings[1],0,sizeof rings[1]);
    memset(strips[1],0,sizeof strips[1]);
    memset(covers[1],0,sizeof covers[1]);
    memset(&backgrounds[1],0,sizeof backgrounds[1]);
    atlases[1]=NULL;
    ui_screen(0);
}

static void textures_reset(void) {
    for (int k = 0; k < 3; k++) {
        WaveRing *w = &g_wr[k];
        if (w->tex) SDL_DestroyTexture(w->tex);
        if (g_ovt[k].tex) SDL_DestroyTexture(g_ovt[k].tex);
        if (k == 1 && layout_single_deck()) {
            free(w->px); memset(w,0,sizeof *w); g_ovt[k].tex = NULL;
            continue;
        }
        int nh = k == 2 ? ED_WAVE_H : WAVE_H;
        if (!w->px || nh != w->h || w->stride != RING) { free(w->px); w->px = calloc((size_t)nh * RING, sizeof(Uint32)); }
        w->h = nh; w->stride = RING;
        memset(w->dirty,0,sizeof w->dirty);
        w->tex = SDL_CreateTexture(R, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, RING, w->h);
        g_ovt[k].tex = SDL_CreateTexture(R, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, OVW, 32);
        if (w->tex) { SDL_SetTextureBlendMode(w->tex, SDL_BLENDMODE_NONE); SDL_SetTextureScaleMode(w->tex, SDL_ScaleModeLinear); }
        if (g_ovt[k].tex) SDL_SetTextureBlendMode(g_ovt[k].tex, SDL_BLENDMODE_NONE);
        w->t = NULL; w->gen = -1;
        g_ovt[k].t = NULL; g_ovt[k].gen = -1;
    }
}

/* Upload the changed column spans. Each span is packed into a tight buffer
 * first: with a pitch that matches the rect, SDL's GLES2 backend hands it
 * straight to glTexSubImage2D instead of allocating and copying every call. */
static void ring_upload(WaveRing *w) {
    static Uint32 *stage; static size_t stage_n;
    for (int s = 0; s < RING; ) {
        if (!w->dirty[s]) { s++; continue; }
        int e = s; while (e < RING && w->dirty[e]) { w->dirty[e] = 0; e++; }
        int cw = e - s;
        size_t need = (size_t)cw * w->h;
        if (need > stage_n) { free(stage); stage = malloc(need * 4); stage_n = stage ? need : 0; }
        SDL_Rect rc = { s, 0, cw, w->h };
        if (stage) {
            for (int y = 0; y < w->h; y++) memcpy(stage + (size_t)y * cw, w->px + (size_t)y * RING + s, (size_t)cw * 4);
            SDL_UpdateTexture(w->tex, &rc, stage, cw * 4);
        } else SDL_UpdateTexture(w->tex, &rc, w->px + s, RING * 4);
        s = e;
    }
}

/* Draw a track's scrolling waveform centred on pos (seconds).
 * Columns are built once at the zoom's pixel rate and cached by absolute
 * column; tempo only changes how wide they are drawn. A deck playing at
 * speed s shows its source audio squeezed by 1/s, so two synced decks show
 * their beats at the same screen spacing across the whole width -- not just
 * at the playhead. Source time t lands at x = cx + (t - pos) * pps / speed. */
static void ring_draw(WaveRing *w, const Track *t, double pos, float zoom, double speed, int y0, int lanes) {
    const int cx = SCREEN_W / 2, h = w->h, half = h / 2 - 2;
    double spp = zoom / SCREEN_W, pps = SCREEN_W / zoom;
    int cols = lanes >= 0 ? atomic_load_explicit(&((Track *)t)->swave_cols, memory_order_acquire)
                          : atomic_load_explicit(&((Track *)t)->wave_cols, memory_order_acquire);
    float gain = t->wave_gain;
    if (w->t != t || w->zoom != zoom || w->gen != g_skin_gen || w->lanes != lanes) {
        for (int s = 0; s < RING; s++) w->tag[s] = INT64_MIN;
        w->t = t; w->zoom = zoom; w->gen = g_skin_gen; w->lanes = lanes;
    }
    double P = pos * pps;                              /* playhead, absolute source pixels */
    int64_t X0 = (int64_t)floor(P - cx * speed);
    int N = (int)ceil(SCREEN_W * speed) + 3; if (N > RING) N = RING;
    for (int i = 0; i < N; i++) {
        int64_t X = X0 + i;
        int s = (int)(((X % RING) + RING) % RING);
        if (w->tag[s] == X && (w->comp[s] < 0 || w->comp[s] >= cols)) continue;
        int c0 = (int)floor(X * spp * WAVE_CPS), c1 = (int)floor((X + 1) * spp * WAVE_CPS);
        if (c1 <= c0) c1 = c0 + 1;
        if (lanes >= 0) {
            uint8_t lv[NSTEMS] = { 0 };
            for (int c = c0 < 0 ? 0 : c0; c < c1 && c < cols; c++)
                for (int st = 0; st < NSTEMS; st++) if (t->swave[c * NSTEMS + st] > lv[st]) lv[st] = t->swave[c * NSTEMS + st];
            lane_column(w->px + s, RING, h, lv, lanes);
        } else {
            uint8_t m[NBANDS] = { 0, 0, 0 };
            for (int c = c0 < 0 ? 0 : c0; c < c1 && c < cols; c++)
                for (int b = 0; b < NBANDS; b++) if (t->wave[c * NBANDS + b] > m[b]) m[b] = t->wave[c * NBANDS + b];
            wave_column(w->px + s, RING, h, h / 2, half, m, gain);
        }
        w->tag[s] = X; w->comp[s] = c1 > cols && c0 >= 0 ? cols : -1;
        w->dirty[s] = 1;
    }
    ring_upload(w);
    if (!w->tex) return;
    int s0 = (int)(((X0 % RING) + RING) % RING);
    float k = (float)(1.0 / speed);
    float fx = (float)(cx + ((double)X0 - P) / speed);
    int first = RING - s0 < N ? RING - s0 : N;
    SDL_Rect sr = { s0, 0, first, h };
    SDL_FRect dr = { fx, (float)y0, first * k, (float)h };
    SDL_RenderCopyF(R, w->tex, &sr, &dr);
    if (first < N) {
        SDL_Rect sr2 = { 0, 0, N - first, h };
        SDL_FRect dr2 = { fx + first * k, (float)y0, (N - first) * k, (float)h };
        SDL_RenderCopyF(R, w->tex, &sr2, &dr2);
    }
}

/* display speed of a deck: its tempo, clamped so WIDE -100 % stays drawable */
static double deck_view_speed(const Deck *d) {
    double s = 1.0 + d->tempo;
    return s < 0.25 ? 0.25 : s;
}

/* ---- deck pieces --------------------------------------------------------- */

static const char *code_label(int keyboard, int code);
static void draw_header(const Deck *d, int y0) {
    const Track *t = d->track;
    Col dc = DECKC[d->id];
    const int cp = g_compact;
    surface(0, y0, SCREEN_W, HDR_H);
    /* badge */
    char L[2] = { (char)('A' + d->id), 0 };
    if (cp) { col(dc); fill(8, y0 + 8, 40, 40); text_c(F_BOLD, 26, 28, y0 + 12, BG, L); }
    else { col(dc); fill(8, y0 + 12, 46, 46); text_c(F_BOLD, 30, 31, y0 + 17, BG, L); }
    const int tx = cp ? 56 : 64;

    char b[64];
    if (!t) {
        int l = LAYER_PLAIN, c;
        const char *key = "START";
        if (input_binding(IC_DECK, ACT_BROWSER, g_ui.kb_hints, &l, &c) &&
            (g_access_readable || c != (g_ui.kb_hints ? SDLK_RETURN : B_START)))
            key = code_label(g_ui.kb_hints, c);
        snprintf(b, sizeof b, "%s%s to browse", LAYER_PREFIX[l], key);
        text(F_SEMI, nav_size(cp ? 20 : 24), tx, y0 + (cp ? 4 : 8), nav_fg(FAINT), "No track");
        text(F_SEMI, nav_size(cp ? 15 : 17), tx, y0 + (cp ? 30 : 38), nav_fg(FAINT), b);
        return;
    }
    if (cp) {                                   /* title, then "artist" after it in the dim colour */
        float tw = text_w(F_SEMI, 20, t->title[0] ? t->title : "Untitled"), mw = SCREEN_W - 330;
        text_fit(F_SEMI, 20, tx, y0 + 2, mw, TEXT, t->title[0] ? t->title : "Untitled");
        if (t->artist[0] && tw + 40 < mw) text_fit(F_SEMI, 15, tx + tw + 10, y0 + 6, mw - tw - 10, DIM, t->artist);
    } else {
        text_fit(F_SEMI, 24, tx, y0 + 4, SCREEN_W - 370, TEXT, t->title[0] ? t->title : "Untitled");
        text_fit(F_SEMI, 17, tx, y0 + 32, SCREEN_W - 370, DIM, t->artist[0] ? t->artist : "");
    }

    /* pills */
    float px = tx; float py = y0 + (cp ? 32 : 54);
    int an = atomic_load(&((Track *)t)->analysed);
    int st = atomic_load(&((Track *)t)->decode_state);
    const Deck *other = &g_eng.deck[!d->id];
    if (g_eng.pfl[d->id]) px += pill(px, py, "HP CUE", LOOPC, BG);
    if (d->play_wait) px += pill(px, py, "WAIT BEAT", (SDL_GetTicks() / 150) & 1 ? dc : LINE, (SDL_GetTicks() / 150) & 1 ? BG : TEXT);
    if (d->sync) px += pill(px, py, "SYNC", dc, BG);
    else if (other->sync && deck_has_grid(d)) px += pill(px, py, "MASTER", LINE, TEXT);
    if (d->keylock) px += pill(px, py, "MT", MTC, TEXT);
    if (d->hpf_lock) { snprintf(b, sizeof b, "HPF %d", (int)g_eng.hpf_hz); px += pill(px, py, b, HPFC, BG); }
    if (g_ui.fx_lock[d->id][0]) px += pill(px, py, "UP LOCK", LOOPC, BG);
    if (g_ui.fx_lock[d->id][1]) px += pill(px, py, "DN LOCK", LOOPC, BG);
    if (d->loop_on) {
        if (d->loop_beats < 1) snprintf(b, sizeof b, "LOOP 1/%g", 1 / d->loop_beats);
        else snprintf(b, sizeof b, "LOOP %g", d->loop_beats);
        px += pill(px, py, b, LOOPC, BG);
    }
    { char kb[48]; key_label(t->key, t->key_det, kb, sizeof kb); if (kb[0]) px += pill(px, py, kb, LINE, TEXT); }
    {   /* stems: on, loading, or why not */
        int ss = atomic_load(&((Track *)t)->stem_state);
        if (ss == STEMS_ON) px += pill(px, py, "STEMS", LOOPC, BG);
        else if (ss == STEMS_LOADING) px += pill(px, py, "STEMS...", LINE, LOOPC);
        else if (ss == STEMS_NO_MEMORY) px += pill(px, py, "STEMS: NO MEMORY", MTC, TEXT);
        else if (ss == STEMS_NO_MATCH) px += pill(px, py, "STEMS DON'T MATCH", MTC, TEXT);
    }
    if (st == 0) px += pill(px, py, "LOADING", LINE, DIM);
    else if (an == 0) px += pill(px, py, "ANALYSING", LINE, DIM);
    else if (an < 0) px += pill(px, py, "NO GRID", LINE, DIM);
    if (st < 0) px += pill(px, py, "LOAD FAILED", MTC, TEXT);

    /* time */
    double len = deck_length(d), pos = g_disp[d->id];
    if (cp) {
        int rx = SCREEN_W - 128;
        if (st == 0) { snprintf(b, sizeof b, "%02d:%02d", (int)(len / 60), (int)len % 60); text_r(F_BOLD, 20, rx, y0 + 4, DIM, b); text_r(F_SEMI, 13, rx, y0 + 30, DIM, "DECODED"); }
        else {
            fmt_time(b, sizeof b, len - pos, 1);
            int warn = len - pos < 30 && d->playing && ((SDL_GetTicks() / 400) & 1);
            text_r(F_BOLD, 20, rx, y0 + 4, warn ? BARC : TEXT, b);
            fmt_time(b, sizeof b, pos, 0);
            text_r(F_SEMI, 13, rx, y0 + 30, DIM, b);
        }
        double bpm = deck_bpm(d);
        if (bpm > 0) snprintf(b, sizeof b, "%.2f", bpm); else snprintf(b, sizeof b, "--.--");
        text_r(F_BOLD, 26, SCREEN_W - 8, y0 + 0, bpm > 0 ? TEXT : FAINT, b);
        snprintf(b, sizeof b, "%+.2f%%", d->tempo * 100);
        text_r(F_SEMI, 15, SCREEN_W - 8, y0 + 32, fabs(d->tempo) < 0.00005 ? DIM : TEXT, b);
        snprintf(b, sizeof b, "\xC2\xB1%.0f", d->range * 100);
        text_r(F_SEMI, 13, SCREEN_W - 8 - text_w(F_SEMI, 15, "+0.00%") - 6, y0 + 34, FAINT, b);
        return;
    }
    if (st == 0) {
        snprintf(b, sizeof b, "%02d:%02d", (int)(len / 60), (int)len % 60);
        text_r(F_SEMI, 15, SCREEN_W - 164, y0 + 10, DIM, "DECODED");
        text_r(F_BOLD, 24, SCREEN_W - 164, y0 + 28, DIM, b);
    } else {
        fmt_time(b, sizeof b, len - pos, 1);
        int warn = len - pos < 30 && d->playing && ((SDL_GetTicks() / 400) & 1);
        text_r(F_BOLD, 24, SCREEN_W - 164, y0 + 6, warn ? BARC : TEXT, b);
        fmt_time(b, sizeof b, pos, 0);
        text_r(F_SEMI, 15, SCREEN_W - 164, y0 + 36, DIM, b);
    }

    /* tempo block */
    double bpm = deck_bpm(d);
    if (bpm > 0) snprintf(b, sizeof b, "%.2f", bpm); else snprintf(b, sizeof b, "--.--");
    text_r(F_BOLD, 30, SCREEN_W - 8, y0 + 2, bpm > 0 ? TEXT : FAINT, b);
    snprintf(b, sizeof b, "%+.2f%%", d->tempo * 100);
    text_r(F_SEMI, 17, SCREEN_W - 8, y0 + 38, fabs(d->tempo) < 0.00005 ? DIM : TEXT, b);
    snprintf(b, sizeof b, "\xC2\xB1%.0f", d->range * 100);
    text_r(F_SEMI, 13, SCREEN_W - 8 - text_w(F_SEMI, 17, "+0.00%") - 8, y0 + 41, FAINT, b);
    text_r(F_SEMI, 13, SCREEN_W - 8, y0 + 56, FAINT, "BPM");
}

/* Whole-track overview strip (704 x 32 at x 8), cached in a texture.
 * Returns the track length it is scaled to, 0 if nothing to show. */
static void draw_cue_regions(const CueBank *, double, int);
static double overview_strip(int slot, const Track *t, double len, int y0) {
    const int x0 = 8, h = 32, half = h / 2, cy = y0 + half;
    col(BG); fill(0, y0, SCREEN_W, h);
    /* Scale to the whole track as soon as it is known: a cached waveform is
     * complete before decoding is, so use whichever is longer. */
    if (t) {
        double wl = atomic_load(&((Track *)t)->wave_cols) / WAVE_CPS;
        if (atomic_load(&((Track *)t)->analysed) != 0 && wl > len) len = wl;
    }
    col(LINE); SDL_RenderDrawLine(R, x0, cy, x0 + OVW - 1, cy);
    if (!t || len <= 0) return 0;
    /* rebuild the cached picture when the data, length or skin changed;
     * while a track is still streaming in, at most 5 times a second */
    OvTex *ot = &g_ovt[slot];
    int cols = atomic_load_explicit(&((Track *)t)->wave_cols, memory_order_acquire), key = (int)(len * 4);
    Uint32 now = SDL_GetTicks();
    int changed = ot->t != t || ot->gen != g_skin_gen || ot->cols != cols || ot->key != key;
    if (changed && (ot->t != t || ot->gen != g_skin_gen || now - ot->at > 200)) {
        /* Bin directly into the current renderer's texture. Reusing peaks
         * computed at the old width shifts every transient after a resize. */
        double per = len * WAVE_CPS / OVW;
        for (int x=0; x<OVW; x++) {
            int first=(int)(x*per), end=(int)((x+1)*per);
            if (end<=first) end=first+1;
            uint8_t peak[NBANDS]={0};
            for (int c=first; c<end && c<cols; c++)
                for (int b=0; b<NBANDS; b++)
                    if (t->wave[c*NBANDS+b]>peak[b]) peak[b]=t->wave[c*NBANDS+b];
            wave_column(ot->px+x,OVW,h,half,half-1,peak,t->wave_gain);
        }
        if (ot->tex) SDL_UpdateTexture(ot->tex, NULL, ot->px, OVW * 4);
        ot->t = t; ot->gen = g_skin_gen; ot->cols = cols; ot->key = key; ot->at = now;
    }
    SDL_Rect dst = { x0, y0, OVW, h };
    if (ot->tex) SDL_RenderCopy(R, ot->tex, NULL, &dst);
    /* Hotcue regions are drawn over the cached waveform so their theme colors
     * remain visible without rebuilding the expensive overview texture. */
    if (slot < 2) draw_cue_regions(remote_library_client()?&remote_decks[assigned_deck_b()].cues:&g_eng.deck[slot].cues, len, y0);
    return len;
}

static Col hotcue_color(int slot) {
    const Col c[] = { DECKC[0], DECKC[1], LOOPC, BARC, GOOD, MTC, HPFC, W_HIGH };
    return c[slot & 7];
}

static void draw_cue_regions(const CueBank *c, double len, int y0) {
    if (!c || len <= 0) return;
    double p[8]; int n = 0;
    for (int i = 0; i < 8; i++) if (c->mask & (1u << i) && c->hot[i] >= 0 && c->hot[i] < len) p[n++] = c->hot[i];
    for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) if (p[j] < p[i]) { double q = p[i]; p[i] = p[j]; p[j] = q; }
    for (int i = 0; i < 8; i++) if (c->mask & (1u << i) && c->hot[i] >= 0 && c->hot[i] < len) {
        double end = len;
        for (int j = 0; j < n; j++) if (p[j] > c->hot[i]) { end = p[j]; break; }
        int x0 = 8 + (int)(c->hot[i] / len * OVW), x1 = 8 + (int)(end / len * OVW);
        Col hc = hotcue_color(i); hc.a = 72;
        if (x1 > x0) { col(hc); fill(x0, y0 + 2, x1 - x0, 22); }
        col(hotcue_color(i)); fill(x0 - 1, y0, 3, 28);
    }
}

static void draw_overview(const Deck *d, int y0) {
    const int x0 = 8, h = 32;
    const Track *t = d->track;
    double len = overview_strip(d->id, t, deck_length(d), y0);
    if (len <= 0) return;
    double pos = g_disp[d->id];
    int play_x = (int)fmin(OVW-1, fmax(0,pos / len * OVW));
    /* played part dimmed */
    cola(BG, 150); fill(x0, y0, play_x, h);
    /* minute ticks */
    cola(FAINT, 200);
    for (int m = 1; m * 60 < len; m++) { int x = x0 + (int)(m * 60 / len * OVW); vline(x, y0 + h - 4, y0 + h - 1); }
    /* loop, cue, playhead */
    if (d->loop_on) {
        int a = x0 + (int)(d->loop_start / t->rate / len * OVW), b = x0 + (int)(d->loop_end / t->rate / len * OVW);
        cola(LOOPC, 90); fill(a, y0, b - a + 1, h);
    }
    int cx = x0 + (int)(d->cue / t->rate / len * OVW);
    tri(cx - 4, y0, cx + 4, y0, cx, y0 + 6, CUEC);
    col(TEXT); fill(x0 + play_x - 1, y0, 2, h);
}

static void draw_wave(const Deck *d, int y0, int h) {
    const int cx = SCREEN_W / 2, cy = y0 + h / 2;
    const Track *t = d->track;
    if (!t) { col(BG); fill(0, y0, SCREEN_W, h); col(LINE); SDL_RenderDrawLine(R, 0, cy, SCREEN_W, cy); }
    int display_id = layout_single_multiplayer() ? assigned_deck_b() : d->id;
    Col dc = DECKC[display_id];
    char L[2] = { (char)('A' + display_id), 0 };
    if (!t) { text(F_BOLD, 20, 8, y0 + 4, FAINT, L); return; }

    if (fabsf(lum(dc)-lum(BG))<.24f) dc=mixc(dc,lum(BG)<.5f?WHITE_:BLACK_,.6f);
    double pos = g_disp[d->id];
    double speed = deck_view_speed(d);
    double spp = g_ui.zoom / SCREEN_W * speed;         /* source seconds per screen pixel */
    double pps = SCREEN_W / g_ui.zoom / speed;         /* screen pixels per source second */
    /* a stem deck: lanes (Settings > Layout), once the stems' levels are in */
    int lanes = -1;
    if (g_set.lay_lanes && t->stem && t->swave && atomic_load(&((Track *)t)->stem_state) >= STEMS_ON) {
        lanes = 0;
        for (int st = 0; st < NSTEMS; st++) if (d->stem_mute[st] || !(t->stem_mask >> st & 1)) lanes |= 1 << st;
    }
    ring_draw(&g_wr[d->id], t, pos, g_ui.zoom, speed, y0, lanes);

    /* beat grid */
    if (deck_has_grid(d)) {
        double per = 60.0 / t->bpm, fb = t->first_beat;
        double tl = pos - cx * spp, tr = pos + (SCREEN_W - cx) * spp;
        long k0 = (long)ceil((tl - fb) / per), k1 = (long)floor((tr - fb) / per);
        for (long k = k0; k <= k1; k++) {
            double bt = fb + k * per;
            if (bt < 0) continue;
            float x = (float)(cx + (bt - pos) * pps);
            int bar = (k % 4 + 4) % 4 == 0;
            if (bar) {
                col(BARC);
                SDL_FRect m1 = { x - 1, (float)y0, 2, 7 }, m2 = { x - 1, (float)(y0 + h - 7), 2, 7 };
                SDL_RenderFillRectF(R, &m1); SDL_RenderFillRectF(R, &m2);
                cola(BARC, 110); SDL_FRect l = { x - 0.5f, (float)(y0 + 7), 1, (float)(h - 14) }; SDL_RenderFillRectF(R, &l);
            } else {
                /* Keep individual beat lines opaque: the handheld GLES
                 * renderer loses the low-alpha line against bright peaks. */
                col(LINE); SDL_FRect l = { x - 0.5f, (float)y0, 1, (float)h }; SDL_RenderFillRectF(R, &l);
            }
        }
    }
    /* loop region */
    if (d->loop_on) {
        int a = cx + (int)lround((d->loop_start / t->rate - pos) * pps);
        int b = cx + (int)lround((d->loop_end / t->rate - pos) * pps);
        cola(LOOPC, 55); fill(a, y0, b - a, h);
        col(LOOPC); fill(a - 1, y0, 2, h); fill(b - 1, y0, 2, h);
    }
    /* cue */
    int qx = cx + (int)lround((d->cue / t->rate - pos) * pps);
    if (qx > -8 && qx < SCREEN_W + 8) {
        col(CUEC); vline(qx, y0, y0 + h);
        tri(qx - 6, y0, qx + 6, y0, qx, y0 + 9, CUEC);
    }
    /* playhead */
    col(lum(BG)<.5f?WHITE_:BLACK_); fill(cx - 1, y0, 2, h);
    tri(cx - 7, y0, cx + 7, y0, cx, y0 + 8, dc);
    tri(cx - 7, y0 + h, cx + 7, y0 + h, cx, y0 + h - 8, dc);
    /* deck letter */
    col(dc); fill(0, y0, 4, h);
    text(F_BOLD, 20, 10, y0 + 4, dc, L);
    if (lanes >= 0 && h / NSTEMS >= 18)                 /* lane names on a dark chip, right of the deck letter */
        for (int st = 0; st < NSTEMS; st++) {
            int ly = y0 + h * st / NSTEMS + (h / NSTEMS - 15) / 2;
            int m = lanes >> st & 1;
            cola(BG, 190); fill(30, ly - 1, 34, 17);
            text(F_BOLD, 13, 34, ly, m ? (d->stem_mute[st] ? MTC : FAINT) : lane_col(st), STEM_SHORT[st]);
        }
    if (!d->playing && d->cue_preview == 0 && d->track) {
        float a = fabsf(d->jog);
        if (a > 0.1f) text(F_SEMI, 13, 10, y0 + h - 20, DIM, a > 0.7f ? "SEARCH >>" : "SCRUB");
    }
}

static void draw_phase(int y0) {
    const int h = 26;
    surface(0, y0, SCREEN_W, h);
    for (int k = 0; k < 2; k++) {
        const Deck *d = &g_eng.deck[k];
        int side = k ^ assigned_deck_b();
        int x0 = side == 0 ? 10 : SCREEN_W - 10 - 4 * 40;
        int lit = -1;
        if (deck_has_grid(d)) {
            double ph = deck_beat_phase(d);
            lit = ((int)floor(ph) % 4 + 4) % 4;
        }
        for (int i = 0; i < 4; i++) {
            Col c = i == lit ? (i == 0 ? BARC : DECKC[k]) : LINE;
            if (i == lit && !d->playing) c.a = 140;
            col(c); fill(x0 + i * 40, y0 + 7, 36, 12);
        }
    }
    if (layout_single_deck()) {
        const Deck *local=&g_eng.deck[0];
        char status[64];
        if (link_connected() && g_eng.peer_bpm>0) {
            double beat=g_eng.peer_phase;
            if (g_eng.peer_playing) beat+=(now_seconds()-g_eng.peer_time)*g_eng.peer_bpm/60;
            double err=beat-deck_beat_phase(local);
            err-=floor(err+.5);
            if (link_external()) snprintf(status,sizeof status,"LINK   %.2f BPM    %+.0f ms",g_eng.peer_bpm,err*60000/g_eng.peer_bpm);
            else snprintf(status,sizeof status,"MASTER %c   %.2f BPM   %+.0f ms",
                          'A'+(link_master()?g_set.role:!g_set.role),
                          link_master()?deck_bpm(local):g_eng.peer_bpm,err*60000/g_eng.peer_bpm);
        } else if (layout_single_multiplayer() && peer_guide.valid) snprintf(status,sizeof status,"WAVEFORM PREVIEW");
        else snprintf(status,sizeof status,"%s",link_connected()?"CONNECTED":link_active()?"SEARCHING":layout_single_multiplayer()?"OFFLINE":"BEAT");
        text_c(F_BOLD,15,SCREEN_W/2,y0+4,link_connected()?GOOD:DIM,status);
        return;
    }
    /* phase offset of B against A */
    const Deck *a = &g_eng.deck[0], *b = &g_eng.deck[1];
    int mx0 = 190, mw = SCREEN_W - 380, mcx = mx0 + mw / 2, my = y0 + 13;
    col(LINE); SDL_RenderDrawLine(R, mx0, my, mx0 + mw, my);
    col(FAINT); vline(mcx, y0 + 4, y0 + h - 4);
    if (deck_has_grid(a) && deck_has_grid(b) && a->playing && b->playing) {
        double e = deck_beat_phase(b) - deck_beat_phase(a);
        e -= floor(e + 0.5);
        int x = mcx + (int)(e * 2 * (mw / 2));
        Col c = fabs(e) < 0.02 ? GOOD : (fabs(e) < 0.08 ? LOOPC : BARC);
        col(c); fill(x - 4, y0 + 5, 8, h - 10);
        char t[32];
        double ms = e * 60000.0 / deck_bpm(a);
        if (fabs(e) < 0.02) snprintf(t, sizeof t, "IN PHASE");
        else snprintf(t, sizeof t, "B %+.0f ms", ms);
        text_c(F_SEMI, 13, mcx, y0 + 6, fabs(e) < 0.02 ? GOOD : DIM, t);
    } else {
        text_c(F_SEMI, 13, mcx, y0 + 6, FAINT, "PHASE");
    }
}

/* one effect at depth a, e.g. "HPF 1.2k", "ECHO 1/4"; 0 if it makes no sound */
static int fx_one(char *b, size_t n, int t, float a) {
    if (t == FX_OFF) { snprintf(b, n, "FX OFF"); return 0; }
    if (t == FX_LPF || t == FX_HPF) {
        if (a > 0.97f) { snprintf(b, n, "%s CUT", FX_SHORT[t]); return 1; }
        float cut = fx_filter_hz(t, a);
        if (cut >= 1000) snprintf(b, n, "%s %.1fk", FX_SHORT[t], cut / 1000); else snprintf(b, n, "%s %.0f", FX_SHORT[t], cut);
    } else if (t == FX_ROLL || t == FX_GATE || t == FX_ECHO) {
        float dv = fx_division(a);
        snprintf(b, n, "%s 1/%d", FX_SHORT[t], (int)lroundf(1.f / dv));
    } else snprintf(b, n, "%s %d%%", FX_SHORT[t], (int)lroundf(a * 100));
    return 1;
}

/* "UP HPF  DN LPF" at rest; the live effect(s) and depth while in use --
 * both when the up and down effects are on together (one of them locked) */
static int fx_label(char *b, size_t n, int k, const float *amt) {
    int up = g_eng.fx_type[k][0], dn = g_eng.fx_type[k][1];
    int on0 = amt[0] >= 0.05f, on1 = amt[1] >= 0.05f;
    if (!on0 && !on1) { snprintf(b, n, "UP %s  DN %s", FX_SHORT[up], FX_SHORT[dn]); return 0; }
    char b0[40] = "", b1[40] = "";
    int l0 = on0 ? fx_one(b0, sizeof b0, up, amt[0]) : 0, l1 = on1 ? fx_one(b1, sizeof b1, dn, amt[1]) : 0;
    if (on0 && on1) snprintf(b, n, "%s + %s", b0, b1); else snprintf(b, n, "%s", on0 ? b0 : b1);
    return l0 || l1;
}

/* EQ indicator, centre-zero like the knob it shows: the white tick is 0 dB,
 * up = boost (to +6 dB at the top), down = cut, red cap + label = killed */
static void eq_bar(int x, int y, int w, int h, float knob, int killed, Col c, const char *lab) {
    col(BG); fill(x, y, w, h); col(LINE); frame(x, y, w, h);
    int mid = y + h / 2;
    int kill = killed || knob <= 0.002f;
    if (!kill) {
        float t = (knob - 0.5f) / 0.5f;                     /* -1 .. 1 */
        int len = (int)(fabsf(t) * (h / 2 - 2) + 0.5f);
        if (len > 0) { col(c); if (t > 0) fill(x + 2, mid - len, w - 4, len + 1); else fill(x + 2, mid, w - 4, len + 1); }
    } else { col(BARC); fill(x + 2, y + h - 6, w - 4, 4); }
    col(TEXT); fill(x - 2, mid, w + 4, 1);                  /* 0 dB tick */
    text_c(F_BOLD, 13, x + w / 2.f, y + h + 1, kill ? BARC : DIM, lab);
}

/* stem fader: the stem's level from the bottom (full = as split), in its
 * lane colour; muted: a red cap, red label, the level greyed */
static void stem_bar(int x, int y, int w, int h, float vol, int muted, Col c, const char *lab) {
    col(BG); fill(x, y, w, h); col(LINE); frame(x, y, w, h);
    int len = (int)(vol * (h - 4) + 0.5f);
    if (len > 0) { if (muted) cola(FAINT, 120); else col(c); fill(x + 2, y + h - 2 - len, w - 4, len); }
    if (muted) { col(BARC); fill(x + 2, y + 2, w - 4, 4); }
    text_c(F_BOLD, 13, x + w / 2.f, y + h + 1, muted ? BARC : DIM, lab);
}

/* GAIN meter, centre-zero like the EQ: the bar is the total input gain
 * (auto + GAIN knob, full scale +-12 dB, clamped), the white tick on it the
 * auto part alone, so a knob move shows as the gap between the two. Label
 * turns the deck colour while the knob is off 0 dB, grey "AUTO" when off. */
static void gain_bar(int x, int y, int w, int h, float total, float aut, int on, float trim, Col c) {
    col(BG); fill(x, y, w, h); col(LINE); frame(x, y, w, h);
    int mid = y + h / 2, half = h / 2 - 2;
    float t = total / 12.f; if (t > 1) t = 1; if (t < -1) t = -1;
    int len = (int)(fabsf(t) * half + 0.5f);
    if (len > 0) { cola(c, 150); if (t > 0) fill(x + 2, mid - len, w - 4, len + 1); else fill(x + 2, mid, w - 4, len + 1); }
    col(TEXT); fill(x - 2, mid, w + 4, 1);                  /* 0 dB */
    if (on) {
        float u = aut / 12.f; if (u > 1) u = 1; if (u < -1) u = -1;
        int ay = mid - (int)(u * half + (u > 0 ? 0.5f : -0.5f));
        col(TEXT); fill(x + 1, ay - 1, w - 2, 2);
    }
    int knob = fabsf(trim) >= 0.5f;
    text_c(F_BOLD, 13, x + w / 2.f, y + h + 1, knob ? c : DIM, "GAIN");
}

static void draw_mixer(int y0) {
    const int h = MIX_H, cp = g_compact;
    surface(0, y0, SCREEN_W, h);
    col(LINE); SDL_RenderDrawLine(R, 0, y0, SCREEN_W, y0);
    char b[48];
    /* a stem deck shows four stem faders where the EQ was (Settings > Layout):
     * its labels move out by one fader and the crossfader gets shorter */
    int stemv[2], any_stem = 0;
    for (int k = 0; k < 2; k++) { stemv[k] = g_set.lay_stem_faders && deck_stem_mode(k); any_stem |= stemv[k]; }
    for (int k = 0; k < 2; k++) {
        const Deck *d = &g_eng.deck[k];
        Col dc = DECKC[k];
        int left = k == 0;
        /* from the screen edge inwards: VOL, level meter, GAIN, HI MID LOW (or the stems), labels */
        const int o_fx = 12, o_vx = 32, o_gn = 48, o_eq = 74, o_lab = stemv[k] ? 162 : 140;
        int fx = left ? o_fx : SCREEN_W - o_fx - 14;
        int vx = left ? o_vx : SCREEN_W - o_vx - 6;
        int ty = y0 + (cp ? 6 : 8), th = cp ? 62 : 82, lr = cp ? 16 : 22, lf = cp ? 13 : 15;
        col(BG); fill(fx, ty, 14, th); col(LINE); frame(fx, ty, 14, th);
        int fh = (int)(d->volume * (th - 4));
        col(dc); fill(fx + 2, ty + th - 2 - fh, 10, fh);
        text_c(F_BOLD, 13, fx + 7.f, ty + th + 1, DIM, "VOL");
        {
            int gx = left ? o_gn : SCREEN_W - o_gn - 12;
            gain_bar(gx, ty, 12, th, d->gain_ui, d->ag_ui, g_eng.ag_on && d->track && atomic_load(&d->track->loud_ok) == 1, d->trim_db, dc);
        }
        static const char *BL[3] = { "HI", "MID", "LOW" };
        if (stemv[k]) {                                     /* same VOC-DRM-BAS-INS order on both sides */
            for (int st = 0; st < NSTEMS; st++) {
                int slot = left ? st : NSTEMS - 1 - st;
                int ex = left ? o_eq + slot * 22 : SCREEN_W - o_eq - slot * 22 - 12;
                int has = d->track && (d->track->stem_mask >> st & 1);
                stem_bar(ex, ty, 12, th, has ? d->stem_vol[st] : 0, d->stem_mute[st], lane_col(st), STEM_SHORT[st]);
            }
        } else if (g_set.lay_eq)
        for (int bnd = 0; bnd < 3; bnd++) {                 /* same HI-MID-LOW order on both sides */
            int slot = left ? bnd : 2 - bnd;
            int ex = left ? o_eq + slot * 22 : SCREEN_W - o_eq - slot * 22 - 12;
            eq_bar(ex, ty, 12, th, d->eq[bnd], d->eq_kill[bnd], dc, BL[bnd]);
        }
        /* vu, decays in the UI */
        float v = g_ui.vu[k];
        float db = v > 1e-5f ? 20 * log10f(v) : -60;
        float lvl = (db + 48) / 48; if (lvl < 0) lvl = 0; if (lvl > 1) lvl = 1;
        col(BG); fill(vx, ty, 6, th);
        int segs = 16;
        for (int s = 0; s < segs; s++) {
            float on = (float)(s + 1) / segs <= lvl;
            Col c = s >= segs - 2 ? BARC : s >= segs - 5 ? LOOPC : GOOD;
            cola(c, on ? 255 : 40);
            fill(vx, ty + th - (s + 1) * (th / segs), 6, th / segs - 1);
        }
        /* labels */
        int lx = left ? o_lab : SCREEN_W - o_lab;
        snprintf(b, sizeof b, "CH %c  %d%%", 'A' + k, (int)lroundf(d->volume * 100));
        if (left) text(F_SEMI, lf, lx, ty, dc, b); else text_r(F_SEMI, lf, lx, ty, dc, b);
        int live = fx_label(b, sizeof b, k, d->fx_amt);
        Col fc = live ? TEXT : FAINT;
        if (d->hpf_lock) {
            char hb[24]; snprintf(hb, sizeof hb, "  +HPF %d", (int)g_eng.hpf_hz);
            if (d->fx_amt[0] < 0.05f && d->fx_amt[1] < 0.05f) snprintf(b, sizeof b, "HPF LOCK %d", (int)g_eng.hpf_hz);
            else strncat(b, hb, sizeof b - strlen(b) - 1);
            fc = HPFC;
        }
        if (left) text(F_SEMI, lf, lx, ty + lr, fc, b); else text_r(F_SEMI, lf, lx, ty + lr, fc, b);
        snprintf(b, sizeof b, "LOOP %s%g", d->loop_beats < 1 ? "1/" : "", d->loop_beats < 1 ? 1 / d->loop_beats : d->loop_beats);
        if (left) text(F_SEMI, lf, lx, ty + 2 * lr, d->loop_on ? LOOPC : FAINT, b); else text_r(F_SEMI, lf, lx, ty + 2 * lr, d->loop_on ? LOOPC : FAINT, b);
        snprintf(b, sizeof b, "KEY LOCK %s", d->keylock ? "ON" : "OFF");
        if (left) text(F_SEMI, lf, lx, ty + 3 * lr, d->keylock ? MTC : FAINT, b); else text_r(F_SEMI, lf, lx, ty + 3 * lr, d->keylock ? MTC : FAINT, b);
    }
    /* crossfader */
    int xw = SCREEN_W - (any_stem ? 580 : 500), xx = (SCREEN_W - xw) / 2, xy = y0 + (cp ? 46 : 64);
    snprintf(b, sizeof b, "CROSSFADER \xC2\xB7 %s", XCURVE_NAMES[g_eng.xcurve]);
    text_c(F_SEMI, 13, SCREEN_W / 2, y0 + (cp ? 4 : 8), FAINT, b);
    snprintf(b, sizeof b, "QUANTIZE %s", g_eng.quantize ? "ON" : "OFF");
    text_c(F_SEMI, 13, SCREEN_W / 2, y0 + (cp ? 18 : 26), g_eng.quantize ? DIM : FAINT, b);
    col(BG); fill(xx, xy - 3, xw, 6);
    col(FAINT); vline(xx + xw / 2, xy - 8, xy + 8);
    text(F_BOLD, 17, xx - 18, xy - 11, DECKC[0], "A");
    text(F_BOLD, 17, xx + xw + 8, xy - 11, DECKC[1], "B");
    int kx = xx + (int)(g_eng.xfade * xw);
    col(TEXT); fill(kx - 9, xy - 16, 18, 32);
    col(BG); fill(kx - 1, xy - 12, 2, 24);
    /* master gain: manual + auto */
    {
        float tot = g_eng.master_db + g_eng.mg_auto;
        if (g_eng.mg_on) snprintf(b, sizeof b, "MASTER %+.1f dB  \xC2\xB7  AUTO %+.1f", tot, g_eng.mg_auto);
        else snprintf(b, sizeof b, "MASTER %+.1f dB", tot);
        text_c(F_SEMI, 13, SCREEN_W / 2, y0 + (cp ? 68 : 84), fabsf(g_eng.master_db) >= 0.5f ? TEXT : FAINT, b);
    }
    /* load / diagnostics */
    if (g_set.show_stats) {
        snprintf(b, sizeof b, "DSP %d%%  %d Hz  %.0f fps", (int)(g_eng.cb_load * 100), g_eng.rate, g_ui.fps);
        text_c(F_SEMI, 13, SCREEN_W / 2, y0 + h - 15, FAINT, b);
    }
}

/* ---- hint bar -------------------------------------------------------------------
 * Two lines at the bottom of every screen. On the deck screen they are built
 * from the live button mapping (both layers), so they follow any remap. Labels
 * are the gamepad buttons, or the keyboard keys when the keyboard was used
 * last (g_ui.kb_hints). Menu templates refer to actions by their legacy
 * button slots, resolved in the context and layer that dispatches them. */
static const char *const KB_KEY[B_COUNT] = {
    [B_A] = "L", [B_B] = "K", [B_X] = "S", [B_Y] = "A", [B_L1] = "Q", [B_R1] = "O",
    [B_L2] = "W", [B_R2] = "P", [B_SELECT] = "SHIFT", [B_START] = "ENTER", [B_L3] = "Z",
    [B_R3] = "M", [B_UP] = "UP", [B_DOWN] = "DOWN", [B_LEFT] = "LEFT", [B_RIGHT] = "RIGHT",
};
static const int KB_CODE[B_COUNT] = {
    [B_A] = SDLK_l, [B_B] = SDLK_k, [B_X] = SDLK_s, [B_Y] = SDLK_a,
    [B_L1] = SDLK_q, [B_R1] = SDLK_o, [B_L2] = SDLK_w, [B_R2] = SDLK_p,
    [B_SELECT] = SDLK_LSHIFT, [B_START] = SDLK_RETURN, [B_L3] = SDLK_z,
    [B_R3] = SDLK_m, [B_UP] = SDLK_UP, [B_DOWN] = SDLK_DOWN,
    [B_LEFT] = SDLK_LEFT, [B_RIGHT] = SDLK_RIGHT,
};
static const char *btn_label(int b) { return g_ui.kb_hints ? KB_KEY[b] : BNAME[b]; }
static int slot_code(int b) { return g_ui.kb_hints ? KB_CODE[b] : b; }
static const char *code_label(int keyboard, int code) {
    if (keyboard) for (int b = 0; b < B_COUNT; b++) if (KB_CODE[b] == code) return KB_KEY[b];
    if (!keyboard) return input_label(0, code);
    /* SDL_GetKeyName may reuse a small buffer for printable keys. Preserve
     * each result when a hint formats several names in one expression. */
    static char labels[16][64];
    static unsigned at;
    char *label = labels[at++ % (sizeof labels / sizeof labels[0])];
    snprintf(label, sizeof labels[0], "%s", input_label(1, code));
    return label;
}
static const char *action_label(int context, int action, int b) {
    int l, c;
    if (!input_binding(context, action, g_ui.kb_hints, &l, &c)) {
        /* In hold mode SELECT's standalone release is a separate gesture. */
        if (g_single_stick && g_access_layer_mode == ACCESS_LAYER_HOLD && (action == IA_FOCUS || action == IA_SCRUB) &&
            input_binding(context, IA_SELECT_LAYER, g_ui.kb_hints, &l, &c)) return code_label(g_ui.kb_hints, c);
        return "--";
    }
    return b >= 0 && c == slot_code(b) ? btn_label(b) : code_label(g_ui.kb_hints, c);
}
static const char *hint_slot_label(int context, int layer, int b, char *out, size_t n) {
    int l, c;
    if (!input_binding(context, IA_UI(layer, b), g_ui.kb_hints, &l, &c)) return "--";
    const char *key = code_label(g_ui.kb_hints, c);
    if (l == layer || l == LAYER_PLAIN) return key;
    snprintf(out, n, "%s%s", LAYER_PREFIX[l], key);
    return out;
}
static int slot_unchanged(int context, int layer, int b) {
    return input_lookup(context, layer, g_ui.kb_hints, slot_code(b)) == IA_UI(layer, b);
}

/* a pair of buttons, first for deck A / left / up, second for deck B / right / down */
static void pair_label(int b1, int b2, char *o, size_t n) {
    const char *dp = g_ui.kb_hints ? "ARROWS" : "D-PAD";
    if (b1 == slot_code(B_LEFT) && b2 == slot_code(B_RIGHT)) snprintf(o, n, "%s L/R", dp);
    else if (b1 == slot_code(B_UP) && b2 == slot_code(B_DOWN)) snprintf(o, n, "%s U/D", dp);
    else snprintf(o, n, "%s/%s", code_label(g_ui.kb_hints, b1), code_label(g_ui.kb_hints, b2));
}

static void hint_expand(const char *t, char *o, size_t n, int context, int layer) {
    static const struct { const char *tok; int b; } TOK[] = {
        { "@START", B_START }, { "@SEL", B_SELECT }, { "@L1", B_L1 }, { "@L2", B_L2 }, { "@L3", B_L3 },
        { "@R1", B_R1 }, { "@R2", B_R2 }, { "@R3", B_R3 }, { "@UP", B_UP }, { "@DOWN", B_DOWN },
        { "@LEFT", B_LEFT }, { "@RIGHT", B_RIGHT }, { "@A", B_A }, { "@B", B_B }, { "@X", B_X }, { "@Y", B_Y },
    };
    size_t k = 0;
    while (*t && k + 1 < n) {
        if (*t == '[' || *t == ']') {
            if (*t == '[' && g_ui.kb_hints) { while (*t && *t != ']') t++; }
            if (*t) t++;
            continue;
        }
        if (*t == '@') {
            const char *w = NULL; size_t tl = 0; char label[80];
            if (!strncmp(t, "@QUIT", 5)) { w = g_ui.kb_hints ? "SHIFT + ENTER" : "SELECT + START"; tl = 5; }
            else if (!strncmp(t, "@EMERGENCY", 10)) { w = btn_label(B_START); tl = 10; }
            else if (!strncmp(t, "@DPAD", 5)) { w = g_ui.kb_hints ? "ARROWS" : "D-PAD"; tl = 5; }
            else if (!strncmp(t, "@CHOOSE", 7)) {
                if (slot_unchanged(context, LAYER_PLAIN, B_UP) && slot_unchanged(context, LAYER_PLAIN, B_DOWN))
                    w = g_ui.kb_hints ? "ARROWS" : "D-PAD";
                else {
                    snprintf(label, sizeof label, "%s / %s", action_label(context, IA_UI(LAYER_PLAIN, B_UP), B_UP),
                             action_label(context, IA_UI(LAYER_PLAIN, B_DOWN), B_DOWN));
                    w = label;
                }
                tl = 7;
            } else if (!strncmp(t, "@SCRUB", 6)) {
                int a = IA_SCRUB;
                if (g_access_layer_mode == ACCESS_LAYER_HOLD && !input_binding(context, a, g_ui.kb_hints, NULL, NULL))
                    a = IA_SELECT_LAYER;
                w = action_label(context, a, B_SELECT); tl = 6;
            }
            else if (!strncmp(t, "@SELECT", 7) || !strncmp(t, "@SEL", 4)) {
                tl = !strncmp(t, "@SELECT", 7) ? 7 : 4;
                w = action_label(context, IA_SELECT_LAYER, B_SELECT);
            } else if (!strncmp(t, "@SORTUP", 7)) { w = action_label(context, IA_UI(LAYER_SELECT, B_UP), B_UP); tl = 7; }
            else if (!strncmp(t, "@SORTDOWN", 9)) { w = action_label(context, IA_UI(LAYER_SELECT, B_DOWN), B_DOWN); tl = 9; }
            else for (size_t q = 0; q < sizeof TOK / sizeof TOK[0]; q++)
                if (!strncmp(t, TOK[q].tok, strlen(TOK[q].tok))) { w = hint_slot_label(context, layer, TOK[q].b, label, sizeof label); tl = strlen(TOK[q].tok); break; }
            if (w) { while (*w && k + 1 < n) o[k++] = *w++; t += tl; continue; }
        }
        o[k++] = *t++;
    }
    o[k] = 0;
}

/* deck functions (A action; B is the same + offset) with their short names */
static const struct { int a; const char *name; int extra; } HINT_DECK[] = {
    { ACT_A_CUE, "cue", 0 }, { ACT_A_PLAY, "play", 0 }, { ACT_A_SYNC, "sync", 0 }, { ACT_A_LOOP, "loop", 0 },
    { ACT_A_LOOP_X2, "loop x2", 0 }, { ACT_A_LOOP_HALF, "loop \xC3\xB7" "2", 0 }, { ACT_A_KEYLOCK, "key lock", 0 },
    { ACT_A_HPF, "HPF lock", 0 }, { ACT_A_PFL, "phones", 0 }, { ACT_A_KILL_HI, "kill HI", 0 },
    { ACT_A_KILL_MID, "kill MID", 0 }, { ACT_A_KILL_LOW, "kill LOW", 0 }, { ACT_A_EQ_RESET, "EQ flat", 0 },
    { ACT_A_TEMPO0, "tempo 0", 1 }, { ACT_A_JUMP_FWD, "+16", 1 }, { ACT_A_JUMP_BACK, "-16", 1 },
};
/* deck-less functions: pairs share a name, singles carry their own */
static const struct { int a1, a2; const char *pair, *n1, *n2; } HINT_GLOB[] = {
    { ACT_XF_LEFT, ACT_XF_RIGHT, "xfade", "xfade A", "xfade B" },
    { ACT_XF_A, ACT_XF_B, "cut", "cut A", "cut B" },
    { ACT_XF_CENTRE, 0, NULL, "centre", NULL },
    { ACT_ZOOM_IN, ACT_ZOOM_OUT, "zoom", "zoom +", "zoom -" },
    { ACT_QUANTIZE, 0, NULL, "quantize", NULL },
    { IA_JOG_LEFT, IA_JOG_RIGHT, "jog", "jog left", "jog right" },
    { IA_TEMPO_DOWN, IA_TEMPO_UP, "tempo", "tempo -", "tempo +" },
    { IA_VOL_DOWN, IA_VOL_UP, "volume", "volume -", "volume +" },
    { IA_FX_DOWN, IA_FX_UP, "FX", "FX down", "FX up" },
};

static int btn_for(int layer, int act) {           /* first input with this action, -1 none */
    if (act <= 0) return -1;
    for (int b = 0; b < B_COUNT; b++) {
        int c = slot_code(b);
        if (input_lookup(IC_DECK, layer, g_ui.kb_hints, c) == act ||
            (layer == LAYER_PLAIN && act == ACT_BROWSER && input_start_tap(g_ui.kb_hints, c) == act)) return c;
    }
    int l, c;
    if (input_binding(IC_DECK, act, g_ui.kb_hints, &l, &c) && l == layer) return c;
    return -1;
}
static void hcat(char *o, size_t n, const char *sep, const char *item) {
    if (o[0]) strncat(o, sep, n - strlen(o) - 1);
    strncat(o, item, n - strlen(o) - 1);
}

/* the START layer: whatever is on it, deck A's then deck B's, short names */
static const char *start_name(int a) {
    switch (a) {
    case ACT_A_STEM_VOC: case ACT_B_STEM_VOC: return "vocals";
    case ACT_A_STEM_DRM: case ACT_B_STEM_DRM: return "drums";
    case ACT_A_STEM_BAS: case ACT_B_STEM_BAS: return "bass";
    case ACT_A_STEM_INS: case ACT_B_STEM_INS: return "other";
    case ACT_A_STEMS_ALL: case ACT_B_STEMS_ALL: return "all stems";
    }
    return NULL;
}
static const char *deck_layer_label(int layer) {
    return action_label(IC_DECK, layer == LAYER_START ? IA_START_LAYER : IA_SELECT_LAYER,
                        layer == LAYER_START ? B_START : B_SELECT);
}
static void deck_layer_prefix(int layer, char *out, size_t n) {
    const char *name = deck_layer_label(layer);
    if (g_access_layer_mode != ACCESS_LAYER_HOLD) { out[0] = 0; return; }
    if (layer == LAYER_SELECT && !g_ui.kb_hints && !strcmp(name, btn_label(B_SELECT))) name = "SEL";
    snprintf(out, n, "%s+  ", name);
}
static void start_hints(char *l1, char *l2, size_t n) {
    char ga[300] = "", gb[300] = "", go[400] = "", it[120], k[64];
    for (int b = 0; b < B_COUNT + (g_ui.kb_hints ? IA_COUNT : 0); b++) {
        int c, a, l;
        if (b < B_COUNT) { c = slot_code(b); a = input_lookup(IC_DECK, LAYER_START, g_ui.kb_hints, c); }
        else {
            a = b - B_COUNT;
            if (!input_binding(IC_DECK, a, 1, &l, &c) || l != LAYER_START || input_legacy_button(c) >= 0) continue;
        }
        if (!a) continue;
        const char *nm = start_name(a);
        int dk = action_deck(a);
        if (nm && dk >= 0) { snprintf(it, sizeof it, "%s %s", code_label(g_ui.kb_hints, c), nm); hcat(dk ? gb : ga, dk ? sizeof gb : sizeof ga, "  ", it); }
        else { snprintf(it, sizeof it, "%s %s", code_label(g_ui.kb_hints, c), input_action_name(IC_DECK, a)); hcat(go, sizeof go, "   ", it); }
    }
    deck_layer_prefix(LAYER_START, k, sizeof k);
    snprintf(l1, n, "%s%s%s%s%s%s", k, ga[0] ? "A:  " : "", ga, ga[0] && gb[0] ? "      " : "", gb[0] ? "B:  " : "", gb);
    if (go[0]) snprintf(l2, n, "%s%s", k, go);
    else if (g_access_layer_mode == ACCESS_LAYER_HOLD)
        snprintf(l2, n, "stems mute / come back as you press  \xC2\xB7  let %s go to return",
                 !strcmp(deck_layer_label(LAYER_START), btn_label(B_START)) ? "START" : deck_layer_label(LAYER_START));
    else snprintf(l2, n, "Stems mute / come back as you press");
}

static void deck_hints(int layer, char *l1, char *l2, size_t n) {
    if (layer == LAYER_START) { start_hints(l1, l2, n); return; }
    const int off = ACT_B_CUE - ACT_A_CUE, nd = (int)(sizeof HINT_DECK / sizeof HINT_DECK[0]);
    char it[96], ga[300] = "", gb[300] = "";
    l1[0] = l2[0] = 0;
    for (int i = 0; i < nd; i++) {
        int ba = btn_for(layer, HINT_DECK[i].a), bb = btn_for(layer, HINT_DECK[i].a + off);
        if (ba < 0 && bb < 0) continue;
        int pair = layer == 1 || HINT_DECK[i].extra;          /* SELECT layer and extras: "Y/B key lock" */
        if (pair && ba >= 0 && bb >= 0) {
            char pl[40]; pair_label(ba, bb, pl, sizeof pl);
            snprintf(it, sizeof it, "%s %s", pl, HINT_DECK[i].name);
            hcat(HINT_DECK[i].extra ? l2 : l1, n, "   ", it);
        } else if (pair) {
            snprintf(it, sizeof it, "%s %s %s", code_label(g_ui.kb_hints, ba >= 0 ? ba : bb), HINT_DECK[i].name, ba >= 0 ? "A" : "B");
            hcat(HINT_DECK[i].extra ? l2 : l1, n, "   ", it);
        } else {
            if (ba >= 0) { snprintf(it, sizeof it, "%s %s", code_label(g_ui.kb_hints, ba), HINT_DECK[i].name); hcat(ga, sizeof ga, "  ", it); }
            if (bb >= 0) { snprintf(it, sizeof it, "%s %s", code_label(g_ui.kb_hints, bb), HINT_DECK[i].name); hcat(gb, sizeof gb, "  ", it); }
        }
    }
    if (ga[0] || gb[0]) {                                   /* normal layer: "A:  Y cue ...   B:  B cue ..." */
        char d[640];
        snprintf(d, sizeof d, "%s%s%s%s%s", ga[0] ? "A:  " : "", ga, ga[0] && gb[0] ? "      " : "", gb[0] ? "B:  " : "", gb);
        char rest[600]; snprintf(rest, sizeof rest, "%s", l1); snprintf(l1, n, "%s", d);
        if (rest[0]) hcat(l1, n, "   ", rest);
    }
    /* line 2: sticks (gamepad only), deck-less functions, extras, browse */
    char g[600] = "";
    if (!g_ui.kb_hints) {
        const char *s = deck_layer_label(LAYER_SELECT);
        const char *sticks = g_single_stick ? "stick" : "sticks";
        if (layout_single_deck() && !g_single_stick) snprintf(g, sizeof g, "L: jog / FX (+%s lock)   R: tempo / level", s);
        else if (layer) snprintf(g, sizeof g, "%s L/R tempo  U/D volume", sticks);
        else snprintf(g, sizeof g, "%s L/R jog  U/D FX  (+%s: backspin / FX lock)", sticks, s);
    }
    for (size_t i = 0; i < sizeof HINT_GLOB / sizeof HINT_GLOB[0]; i++) {
        int b1 = btn_for(layer, HINT_GLOB[i].a1), b2 = HINT_GLOB[i].a2 ? btn_for(layer, HINT_GLOB[i].a2) : -1;
        if (b1 >= 0 && b2 >= 0) { char pl[40]; pair_label(b1, b2, pl, sizeof pl); snprintf(it, sizeof it, "%s %s", pl, HINT_GLOB[i].pair); hcat(g, sizeof g, "   ", it); }
        else {
            if (b1 >= 0) { snprintf(it, sizeof it, "%s %s", code_label(g_ui.kb_hints, b1), HINT_GLOB[i].n1); hcat(g, sizeof g, "   ", it); }
            if (b2 >= 0) { snprintf(it, sizeof it, "%s %s", code_label(g_ui.kb_hints, b2), HINT_GLOB[i].n2); hcat(g, sizeof g, "   ", it); }
        }
    }
    if (l2[0]) hcat(g, sizeof g, "   ", l2);
    int bb = btn_for(layer, ACT_BROWSER);
    if (bb >= 0) { snprintf(it, sizeof it, "%s browse", code_label(g_ui.kb_hints, bb)); hcat(g, sizeof g, "   ", it); }
    if (!layer) {
        const char *verb = g_access_layer_mode == ACCESS_LAYER_HOLD ? "hold" : "press";
        const char *s = deck_layer_label(LAYER_SELECT), *t = deck_layer_label(LAYER_START);
        if (strcmp(s, "--")) { snprintf(it, sizeof it, "%s %s", verb, s); hcat(g, sizeof g, "   ", it); }
        if (strcmp(t, "--")) { snprintf(it, sizeof it, "%s %s stems", verb, t); hcat(g, sizeof g, "   ", it); }
        if (g_single_stick) {
            const char *f = action_label(IC_DECK, IA_FOCUS, B_SELECT);
            if (strcmp(f, "--")) { snprintf(it, sizeof it, "%s focus", f); hcat(g, sizeof g, "   ", it); }
        }
    }
    char k[64] = "";
    if (layer) deck_layer_prefix(layer, k, sizeof k);
    snprintf(l2, n, "%s%s", k, g);
    if (k[0]) { char t[640]; snprintf(t, sizeof t, "%s%s", k, l1); snprintf(l1, n, "%s", t); }
}

static int settings_hint_context(void) {
    static const int sub[] = { IC_SETTINGS, IC_MAPPING, IC_AUDIO, IC_CREDITS, IC_GAIN, IC_STEMS, IC_LAYOUT, IC_LINK, IC_DVS };
    if (g_ui.sub >= 0 && g_ui.sub < (int)(sizeof sub / sizeof sub[0])) return sub[g_ui.sub];
    return IC_SETTINGS;
}

static void hint_background(int y0) {
    if (g_access_readable) { col(BLACK_); fill(0, y0, SCREEN_W, SCREEN_H - y0); }
    else if (STYLE == STYLE_FLAT) { col(BG); fill(0, y0, SCREEN_W, SCREEN_H - y0); }
    else surface(0, y0, SCREEN_W, SCREEN_H - y0);                 /* glass / a taskbar */
    col(g_access_readable ? WHITE_ : LINE); SDL_RenderDrawLine(R, 0, y0, SCREEN_W, y0);
}

/* Wrap across the two extra rows in large-text mode. Keep ordinary item
 * groups whole; only split on single spaces when a group itself is too long. */
static void hint_wrap(const char *line, char out[2][640]) {
    const int maxw = SCREEN_W - 16;
    snprintf(out[0], sizeof out[0], "%s", line);
    out[1][0] = 0;
    if (text_w(F_SEMI, 20, line) <= maxw) return;
    size_t best = 0, any = 0;
    for (size_t i = 1; out[0][i]; i++) if (out[0][i] == ' ' && out[0][i - 1] != ' ') {
        out[0][i] = 0;
        if (text_w(F_SEMI, 20, out[0]) > maxw) { out[0][i] = ' '; break; }
        out[0][i] = ' ';
        any = i;
        if (out[0][i + 1] == ' ') best = i;
    }
    if (!best) best = any;
    if (best) {
        const char *rest = line + best;
        while (*rest == ' ') rest++;
        snprintf(out[1], sizeof out[1], "%s", rest);
        out[0][best] = 0;
    }
}

static void draw_pane_hints(int y0, int context) {
    hint_background(y0);
    /* The two lines only change with the screen, the SELECT layer, the input
     * device or the mapping: build and measure them only then. */
    int layer = g_ui.select_held ? LAYER_SELECT : g_ui.start_held ? LAYER_START : g_active_layer;
    uint32_t key = 2166136261u;
    uint32_t parts[] = { (uint32_t)context, (uint32_t)layer, (uint32_t)g_ui.kb_hints, (uint32_t)SCREEN_W,
                         input_revision(), (uint32_t)g_single_stick, (uint32_t)g_access_layer_mode,
                         (uint32_t)g_set.single, (uint32_t)remote_library_client() };
    for (size_t i = 0; i < sizeof parts / sizeof parts[0]; i++) { key ^= parts[i]; key *= 16777619u; }
    static uint32_t ckey; static int cfs, cvalid; static float cw[2]; static char l1[640], l2[640];
    static char large[2][2][640];
    if (!cvalid || key != ckey) {
    const char *t1, *t2;
    if (context == IC_EDITOR) {
        if (layer == LAYER_SELECT) {
            t1 = g_access_layer_mode == ACCESS_LAYER_HOLD
               ? "@SEL+  @Y snap to the kicks    @L2 / @R2 BPM \xC3\xB7" "2 / x2    @A round BPM    @UP / @DOWN zoom"
               : "@Y snap to kicks    @L2 / @R2 BPM \xC3\xB7" "2 / x2    @A round BPM    @UP / @DOWN zoom";
            t2 = g_access_layer_mode == ACCESS_LAYER_HOLD
               ? "@SEL+  @B undo all changes    @X back to automatic grid    @EMERGENCY quit"
               : "@B undo all changes    @X back to automatic grid";
        } else {
            t1 = slot_unchanged(context, LAYER_PLAIN, B_LEFT) && slot_unchanged(context, LAYER_PLAIN, B_RIGHT) &&
                 slot_unchanged(context, LAYER_PLAIN, B_UP) && slot_unchanged(context, LAYER_PLAIN, B_DOWN)
               ? "@DPAD L/R move grid  U/D BPM   @Y beat on playhead   @A beat 1 here   @X metronome"
               : "@LEFT/@RIGHT move grid   @UP/@DOWN BPM   @Y beat on playhead   @A beat 1 here   @X metronome";
            t2 = g_single_stick ? "@SCRUB scrub mode   @L1/@R1 1 bar   @L2/@R2 16 bars   @START play   @B back   @SELECT layer"
               : g_access_layer_mode != ACCESS_LAYER_HOLD ? "[sticks scrub   ]@L1/@R1 1 bar   @L2/@R2 16 bars   @START play   @B back   @SELECT layer"
               : "[sticks scrub   ]@L1/@R1 1 bar   @L2/@R2 16 bars   @START play   @B back   hold @SELECT";
        }
    } else if (context == IC_MAPPING) {
        t1 = "@UP/@DOWN choose   @LEFT/@RIGHT context   @A assign   @X MIDI   @Y clear";
        t2 = "@L1/@R1 page   @B back";
    } else if (context == IC_CREDITS) {
        t1 = "@UP / @DOWN scroll";
        t2 = "@B back    @QUIT quit";
    } else if (context == IC_AUDIO || context == IC_GAIN || context == IC_STEMS || context == IC_LAYOUT ||
               context == IC_LINK || context == IC_DVS) {
        t1 = "@UP / @DOWN choose    @LEFT / @RIGHT change (applies at once)";
        t2 = "@B back (saves)    @QUIT quit";
    } else if (context == IC_SETTINGS) {
        t1 = slot_unchanged(context, LAYER_PLAIN, B_UP) && slot_unchanged(context, LAYER_PLAIN, B_DOWN)
           ? "@DPAD @UP / @DOWN choose    @LEFT / @RIGHT change (applies live)"
           : "@UP / @DOWN choose    @LEFT / @RIGHT change (applies live)";
        t2 = "@B or @R2 back to BROWSE (saves)    @QUIT quit";
    } else if (context == IC_BROWSE) {
        if (remote_library_client()) {
            t1 = "@CHOOSE select    @LEFT / @RIGHT folder up / open    @L1 / @R1 page";
            t2 = "@Y / @B load    @X / @A play    @L2 GRID EDITOR    @R2 SETTINGS    @START close";
        } else if (layout_single_deck()) {
            t1 = g_set.single == 1
               ? "@CHOOSE select    @Y load    @B reference    @L1 / @R1 page"
               : "@CHOOSE select    @LEFT / @RIGHT folders    @L1 / @R1 page    @Y / @B load";
            t2 = "@X / @A play    @L2 GRID EDITOR    @R2 SETTINGS    @START close";
        } else {
            t1 = "@CHOOSE[ / L-STICK] select    @LEFT / @RIGHT folder up / open    @L1 / @R1 page    @Y / @B load A / B";
            t2 = g_access_layer_mode == ACCESS_LAYER_HOLD
           ? "@X / @A play A / B    @L2 GRID EDITOR    @R2 SETTINGS    @SEL+@SORTUP/@SORTDOWN sort    @START close"
           : "@X / @A play A / B    @L2 GRID EDITOR    @R2 SETTINGS    @SEL layer for @SORTUP/@SORTDOWN sort    @START close";
        }
    } else {
        deck_hints(layer, l1, l2, sizeof l1);
        t1 = t2 = NULL;
    }
    if (t1) {
        int hint_layer = context == IC_EDITOR && layer == LAYER_SELECT ? layer : LAYER_PLAIN;
        hint_expand(t1, l1, sizeof l1, context, hint_layer); hint_expand(t2, l2, sizeof l2, context, hint_layer);
        if (context == IC_EDITOR && layer == LAYER_PLAIN) {
            const char *back = action_label(context, IA_SEEK_BACK, -1), *fwd = action_label(context, IA_SEEK_FWD, -1);
            if (strcmp(back, "--") || strcmp(fwd, "--")) {
                char it[80]; snprintf(it, sizeof it, "%s/%s seek", back, fwd);
                hcat(l2, sizeof l2, "   ", it);
            }
        }
    }
    cfs = text_w(F_SEMI, 15, l1) > SCREEN_W - 8 || text_w(F_SEMI, 15, l2) > SCREEN_W - 8 ? 13 : 15;
    cw[0] = text_w(F_SEMI, cfs, l1); cw[1] = text_w(F_SEMI, cfs, l2);
    hint_wrap(l1, large[0]); hint_wrap(l2, large[1]);
    ckey = key; cvalid = 1;
    }
    if (g_access_readable) {
        int line = 0;
        for (int i = 0; i < 2; i++) for (int j = 0; j < 2; j++) if (large[i][j][0])
            text_fit(F_SEMI, 20, 8, y0 + 2 + 20 * line++, SCREEN_W - 16, WHITE_, large[i][j]);
        return;
    }
    int fs = cfs;
    Col c = layer == LAYER_SELECT || (layer == LAYER_START && context == IC_DECK) ? LOOPC : DIM;
    for (int k = 0; k < 2; k++) {
        const char *l = k ? l2 : l1; float y = y0 + (k ? 23 : 4);
        float w = cw[k];
        if (w <= SCREEN_W - 8) text_c(F_SEMI, fs, SCREEN_W / 2, y, c, l);
        else text_fit(F_SEMI, fs, 4, y, SCREEN_W - 8, c, l);   /* very long custom mapping: cut */
    }
}

static void draw_hints(int y0) { draw_pane_hints(y0, settings_hint_context()); }

/* ---- browser ----------------------------------------------------------- */

enum { BROWSER_TOP = 54 };
static int browser_row_height(void) { return g_access_readable ? 56 : 50; }

int ui_browser_row_at(int y) {
    int bottom = SCREEN_H - hint_height();
    if (screen_index && g_set.dual == 2 && mixer_visible()) bottom -= MIX_H;
    const int row_h = browser_row_height();
    if (y < BROWSER_TOP || y >= BROWSER_TOP + ((bottom - BROWSER_TOP) / row_h) * row_h) return -1;
    const int row = g_ui.scroll + (y - BROWSER_TOP) / row_h;
    const int n = remote_library_client() ? link_remote_library_count() : g_lib.n;
    return row >= 0 && row < n ? row : -1;
}

static void draw_remote_browser(void) {
    int n = link_remote_library_count(), bottom = SCREEN_H - hint_height();
    if (!n) {
        text_c(F_SEMI, nav_size(18), SCREEN_W / 2, SCREEN_H / 2 - 20, nav_fg(TEXT),
               !link_connected() ? "CONNECT TO HOST" : link_remote_total() == 0 ? "EMPTY FOLDER" : "RECEIVING HOST LIBRARY");
        draw_pane_hints(bottom, IC_BROWSE);
        return;
    }
    const int top = BROWSER_TOP, row_h = browser_row_height();
    int rows = (bottom - top) / row_h;
    if (rows < 1) rows = 1;
    if (g_ui.sel < 0) g_ui.sel = 0;
    if (g_ui.sel >= n) g_ui.sel = n - 1;
    if (g_ui.sel < g_ui.scroll) g_ui.scroll = g_ui.sel;
    if (g_ui.sel >= g_ui.scroll + rows) g_ui.scroll = g_ui.sel - rows + 1;
    for (int r = 0; r < rows; r++) {
        int i = g_ui.scroll + r, y = top + r * row_h;
        if (i >= n) break;
        const RemoteLibEntry *e = link_remote_library_entry(i);
        if (i == g_ui.sel) { nav_select(0, y, SCREEN_W - 8, row_h - 2); col(nav_fg(TEXT)); fill(0, y, 4, row_h - 2); }
        else { col(PANEL); fill(0, y + row_h - 2, SCREEN_W - 8, 1); }
        text_fit(F_SEMI, nav_size(20), 24, y + 4, SCREEN_W - 48, nav_fg(TEXT), e->title[0] ? e->title : e->rel);
        text_fit(F_SEMI, nav_size(15), 24, y + 28, SCREEN_W - 48, nav_fg(DIM), e->artist);
    }
    draw_pane_hints(bottom, IC_BROWSE);
}

static void draw_browser(void) {
    int remote_library = remote_library_client();
    const char *title = remote_library ? "HOST LIBRARY" : "BROWSE";
    const int bottom = SCREEN_H - hint_height();
    nav_backdrop();
    nav_head(50);
    text(F_BOLD, nav_size(24), 14, 10, nav_fg(TEXT), title);
    access_status(14 + (int)text_w(F_BOLD, nav_size(24), title) + 16, 5, -1, 0);
    if (remote_library) { draw_remote_browser(); return; }
    char b[256];
    int pending = 0;
    for (int i = 0; i < g_lib.n; i++) if (g_lib.e[i].kind == LIB_TRACK && (g_lib.e[i].state == 0 || g_lib.e[i].state == 2)) pending++;
    char nd[40] = "";
    if (g_lib.ndirs) snprintf(nd, sizeof nd, "%d folder%s \xC2\xB7 ", g_lib.ndirs, g_lib.ndirs == 1 ? "" : "s");
    if (pending && !atomic_load(&g_lib.done)) snprintf(b, sizeof b, "%s%d tracks \xC2\xB7 analysing %d", nd, g_lib.ntracks, pending);
    else snprintf(b, sizeof b, "%s%d tracks", nd, g_lib.ntracks);
#ifdef __ANDROID__
    text_r(F_BOLD, nav_size(17), SCREEN_W - 14, 8, nav_fg(TEXT), "SETTINGS");
#else
    text_r(F_SEMI, nav_size(17), SCREEN_W - 14, 8, nav_fg(DIM), b);
#endif
    snprintf(b, sizeof b, "SORT  %s", SORT_NAMES[g_set.sort]);
    float sw = text_w(F_BOLD, nav_size(13), b);
    text_r(F_BOLD, nav_size(13), SCREEN_W - 14, 30, nav_fg(g_set.sort ? DIM : FAINT), b);
    text_fit(F_SEMI, nav_size(13), g_access_readable ? 136 : 120, 30, SCREEN_W - (g_access_readable ? 166 : 150) - (int)sw,
             nav_fg(FAINT), g_lib.root[0] ? g_lib.root : "all drives");

    if (g_lib.n == 0) {
        text_c(F_SEMI, nav_size(20), SCREEN_W / 2, SCREEN_H / 2 - 80, nav_fg(TEXT), "No music found");
        snprintf(b, sizeof b, "Copy MP3, FLAC or WAV files into %s", g_lib.root[0] ? g_lib.root : "a folder");
        if (g_access_readable) text_fit(F_SEMI, nav_size(15), 14, SCREEN_H / 2 - 46, SCREEN_W - 28, WHITE_, b);
        else text_c(F_SEMI, 15, SCREEN_W / 2, SCREEN_H / 2 - 46, DIM, b);
        draw_pane_hints(bottom, IC_BROWSE);
        return;
    }
    const int row_h = browser_row_height(), top = BROWSER_TOP;
    int rows = (bottom - top) / row_h;
    if (rows < 1) rows = 1;
    if (g_ui.sel < 0) g_ui.sel = 0;
    if (g_ui.sel >= g_lib.n) g_ui.sel = g_lib.n - 1;
    if (g_ui.sel < g_ui.scroll) g_ui.scroll = g_ui.sel;
    if (g_ui.sel >= g_ui.scroll + rows) g_ui.scroll = g_ui.sel - rows + 1;
    for (int r = 0; r < rows; r++) {
        int i = g_ui.scroll + r;
        if (i >= g_lib.n) break;
        LibEntry *e = &g_lib.e[i];
        int y = top + r * row_h;
        if (i == g_ui.sel) { nav_select(0, y, SCREEN_W - 8, row_h - 2); col(nav_fg(TEXT)); fill(0, y, 4, row_h - 2); }
        else { col(PANEL); fill(0, y + row_h - 2, SCREEN_W - 8, 1); }
        if (e->kind != LIB_TRACK) {                      /* the parent folder, or a sub-folder */
            col(nav_fg(i == g_ui.sel ? TEXT : DIM));
            if (e->kind == LIB_UP) {                     /* an arrow pointing up */
                for (int k = 0; k < 11; k++) fill(33 - k, y + 12 + k, 2 * k + 1, 1);
                fill(29, y + 23, 9, 12);
            } else {                                     /* a folder */
                fill(20, y + 15, 12, 4); fill(20, y + 18, 28, 17);
                col(g_access_readable ? BLACK_ : i == g_ui.sel ? SELC : BG); fill(22, y + 21, 24, 12);
            }
            text_fit(F_SEMI, nav_size(20), 62, y + 4, SCREEN_W - 90, nav_fg(TEXT), e->title);
            if (e->artist[0]) text_fit(F_SEMI, nav_size(15), 62, y + 28, SCREEN_W - 90, nav_fg(DIM), e->artist);
            continue;
        }
        /* played this set: a tick and its place in the set, the title dimmed */
        int played = library_played(e->path), loaded = 0;
        for (int k = 0; k < 2; k++) if (g_eng.deck[k].track && !strcmp(g_eng.deck[k].track->path, e->path)) loaded = 1;
        if (played && !loaded) {
            col(GOOD);
            for (int k = 0; k < 4; k++) fill(16 + k, y + 16 + k, 3, 3);        /* the short stroke */
            for (int k = 0; k < 9; k++) fill(20 + k, y + 19 - k, 3, 3);        /* the long stroke */
            snprintf(b, sizeof b, "#%d", played);
            text_c(F_BOLD, 13, 27, y + 27, GOOD, b);
        }
        /* loaded markers */
        for (int k = 0; k < 2; k++) {
            const Deck *d = &g_eng.deck[k];
            if (d->track && !strcmp(d->track->path, e->path)) {
                int bx = 10 + k * 24;
                col(DECKC[k]); fill(bx, y + 13, 20, 22);
                char L[2] = { (char)('A' + k), 0 };
                text_c(F_BOLD, 17, bx + 10, y + 14, BG, L);
            }
        }
        text_fit(F_SEMI, nav_size(20), 62, y + 4, SCREEN_W - 200, nav_fg(played && i != g_ui.sel ? DIM : TEXT), e->title);
        text_fit(F_SEMI, nav_size(15), 62, y + 28, SCREEN_W - 200, nav_fg(played && i != g_ui.sel ? FAINT : DIM), e->artist);
        if (e->state == 1) { snprintf(b, sizeof b, "%.2f", e->bpm); text_r(F_BOLD, 24, SCREEN_W - 20, y + 4, TEXT, b); }
        else if (e->state == 0 || e->state == 2) text_r(F_SEMI, 17, SCREEN_W - 20, y + 8, FAINT, "\xE2\x80\xA6");
        else text_r(F_SEMI, 15, SCREEN_W - 20, y + 8, FAINT, "no tempo");
        if (e->duration > 0) {
            snprintf(b, sizeof b, "%d:%02d", (int)(e->duration / 60), (int)e->duration % 60);
            text_r(F_SEMI, 15, SCREEN_W - 20, y + 30, DIM, b);
        }
        char kb[48]; key_label(e->key, e->key_det, kb, sizeof kb);
        if (kb[0]) text_r(F_SEMI, 15, SCREEN_W - 74, y + 30, DIM, kb);
        float gx = SCREEN_W - 122 - (kb[0] ? text_w(F_SEMI, 15, kb) + 8 : 0);
        if (e->user_grid) { text_r(F_BOLD, 13, gx, y + 31, HPFC, "GRID"); gx -= text_w(F_BOLD, 13, "GRID") + 8; }
        if (e->stems) text_r(F_BOLD, 13, gx, y + 31, LOOPC, "STEMS");
    }
    /* scrollbar */
    if (g_lib.n > rows) {
        int th = bottom - top, bh = th * rows / g_lib.n; if (bh < 20) bh = 20;
        int by = top + (th - bh) * g_ui.scroll / (g_lib.n - rows);
        col(LINE); fill(SCREEN_W - 6, top, 4, th);
        col(DIM); fill(SCREEN_W - 6, by, 4, bh);
    }
    draw_pane_hints(bottom, IC_BROWSE);
}

/* ---- grid editor ------------------------------------------------------- */

/* three small fixed windows across the track (20 / 50 / 80 %): if the BPM is
 * right, the grid lines sit on the hits in all three */
#define DW g_dw                 /* 228 at 720 */
#define DWMAX 640
#define DH 120
#define DSPAN 1.5                 /* seconds across a window */
typedef struct { SDL_Texture *tex; Uint32 px[DWMAX * DH]; const Track *t; int gen, cols; double c; } DriftTex;
static DriftTex drift_textures[2][3];
#define g_dt drift_textures[screen_index]
static void clear_second_drift(void) { memset(drift_textures[1],0,sizeof drift_textures[1]); }
static void draw_editor_hotcue_row(int y, int h);

/* Window centres: near 20 / 50 / 80 % of the track, moved (within 20 s) to
 * the stretch with the strongest kick attacks, so a breakdown never fills a
 * window. Low-band rises are summed from the cached waveform columns. */
static struct { const Track *t; int cols; double len; double c[3]; } g_dc;
static void drift_centres(const Track *t, double len) {
    int cols = atomic_load_explicit(&((Track *)t)->wave_cols, memory_order_acquire);
    if (g_dc.t == t && g_dc.cols == cols && fabs(g_dc.len - len) < 0.5) return;
    g_dc.t = t; g_dc.cols = cols; g_dc.len = len;
    static const double FR[3] = { 0.2, 0.5, 0.8 };
    const int half = (int)(DSPAN / 2 * WAVE_CPS), reach = (int)(20 * WAVE_CPS);
    static double pre[150 * 42 + 8];             /* 41 s of columns at WAVE_CPS 150 */
    for (int i = 0; i < 3; i++) {
        int tc = (int)(len * FR[i] * WAVE_CPS);
        int lo = tc - reach - half, hi = tc + reach + half;
        if (lo < 1) lo = 1; if (hi > cols - 1) hi = cols - 1;
        g_dc.c[i] = len * FR[i];
        if (hi - lo < 2 * half + 2) continue;
        pre[0] = 0;
        for (int c = lo; c < hi; c++) {
            int d = (int)t->wave[c * NBANDS] - (int)t->wave[(c - 1) * NBANDS];
            pre[c - lo + 1] = pre[c - lo] + (d > 0 ? d : 0);
        }
        double best = -1; int bc = tc;
        for (int c = lo + half; c < hi - half; c += 5) {
            double sc = pre[c + half - lo] - pre[c - half - lo];
            sc *= 1.0 - 0.3 * fabs((double)(c - tc)) / reach;        /* prefer the mark itself */
            if (sc > best) { best = sc; bc = c; }
        }
        g_dc.c[i] = bc / WAVE_CPS;
    }
}

static void drift_window(int i, const Track *t, double len, int x0, int y0) {
    DriftTex *w = &g_dt[i];
    if (!w->tex) {
        w->tex = SDL_CreateTexture(R, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, DW, DH);
        if (w->tex) SDL_SetTextureBlendMode(w->tex, SDL_BLENDMODE_NONE);
    }
    double c = g_dc.c[i];
    int cols = atomic_load_explicit(&((Track *)t)->wave_cols, memory_order_acquire);
    if (w->t != t || w->gen != g_skin_gen || fabs(w->c - c) > 0.01 || (w->cols != cols && cols < (c + DSPAN) * WAVE_CPS + 2)) {
        double spp = DSPAN / DW;
        for (int x = 0; x < DW; x++) {
            double t0 = c + (x - DW / 2) * spp;
            int c0 = (int)floor(t0 * WAVE_CPS), c1 = (int)floor((t0 + spp) * WAVE_CPS); if (c1 <= c0) c1 = c0 + 1;
            uint8_t m[NBANDS] = { 0, 0, 0 };
            for (int k = c0 < 0 ? 0 : c0; k < c1 && k < cols; k++)
                for (int b = 0; b < NBANDS; b++) if (t->wave[k * NBANDS + b] > m[b]) m[b] = t->wave[k * NBANDS + b];
            wave_column(w->px + x, DW, DH, DH / 2, DH / 2 - 2, m, t->wave_gain);
        }
        if (w->tex) SDL_UpdateTexture(w->tex, NULL, w->px, DW * 4);
        w->t = t; w->gen = g_skin_gen; w->c = c; w->cols = cols;
    }
    SDL_Rect dst = { x0, y0, DW, DH };
    if (w->tex) SDL_RenderCopy(R, w->tex, NULL, &dst);
    if (atomic_load(&((Track *)t)->analysed) == 1 && t->bpm > 0) {
        double per = 60.0 / t->bpm, fb = t->first_beat;
        long k0 = (long)ceil((c - DSPAN / 2 - fb) / per), k1 = (long)floor((c + DSPAN / 2 - fb) / per);
        for (long k = k0; k <= k1; k++) {
            float x = (float)(x0 + DW / 2 + (fb + k * per - c) * DW / DSPAN);
            int bar = (k % 4 + 4) % 4 == 0;
            if (bar) { col(BARC); SDL_FRect l = { x - 1, (float)y0, 2, DH }; SDL_RenderFillRectF(R, &l); }
            else { cola(TEXT, 110); SDL_FRect l = { x - 0.5f, (float)y0, 1, DH }; SDL_RenderFillRectF(R, &l); }
        }
    }
    col(LINE); frame(x0 - 1, y0 - 1, DW + 2, DH + 2);
    char b[48], tm[16];
    fmt_time(tm, sizeof tm, c, 0);
    snprintf(b, sizeof b, "%d%%  %s", (int)lround(c / len * 100), tm);
    text(F_SEMI, 13, x0, y0 - 18, DIM, b);
}

static void draw_editor(void) {
    if(remote_library_client()) {
        static unsigned seen;
        if(seen!=remote_revision[2]) {
            g_wr[2].t=NULL; g_ovt[2].t=NULL; g_dc.t=NULL;
            seen=remote_revision[2];
        }
    }
    Track *t = g_ed.t;
    char b[256], tm[24], tl[24];
    nav_backdrop();
    nav_head(62);
    text(F_BOLD, nav_size(24), 14, 4, nav_fg(TEXT), "GRID EDITOR");
    access_status(14 + (int)text_w(F_BOLD, nav_size(24), "GRID EDITOR") + 16, 5, -1, 1);
    if (!t) { draw_pane_hints(SCREEN_H - hint_height(), IC_EDITOR); return; }
    if (t->artist[0]) snprintf(b, sizeof b, "%s - %s", t->artist, t->title); else snprintf(b, sizeof b, "%s", t->title);
    text_fit(F_SEMI, nav_size(17), 14, 36, SCREEN_W - 250, nav_fg(DIM), b);
    int an = atomic_load(&t->analysed);
    int grid = an == 1 && t->bpm > 0;
    if (grid) snprintf(b, sizeof b, "%.2f", t->bpm); else snprintf(b, sizeof b, an == 0 ? "..." : "--");
    text_r(F_BOLD, 30, SCREEN_W - 14, 0, nav_fg(TEXT), b);
    text_r(F_SEMI, nav_size(13), SCREEN_W - 14, 40, nav_fg(FAINT), "BPM");
    if (g_ed.user_grid) pill(SCREEN_W - 160, 40, "EDITED GRID", HPFC, BG);
    else if (grid) pill(SCREEN_W - 140, 40, "AUTO GRID", LINE, DIM);

    /* position, bar.beat, first beat */
    double pos = editor_pos(), len = (double)atomic_load(&t->frames_ready) / t->rate;
    { double wl = atomic_load(&t->wave_cols) / WAVE_CPS; if (an != 0 && wl > len) len = wl; }
    int bar, beat;
    if (editor_bar_beat(pos, &bar, &beat)) snprintf(b, sizeof b, "BAR %d . %d", bar, beat);
    else snprintf(b, sizeof b, grid ? "BEFORE BAR 1" : an == 0 ? "ANALYSING..." : "NO GRID YET");
    text(F_BOLD, 24, 14, 68, TEXT, b);
    if (grid) {
        int beat_in_bar = 0; double ph = 0;
        if (editor_bar_beat(pos, &bar, &beat)) { beat_in_bar = beat; ph = (pos - t->first_beat) * t->bpm / 60.0; ph -= floor(ph); }
        for (int i = 0; i < 4; i++) {                 /* beat lamps */
            int on = i + 1 == beat_in_bar;
            Col lc = on ? (i == 0 ? BARC : TEXT) : LINE;
            cola(lc, on ? (Uint8)(255 - 150 * ph) : 255); fill(200 + i * 26, 74, 20, 20);
        }
        snprintf(b, sizeof b, "FIRST BEAT %.3f s", t->first_beat);
        text_c(F_SEMI, 15, SCREEN_W / 2 + 80, 74, DIM, b);
    }
    fmt_time(tm, sizeof tm, pos, 0); fmt_time(tl, sizeof tl, len, 0);
    snprintf(b, sizeof b, "%s / %s", tm, tl);
    text_r(F_SEMI, 17, SCREEN_W - 14, 72, DIM, b);
    text_r(F_SEMI, 13, SCREEN_W - 14, 92, g_eng.ed_metro ? LOOPC : FAINT, g_eng.ed_metro ? "METRONOME ON" : "METRONOME OFF");

    /* main waveform */
    const int wy = 112, wh = ED_WAVE_H, cx = SCREEN_W / 2;
    if (atomic_load(&t->wave_cols) > 0) ring_draw(&g_wr[2], t, pos, g_ed.zoom, 1.0, wy, -1);
    else { surface(0, wy, SCREEN_W, wh); text_c(F_SEMI, 17, cx, wy + wh / 2 - 10, DIM, "Loading..."); }
    double pps = SCREEN_W / g_ed.zoom;
    if (grid) {
        double per = 60.0 / t->bpm, fb = t->first_beat;
        long k0 = (long)ceil((pos - cx / pps - fb) / per), k1 = (long)floor((pos + (SCREEN_W - cx) / pps - fb) / per);
        for (long k = k0; k <= k1; k++) {
            double bt = fb + k * per;
            if (bt < 0) continue;
            float x = (float)(cx + (bt - pos) * pps);
            int bi = (int)((k % 4 + 4) % 4);
            if (bi == 0) {
                col(BARC); SDL_FRect l = { x - 1, (float)wy, 2, (float)wh }; SDL_RenderFillRectF(R, &l);
                snprintf(b, sizeof b, "%ld", k / 4 + 1);
                float w = text_w(F_BOLD, 15, b) + 8;
                col(BARC); fill((int)(x + 1), wy, (int)w, 18);
                text(F_BOLD, 15, x + 5, wy, BG, b);
            } else {
                cola(TEXT, 100); SDL_FRect l = { x - 0.5f, (float)wy, 1, (float)wh }; SDL_RenderFillRectF(R, &l);
                if (pps * per > 28) { snprintf(b, sizeof b, "%d", bi + 1); text(F_SEMI, 13, x + 4, wy + 2, DIM, b); }
            }
        }
        if (g_ed.anchor >= 0) {                       /* BPM pivot */
            float ax = (float)(cx + (g_ed.anchor - pos) * pps);
            if (ax > -10 && ax < SCREEN_W + 10) {
                tri(ax - 7, wy + wh, ax + 7, wy + wh, ax, wy + wh - 10, LOOPC);
                text(F_SEMI, 13, ax + 8, wy + wh - 18, LOOPC, "PIVOT");
            }
        }
    }
    col(TEXT); fill(cx - 1, wy, 2, wh);
    tri(cx - 8, wy, cx + 8, wy, cx, wy + 9, TEXT);
    snprintf(b, sizeof b, "ZOOM %g s", g_ed.zoom);
    text_r(F_SEMI, 13, SCREEN_W - 8, wy + wh - 18, FAINT, b);
    if (!g_eng.ed_playing) text(F_BOLD, 15, 8, wy + wh - 20, DIM, "PAUSED");

    /* whole track */
    const int oy = wy + wh + 10;                   /* 392 at 720 */
    double l2 = overview_strip(2, t, len, oy);
    if (len > 2) drift_centres(t, len);
    if (l2 > 0) {
        draw_cue_regions(&g_ed.cues, l2, oy);
        int px = 8 + (int)(pos / l2 * OVW);
        cola(BG, 150); fill(8, oy, px - 8, 32);
        for (int i = 0; i < 3; i++) { int x = 8 + (int)(g_dc.c[i] / l2 * OVW); col(LOOPC); fill(x - 1, oy + 24, 3, 8); }
        col(TEXT); fill(px - 1, oy, 2, 32);
    }
    if (g_compact) {                              /* no room for the drift check */
        if (ui_editor_hotcue_row_visible()) draw_editor_hotcue_row(SCREEN_H - 58, 56);
        else draw_pane_hints(SCREEN_H - hint_height(), IC_EDITOR);
        return;
    }

    const int drift_y = ED_WAVE_H - 270;           /* below the waveform, rows follow its height */
    text_fit(F_SEMI, nav_size(13), 8, 432 + drift_y, SCREEN_W - 16, nav_fg(FAINT),
             "DRIFT CHECK -- early, middle and late in the track: the lines should sit on the kicks in all three");
    if (len > 2) for (int i = 0; i < 3; i++) drift_window(i, t, len, 8 + i * (DW + 10), 472 + drift_y);

    /* tips */
    const char *tip = !grid ? (an == 0 ? "Analysing the track... the grid appears when it is done."
                                       : "No tempo found. Put the playhead on a kick and press @Y, then set the BPM with @UP / @DOWN.")
                            : "Playhead on a kick + @Y   \xC2\xB7   on a bar start + @A   \xC2\xB7   @UP / @DOWN until all three line up";
    hint_expand(tip, b, sizeof b, IC_EDITOR, LAYER_PLAIN);
    if (g_access_readable) text_fit(F_SEMI, nav_size(15), 8, 612 + drift_y, SCREEN_W - 16, WHITE_, b);
    else text_c(F_SEMI, 15, SCREEN_W / 2, 612 + drift_y, DIM, b);
    snprintf(b, sizeof b, "Saved by itself for this track only. Other tracks are not touched.");
    text_c(F_SEMI, nav_size(13), SCREEN_W / 2, 640 + drift_y, nav_fg(FAINT), b);
    if (ui_editor_hotcue_row_visible()) draw_editor_hotcue_row(SCREEN_H - 58, 56);
    else draw_pane_hints(SCREEN_H - hint_height(), IC_EDITOR);
}

/* little plot of a crossfader curve: deck A and deck B gain across the travel */
static void draw_curve(int x, int y, int w, int h, int curve) {
    col(BG); fill(x, y, w, h); col(LINE); frame(x, y, w, h);
    SDL_FPoint pa[49], pb[49];
    for (int i = 0; i <= 48; i++) {
        float t = i / 48.f, a, b; xfade_gains(curve, t, &a, &b);
        pa[i] = (SDL_FPoint){ x + 2 + t * (w - 4), y + h - 2 - a * (h - 4) };
        pb[i] = (SDL_FPoint){ x + 2 + t * (w - 4), y + h - 2 - b * (h - 4) };
    }
    col(DECKC[0]); SDL_RenderDrawLinesF(R, pa, 49);
    col(DECKC[1]); SDL_RenderDrawLinesF(R, pb, 49);
    /* thicken */
    for (int i = 0; i <= 48; i++) { pa[i].y += 1; pb[i].y += 1; }
    col(DECKC[0]); SDL_RenderDrawLinesF(R, pa, 49);
    col(DECKC[1]); SDL_RenderDrawLinesF(R, pb, 49);
}

/* ---- settings ---------------------------------------------------------- */

/* ---- settings submenus ----------------------------------------------------- */
static void list_window(int sel, int n, int rows, int *scroll) {
    if (sel < *scroll) *scroll = sel;
    if (sel >= *scroll + rows) *scroll = sel - rows + 1;
    if (*scroll > n - rows) *scroll = n - rows;
    if (*scroll < 0) *scroll = 0;
}
static void scrollbar(int top, int rows, int row_h, int n, int scroll) {
    if (n <= rows) return;
    int th = rows * row_h - 3, bh = th * rows / n, by = top + (th - bh) * scroll / (n - rows);
    col(LINE); fill(SCREEN_W - 6, top, 4, th);
    col(DIM); fill(SCREEN_W - 6, by, 4, bh);
}

/* An edit is committed only from Review. The capture button itself never
 * confirms a change, even if it is also the menu's confirm button. */
enum { MAP_LIST, MAP_SETUP, MAP_CAPTURE, MAP_REVIEW };
enum { MAP_ASSIGN, MAP_CLEAR, MAP_RESTORE };
enum { MAP_PAD, MAP_KEY, MAP_MIDI };
static const char *const MAP_CONTEXT[IC_COUNT] = {
    [IC_DECK] = "Decks", [IC_BROWSE] = "Browse", [IC_SETTINGS] = "Settings",
    [IC_MAPPING] = "Mapping", [IC_AUDIO] = "Audio routing", [IC_CREDITS] = "Credits",
    [IC_GAIN] = "Gain & loudness", [IC_STEMS] = "Stems", [IC_LAYOUT] = "Layout",
    [IC_EDITOR] = "Grid Editor", [IC_LINK] = "Sync over WiFi", [IC_DVS] = "DVS Decoder",
};
enum { MAP_BANK_ROW, MAP_RESTORE_ROW, MAP_FIRST_ACTION_ROW };
static const char *const MAP_DEVICE[] = { "Gamepad", "Keyboard", "MIDI" };
static const char *const MAP_LAYER[] = { "Plain", "SELECT", "START" };
static struct {
    InputContext ctx;
    int stage, op, action, device, layer, code, field, slot;
    char message[160];
} g_map_ui;

static int map_midi_action(void) {
    return g_map_ui.ctx == IC_DECK && g_map_ui.action > 0 && g_map_ui.action < NACT;
}

static int map_actions[IA_COUNT], map_context_cached = -1, map_n;
static int map_row_count(InputContext ctx) {
    if (map_context_cached != (int)ctx) {
        map_context_cached = ctx;
        map_n = MAP_FIRST_ACTION_ROW;
        for (int i = 0, a; (a = input_action_at(ctx, i)); i++) map_actions[map_n++] = a;
        /* Continuous actions are not button targets, but must remain learnable. */
        if (ctx == IC_DECK)
            for (int a = 1; a < NACT; a++) if (action_continuous(a)) map_actions[map_n++] = a;
    }
    return map_n;
}

static int map_row_action(InputContext ctx, int row) {
    return row >= MAP_FIRST_ACTION_ROW && row < map_row_count(ctx) ? map_actions[row] : 0;
}

static const char *map_action_name(InputContext ctx, int a) {
    return ctx == IC_DECK && a > 0 && a < NACT ? action_name(a) : input_action_name(ctx, a);
}

static int map_safe_mode(void) {
    const char *safe = getenv("OD2_SAFE_BINDINGS");
    return safe && !strcmp(safe, "1");
}

void ui_mapping_cancel_capture(void) {
    if (g_map_ui.stage != MAP_LIST && g_map_ui.device == MAP_MIDI) mapping_midi_learn(-1);
    g_map_ui.stage = MAP_LIST;
    g_map_ui.message[0] = 0;
}

void ui_mapping_open(void) {
    ui_mapping_cancel_capture();
    memset(&g_map_ui, 0, sizeof g_map_ui);
    g_ui.sub_sel = MAP_FIRST_ACTION_ROW;
    g_ui.sub_scroll = 0;
}

int ui_mapping_capturing(void) { return g_map_ui.stage != MAP_LIST; }

static void map_label(int layer, int keyboard, int code, char *out, size_t n) {
    snprintf(out, n, "%s%s", LAYER_PREFIX[layer], code_label(keyboard, code));
}

static void map_binding_text(InputContext ctx, int a, int device, int defaults, char *out, size_t n) {
    int l, c, keyboard = device == MAP_KEY;
    if (device == MAP_MIDI) {
        if (defaults || ctx != IC_DECK || a <= 0 || a >= NACT) snprintf(out, n, "--");
        else midi_bind_text(&g_midi_map[a], out, n);
    } else if (defaults ? input_default_binding(ctx, a, keyboard, &l, &c) : input_binding(ctx, a, keyboard, &l, &c)) {
        map_label(l, keyboard, c, out, n);
    } else if (g_single_stick && g_access_layer_mode == ACCESS_LAYER_HOLD && (a == IA_FOCUS || a == IA_SCRUB) &&
               (defaults ? input_default_binding(ctx, IA_SELECT_LAYER, keyboard, &l, &c)
                         : input_binding(ctx, IA_SELECT_LAYER, keyboard, &l, &c))) {
        snprintf(out, n, "%s alone", code_label(keyboard, c));
    } else snprintf(out, n, "--");
}

static int map_can_choose_layer(void) {
    return g_map_ui.device != MAP_MIDI && g_map_ui.op == MAP_ASSIGN &&
           g_map_ui.action != IA_SELECT_LAYER && g_map_ui.action != IA_START_LAYER;
}

static int map_can_choose_slot(void) { return g_map_ui.device == MAP_PAD && g_map_ui.op == MAP_ASSIGN && g_map_ui.ctx == IC_DECK && g_single_stick; }
static int map_setup_fields(void) { return 2 + map_can_choose_layer() + map_can_choose_slot(); }

static void map_review_code(int code) {
    g_map_ui.code = code;
    g_map_ui.stage = MAP_REVIEW;
    int prev = input_lookup(g_map_ui.ctx, g_map_ui.layer, g_map_ui.device == MAP_KEY, code);
    if (prev && prev != g_map_ui.action)
        snprintf(g_map_ui.message, sizeof g_map_ui.message, "Overrides: %s", map_action_name(g_map_ui.ctx, prev));
}

int ui_mapping_capture(int keyboard, int code) {
    if (g_map_ui.stage != MAP_CAPTURE || g_map_ui.device == MAP_MIDI || g_map_ui.device != keyboard) return 0;
    if (keyboard && (code == SDLK_ESCAPE || code == SDLK_F11 || code == SDLK_UNKNOWN)) return 0;
    if (!keyboard && (code < 0 || code >= B_COUNT)) return 0;
    map_review_code(code);
    return 1;
}

static void map_begin_capture(void) {
    if (g_map_ui.op == MAP_CLEAR) { g_map_ui.stage = MAP_REVIEW; return; }
    if (g_map_ui.device == MAP_MIDI) {
        if (!mapping_midi_device()) {
            snprintf(g_map_ui.message, sizeof g_map_ui.message, "No MIDI device connected");
            return;
        }
        mapping_midi_learn(g_map_ui.action);
    } else if (map_can_choose_slot() && g_map_ui.slot) {
        map_review_code(g_map_ui.slot == 1 ? B_L3 : B_R3);
        return;
    }
    g_map_ui.message[0] = 0;
    g_map_ui.stage = MAP_CAPTURE;
}

static void map_finish(void) {
    char msg[160] = "";
    int ok = 0, kb = g_map_ui.device == MAP_KEY;
    if (g_map_ui.op == MAP_RESTORE) {
        mapping_defaults(); ok = 1; snprintf(msg, sizeof msg, "Default mapping restored");
    } else if (g_map_ui.device == MAP_MIDI) {
        int a = g_map_ui.action;
        if (g_map_ui.op == MAP_CLEAR) {
            g_midi_map[a] = (MidiBind){0}; ok = 1;
        } else ok = mapping_midi_commit();
    } else if (g_map_ui.op == MAP_CLEAR) {
        ok = input_clear(g_map_ui.ctx, g_map_ui.action, kb, msg, sizeof msg);
    } else {
        ok = input_assign(g_map_ui.ctx, g_map_ui.action, g_map_ui.layer, kb, g_map_ui.code, 1, msg, sizeof msg);
    }
    if (ok > 0) {
        mapping_save();
        ui_mapping_cancel_capture();
        if (map_safe_mode()) ui_toast("Safe bindings: change is temporary");
        else ui_toast("%s", msg[0] ? msg : "Mapping saved");
    } else {
        snprintf(g_map_ui.message, sizeof g_map_ui.message, "%s", msg[0] ? msg : "This edit cannot be applied");
    }
}

static void map_sync_midi(void) {
    MidiBind midi;
    if (g_map_ui.stage != MAP_CAPTURE || g_map_ui.device != MAP_MIDI || !mapping_midi_pending(&midi)) return;
    g_map_ui.stage = MAP_REVIEW;
    for (int a = 1; a < NACT; a++) {
        const MidiBind *old = &g_midi_map[a];
        if (a == g_map_ui.action || old->type != midi.type || old->ch != midi.ch || old->num != midi.num) continue;
        if (g_map_ui.message[0]) {
            snprintf(g_map_ui.message, sizeof g_map_ui.message, "Replaces multiple MIDI bindings");
            break;
        }
        snprintf(g_map_ui.message, sizeof g_map_ui.message, "Replaces: %s", action_name(a));
    }
}

void ui_mapping_press(int b) {
    map_sync_midi();
    if (g_map_ui.stage != MAP_LIST) {
        if (b == B_B || b == B_START) { ui_mapping_cancel_capture(); return; }
        if (g_map_ui.stage == MAP_REVIEW) { if (b == B_A) map_finish(); return; }
        if (g_map_ui.stage != MAP_SETUP) return;
        int fields = map_setup_fields(), next = g_map_ui.field;
        if (b == B_UP) g_map_ui.field = (next + fields - 1) % fields;
        else if (b == B_DOWN) g_map_ui.field = (next + 1) % fields;
        else if (b == B_LEFT || b == B_RIGHT) {
            int dir = b == B_LEFT ? -1 : 1;
            if (next == 0 && !(map_midi_action() && action_continuous(g_map_ui.action))) {
                int n = map_midi_action() ? 3 : 2;
                g_map_ui.device = (g_map_ui.device + n + dir) % n;
                if (!map_can_choose_layer()) g_map_ui.layer = LAYER_PLAIN;
                if (!map_can_choose_slot()) g_map_ui.slot = 0;
            } else if (next == 1 && map_can_choose_layer()) {
                int n = NLAYERS;
                g_map_ui.layer = (g_map_ui.layer + n + dir) % n;
            } else if (next == 1 + map_can_choose_layer() && map_can_choose_slot()) {
                g_map_ui.slot = (g_map_ui.slot + 3 + dir) % 3;
            }
            g_map_ui.message[0] = 0;
        } else if (b == B_A) {
            if (next == fields - 1) map_begin_capture();
            else g_map_ui.field++;
        }
        return;
    }

    int n = map_row_count(g_map_ui.ctx);
    switch (b) {
    case B_UP: g_ui.sub_sel = (g_ui.sub_sel + n - 1) % n; break;
    case B_DOWN: g_ui.sub_sel = (g_ui.sub_sel + 1) % n; break;
    case B_L1: g_ui.sub_sel = g_ui.sub_sel < 8 ? 0 : g_ui.sub_sel - 8; break;
    case B_R1: g_ui.sub_sel = g_ui.sub_sel + 8 >= n ? n - 1 : g_ui.sub_sel + 8; break;
    case B_LEFT: case B_RIGHT:
        g_map_ui.ctx = (g_map_ui.ctx + IC_COUNT + (b == B_LEFT ? -1 : 1)) % IC_COUNT;
        g_ui.sub_sel = MAP_FIRST_ACTION_ROW; g_ui.sub_scroll = 0; break;
    case B_A: case B_X: case B_Y:
        if (g_ui.sub_sel == MAP_BANK_ROW) {
            if (b == B_A) {
                input_mapping_profile(!map_single);
                ui_toast("Editing %s deck mapping", map_single ? "single" : "double");
            }
            break;
        }
        g_map_ui.action = map_row_action(g_map_ui.ctx, g_ui.sub_sel);
        g_map_ui.message[0] = 0;
        if (!g_map_ui.action) {
            if (b == B_A) { g_map_ui.op = MAP_RESTORE; g_map_ui.stage = MAP_REVIEW; }
            break;
        }
        if (b == B_X && !map_midi_action()) break;
        g_map_ui.op = b == B_Y ? MAP_CLEAR : MAP_ASSIGN;
        g_map_ui.device = b == B_X || (map_midi_action() && action_continuous(g_map_ui.action)) ? MAP_MIDI
                         : g_ui.kb_hints ? MAP_KEY : MAP_PAD;
        g_map_ui.layer = LAYER_PLAIN;
        g_map_ui.slot = 0;
        if (map_can_choose_layer()) input_binding(g_map_ui.ctx, g_map_ui.action, g_map_ui.device == MAP_KEY, &g_map_ui.layer, NULL);
        g_map_ui.field = 0; g_map_ui.stage = MAP_SETUP;
        if (b == B_X) { g_map_ui.field = map_setup_fields() - 1; map_begin_capture(); }
        break;
    case B_B: case B_START: ui_mapping_cancel_capture(); g_ui.sub = 0; break;
    }
}

static void map_panel(int hint_y) {
    if (g_map_ui.stage == MAP_LIST) return;
    MidiBind midi;
    map_sync_midi();

    const int x = 26, w = SCREEN_W - 2 * x, y = (hint_y - 320) / 2, fs = g_access_readable ? 22 : 19;
    const Col fg = g_access_readable ? WHITE_ : TEXT;
    char b[256], active[64], defaults[64], next[64], confirm[64], cancel[64];
    const char *ok = action_label(IC_MAPPING, IA_UI(LAYER_PLAIN, B_A), B_A);
    const char *back = action_label(IC_MAPPING, IA_UI(LAYER_PLAIN, B_B), B_B);
    snprintf(confirm, sizeof confirm, "%s%s", ok, !strcmp(ok, "ENTER") ? "" : " / Enter");
    snprintf(cancel, sizeof cancel, "%s / Esc", back);
    col(g_access_readable ? BLACK_ : BG); fill(x, y, w, 320);
    col(fg); frame(x, y, w, 320);
    const char *title = g_map_ui.stage == MAP_SETUP ? "Choose input"
                      : g_map_ui.stage == MAP_CAPTURE ? "Capture input" : "Review edit";
    text(F_BOLD, 28, x + 18, y + 10, fg, title);
    if (g_map_ui.op == MAP_RESTORE) {
        text(F_SEMI, fs, x + 18, y + 62, fg, map_single ? "Restore single-deck defaults?" : "Restore double-deck defaults?");
        text_fit(F_SEMI, fs, x + 18, y + 96, w - 36, fg, "This replaces custom gamepad, keyboard and MIDI bindings.");
    } else {
        snprintf(b, sizeof b, "%s: %s", MAP_CONTEXT[g_map_ui.ctx], map_action_name(g_map_ui.ctx, g_map_ui.action));
        text_fit(F_SEMI, fs, x + 18, y + 52, w - 36, fg, b);
        map_binding_text(g_map_ui.ctx, g_map_ui.action, g_map_ui.device, 0, active, sizeof active);
        map_binding_text(g_map_ui.ctx, g_map_ui.action, g_map_ui.device, 1, defaults, sizeof defaults);
        snprintf(b, sizeof b, "Active: %s   /   Default: %s", active, defaults);
        text_fit(F_SEMI, fs, x + 18, y + 86, w - 36, fg, b);
        if (g_map_ui.stage == MAP_SETUP) {
            const char *fields[4];
            char dev[64], lay[64], slot[64];
            int n = 0;
            snprintf(dev, sizeof dev, "Device: < %s >", MAP_DEVICE[g_map_ui.device]); fields[n++] = dev;
            if (map_can_choose_layer()) { snprintf(lay, sizeof lay, "Layer: < %s >", MAP_LAYER[g_map_ui.layer]); fields[n++] = lay; }
            if (map_can_choose_slot()) {
                static const char *const which[] = { "Learn a button", "Virtual L3 (Deck A)", "Virtual R3 (Deck B)" };
                snprintf(slot, sizeof slot, "Input: < %s >", which[g_map_ui.slot]); fields[n++] = slot;
            }
            fields[n++] = g_map_ui.op == MAP_CLEAR ? "Review clearing binding" : "Continue";
            for (int i = 0; i < n; i++) {
                if (i == g_map_ui.field) text(F_BOLD, fs, x + 18, y + 127 + i * 32, fg, ">");
                text(F_SEMI, fs, x + 40, y + 127 + i * 32, fg, fields[i]);
            }
            snprintf(b, sizeof b, "%s/%s choose   %s/%s change   %s continue",
                     action_label(IC_MAPPING, IA_UI(LAYER_PLAIN, B_UP), B_UP),
                     action_label(IC_MAPPING, IA_UI(LAYER_PLAIN, B_DOWN), B_DOWN),
                     action_label(IC_MAPPING, IA_UI(LAYER_PLAIN, B_LEFT), B_LEFT),
                     action_label(IC_MAPPING, IA_UI(LAYER_PLAIN, B_RIGHT), B_RIGHT), confirm);
            text_fit(F_SEMI, fs, x + 18, y + 262, w - 36, fg, b);
        } else if (g_map_ui.stage == MAP_CAPTURE) {
            const char *prompt = g_map_ui.device == MAP_MIDI ? "Move or press a MIDI control"
                               : g_map_ui.device == MAP_KEY ? "Press the keyboard key to assign" : "Press the gamepad button to assign";
            text(F_BOLD, fs, x + 18, y + 132, fg, prompt);
            snprintf(b, sizeof b, "%s%s%s. No time limit or chord.",
                     MAP_DEVICE[g_map_ui.device], g_map_ui.device == MAP_MIDI ? "" : " / ",
                     g_map_ui.device == MAP_MIDI ? "" : MAP_LAYER[g_map_ui.layer]);
            text_fit(F_SEMI, fs, x + 18, y + 166, w - 36, fg, b);
            if (g_map_ui.device == MAP_PAD) {
                int c;
                if (input_binding(IC_MAPPING, IA_UI(LAYER_PLAIN, B_B), 0, NULL, &c) ||
                    input_binding(IC_MAPPING, IA_UI(LAYER_PLAIN, B_START), 0, NULL, &c)) {
                    snprintf(b, sizeof b, "To cancel with the gamepad, press %s twice.", code_label(0, c));
                    text_fit(F_SEMI, fs, x + 18, y + 208, w - 36, fg, b);
                }
            }
        } else {
            if (g_map_ui.op == MAP_CLEAR) snprintf(next, sizeof next, "Unbound");
            else if (g_map_ui.device == MAP_MIDI && mapping_midi_pending(&midi)) midi_bind_text(&midi, next, sizeof next);
            else map_label(g_map_ui.layer, g_map_ui.device == MAP_KEY, g_map_ui.code, next, sizeof next);
            snprintf(b, sizeof b, "%s: %s", MAP_DEVICE[g_map_ui.device], next);
            text_fit(F_BOLD, fs, x + 18, y + 132, w - 36, fg, b);
            snprintf(b, sizeof b, "%s applies the change", confirm);
            text_fit(F_SEMI, fs, x + 18, y + 206, w - 36, fg, b);
        }
    }
    if (g_map_ui.op == MAP_RESTORE) {
        snprintf(b, sizeof b, "%s restores defaults", confirm);
        text_fit(F_SEMI, fs, x + 18, y + 206, w - 36, fg, b);
    }
    if (g_map_ui.message[0]) text_fit(F_SEMI, fs, x + 18, y + 234, w - 36, fg, g_map_ui.message);
    if (g_map_ui.stage == MAP_CAPTURE && g_map_ui.device == MAP_PAD) snprintf(b, sizeof b, "Esc cancels");
    else if (g_map_ui.stage == MAP_CAPTURE && g_map_ui.device == MAP_KEY) {
        int c;
        if (input_binding(IC_MAPPING, IA_UI(LAYER_PLAIN, B_B), 0, NULL, &c) ||
            input_binding(IC_MAPPING, IA_UI(LAYER_PLAIN, B_START), 0, NULL, &c))
            snprintf(b, sizeof b, "Esc or gamepad %s cancels", code_label(0, c));
        else snprintf(b, sizeof b, "Esc cancels");
    } else snprintf(b, sizeof b, "%s cancels", cancel);
    text_fit(F_SEMI, fs, x + 18, y + 288, w - 36, fg, b);
}

static void draw_mapping(void) {
    char b[256], label[64];
    const int big = g_access_readable, fs = big ? 22 : 18;
    const Col fg = big ? WHITE_ : TEXT, muted = big ? WHITE_ : DIM;
    nav_backdrop();
    nav_head(83);
    text(F_BOLD, 25, 14, 6, fg, "CONTROL MAPPING");
    const char *md = mapping_midi_device();
    snprintf(b, sizeof b, "MIDI: %s", md ? md : "not connected");
    text_fit(F_SEMI, fs, SCREEN_W / 2, 10, SCREEN_W / 2 - 14, muted, b);
    snprintf(b, sizeof b, "Context: < %s >", MAP_CONTEXT[g_map_ui.ctx]);
    text(F_BOLD, fs, 14, 40, fg, b);
    int px = SCREEN_W * 44 / 100, kx = SCREEN_W * 63 / 100, mx = SCREEN_W * 82 / 100;
    text(F_SEMI, fs, px, 56, muted, "Gamepad");
    text(F_SEMI, fs, kx, 56, muted, "Keyboard");
    text(F_SEMI, fs, mx, 56, muted, "MIDI");
    int hint_y = SCREEN_H - hint_height(), bottom = hint_y - 24;
    const int top = 88, row_h = big ? 46 : 38, n = map_row_count(g_map_ui.ctx);
    int rows = (bottom - top) / row_h;
    if (rows > n) rows = n;
    list_window(g_ui.sub_sel, n, rows, &g_ui.sub_scroll);
    for (int r = 0; r < rows; r++) {
        int i = g_ui.sub_scroll + r, a = map_row_action(g_map_ui.ctx, i), y = top + r * row_h, sel = i == g_ui.sub_sel;
        if (sel) {
            if (big) { col(WHITE_); frame(0, y, SCREEN_W - 8, row_h - 2); }
            else selbar(0, y, SCREEN_W - 8, row_h - 2);
            col(fg); fill(0, y, 4, row_h - 2);
        } else { col(LINE); fill(0, y + row_h - 2, SCREEN_W - 8, 1); }
        int ty = y + (row_h - fs - 4) / 2;
        if (i == MAP_RESTORE_ROW) { text(F_BOLD, fs, 14, ty, fg, "Restore this bank's defaults"); continue; }
        if (i == MAP_BANK_ROW) {
            const char *confirm = action_label(IC_MAPPING, IA_UI(LAYER_PLAIN, B_A), B_A);
            snprintf(b, sizeof b, "%s deck   \xC2\xB7   %s to switch", map_single ? "Single" : "Double", confirm);
            text(F_BOLD, fs, 14, ty, fg, "Mapping bank");
            text_fit(F_SEMI, fs, px, ty, SCREEN_W - px - 14, muted, b);
            continue;
        }
        text_fit(F_SEMI, fs, 14, ty, px - 26, sel ? fg : muted, map_action_name(g_map_ui.ctx, a));
        map_binding_text(g_map_ui.ctx, a, MAP_PAD, 0, label, sizeof label);
        text_fit(F_SEMI, fs, px, ty, kx - px - 8, fg, label);
        map_binding_text(g_map_ui.ctx, a, MAP_KEY, 0, label, sizeof label);
        text_fit(F_SEMI, fs, kx, ty, mx - kx - 8, fg, label);
        map_binding_text(g_map_ui.ctx, a, MAP_MIDI, 0, label, sizeof label);
        text_fit(F_SEMI, fs, mx, ty, SCREEN_W - mx - 12, fg, label);
    }
    scrollbar(top, rows, row_h, n, g_ui.sub_scroll);
    snprintf(b, sizeof b, "%d / %d   \xC2\xB7   %s", g_ui.sub_sel + 1, n,
             map_safe_mode() ? "Safe bindings: changes are temporary" :
             map_single ? "Saved to data/mapping-single.conf" : "Saved to data/mapping.conf");
    text_c(F_SEMI, big ? 18 : 15, SCREEN_W / 2, bottom + 2, muted, b);
    draw_hints(hint_y);
    if (ui_mapping_capturing()) {
        text_flush();
        map_panel(hint_y);
    }
}

/* Settings > Gain & loudness: rows, then what each deck and the master are doing now */
static void draw_gain(void) {
    char b[300];
    nav_backdrop();
    nav_head(50);
    text(F_BOLD, nav_size(24), 14, 10, nav_fg(TEXT), "GAIN & LOUDNESS");
    const int top = 56, panel = 92;
    const int bottom = SCREEN_H - hint_height();
    int avail = (bottom - 8 - panel - top) / NGAINROWS, row_h = g_access_readable ? 40 : avail > 40 ? 40 : avail < 26 ? 26 : avail;
    int fs = g_access_readable ? 22 : row_h >= 34 ? 18 : 15;
    /* short screens: the rows scroll above the readout */
    int rows = (bottom - 8 - panel - top) / row_h; if (rows > NGAINROWS) rows = NGAINROWS;
    static int scroll; list_window(g_ui.sub_sel, NGAINROWS, rows, &scroll);
    for (int r = 0; r < rows; r++) {
        int i = scroll + r, y = top + r * row_h, sel = i == g_ui.sub_sel;
        if (sel) { nav_select(0, y, SCREEN_W, row_h - 2); col(nav_fg(TEXT)); fill(0, y, 4, row_h - 2); }
        else { col(PANEL); fill(0, y + row_h - 2, SCREEN_W, 1); }
        if (i == 7 && r > 0) { col(LINE); fill(0, y - 1, SCREEN_W, 2); }  /* deck rows | master rows */
        int ty = y + (row_h - 2 - fs - 4) / 2;
        if (g_access_readable) text_fit(F_SEMI, fs, 22, ty, 280, WHITE_, gain_row_name(i));
        else text(F_SEMI, fs, 22, ty, sel ? TEXT : DIM, gain_row_name(i));
        gain_row_value(i, b, sizeof b);
        float vx = SCREEN_W - 50, mw = SCREEN_W - 50 - 330;
        float w = text_w(F_BOLD, fs - 2, b); if (w > mw) w = mw;
        text_fit(F_BOLD, fs - 2, (int)(vx - w), ty + 2, (int)mw, nav_fg(sel ? DECKC[0] : TEXT), b);
        if (sel) { text(F_BOLD, fs, (int)(vx - w) - 22, ty, nav_fg(DIM), "<"); text(F_BOLD, fs, (int)vx + 14, ty, nav_fg(DIM), ">"); }
    }
    if (rows < NGAINROWS) scrollbar(top, rows, row_h, NGAINROWS, scroll);
    int y = top + rows * row_h + 6;
    if (!g_access_readable) surface(8, y, SCREEN_W - 16, bottom - y - 6);
    for (int k = 0; k < 2; k++) {
        const Deck *d = &g_eng.deck[k];
        const Track *t = d->track;
        if (!t) snprintf(b, sizeof b, "DECK %c  empty", 'A' + k);
        else if (atomic_load(&((Track *)t)->loud_ok) != 1) snprintf(b, sizeof b, "DECK %c  measuring...   manual %+.1f dB", 'A' + k, d->trim_db);
        else snprintf(b, sizeof b, "DECK %c  track %.1f LUFS (whole %.1f, peak %.1f dBFS)   auto %+.1f   manual %+.1f   =  %+.1f dB",
                      'A' + k, t->lufs_top[1], t->lufs, t->peak_db, autogain_db(t), d->trim_db, autogain_db(t) + d->trim_db);
        text_fit(F_SEMI, nav_size(15), 20, y + 6 + k * 22, SCREEN_W - 40, nav_fg(DECKC[k]), b);
    }
    if (g_eng.mg_lufs > -60) snprintf(b, sizeof b, "MASTER  now %.1f LUFS (3 s)   auto %+.1f   manual %+.1f dB", g_eng.mg_lufs, g_eng.mg_auto, g_eng.master_db);
    else snprintf(b, sizeof b, "MASTER  silent   auto %+.1f   manual %+.1f dB", g_eng.mg_auto, g_eng.master_db);
    text_fit(F_SEMI, nav_size(15), 20, y + 50, SCREEN_W - 40, nav_fg(TEXT), b);
    if (g_access_readable || !slot_unchanged(IC_GAIN, LAYER_PLAIN, B_UP) || !slot_unchanged(IC_GAIN, LAYER_PLAIN, B_DOWN) ||
        !slot_unchanged(IC_GAIN, LAYER_PLAIN, B_LEFT) || !slot_unchanged(IC_GAIN, LAYER_PLAIN, B_RIGHT) ||
        !slot_unchanged(IC_GAIN, LAYER_PLAIN, B_B)) draw_hints(bottom);
}

static void draw_audio(void) {
    char b[300];
    nav_backdrop();
    nav_head(50);
    text(F_BOLD, nav_size(24), 14, 10, nav_fg(TEXT), "AUDIO ROUTING & HEADPHONE CUE");
    /* rows shrink on short screens so the status panel (~100 px) still fits */
    const int top = 56, bottom = SCREEN_H - hint_height(), avail = (bottom - 8 - 100 - top) / NAUDIO;
    const int row_h = avail < 50 ? (avail < 36 ? 36 : avail) : 50;
    for (int i = 0; i < NAUDIO; i++) {
        int y = top + i * row_h, sel = i == g_ui.sub_sel;
        if (sel) { nav_select(0, y, SCREEN_W, row_h - 3); col(nav_fg(TEXT)); fill(0, y, 4, row_h - 3); }
        else { col(PANEL); fill(0, y + row_h - 3, SCREEN_W, 1); }
        if (i == 3 || i == 4) { col(DECKC[i - 3]); fill(10, y + 10, 4, row_h - 23); }
        int ty = y + (row_h - 3 - 24) / 2;
        if (g_access_readable) text_fit(F_SEMI, nav_size(20), 22, ty, 250, WHITE_, audio_row_name(i));
        else text(F_SEMI, 20, 22, ty, sel ? TEXT : DIM, audio_row_name(i));
        audio_row_value(i, b, sizeof b);
        float vx = SCREEN_W - 50;
        float vw = text_w(F_BOLD, nav_size(17), b);
        text_fit(F_BOLD, nav_size(17), vx - vw < 300 ? 300 : vx - vw, ty + 2, vx - 300, nav_fg(sel ? DECKC[0] : TEXT), b);
        if (sel) { text(F_BOLD, nav_size(20), 278, ty, nav_fg(DIM), "<"); text(F_BOLD, nav_size(20), vx + 14, ty, nav_fg(DIM), ">"); }
    }
    /* what is actually open, and what the mode means */
    int y = top + NAUDIO * row_h + 8;
    if (!g_access_readable) surface(8, y, SCREEN_W - 16, bottom - y - 8);
    if (g_eng.dev) snprintf(b, sizeof b, "Master now on: %s  \xC2\xB7  %d ch  \xC2\xB7  %d Hz", g_eng.dev_name[0] ? g_eng.dev_name : "system default", g_eng.out_channels, g_eng.rate);
    else snprintf(b, sizeof b, "No audio output open -- check log.txt");
    text_fit(F_SEMI, nav_size(15), 20, y + 8, SCREEN_W - 40, nav_fg(g_eng.dev ? GOOD : BARC), b);
    static const char *EXPL[NOUTMODES] = {
        "One output, as before. The headphone cue is not sent anywhere.",
        "One jack + a stereo-to-two-mono splitter: left = master (speakers), right = headphones.",
        "A 4-channel DJ interface on the OTG port: outputs 1-2 master, 3-4 headphones.",
        "Master on one output, headphones on another -- e.g. the jack and a USB DAC.",
    };
    text_fit(F_SEMI, nav_size(15), 20, y + 30, SCREEN_W - 40, nav_fg(TEXT), EXPL[g_eng.out_mode]);
    if (g_eng.out_mode != OUT_STEREO) {
        /* what the headphones hear right now: master until a deck cue is pressed */
        const char *hear = !g_eng.pfl[0] && !g_eng.pfl[1] ? (g_eng.hp_auto ? "MASTER (no deck cue on)" : "nothing (no deck cue on)")
                         : g_eng.pfl[0] && g_eng.pfl[1] ? "CUE A + B" : g_eng.pfl[0] ? "CUE A" : "CUE B";
        if (g_eng.out_mode == OUT_TWO && !g_eng.cue_dev) snprintf(b, sizeof b, "Headphone output not open -- pick a second device above");
        else if (g_eng.out_mode == OUT_TWO) snprintf(b, sizeof b, "Headphones on %s  \xC2\xB7  hearing %s", g_eng.cue_name[0] ? g_eng.cue_name : "system default", hear);
        else snprintf(b, sizeof b, "Headphones hearing %s", hear);
        text_fit(F_SEMI, nav_size(15), 20, y + 52, SCREEN_W - 40, nav_fg(g_eng.out_mode == OUT_TWO && !g_eng.cue_dev ? LOOPC : GOOD), b);
    }
    static char devs[300]; static Uint32 devs_at;        /* the device list, refreshed once a second */
    if (!devs_at || SDL_GetTicks() - devs_at > 1000) {
        int n = SDL_GetNumAudioDevices(0);
        snprintf(devs, sizeof devs, "%d output%s found", n, n == 1 ? "" : "s");
        for (int k = 0; k < n && k < 3; k++) { const char *nm = SDL_GetAudioDeviceName(k, 0); if (nm) { strncat(devs, k ? ", " : ": ", sizeof devs - strlen(devs) - 1); strncat(devs, nm, sizeof devs - strlen(devs) - 1); } }
        devs_at = SDL_GetTicks();
    }
    text_fit(F_SEMI, nav_size(13), 20, y + 76, SCREEN_W - 40, nav_fg(FAINT), devs);
    draw_hints(bottom);
}

/* ---- Stems and Layout pages: rows, then an info panel ----------------------------- */
int settings_row_height(int n) {
    (void)n;
    return SCREEN_H < 560 ? 40 : 50;
}

static int rows_page_rows(int n, int ninfo) {
    const int top = 56, bottom = SCREEN_H - hint_height();
    int rows = (bottom - top - 8 - (ninfo ? 20 + 22 * ninfo : 0)) / settings_row_height(n);
    if (rows < 1) rows = 1;
    return rows < n ? rows : n;
}

int ui_settings_sub_row_at(int y) {
    int n, info;
    switch (g_ui.sub) {
    case 5: n = NSTEMROWS; info = 5; break;
    case 6: n = NLAYOUTROWS + ACCESS_LAYOUT_ROWS; info = 3; break;
    case 7: n = LINK_ROWS; info = 3; break;
    case 8: n = DVS_ROWS; info = 3; break;
    default: return -1;
    }
    const int top = 56, row_h = settings_row_height(n);
    if (y < top || y >= top + rows_page_rows(n, info) * row_h) return -1;
    int row = g_ui.sub_scroll + (y - top) / row_h;
    return row >= 0 && row < n ? row : -1;
}

static void draw_rows_page(const char *title, int n, const char *(*name)(int), void (*value)(int, char *, size_t),
                           const char *const *info, int ninfo) {
    char b[300];
    nav_backdrop();
    nav_head(50);
    text(F_BOLD, nav_size(24), 14, 10, nav_fg(TEXT), title);
    const int top = 56, row_h = settings_row_height(n), bottom = SCREEN_H - hint_height();
    const int rows = rows_page_rows(n, ninfo);
    list_window(g_ui.sub_sel, n, rows, &g_ui.sub_scroll);
    for (int r = 0; r < rows; r++) {
        int i = r + g_ui.sub_scroll, y = top + r * row_h, sel = i == g_ui.sub_sel;
        if (sel) { nav_select(0, y, SCREEN_W, row_h - 3); col(nav_fg(TEXT)); fill(0, y, 4, row_h - 3); }
        else { col(PANEL); fill(0, y + row_h - 3, SCREEN_W, 1); }
        int ty = y + (row_h - 3 - 24) / 2;
        value(i, b, sizeof b);
        int swatches = name == layout_row_name && (i == 9 || i == 10);
        float vx = SCREEN_W - 50, w = text_w(F_BOLD, nav_size(17), b);
        float label_end = vx - w - 32;
        if (swatches && label_end >= 400) label_end = 286;
        else swatches = 0;
        text_fit(F_SEMI, nav_size(20), 22, ty, label_end - 22, nav_fg(sel ? TEXT : DIM), name(i));
        text(F_BOLD, nav_size(17), vx - w, ty + 2, nav_fg(sel ? DECKC[0] : TEXT), b);
        if (sel) { text(F_BOLD, nav_size(20), vx - w - 22, ty, nav_fg(DIM), "<"); text(F_BOLD, nav_size(20), vx + 14, ty, nav_fg(DIM), ">"); }
        if (swatches) {
            /* Keep the theme preview swatches with the controls in Layout,
             * matching the former look screen without exposing a second set
             * of theme rows in the main settings list. */
            int sy = y + (row_h - 18) / 2;
            if (i == 9) {
                Col sw[4] = { DECKC[0], DECKC[1], BG, PANEL };
                for (int k = 0; k < 4; k++) { int sx = 300 + k * 22; col(sw[k]); fill(sx, sy, 18, 18); col(LINE); frame(sx, sy, 18, 18); }
            } else {
                Col sw[3] = { W_LOW, W_MID, W_HIGH };
                for (int k = 0; k < 3; k++) { int sx = 300 + k * 22; col(BG); fill(sx, sy, 18, 18); col(sw[k]); fill(sx + 3, sy + 3, 12, 12); col(LINE); frame(sx, sy, 18, 18); }
            }
        }
    }
    scrollbar(top, rows, row_h, n, g_ui.sub_scroll);
    int y = top + rows * row_h + 8;
    if (!g_access_readable && bottom - y > 8) surface(8, y, SCREEN_W - 16, bottom - y - 8);
    for (int i = 0; i < ninfo && y + 8 + i * 22 + 18 <= bottom; i++)
        text_fit(F_SEMI, nav_size(15), 20, y + 8 + i * 22, SCREEN_W - 40, nav_fg(i == 0 ? TEXT : DIM), info[i]);
    draw_hints(bottom);
}
static void draw_stems_page(void) {
    static char mem[160], use[160];
    long av = mem_available_mb();
    long long pcm = atomic_load(&g_pcm_bytes) >> 20;
    if (av >= 0) snprintf(mem, sizeof mem, "Memory: %lld MB of decoded audio in use, %ld MB free. Stems use 4x a track (~42 MB a minute).", pcm, av);
    else snprintf(mem, sizeof mem, "Memory: %lld MB of decoded audio in use (limit %d MB). Stems use 4x a track (~42 MB a minute).", pcm, STEM_MEM_MAX_MB);
    snprintf(use, sizeof use, "Mute them with START held: Y X L1 L2 deck A, B A R1 R2 deck B, L3 / R3 all back on (Settings > mapping).");
    const char *info[] = {
        "Split tracks on a computer (Demucs, UVR, Logic ...), then put the stems next to the track:",
        "  Track.mp3 + folder Track.stems/ with vocals, drums, bass, other (.wav / .flac / .mp3)",
        "  or files named Track (Vocals).wav, Track - Drums.wav, Track_bass.wav ...",
        use, mem,
    };
    draw_rows_page("STEMS", NSTEMROWS, stem_row_name, stem_row_value, info, 5);
}
static void draw_layout_page(void) {
    const char *access_info[] = {
        "One-shot: press the layer key, then an action. Press the layer key again to cancel.",
        "Latched: press the layer key again to return to the plain layer.",
        "Hiding the deck hints gives waveforms their room; focus and layer indicators stay visible.",
    };
    const char *layout_info[] = {
        "Single deck unloads deck B. Stop B before switching. Mixer controls stay mapped when hidden.",
        "Hiding the hint lines gives the waveforms their room.",
        "On a deck with stems, the stem faders take the EQ's place (the EQ still works if mapped).",
    };
    draw_rows_page("LAYOUT & ACCESSIBILITY", NLAYOUTROWS + ACCESS_LAYOUT_ROWS, layout_row_name, layout_row_value,
                   g_ui.sub_sel >= NLAYOUTROWS ? access_info : layout_info, 3);
}

/* ---- credits (Settings > Credits) ----------------------------------------------
 * One entry per line: 'H' heading, 'T' title line, 'L' library name, 'D' detail.
 * Keep this list in step with THIRD_PARTY.md when a library is added. */
static const char *const CREDITS[] = {
    "Tdecks4all " OD2_VERSION,
    "DTwo-deck DJ player for handhelds and computers",
    "H",
    "HCREATED BY",
    "LKim Schultz",
    "D@kimschultz.jpg  \xC2\xB7  kimschultz.com.br",
    "H",
    "HLIBRARIES",
    "LSDL2 -- Simple DirectMedia Layer",
    "DSam Lantinga and the SDL contributors  \xC2\xB7  zlib licence",
    "DWindow, graphics, audio output, gamepads, keyboard",
    "Lxwax 1.9 timecode decoder",
    "DMark Hills / GPL version 3",
    "Lyxml",
    "DYoran Heling / MIT",
    "Ldr_mp3, dr_flac, dr_wav  (dr_libs)",
    "DDavid Reid  \xC2\xB7  public domain (Unlicense) or MIT-0",
    "DMP3, FLAC, WAV and AIFF decoding",
    "Lstb_truetype",
    "DSean Barrett  \xC2\xB7  public domain or MIT",
    "DFont rendering",
    "Lstb_image / album covers",
    "DSean Barrett and contributors / public domain or MIT",
    "Lstb_image_write",
    "DSean Barrett  \xC2\xB7  public domain or MIT",
    "DScreenshots in the offline test mode",
    "H",
    "HFONT",
    "LBarlow Condensed",
    "DJeremy Tribby  \xC2\xB7  SIL Open Font License 1.1",
    "H",
    "HPLATFORM",
    "LPortMaster",
    "DThe PortMaster team  \xC2\xB7  launcher and gptokeyb on handhelds",
    "LALSA raw MIDI  \xC2\xB7  Windows MIDI (WinMM)  \xC2\xB7  CoreMIDI",
    "DThe operating systems' own MIDI input, no extra libraries",
    "H",
    "DFull licence texts: THIRD_PARTY.md and LICENSE.font-barlow.txt",
};
#define NCREDITS ((int)(sizeof CREDITS / sizeof CREDITS[0]))

static void draw_credits(void) {
    nav_backdrop();
    nav_head(48);
    text(F_BOLD, nav_size(24), 14, 10, nav_fg(TEXT), "CREDITS");
    const int top = 64, bottom = SCREEN_H - hint_height() - 8, lh = g_access_readable ? 34 : 30;
    int rows = (bottom - top) / lh, maxs = NCREDITS - rows; if (maxs < 0) maxs = 0;
    if (g_ui.sub_scroll > maxs) g_ui.sub_scroll = maxs;
    for (int i = 0; i < rows && g_ui.sub_scroll + i < NCREDITS; i++) {
        const char *c = CREDITS[g_ui.sub_scroll + i];
        int y = top + i * lh;
        switch (c[0]) {
        case 'T': text(F_BOLD, nav_size(24), 22, y, nav_fg(TEXT), c + 1); break;
        case 'H': if (c[1]) { text(F_BOLD, nav_size(15), 22, y + 8, nav_fg(LOOPC), c + 1); col(LINE); fill(22, y + lh - 3, SCREEN_W - 44, 1); } break;
        case 'L': text(F_SEMI, nav_size(20), 22, y + 2, nav_fg(TEXT), c + 1); break;
        default:  text_fit(F_SEMI, nav_size(15), 34, y + 5, SCREEN_W - 56, nav_fg(DIM), c + 1); break;
        }
    }
    if (maxs > 0) {
        int th = rows * lh, bh = th * rows / NCREDITS, by = top + (th - bh) * g_ui.sub_scroll / maxs;
        col(LINE); fill(SCREEN_W - 6, top, 4, th); col(DIM); fill(SCREEN_W - 6, by, 4, bh);
    }
    draw_hints(SCREEN_H - hint_height());
}

int ui_settings_rows(void) {
    return settings_visible_count() + (g_single_stick || g_access_readable || g_access_toast_ms != 1600 ||
                        g_access_repeat != ACCESS_REPEAT_NORMAL || g_access_layer_mode != ACCESS_LAYER_HOLD);
}

int ui_settings_entry(int row) {
    if (row < 0 || row >= ui_settings_rows()) return -1;
    return row == settings_visible_count() ? NSETTINGS : settings_row_at(row);
}

static int settings_rows_on_screen(void) {
    int rows = (SCREEN_H - hint_height() - 22 - 56) / 52, n = ui_settings_rows();
    return rows < 1 ? 1 : rows > n ? n : rows;
}

static void draw_settings(void) {
    if (g_ui.sub == 1) { draw_mapping(); return; }
    if (g_ui.sub == 2) { draw_audio(); return; }
    if (g_ui.sub == 4) { draw_gain(); return; }
    if (g_ui.sub == 5) { draw_stems_page(); return; }
    if (g_ui.sub == 8) {
        const char *info[]={"Connect stereo line-level timecode to inputs 1 and 2. Turn direct monitoring off.",
          "Relative controls speed and direction. Absolute also follows needle position.",
          "Select START to enable capture. Changing any option stops decoding."};
        draw_rows_page("DVS DECODER",DVS_ROWS,dvs_name,dvs_value,info,3); return;
    }
    if (g_ui.sub == 7) {
        const char *info[] = {"Use the same WiFi network and session on every device.",
            g_set.single==3 ? "Choose HOST on the computer, DECK A and DECK B on the controllers." :
                "Choose different players and matching mixer settings.",
            g_set.single==3 ? "Select CONNECT on all three. The host plays both decks." :
                "Select CONNECT on both players."};
        draw_rows_page("SYNC OVER WIFI",LINK_ROWS,link_name,link_value,info,3); return;
    }
    if (g_ui.sub == 6) { draw_layout_page(); return; }
    if (g_ui.sub == 3) { draw_credits(); return; }
    nav_backdrop();
    nav_head(50);
    text(F_BOLD, nav_size(24), 14, 10, nav_fg(TEXT), "SETTINGS");
    text_r(F_SEMI, nav_size(15), SCREEN_W - 14, 16, nav_fg(DIM), "decks4all " OD2_VERSION);
    /* A scrolling list: the visible row count comes from the screen height,
     * so other resolutions only change how many rows show at once. */
    const int top = 56, row_h = 52, hint_y = SCREEN_H - hint_height(), bottom = hint_y - 22, n = ui_settings_rows();
    const int rows = settings_rows_on_screen();
    if (g_ui.set_sel >= n) g_ui.set_sel = n - 1;
    list_window(g_ui.set_sel, n, rows, &g_ui.set_scroll);
    char b[64];
    for (int r = 0; r < rows; r++) {
        int row = g_ui.set_scroll + r;
        int i = ui_settings_entry(row);
        int y = top + r * row_h, sel = row == g_ui.set_sel;
        if (sel) { nav_select(0, y, SCREEN_W, row_h - 3); col(nav_fg(TEXT)); fill(0, y, 4, row_h - 3); }
        else { col(PANEL); fill(0, y + row_h - 3, SCREEN_W, 1); }
        int fxrow = i >= SET_FX_AU && i <= SET_FX_BD;
        if (fxrow) {                                    /* FX rows: deck colour tab */
            col(DECKC[(i - SET_FX_AU) / 2]); fill(10, y + 10, 4, row_h - 23);
        }
        int ty = y + (row_h - 3 - 24) / 2;
        if (i == NSETTINGS) {
            text(F_SEMI, nav_size(20), 22, ty, nav_fg(sel ? TEXT : DIM), "Quit decks4all");
            snprintf(b, sizeof b, "%s to quit", action_label(IC_SETTINGS, IA_UI(LAYER_PLAIN, B_A), B_A));
        } else settings_value(i, b, sizeof b);
        float vw = text_w(F_BOLD, nav_size(20), b);
        Col vc = nav_fg(sel ? DECKC[fxrow ? (i - SET_FX_AU) / 2 : 0] : TEXT);
        int vx = SCREEN_W - 50;
        if (i < NSETTINGS) {
            if (g_access_readable) {
                float bound = i == SET_PALETTE || i == SET_WAVE || i == SET_XCURVE ? 300 : vx - vw - 34;
                text_fit(F_SEMI, nav_size(20), 22, ty, bound - 22, WHITE_, settings_name(i));
            } else text(F_SEMI, 20, 22, ty, sel ? TEXT : DIM, settings_name(i));
        }
        text_r(F_BOLD, nav_size(20), vx, ty, vc, b);
        if (sel && i < NSETTINGS) { text(F_BOLD, nav_size(20), vx - vw - 26, ty, nav_fg(DIM), "<"); text(F_BOLD, nav_size(20), vx + 14, ty, nav_fg(DIM), ">"); }
        if (i == SET_PALETTE || i == SET_WAVE) {        /* swatches: decks + background + panel / the three bands */
            Col sw[4] = { DECKC[0], DECKC[1], BG, PANEL }, ww[3] = { W_LOW, W_MID, W_HIGH };
            int n = i == SET_PALETTE ? 4 : 3;
            for (int k = 0; k < n; k++) {
                int sx = 300 + k * 22;
                if (i == SET_WAVE) { col(BG); fill(sx, y + 14, 18, 18); }
                col(i == SET_PALETTE ? sw[k] : ww[k]); if (i == SET_PALETTE) fill(sx, y + 14, 18, 18); else fill(sx + 3, y + 17, 12, 12);
                col(LINE); frame(sx, y + 14, 18, 18);
            }
        }
        if (i == SET_XCURVE) draw_curve(300, y + 5, 110, row_h - 12, g_set.xcurve);
        if (i == SET_MAPPING || i == SET_AUDIO || i == SET_CREDITS || i == SET_GAIN) { col(LINE); fill(10, y + 10, 4, row_h - 23); }
    }
    /* scrollbar + position */
    scrollbar(top, rows, row_h, n, g_ui.set_scroll);
    snprintf(b, sizeof b, "%d / %d   \xC2\xB7   saved to data/settings.conf", g_ui.set_sel + 1, n);
    text_c(F_SEMI, nav_size(13), SCREEN_W / 2, bottom + 3, nav_fg(FAINT), b);
    draw_hints(hint_y);
}

/* ---- frame --------------------------------------------------------------- */

/* Single player. Drawing records the same bounds used for pointer events. */
enum { OPEN_HOT = NACT, OPEN_PERFORMANCE, MIX_FADER };
static struct { SDL_Rect rect; int action; } hitboxes[2][32];
static int counts[2], pointers[2];
#define pointer_action pointers[screen_index]
#define player_keys hitboxes[screen_index]
#define player_count counts[screen_index]
static int player_unit(void) { return SCREEN_H < 560 ? 46 : SCREEN_H > 740 ? 66 : 56; }

static void player_key(int x, int y, int w, int h, const char *title, const char *hint, Col accent, int act) {
    if (player_count >= 32) return;
    player_keys[player_count].rect = (SDL_Rect){x,y,w,h};
    player_keys[player_count++].action = act;
    int held = mapping_action_held(act);
    surface(x+2,y+2,w-4,h-4);
    if (held) { Col pc = accent; pc.a = 210; col(pc); fill(x+3, y+3, w-6, h-7); }
    col(held ? TEXT : LINE); frame(x+2,y+2,w-4,h-4);
    col(accent); fill(x+3,y+h-6,w-6,3);
    int fs = h < 36 || w<76 ? 14 : h > 74 ? 23 : 19;
    text_c(F_BOLD,fs,x+w/2,y+(h-fs-(hint ? 17 : 0))/2-3,held ? BG : TEXT,title);
    if (hint) text_c(F_SEMI,14,x+w/2,y+h/2+1,DIM,hint);
}

/* The upper half of the single-deck MIXER tile is deliberately display-only.
 * It mirrors the compact channel strip in the full mixer without stealing a
 * click from the actual MIXER button below it. */
static void draw_single_mixer_status(int x, int y, int w, int h, const Deck *d, int side, int hpf_lock) {
    surface(x + 2, y + 2, w - 4, h - 4);
    col(LINE); frame(x + 2, y + 2, w - 4, h - 4);
    char b[96], fx[80];
    int cw = (w - 6) / 2, rh = (h - 6) / 2;
    int cx[2] = { x + 3 + cw / 2, x + 3 + cw + (w - 6 - cw) / 2 };
    int cy[2] = { y + 3 + rh / 2 - 5, y + 3 + rh + (h - 6 - rh) / 2 - 5 };
    /* Keep each label inside its own cell; this prevents long FX names from
     * drifting into the neighboring column on 480x320 and portrait layouts. */
    #define STATUS_CELL(font,px,col_,colidx,rowidx,str_) do { \
        float _mw = (float)cw - 6, _tw = text_w((font),(px),(str_)); \
        text_fit((font),(px),cx[(colidx)] - fminf(_tw,_mw) / 2.f,cy[(rowidx)],_mw,(col_), (str_)); \
    } while (0)
    snprintf(b, sizeof b, "CH %c %d%%", 'A' + side, (int)lroundf(d->volume * 100));
    STATUS_CELL(F_BOLD, 10, DECKC[side], 0, 0, b);
    fx_label(fx, sizeof fx, 0, d->fx_amt);
    STATUS_CELL(F_SEMI, 9, DIM, 1, 0, fx);
    snprintf(b, sizeof b, "HPF LOCK %s", hpf_lock ? "ON" : "OFF");
    STATUS_CELL(F_SEMI, 9, hpf_lock ? GOOD : DIM, 0, 1, b);
    snprintf(b, sizeof b, "EQ LOW CUT %s", d->eq_kill[2] ? "ON" : "OFF");
    STATUS_CELL(F_SEMI, 9, d->eq_kill[2] ? BARC : DIM, 1, 1, b);
    #undef STATUS_CELL
    col(LINE); vline(x + 3 + cw, y + 5, y + h - 5); SDL_RenderDrawLine(R, x + 5, y + 3 + rh, x + w - 5, y + 3 + rh);
}

int ui_settings_row_at(int y) {
    const int top = 56, row_h = 52;
    if (y < top || y >= top + settings_rows_on_screen() * row_h) return -1;
    int row = g_ui.set_scroll + (y - top) / row_h;
    return row >= 0 && row < ui_settings_rows() ? row : -1;
}

void ui_settings_hover(int y) {
    int row = ui_settings_row_at(y);
    if (row >= 0) g_ui.set_sel = row;
}

static int editor_hotcue_held(int slot) {
    if (!g_ui.start_held) return 0;
    for (int b = 0; b < B_COUNT; b++)
        if (g_ui.pad_held[b] && mapping_hotcue_slot(LAYER_START, b) == slot) return 1;
    return 0;
}

static void draw_editor_hotcue_row(int y, int h) {
    for (int i = 0; i < 9; i++) {
        int x = i * SCREEN_W / 9, w = SCREEN_W / 9;
        if (i == 8) {
            int held = g_ui.start_held && g_ui.pad_held[B_L3];
            surface(x + 2, y + 2, w - 4, h - 4);
            if (held) { Col pc = BARC; pc.a = 210; col(pc); fill(x + 3, y + 3, w - 6, h - 7); }
            col(held ? TEXT : BARC); frame(x + 2, y + 2, w - 4, h - 4);
            col(BARC); fill(x + 3, y + h - 6, w - 6, 3);
            text_c(F_BOLD, 14, x + w / 2, y + h / 2 - 10, held ? BG : TEXT, "CLEAR ALL");
            text_c(F_SEMI, 11, x + w / 2, y + h / 2 + 9, held ? BG : BARC, "START+L3");
            continue;
        }
        int held = editor_hotcue_held(i);
        Col ac = hotcue_color(i);
        surface(x + 2, y + 2, w - 4, h - 4);
        if (held) { Col pc = ac; pc.a = 210; col(pc); fill(x + 3, y + 3, w - 6, h - 7); }
        col(held ? TEXT : LINE); frame(x + 2, y + 2, w - 4, h - 4);
        col(ac); fill(x + 3, y + h - 6, w - 6, 3);
        char b[16]; snprintf(b, sizeof b, "HOT CUE %d", i + 1);
        text_c(F_BOLD, h > 40 ? 17 : 14, x + w / 2, y + h / 2 - 10, held ? BG : TEXT, b);
        text_c(F_SEMI, 12, x + w / 2, y + h / 2 + 9, held ? BG : DIM, i < 4 ? "D-PAD" : "FACE");
    }
}

void player_click(int x, int y, int down) {
    if (!down) {
        if (pointer_action) mapping_action(pointer_action,0);
        pointer_action = 0;
        return;
    }
    if ((!layout_single_deck() && g_set.dual!=1) || (!screen_index && (g_ui.settings || g_ui.browser || g_ed.open))) return;
    SDL_Point pt = {x,y};
    for (int i=0; i<player_count; i++) {
        SDL_Rect r = player_keys[i].rect;
        if (!SDL_PointInRect(&pt,&r)) continue;
        int a = player_keys[i].action;
        if (g_set.dual==1 && a==ACT_MIXER) { g_set.placement ^= 1<<screen_index; return; }
        if (screen_index) {
            if (a>=ACT_A_CUE && a<=ACT_A_PFL) a+=ACT_B_CUE-ACT_A_CUE;
            else if (a==ACT_PITCH_DOWN || a==ACT_PITCH_UP) {
                deck_tempo_nudge(&g_eng.deck[1],a==ACT_PITCH_UP?.0005:-.0005); return;
            } else if (a>=ACT_HOT1 && a<=ACT_HOT8) {
                deck_hot(&g_eng.deck[1],4*g_ui.bank+a-ACT_HOT1); return;
            }
        }
        if (a == OPEN_HOT || a==OPEN_PERFORMANCE) {
            int page=a==OPEN_HOT?1:2;
            if (page==2 && g_ui.hot_open==2) g_ui.hot_open=3;
            else if (page==2 && g_ui.hot_open==3) g_ui.hot_open=0;
            else g_ui.hot_open=g_ui.hot_open==page?0:page;
            g_ui.mixer_open=0;
        }
        else if (a >= MIX_FADER) {
            float v = fminf(1,fmaxf(0,1.f-(y-r.y-8.f)/(r.h-36)));
            g_ui.mix_sel=a-MIX_FADER;
            mixer_set(g_ui.mix_sel,v);
        } else { pointer_action = a; mapping_action(a,1); }
        return;
    }
}

static AnalysisResult reference;
static char reference_title[256],reference_artist[256],reference_key[16];
static CoverArt reference_cover;
static double reference_start;
void guide_clear(void) {
    free(reference.wave); reference=(AnalysisResult){0};
}
void guide_select(const char *path,const char *name) {
    AnalysisResult r={0};
    if (cache_load(g_lib.cache,path,&r) || !r.wave || r.wave_cols<=0) {
        free(r.wave); ui_toast("Wait for track analysis before choosing a reference"); return;
    }
    guide_clear(); reference=r; reference_start=now_seconds();
    library_tags(path,reference_title,sizeof reference_title,reference_artist,sizeof reference_artist,
              reference_key,sizeof reference_key);
    if (!reference_title[0]) snprintf(reference_title,sizeof reference_title,"%s",name);
    cover_load(&reference_cover,path);
    if (getenv("OD2_TEST")) reference_start-=8;
    else ui_toast("Reference running at %.2f BPM",r.bpm);
}
static int guide_height(void) {
    if (layout_single_deck() || g_set.dual==1) return (int)fmax(28,fmin(72,SCREEN_H*.086));
    return 0;
}
static void draw_guide(int y,int h,int other) {
    int width=SCREEN_W,cx=width/2,cy=y+h/2;
    double now=now_seconds(),bpm=0,phase=0,pos=0,speed=1,age=0;
    const unsigned char *wave=NULL;
    const char *title=NULL;
    int cols=0,remote=0;
    if (remote_library_client()) {
        Deck *d=&remote_decks[other];
        if(d->track) {
            wave=d->track->wave; cols=d->track->wave_cols;
            pos=remote_seconds(other); speed=deck_view_speed(d);
            bpm=deck_bpm(d); phase=(pos-d->track->first_beat)*d->track->bpm/60;
            title=d->track->title;
        }
    } else if (layout_single_multiplayer() && peer_guide.valid) {
        remote=1; title=peer_guide.title; bpm=peer_guide.bpm;
        age=peer_guide.playing?fmax(0,now-peer_guide.when):0;
        phase=peer_guide.phase+age*bpm/60;
    } else if (g_set.single==1 && reference.wave) {
        wave=reference.wave; cols=reference.wave_cols; bpm=reference.bpm;
        pos=fmod(reference.default_cue+now-reference_start,cols/WAVE_CPS);
        phase=(pos-reference.first_beat)*bpm/60;
        title=reference_title;
    } else if (g_set.dual==1 && g_eng.deck[other].track) {
        Deck *d=&g_eng.deck[other];
        wave=d->track->wave; cols=atomic_load(&d->track->wave_cols);
        speed=deck_view_speed(d); pos=g_disp[other]; bpm=deck_bpm(d);
        phase=(pos-d->track->first_beat)*d->track->bpm/60;
        title=d->track->title;
    }
    surface(0,y,width,h);
    col(LINE); fill(0,cy,width,1); fill(0,y+h-1,width,1);
    if (!title) {
        text_c(F_SEMI,14,cx,cy-8,DIM,g_set.single==1?"B IN BROWSER  /  SELECT REFERENCE":other?"DECK B  /  WAITING FOR TRACK":"DECK A  /  WAITING FOR TRACK");
        return;
    }
    if (wave && remote_library_client()) {
        /* Batch the reference strip by band, even on software renderers. */
        const Col colors[NBANDS]={W_LOW,W_MID,W_HIGH};
        float gain=remote_decks[other].track->wave_gain;
        double step=g_ui.zoom*speed*WAVE_CPS/width;
        for(int base=0;base<width;base+=512) {
            SDL_Rect spans[NBANDS][256];
            int counts[NBANDS]={0};
            for(int x=base;x<width && x<base+512;x+=2) {
                int start=(int)floor(pos*WAVE_CPS+(x-cx)*step);
                int end=start+1+(int)(2*step);
                uint8_t peak[NBANDS]={0};
                for(int i=start<0?0:start;i<cols && i<end;i++)
                    for(int b=0;b<NBANDS;b++)
                        if(wave[i*NBANDS+b]>peak[b]) peak[b]=wave[i*NBANDS+b];
                for(int b=0;b<NBANDS;b++) {
                    int a=band_h(peak[b],gain*BANDG[b],h/2-2);
                    if(a) spans[b][counts[b]++]=(SDL_Rect){x,cy-a,2,a*2};
                }
            }
            for(int b=0;b<NBANDS;b++) if(counts[b]) {
                col(colors[b]); SDL_RenderFillRects(R,spans[b],counts[b]);
            }
        }
    } else {
    col(DECKC[other]);
    for (int x=0;x<width;x+=2) {
        double dt=(x-cx)*g_ui.zoom/width;
        int peak=0;
        if (remote) {
            int k=(int)floor(GUIDE_BINS/2+(dt+age)*50);
            if ((unsigned)k<GUIDE_BINS) peak=peer_guide.wave[k];
        } else if (wave) {
            int k=(int)floor((pos+dt*speed)*WAVE_CPS);
            int end=k+1+(int)(2*g_ui.zoom*speed*WAVE_CPS/width);
            for (;k<end;k++) if ((unsigned)k<(unsigned)cols)
                for (int j=0;j<NBANDS;j++) if (wave[k*NBANDS+j]>peak) peak=wave[k*NBANDS+j];
        }
        int a=peak*(h-6)/400; if (a>h/2-2) a=h/2-2;
        if (a) fill(x,cy-a,2,2*a);
    }
    }
    if (bpm>0) {
        double step=60.*width/(bpm*g_ui.zoom);
        col(DIM);
        for (double x=cx+(ceil(phase)-phase)*step; x<width; x+=step) fill((int)x,y+1,1,h-2);
        for (double x=cx+(ceil(phase)-phase-1)*step; x>=0; x-=step) fill((int)x,y+1,1,h-2);
    }
    char caption[300];
    snprintf(caption,sizeof caption,"%s  %.2f   %s",g_set.single==1?"REF":other?"B":"A",bpm,title);
    col(PANEL); fill(0,y,cx-14,18);
    text_fit(F_SEMI,14,5,y,cx-20,TEXT,caption);
    col(TEXT); fill(cx-1,y,2,h);
}

/* Two equal track headers. Letter and color stay with the physical player
 * when tempo control moves. Only the current screen's transport is active. */
static void header_cover(int side,int x,int y,int n,const CoverArt *art) {
    CoverTexture *cache=&covers[screen_index][side];
    if (art && art->valid) {
        if (!cache->texture)
            cache->texture=SDL_CreateTexture(R,SDL_PIXELFORMAT_RGB565,SDL_TEXTUREACCESS_STATIC,COVER_SIDE,COVER_SIDE);
        if (cache->texture && (!cache->last.valid || memcmp(art->pixels,cache->last.pixels,sizeof art->pixels))) {
            if (SDL_UpdateTexture(cache->texture,NULL,art->pixels,2*COVER_SIDE)==0) cache->last=*art;
            else cache->last.valid=0;
        }
        if (cache->texture && cache->last.valid) {
            SDL_Rect dst={x,y,n,n};
            SDL_RenderCopy(R,cache->texture,NULL,&dst);
            return;
        }
    }
    /* Empty sleeve and record for untagged tracks. */
    Col accent=DECKC[side];
    col(mixc(PANEL,accent,.15f)); fill(x,y,n,n);
    float r=n*.44f,cx=x+n*.5f,cy=y+n*.5f;
    ball(cx,cy,r,r,-.45f,-.45f,rgba(66,70,78,255),rgba(9,9,12,255));
    ball(cx,cy,r*.36f,r*.36f,0,0,accent,accent);
    ball(cx,cy,1.5f,1.5f,0,0,BLACK_,BLACK_);
}

static void track_header(int side,int role,int height) {
    /* Each title gets a quarter of the header. The four transport controls
     * share the remaining half, including in paired play. */
    int x=side*SCREEN_W/4,end=(side+1)*SCREEN_W/4;
    int local=side==role, badge=height*2/5, square=height-12;
    const Deck *deck=remote_library_client()?&remote_decks[side]:local?&g_eng.deck[screen_index]:g_set.dual==1?&g_eng.deck[side]:NULL;
    const Track *track=deck?deck->track:NULL;
    const CoverArt *art=NULL;
    const char *title="No track",*artist="Open BROWSE";
    int key=-1, shift=0;
    if (track) {
        title=track->title; artist=track->artist;
        int ready=atomic_load_explicit(&track->analysed,memory_order_acquire);
        key=key_resolve(track->key,ready?track->key_det:-1);
        shift=deck->key_shift;
        if (atomic_load_explicit(&track->cover_ready,memory_order_acquire)) art=&track->cover;
    } else if (!local && g_set.single==1) {
        if (reference.wave) {
            title=reference_title; artist=reference_artist; art=&reference_cover;
            key=key_resolve(reference_key,reference.key);
        } else { title="Reference"; artist="B in browser"; }
    } else if (!local && g_set.single==2) {
        if (peer_guide.valid) {
            title=peer_guide.title; artist=peer_guide.artist; art=&peer_guide.cover;
            key=key_resolve(peer_guide.key,peer_guide.detected_key); shift=peer_guide.key_shift;
        } else artist=link_connected()?"Waiting for track":"Waiting for link";
    }
    Col dc=DECKC[side];
    col(local?dc:mixc(PANEL,dc,.15f)); fill(x,0,badge,height);
    text_c(F_BOLD,20,x+badge/2,(height-20)/2,
           local?(lum(dc)>.51f?BLACK_:WHITE_):dc,side?"B":"A");
    header_cover(side,x+badge+5,6,square,art);
    int left=x+badge+square+11,width=end-left-5;
    text_fit(F_BOLD,height<52?17:20,left,height/2-22,width,TEXT,title);
    if (track || art) {
        char short_key[12]="--";
        if (key>=0) key_short((key/12)*12+(key+shift+12)%12,short_key,sizeof short_key);
        if (shift) snprintf(short_key+strlen(short_key),sizeof short_key-strlen(short_key)," %+d",shift);
        int pad=(int)ceilf(text(F_BOLD,15,left,height/2+2,dc,short_key))+7;
        left+=pad; width-=pad;
    }
    if (width>12) text_fit(F_SEMI,15,left,height/2+2,width,DIM,artist);
    if (layout_single_multiplayer() && link_connected() && !link_external() && local!=link_master()) {
        player_keys[player_count].rect=(SDL_Rect){x,0,end-x,height};
        player_keys[player_count++].action=ACT_SYNC_MASTER;
    }
    col(local?dc:LINE); fill(x,height-2,end-x,2);
}

static void draw_player(void) {
    int side=assigned_deck_b(), remote=remote_library_client();
    Deck *d=remote?&remote_decks[side]:&g_eng.deck[screen_index];
    const Deck *status_d=remote?&g_eng.deck[0]:d;
    int status_hpf=remote?remote_decks[side].hpf_lock:d->hpf_lock;
    Track *t=d->track;
    if(remote) {
        static unsigned seen[2];
        if(seen[screen_index]!=remote_revision[side]) {
            g_wr[0].t=NULL; g_ovt[0].t=NULL;
            seen[screen_index]=remote_revision[side];
        }
        g_disp[0]=remote_seconds(side);
    }
    int u = player_unit(), w = SCREEN_W, h = SCREEN_H;
    int top = 2*u+28+guide_height(), bottom = h-3*u;
    int strip = g_set.dual && mixer_visible() ? MIX_H : 0;
    if (strip) draw_mixer(bottom-strip);
    char b[64], bpm[24] = "--.--", remain[24] = "--:--.-";
    int role = screen_index || assigned_deck_b();
    Col dc = DECKC[role];
    player_count = 0;
    draw_guide(2*u+28,guide_height(),!role);
    surface(0,0,w,u);
    track_header(0,role,u);
    track_header(1,role,u);
    if (t) {
        fmt_time(remain,sizeof remain,deck_length(d)-g_disp[screen_index],1);
        if (deck_bpm(d)>0) snprintf(bpm,sizeof bpm,"%.2f",deck_bpm(d));
    }
    const char *buttons[]={"MT","SYNC","PFL","BROWSE"};
    const int actions[]={ACT_A_KEYLOCK,ACT_A_SYNC,ACT_A_PFL,ACT_BROWSER};
    Col accents[]={d->keylock?dc:LINE,d->sync?dc:LINE,g_eng.pfl[screen_index]?LOOPC:LINE,dc};
    for (int i=0;i<4;i++) {
        int x=w*(4+i)/8, end=w*(5+i)/8;
        player_key(x,0,end-x,u,buttons[i],NULL,accents[i],actions[i]);
    }
    snprintf(b,sizeof b,"%+.2f%%",100*d->tempo);
    const char *labels[] = {"REMAIN","QUANTIZE","PLAYER","TEMPO","BPM"};
    char grid[12]="ON";
    if (!g_eng.quantize) strcpy(grid,"OFF");
    else if (g_set.quant_div>1) snprintf(grid,sizeof grid,"1/%d",g_set.quant_div);
    const char *values[] = {remain,grid,d->reverse?"REV":d->slipping?"SLIP":d->vinyl?"VINYL":d->slip?"SLIP ON":d->playing?"PLAYING":d->play_wait?"WAIT":"READY",b,bpm};
    int centers[] = {9,29,47,66,89};
    if (STYLE==STYLE_BEVEL || fabsf(lum(TEXT)-lum(BG))<.4f) surface(0,u,w,u);
    for (int i=0;i<5;i++) {
        int x=w*centers[i]/100;
        text_c(F_SEMI,14,x,u+2,DIM,labels[i]);
        Col c=i==1?LOOPC:i==2?dc:TEXT;
        if (fabsf(lum(c)-lum(PANEL))<.35f) c=mixc(c,TEXT,.65f);
        text_c(F_BOLD,22,x,u+19,c,values[i]);
    }
    for (int i=0;i<10;i++) {
        col(g_ui.vu[screen_index]*10>i ? (i>7?BARC:GOOD) : LINE);
        fill(w-19,2*u-(i+1)*(u/10),13,u/10-1);
    }
    if (!g_ui.mixer_open || !mixer_visible()) draw_phase(2*u);
    if (!g_set.dual && g_ui.mixer_open && mixer_visible()) {
        const char *labs[] = {"GAIN","HI","MID","LOW","VOL"};
        int count=mixer_count();
        for (int i=0;i<count;i++) {
            int x = w*i/count, width = w*(i+1)/count-x, height = WAVE_H;
            float v = mixer_value(i);
            Col accent = !mixer_allowed(i) ? FAINT : i<10 ? DECKC[i/5] : LOOPC;
            player_keys[player_count].rect = (SDL_Rect){x,top,width,height};
            player_keys[player_count++].action = MIX_FADER+i;
            int y = top+8+(int)((height-36)*(1-v));
            if (i==g_ui.mix_sel) { col(accent); frame(x+1,top,width-2,height); }
            col(LINE); fill(x+width/2-2,top+8,4,height-36);
            col(accent); fill(x+width/2-16,y-3,32,6);
            if (i<10) snprintf(b,sizeof b,"%c %s",'A'+i/5,labs[i%5]);
            else snprintf(b,sizeof b,"%s",i==10?"CROSS":"MAIN");
            text_c(F_BOLD,14,x+width/2,top+height-21,TEXT,b);
            if (i==g_ui.mix_sel) {
                if (i==0 || i==5) snprintf(b,sizeof b,"GAIN %+.1f dB",24*v-12);
                else if (i==11) snprintf(b,sizeof b,"MASTER %+.1f dB",18*v-12);
                else snprintf(b,sizeof b,"%.1f%%",100*v);
                col(PANEL); fill(w/2-90,top-27,180,25);
                text_c(F_BOLD,16,w/2,top-24,accent,mixer_allowed(i)?b:"LOCKED");
            }
        }
    } else draw_wave(d,top,WAVE_H);
    draw_overview(d,bottom-strip-36);
    int edge[] = {0,12,24,34,52,62,74,88,100};
    int acts[] = {ACT_A_JUMP_BACK,ACT_A_JUMP_FWD,ACT_A_LOOP_HALF,ACT_A_LOOP,ACT_A_LOOP_X2,ACT_PITCH_DOWN,ACT_A_TEMPO0,ACT_PITCH_UP};
    char back[16],fwd[16],loop[16];
    double jump = g_set.dual ? 16 : g_set.jump_beats;
    snprintf(back,sizeof back,"-%g",jump);
    snprintf(fwd,sizeof fwd,"+%g",jump);
    if (d->loop_beats<=0) snprintf(loop,sizeof loop,"4");
    else if (d->loop_beats<1) snprintf(loop,sizeof loop,"1/%g",1/d->loop_beats);
    else snprintf(loop,sizeof loop,"%g",d->loop_beats);
    const char *titles[] = {back,fwd,"1/2",loop,"x2","-","0%","+"};
    const char *hints[] = {"JUMP","JUMP",NULL,d->loop_on?"EXIT":"LOOP",NULL,"TEMPO","RESET","TEMPO"};
    if (g_ui.start_held || g_active_layer == LAYER_START) {
        for (int i = 0; i < 8; i++) {
            char hb[8]; snprintf(hb, sizeof hb, "HOT %d", i + 1);
            player_key(i * w / 8, bottom, w / 8, u, hb, i < 4 ? "D-PAD" : "FACE", hotcue_color(i), ACT_HOT1 + i);
        }
    } else if (g_ui.hot_open==3 && layout_single_deck()) {
        int actions[]={ACT_SHIFT_DOWN,ACT_SHIFT_RESET,ACT_SHIFT_UP,ACT_REV_TOGGLE,ACT_SLIP_REV,ACT_JUMP_SMALL,ACT_JUMP_BIG,ACT_QUANTIZE};
        const char *labels[]={"-1","RESET","+1","REV","SLIP","1/2","x2",grid};
        const char *hint[]={"KEY","KEY","KEY","TOGGLE","REV","JUMP","JUMP","GRID"};
        for (int i=0;i<8;i++)
            player_key(i*w/8,bottom,w/8,u,labels[i],hint[i],i==3 && d->reverse?GOOD:i<3?LOOPC:dc,actions[i]);
    } else if (g_ui.hot_open==2 && layout_single_deck()) {
        int actions[]={ACT_LOOP_IN,ACT_LOOP_OUT,ACT_ROLL,ACT_SLIP,ACT_VINYL,ACT_MEM_PREV,ACT_MEM_SAVE,ACT_MEM_NEXT};
        const char *label[]={"IN","OUT","ROLL","SLIP","VINYL","PREV","SAVE","NEXT"};
        for (int i=0;i<8;i++)
            player_key(i*w/8,bottom,w/8,u,label[i],i>=5?"MEMORY":NULL,
                i==3 && d->slip?GOOD:i==4 && d->vinyl?GOOD:i<3?LOOPC:dc,actions[i]);
    } else if (g_ui.hot_open==1) {
        for (int i=0;i<5;i++) {
            int slot = 4*g_ui.bank+i;
            snprintf(b,sizeof b,"%c",'A'+slot);
            int set = d->cues.mask & (1u<<slot);
            player_key(i*w/5,bottom,w/5,u,i==4?"BANK":b,i==4?(g_ui.bank?"E-H":"A-D"):set?"CALL":"STORE",
                       set?dc:LINE,i==4?ACT_BANK:ACT_HOT1+i);
        }
    } else for (int i=0;i<8;i++) {
        int x=w*edge[i]/100;
        player_key(x,bottom,w*edge[i+1]/100-x,u,titles[i],hints[i],i<2?dc:i<5?LOOPC:FAINT,acts[i]);
    }
    int n = g_set.dual || mixer_visible() ? 4 : 3;
    player_key(0,bottom+u,w/n,2*u,"CUE",NULL,CUEC,ACT_A_CUE);
    player_key(w/n,bottom+u,w/n,2*u,d->playing?"PAUSE":"PLAY",NULL,GOOD,ACT_A_PLAY);
    if (layout_single_deck()) {
        player_key(2*w/n,bottom+u,w/n,u,"HOT CUE",NULL,g_ui.hot_open==1?GOOD:LOOPC,OPEN_HOT);
        player_key(2*w/n,bottom+2*u,w/n,u,g_ui.hot_open==2?"PERFORM 1/2":g_ui.hot_open==3?"PERFORM 2/2":"PERFORM",NULL,g_ui.hot_open>=2?GOOD:dc,OPEN_PERFORMANCE);
    } else player_key(2*w/n,bottom+u,w/n,2*u,"HOT CUE",NULL,LOOPC,OPEN_HOT);
    if (n==4) {
        int mx = 3*w/n, mw = w/n;
        if (layout_single_deck()) {
            draw_single_mixer_status(mx, bottom + u, mw, u, status_d, role, status_hpf);
            player_key(mx, bottom + 2*u, mw, u, "MIXER", NULL, dc, ACT_MIXER);
        } else player_key(mx, bottom+u,mw,2*u,"MIXER",NULL,dc,ACT_MIXER);
    }
    access_status(8, top + 24, layout_single_deck() ? role : g_stick_focus, 0);
}

static void draw_double_deck(void) {
    const int hh = HDR_H + 2, wy = hh + 36;
    const int wh = WAVE_H, yp = wy + wh + 2, yb = yp + 28, yo = yb + wh + 4;
    draw_header(&g_eng.deck[0], 0);
    draw_overview(&g_eng.deck[0], hh);
    draw_wave(&g_eng.deck[0], wy, wh);
    draw_phase(yp);
    draw_wave(&g_eng.deck[1], yb, wh);
    draw_overview(&g_eng.deck[1], yo);
    draw_header(&g_eng.deck[1], yo + 34);
    int mix = mixer_visible() ? MIX_H : 0;
    if (mix) draw_mixer(yo + 34 + HDR_H + 4);
    if (g_hints_on) draw_pane_hints(yo + 34 + HDR_H + 4 + mix + 2, IC_DECK);
    access_status(8, (g_single_stick && g_stick_focus ? yb : wy) + 24, g_stick_focus, 0);
}

void ui_draw(SDL_Renderer *r) {
    if (R != r) { R = r; }
    if (draw_splash()) return;
    double now = now_seconds();
    for (int k = 0; k < 2; k++) {
        const Deck *d = &g_eng.deck[k];
        g_disp[k] = d->track ? deck_display_pos(k, now) / d->track->rate : 0;
    }
    g_hints_on = g_set.lay_hints;
    int mix = mixer_visible() ? MIX_H : 0;
    int player = layout_single_deck() || g_set.dual==1;
    int height = player ? SCREEN_H - 5*player_unit() - 64 - guide_height() - (g_set.dual ? mix : 0) :
        (SCREEN_H - (HDR_H + 2) - 36 - 2 - 28 - 4 - 34 - (HDR_H + 4) - mix - (g_hints_on ? hint_height() + 2 : 0)) / 2;
    int editor = editor_visible();
    int edheight = editor ? editor_wave_height() : g_edwave_h;
    if (height < 1) height = 1;
    if (edheight < 1) edheight = 1;
    if (height != g_wave_h || edheight != g_edwave_h || (!layout_single_deck() && !g_wr[1].px)) {
        g_wave_h = height;
        g_edwave_h = edheight;
        textures_reset();
    }
    col(BG); SDL_RenderClear(R);
    g_halo = 0;                                     /* backdrop() turns it on for the busy scenes */
    if (!screen_index && g_ui.settings) { draw_settings(); }
    else if (screen_index && g_set.dual==2) {
        if (editor) draw_editor();
        else {
            g_sh -= mix;
            draw_browser();
            g_sh += mix;
            if (mix) draw_mixer(g_sh-mix);
        }
    }
    else if (editor) { draw_editor(); }
    else if (!screen_index && g_set.dual!=2 && g_ui.browser) { draw_browser(); }
    else if (player) draw_player();
    else draw_double_deck();
    text_flush();                                   /* everything above lies over text */
    if (g_ui.toast[0] && SDL_TICKS_PASSED(g_ui.toast_until, SDL_GetTicks()) &&
        !(!screen_index && g_ui.settings && g_ui.sub == 1 && ui_mapping_capturing())) {
        int fs = nav_size(20);
        float w = text_w(F_SEMI, fs, g_ui.toast) + 40;
        if (w > SCREEN_W - 16) w = SCREEN_W - 16;
        int x = (int)((SCREEN_W - w) / 2);
        int y = player ? SCREEN_H / 2 - 25 : HDR_H + 38 + WAVE_H - 10;
        cola(g_access_readable ? BLACK_ : PANEL, g_access_readable ? 255 : 240); fill(x, y, (int)w, 50);
        col(nav_fg(LINE)); frame(x, y, (int)w, 50);
        if (w < SCREEN_W - 16) text_c(F_SEMI, fs, SCREEN_W / 2, y + 12, nav_fg(TEXT), g_ui.toast);
        else text_fit(F_SEMI, fs, x + 20, y + 12, w - 40, nav_fg(TEXT), g_ui.toast);
    }
    text_flush();
    if (g_ui.show_pad_debug && g_ui.pad_debug[0]) {
        cola(BG, 220); fill(0, 0, SCREEN_W, 22);
        text(F_SEMI, 15, 6, 2, LOOPC, g_ui.pad_debug);
    }
    text_flush();
}
