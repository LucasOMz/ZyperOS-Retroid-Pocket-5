/* SPDX-License-Identifier: GPL-3.0-only */
/* Quick Settings on the screen (src/quick_draw.h, DESIGN.md 11.99).
 *
 * The sheet is the screen's whole width and all of its height but
 * QUICK_PEEK, with the screen it came over dim under it. From the top: the
 * top line (the clock, the date, the battery with its charge and its time
 * left), the page of tiles, and the foot with the pages' dots.
 *
 * Every texture here is opaque where it can be: a page is the sheet's
 * ground with its tiles on it, and a tile under the cursor is its own box
 * with the ground in its four corners. Text drawn into a clear texture and
 * copied again would be blended twice and stand thin; drawn onto its own
 * ground it is blended once, and the copy is a plain one.
 *
 * The marks are sprites of design/pixel/marks, a cell a texel, copied with
 * nearest sampling at osdbar_cell's pixels a cell onto a whole pixel, as the
 * level pill draws its own. */
#include "quick_draw.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* A name that tells who or where the player is (a network, an account, an
 * address) is in a frame that src/private.h keeps out of a capture of the
 * whole screen. The sheet's pictures are made once and copied in later
 * frames, so no text is drawn in those: each picture keeps whether a name
 * is in it (a page, a tile under the cursor, and the screen under the
 * sheet), and a frame is marked here, by hand, by the
 * pictures it draws. So a picture not yet made again for a name that left
 * still marks its frames, and the screen under the sheet keeps its mark all
 * the sheet's way down and up. */
#include "private.h"
#include "canvas.h"
#include "design.h"
#include "home.h"
#include "look.h"
#include "osdbar.h"
#include "panel.h"
#include "pixtape_small_tex.h"
#include "platform.h"
#include "quick_marks.h"
#include "status.h"
#include "theme.h"
#include "topbar.h"
#include "ui.h"

/* A tile's own places, in units from its corner: the design's
 * (design/tools/designdef.py's LAYOUT, DESIGN.md 11.99) */
#define SMALL_PAD     DS_QUICK_SMALL_PAD   /* a small tile's sides */
#define SMALL_TOP     DS_QUICK_SMALL_TOP   /* its mark's top, and its name's foot */
#define WIDE_PAD      DS_QUICK_WIDE_PAD    /* a wide tile's sides */
#define WIDE_TEXT_X   DS_QUICK_WIDE_TEXT   /* a wide tile's name: past the square and a gap */
#define SQUARE        DS_QUICK_SQUARE      /* the square a switch's mark stands in */
#define BARE          DS_QUICK_BARE        /* a bare mark's box */
#define LINE_H        DS_QUICK_LINE        /* a line of the name's size */
#define SQUARE_RING     3   /* the hollow square's line */
#define SQUARE_R      DS_QUICK_SQUARE_R    /* its corners */
#define SWITCH_W      DS_QUICK_SWITCH_W    /* a switch's small switch at its tile's top right */
#define SWITCH_H      DS_QUICK_SWITCH_H
#define SWITCH_LINE     2   /* its outline when off */
#define SWITCH_IN       7   /* its knob from its edge: a ring when off, a disc when on */
#define KNOB_LINE       3
#define METER_W       DS_QUICK_METER_W     /* a meter's step */
#define METER_H       DS_QUICK_METER_H
#define METER_GAP       4
#define MARK_GAP      DS_QUICK_MARK_GAP    /* a level's mark to its first step, as the keys' pill has it */
#define TAPE_W        DS_QUICK_TAPE_W      /* the song's tape stands in the middle of this box */
#define TAPE_H        DS_QUICK_TAPE_H
#define SONG_TEXT_X   (WIDE_PAD + TAPE_W + 20)   /* past the tape and a gap */
#define SONG_KEY       32   /* Y's glyph, before the mark of what it does */
#define SONG_KEY_X    (SONG_MARK_X + 42)   /* its middle from the tile's right edge */
#define SONG_MARK_X   DS_QUICK_SONG_MARK   /* the play mark's middle from the tile's right edge, beside Y */
#define SONG_RAIL_END DS_QUICK_SONG_RAIL   /* the rail's end from the tile's right edge */
#define RAIL_H          8
#define PILL_MARK_X   DS_QUICK_PILL_MARK   /* a level's mark from its pill's end */
#define PILL_END      DS_QUICK_PILL_END    /* its last step from the other end */
#define DOT           DS_QUICK_DOT
#define DOT_STEP      DS_QUICK_DOT_STEP
#define DOT_NOW       DS_QUICK_DOT_NOW     /* the dot of the page shown */
#define HANDLE_W      DS_QUICK_HANDLE_W
#define HANDLE_H      DS_QUICK_HANDLE_H
#define DATE_GAP      DS_QUICK_DATE_GAP    /* the clock to the date */
#define BUSY_STEP_MS  400   /* a busy mark's step */
#define DIP           0.86f /* a pressed tile's light at the press */

typedef struct {
	const char *name;
	const char *const *rows;
	int n;                  /* cells a side */
} sprite;

static const sprite SPRITES[] = {
	{ "wifi-1", PIXEL_MARKS_WIFI_1, PIXEL_MARKS_WIFI_1_W },
	{ "wifi-2", PIXEL_MARKS_WIFI_2, PIXEL_MARKS_WIFI_2_W },
	{ "wifi-3", PIXEL_MARKS_WIFI_3, PIXEL_MARKS_WIFI_3_W },
	{ "bluetooth", PIXEL_MARKS_BLUETOOTH, PIXEL_MARKS_BLUETOOTH_W },
	{ "night", PIXEL_MARKS_NIGHT, PIXEL_MARKS_NIGHT_W },
	{ "rumble", PIXEL_MARKS_RUMBLE, PIXEL_MARKS_RUMBLE_W },
	{ "lights", PIXEL_MARKS_LIGHTS, PIXEL_MARKS_LIGHTS_W },
	{ "lock", PIXEL_MARKS_LOCK, PIXEL_MARKS_LOCK_W },
	{ "power", PIXEL_MARKS_POWER, PIXEL_MARKS_POWER_W },
	{ "transfer", PIXEL_MARKS_TRANSFER, PIXEL_MARKS_TRANSFER_W },
	{ "ssh", PIXEL_MARKS_SSH, PIXEL_MARKS_SSH_W },
	{ "appearance", PIXEL_MARKS_APPEARANCE, PIXEL_MARKS_APPEARANCE_W },
	{ "auto-off", PIXEL_MARKS_AUTO_OFF, PIXEL_MARKS_AUTO_OFF_W },
	{ "play", PIXEL_MARKS_PLAY, PIXEL_MARKS_PLAY_W },
	{ "pause", PIXEL_MARKS_PAUSE, PIXEL_MARKS_PAUSE_W },
};
#define SPRITE_N ((int)(sizeof SPRITES / sizeof SPRITES[0]))

enum { PILL_BRIGHT, PILL_VOLUME, PILLS };

static struct {
	SDL_Renderer *r;
	float k;                /* pixels a unit */
	int cell;               /* pixels a cell of a mark */
	unsigned now;           /* the frame's, for a busy mark's step */
	SDL_Texture *still;
	SDL_Texture *scene;     /* quick_draw_scene's frame, before it is set into its stage */
	bool still_private;                     /* the screen it was read from had a name on it */
	bool page_private[QUICK_PAGES_MAX];     /* a name is in the picture, as it was made */
	bool lit_private[QUICK_TILES];
	bool painted_private;                   /* tile_paint drew one since this was put down */
	SDL_Texture *body;
	unsigned body_key;
	topbar_drawn bar;
	SDL_Texture *page[QUICK_PAGES_MAX];
	unsigned page_key[QUICK_PAGES_MAX];
	SDL_Texture *lit[QUICK_TILES];          /* by place */
	unsigned lit_key[QUICK_TILES];
	SDL_Texture *pill[PILLS][2];            /* [][1] under the cursor */
	unsigned pill_key[PILLS][2];
	int pill_w[PILLS], pill_h[PILLS];       /* pixels */
	SDL_Texture *mark[SPRITE_N];
	pts_tex tape;                           /* the song's small tape (src/pixtape_small_tex.h) */
} D;

/* ---- small things ---------------------------------------------------- */

static unsigned h_int(unsigned h, unsigned v)
{
	return (h ^ v) * 16777619u;
}

static unsigned h_str(unsigned h, const char *s)
{
	if (!s) return h_int(h, 0x9e3779b9u);
	for (; *s; s++) h = h_int(h, (unsigned char)*s);
	return h_int(h, 0xffu);
}

static unsigned h_rgb(unsigned h, ds_rgb c)
{
	return h_int(h, (unsigned)c.r << 16 | (unsigned)c.g << 8 | c.b);
}

static SDL_Color mix(ds_rgb a, ds_rgb b, float t)
{
	return (SDL_Color){ (Uint8)lroundf(a.r + (b.r - a.r) * t), (Uint8)lroundf(a.g + (b.g - a.g) * t),
	                    (Uint8)lroundf(a.b + (b.b - a.b) * t), 255 };
}

/* `u` units on a whole pixel */
static float snap(float u)
{
	return roundf(u * D.k) / D.k;
}

static int px_of(int units)
{
	const int p = (int)ceilf((float)units * D.k - 0.001f);

	return p < 1 ? 1 : p;
}

static int sheet_h(void) { return canvas_h - QUICK_PEEK; }

static void fill(SDL_Renderer *r, float x, float y, float w, float h, SDL_Color c)
{
	const SDL_FRect q = { x, y, w, h };

	SDL_SetRenderDrawBlendMode(r, c.a == 255 ? SDL_BLENDMODE_NONE : SDL_BLENDMODE_BLEND);
	SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
	SDL_RenderFillRectF(r, &q);
}

/* What every texture depends on: the theme and its accent, the screen's
 * format and pixels, the language */
static unsigned look_key(void)
{
	const ds_theme *th = theme();
	unsigned h = 2166136261u;

	h = h_int(h, (unsigned)theme_index());
	h = h_rgb(h, th->accent);
	h = h_rgb(h, th->ground);
	h = h_int(h, (unsigned)lroundf(D.k * 4096.0f));
	h = h_int(h, (unsigned)D.cell);
	h = h_int(h, (unsigned)canvas_w);
	h = h_int(h, (unsigned)canvas_h);
	h = h_int(h, (unsigned)i18n_lang());
	/* Corners, and every other change of the look */
	h = h_int(h, look_square());
	h = h_int(h, look_gen());
	return h;
}

/* ---- a target texture ------------------------------------------------ */

typedef struct {
	SDL_Texture *was;
	SDL_Rect view, clip;
	SDL_bool clipped;
	SDL_BlendMode mode;
	Uint8 c[4];
	float sx, sy;
} kept;

/* Draw into `t` from here, in units, with what the renderer had put by */
static bool into(SDL_Renderer *r, SDL_Texture *t, kept *s)
{
	s->was = SDL_GetRenderTarget(r);
	SDL_RenderGetViewport(r, &s->view);
	s->clipped = SDL_RenderIsClipEnabled(r);
	SDL_RenderGetClipRect(r, &s->clip);
	SDL_RenderGetScale(r, &s->sx, &s->sy);
	SDL_GetRenderDrawBlendMode(r, &s->mode);
	SDL_GetRenderDrawColor(r, &s->c[0], &s->c[1], &s->c[2], &s->c[3]);
	if (SDL_SetRenderTarget(r, t) != 0) return false;
	SDL_RenderSetScale(r, D.k, D.k);
	return true;
}

static void back(SDL_Renderer *r, const kept *s)
{
	SDL_SetRenderTarget(r, s->was);
	SDL_RenderSetScale(r, s->sx, s->sy);
	SDL_RenderSetViewport(r, &s->view);
	SDL_RenderSetClipRect(r, s->clipped ? &s->clip : NULL);
	SDL_SetRenderDrawBlendMode(r, s->mode);
	SDL_SetRenderDrawColor(r, s->c[0], s->c[1], s->c[2], s->c[3]);
}

/* A target of `w` x `h` units, `*t` kept if it is that size already */
static bool target(SDL_Renderer *r, SDL_Texture **t, int w, int h, bool clear_ends)
{
	const int pw = px_of(w), ph = px_of(h);
	int tw = 0, th = 0;

	if (*t && (SDL_QueryTexture(*t, NULL, NULL, &tw, &th) != 0 || tw != pw || th != ph)) {
		SDL_DestroyTexture(*t);
		*t = NULL;
	}
	if (!*t) {
		*t = SDL_CreateTexture(r, PLAT_TARGET_FORMAT, SDL_TEXTUREACCESS_TARGET, pw, ph);
		if (!*t) return false;
		SDL_SetTextureScaleMode(*t, SDL_ScaleModeNearest);
	}
	SDL_SetTextureBlendMode(*t, clear_ends ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
	return true;
}

/* ---- the marks ------------------------------------------------------- */

static int sprite_at(const char *name)
{
	int i;

	for (i = 0; i < SPRITE_N; i++)
		if (!strcmp(SPRITES[i].name, name)) return i;
	return -1;
}

/* The sprite of a tile's mark now: its step's where the mark has steps (a
 * busy one steps by itself), the song's by what Y would do */
/* A busy mark that has steps: the frame draws it, over the tile's picture,
 * so a step makes no picture again */
static bool steps_alone(const quick_tile *t, const quick_state *st)
{
	char name[48];

	if (st->phase != QUICK_BUSY || t->kind == QUICK_KIND_SONG) return false;
	snprintf(name, sizeof name, "%s-1", t->mark);
	return sprite_at(name) >= 0;
}

static int tile_sprite(const quick_tile *t, const quick_state *st)
{
	char name[48];
	int step = st->mark_step, i;

	if (t->kind == QUICK_KIND_SONG) return sprite_at(st->phase == QUICK_ON ? "pause" : "play");
	if (st->phase == QUICK_BUSY) step = 1 + (int)(D.now / BUSY_STEP_MS % 3);
	if (step < 1) step = 3;
	snprintf(name, sizeof name, "%s-%d", t->mark, step);
	if ((i = sprite_at(name)) >= 0) return i;
	return sprite_at(t->mark);
}

static SDL_Texture *sprite_tex(SDL_Renderer *r, int i)
{
	const sprite *s;
	uint32_t *px;
	int x, y;

	if (i < 0) return NULL;
	if (D.mark[i]) return D.mark[i];
	s = &SPRITES[i];
	if (!(px = calloc((size_t)s->n * s->n, sizeof *px))) return NULL;
	for (y = 0; y < s->n; y++)
		for (x = 0; x < s->n && s->rows[y][x]; x++) {
			const char c = s->rows[y][x];

			if (c == 'X') px[y * s->n + x] = 0xffffffffu;
			else if (c == 'x') px[y * s->n + x] = 0x8cffffffu;
		}
	D.mark[i] = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, s->n, s->n);
	if (D.mark[i]) {
		SDL_UpdateTexture(D.mark[i], NULL, px, s->n * (int)sizeof *px);
		SDL_SetTextureBlendMode(D.mark[i], SDL_BLENDMODE_BLEND);
		SDL_SetTextureScaleMode(D.mark[i], SDL_ScaleModeNearest);
	}
	free(px);
	return D.mark[i];
}

/* Sprite `i` with its middle at (cx, cy) units, on whole pixels */
static void mark_at(SDL_Renderer *r, int i, float cx, float cy, SDL_Color c)
{
	SDL_Texture *t = sprite_tex(r, i);
	SDL_FRect q;
	float side;

	if (!t) return;
	side = (float)(SPRITES[i].n * D.cell);
	q.x = roundf(cx * D.k - side / 2.0f) / D.k;
	q.y = roundf(cy * D.k - side / 2.0f) / D.k;
	q.w = q.h = side / D.k;
	SDL_SetTextureColorMod(t, c.r, c.g, c.b);
	SDL_SetTextureAlphaMod(t, c.a);
	SDL_RenderCopyF(r, t, NULL, &q);
}

/* A level's pill: its two ends in steps of whole cells */
static void pill_box(SDL_Renderer *r, float x, float y, float w, float h, SDL_Color c)
{
	static const int IN[] = { 7, 5, 3, 2, 2, 1, 1 };
	enum { ROWS = (int)(sizeof IN / sizeof IN[0]) };
	const float cell = (float)D.cell / D.k;
	int i;

	for (i = 0; i < ROWS; i++) {
		const float in = (float)IN[i] * cell;

		fill(r, x + in, y + (float)i * cell, w - 2 * in, cell, c);
		fill(r, x + in, y + h - (float)(i + 1) * cell, w - 2 * in, cell, c);
	}
	fill(r, x, y + ROWS * cell, w, h - 2 * ROWS * cell, c);
}

/* ---- a tile ---------------------------------------------------------- */

typedef struct {
	SDL_Color ground, name, line, mark, fail;
	SDL_Color ring, ring_mark;      /* a switch that is off */
	SDL_Color solid, solid_mark;    /* a switch that is on */
	SDL_Color rail, rail_on;
} tones;

static tones tones_of(bool lit)
{
	const ds_theme *th = theme();
	tones t;

	if (lit) {
		t.ground = ui_col(th->accent, 255);
		t.name = t.mark = ui_col(th->on_accent, 255);
		t.line = mix(th->accent, th->on_accent, 0.76f);
		t.fail = t.name;
		t.ring = mix(th->accent, th->on_accent, 0.42f);
		t.ring_mark = mix(th->accent, th->on_accent, 0.62f);
		t.solid = ui_col(th->on_accent, 255);
		t.solid_mark = ui_col(th->accent, 255);
		t.rail = mix(th->accent, th->on_accent, 0.28f);
		t.rail_on = ui_col(th->on_accent, 255);
	} else {
		t.ground = ui_col(th->raised, 255);
		t.name = t.mark = ui_col(th->text, 255);
		t.line = ui_col(th->text_soft, 255);
		t.fail = ui_col(th->warning, 255);
		t.ring = mix(th->raised, th->text_dim, 0.5f);
		t.ring_mark = ui_col(th->text_dim, 255);
		t.solid = ui_col(th->accent, 255);
		t.solid_mark = ui_col(th->on_accent, 255);
		t.rail = ui_col(th->track, 255);
		t.rail_on = ui_col(th->accent_ink, 255);
	}
	return t;
}

/* Whether the tile's mark stands in a square: a switch that is set up */
/* A value with steps of its own (Rumble's levels) shows them as a meter */
static bool has_meter(const quick_tile *t, const quick_state *st)
{
	return t->kind == QUICK_KIND_VALUE && st->max > 0;
}

/* What is on or off has its mark in a square: a switch, and a value with a
 * meter, whose first step is off */
static bool in_square(const quick_tile *t, const quick_state *st)
{
	return (t->kind == QUICK_KIND_SWITCH || has_meter(t, st)) && st->phase != QUICK_UNSET;
}

/* A box with round corners, on whole pixels */
static void round_box(SDL_Renderer *r, float x, float y, float w, float h, int radius, SDL_Color c)
{
	const SDL_Rect q = { (int)lroundf(x), (int)lroundf(y), (int)lroundf(w), (int)lroundf(h) };

	if (q.w > 0 && q.h > 0) ui_round_rect(r, &q, radius, c);
}

/* What stands at a tile's top right in place of a word: a switch's small
 * switch, the knob at its right and the ground solid when on, or a meter's
 * steps. (x, y) is its right end and its middle. Its width, 0 for none. */
static int gauge_paint(SDL_Renderer *r, const quick_tile *t, const quick_state *st, const tones *c, int x, int y)
{
	if (t->kind == QUICK_KIND_SWITCH && st->phase != QUICK_UNSET) {
		const bool on = st->phase == QUICK_ON;
		const float x0 = (float)(x - SWITCH_W), y0 = (float)(y - SWITCH_H / 2);
		const float knob = (float)(SWITCH_H - 2 * SWITCH_IN);

		if (!r) return SWITCH_W;
		if (on) {
			round_box(r, x0, y0, SWITCH_W, SWITCH_H, SWITCH_H / 2, c->solid);
		} else {
			round_box(r, x0, y0, SWITCH_W, SWITCH_H, SWITCH_H / 2, c->ring_mark);
			round_box(r, x0 + SWITCH_LINE, y0 + SWITCH_LINE, SWITCH_W - 2 * SWITCH_LINE, SWITCH_H - 2 * SWITCH_LINE,
			          SWITCH_H / 2 - SWITCH_LINE, c->ground);
		}
		round_box(r, on ? (float)(x - SWITCH_IN) - knob : x0 + SWITCH_IN, y0 + SWITCH_IN, knob, knob, (int)knob / 2,
		          on ? c->solid_mark : c->ring_mark);
		if (!on)
			round_box(r, x0 + SWITCH_IN + KNOB_LINE, y0 + SWITCH_IN + KNOB_LINE, knob - 2 * KNOB_LINE,
			          knob - 2 * KNOB_LINE, (int)knob / 2 - KNOB_LINE, c->ground);
		return SWITCH_W;
	}
	if (has_meter(t, st)) {
		const int w = st->max * METER_W + (st->max - 1) * METER_GAP;
		int k;

		if (!r) return w;
		for (k = 0; k < st->max; k++)
			fill(r, snap((float)(x - w + k * (METER_W + METER_GAP))), snap((float)(y - METER_H / 2)),
			     snap((float)METER_W), snap((float)METER_H), k < st->level ? c->rail_on : c->rail);
		return w;
	}
	return 0;
}

/* The mark, bare or in its square of SQUARE units with its corner at (x, y) */
enum { MARK_BOX = 1, MARK_SPRITE = 2 };

static void mark_paint(SDL_Renderer *r, const quick_tile *t, const quick_state *st, const tones *c,
                       float x, float y, float box, int parts)
{
	const int sp = tile_sprite(t, st);
	SDL_Color m = c->mark;

	x = snap(x);
	y = snap(y);
	box = snap(box);
	if (in_square(t, st)) {
		const bool on = st->phase == QUICK_ON;
		const float ring = snap((float)SQUARE_RING) > 0 ? snap((float)SQUARE_RING) : 1.0f / D.k;

		if (on) {
			if (parts & MARK_BOX) round_box(r, x, y, box, box, SQUARE_R, c->solid);
			m = c->solid_mark;
		} else {
			if (parts & MARK_BOX) {
				round_box(r, x, y, box, box, SQUARE_R, c->ring);
				round_box(r, x + ring, y + ring, box - 2 * ring, box - 2 * ring, SQUARE_R - SQUARE_RING, c->ground);
			}
			m = c->ring_mark;
		}
	}
	if (!(parts & MARK_SPRITE)) return;
	/* a mark with no steps of its own waits at part of its weight */
	if (st->phase == QUICK_BUSY && sp >= 0 && sprite_at(t->mark) == sp) m.a = 115;
	mark_at(r, sp, x + box / 2, y + box / 2, m);
}

/* A state's line as the sheet draws, measures and compares it: every reader
 * of `line` here goes through this */
static const char *line_of(const quick_state *st)
{
	if (!st || !st->line || !st->line[0]) return NULL;
	return st->line;
}

/* The line under a wide tile's name: the state's own, and for a switch
 * that has none MENU's own words for on and off */
static const char *state_word(const quick_tile *t, const quick_state *st)
{
	if (line_of(st)) return line_of(st);
	if (t->kind != QUICK_KIND_SWITCH) return NULL;
	if (st->phase == QUICK_ON) return T(S_MENU_ON_TITLE);
	if (st->phase == QUICK_OFF) return T(S_MENU_OFF_TITLE);
	return NULL;
}

/* A name on two lines: the byte of the space it breaks at, where the longer
 * of the two lines is the shortest, and that line's width in `*two_w`; -1
 * and the name's own width for one word. The layout's width and the
 * drawing's lines are this one answer (quick_measure, tile_paint). */
static int name_break(TTF_Font *f, const char *name, int *two_w)
{
	char left[192];
	int best = ui_text_width(f, name), at = -1, i;

	for (i = 1; name[i] && i < (int)sizeof left - 1; i++) {
		int l, w;

		if (name[i] != ' ') continue;
		memcpy(left, name, (size_t)i);
		left[i] = 0;
		l = ui_text_width(f, left);
		w = ui_text_width(f, name + i + 1);
		if (w > l) l = w;
		if (l < best) {
			best = l;
			at = i;
		}
	}
	*two_w = best;
	return at;
}

/* This frame draws a picture with a name in it */
static void frame_private(void)
{
	private_mark();
}

static void text_in(SDL_Renderer *r, TTF_Font *f, const char *s, int x, int mid, int room, int anchor,
                    SDL_Color c)
{
	char fit[192];

	if (!s || !s[0] || room <= 0) return;
	ui_fit_text(f, s, fit, sizeof fit, room);
	ui_text(r, f, fit, x, ui_cap_y(f, mid), anchor, c);
}

/* Place `i` with its corner at (ox, oy), as it is with the cursor on it
 * (`lit`) or elsewhere: its box and all in it that stands still. A level's
 * steps and the song's rail are the frame's. */
static void tile_paint(SDL_Renderer *r, const quick_view *v, int i, int ox, int oy, bool lit)
{
	const quick_place *p = &v->plan.at[i];
	const quick_tile *t = v->tile[i];
	const quick_state *st = &v->st[i];
	const tones c = tones_of(lit);
	TTF_Font *f = ui_font(UI_F_META);
	const SDL_Color line = st->phase == QUICK_FAILED ? c.fail : c.line;
	const int parts = steps_alone(t, st) ? MARK_BOX : MARK_BOX | MARK_SPRITE;
	SDL_Rect box = { ox, oy, p->w, p->h };

	if (p->form == QUICK_FORM_PILL) {
		pill_box(r, snap((float)ox), snap((float)oy), snap((float)p->w), snap((float)p->h), c.ground);
		return;
	}
	ui_round_rect(r, &box, DS_RADIUS_CARD, c.ground);
	if (p->form == QUICK_FORM_SONG) {
		const int mid = oy + p->h / 2, tx = ox + SONG_TEXT_X, room = p->w - SONG_TEXT_X - WIDE_PAD;
		const bool song = st->phase != QUICK_UNSET;

		/* the tape is the frame's: its reels turn */
		if (!song) {
			text_in(r, page_font(PAGE_GAME_TITLE), v->name[i], tx, mid, room, -1, c.name);
			return;
		}
		text_in(r, page_font(PAGE_GAME_TITLE), st->buf, tx, mid - 42, room, -1, c.name);
		text_in(r, f, line_of(st), tx, mid - 2, room, -1, c.line);
		if (st->line_private && line_of(st)) D.painted_private = true;
		/* Y on the thing it moves: beside the mark of what it would do */
		ui_button(r, "Y", ox + p->w - SONG_KEY_X, mid + 42, SONG_KEY, lit ? UI_BUTTON_ON_ACCENT : UI_BUTTON_PLAIN);
		mark_at(r, tile_sprite(t, st), (float)(ox + p->w - SONG_MARK_X), (float)(mid + 42), c.mark);
		return;
	}
	if (p->form == QUICK_FORM_WIDE) {
		const int mid = oy + p->h / 2, tx = ox + WIDE_TEXT_X;
		const int gauge = gauge_paint(r, t, st, &c, ox + p->w - WIDE_PAD, oy + WIDE_PAD + SWITCH_H / 2);
		const int room = p->w - WIDE_TEXT_X - WIDE_PAD;
		const char *word = state_word(t, st);
		/* the name beside the switch, on two lines where one is too short
		 * (at the break the layout measured); the state's line under it,
		 * on the tile's whole room */
		const int name_room = room - (gauge ? gauge + SMALL_PAD : 0);
		char first[192];
		int two = 0, at = -1, lines, y;

		if (ui_text_width(f, v->name[i]) > name_room) at = name_break(f, v->name[i], &two);
		if (at > 0) snprintf(first, sizeof first, "%.*s", at, v->name[i]);
		lines = 1 + (at > 0) + (word ? 1 : 0);
		y = mid - (lines - 1) * LINE_H / 2;
		mark_paint(r, t, st, &c, (float)(ox + WIDE_PAD), (float)(mid - SQUARE / 2), (float)SQUARE, parts);
		text_in(r, f, at > 0 ? first : v->name[i], tx, y, name_room, -1, c.name);
		y += LINE_H;
		if (at > 0) {
			text_in(r, f, v->name[i] + at + 1, tx, y, name_room, -1, c.name);
			y += LINE_H;
		}
		text_in(r, f, word, tx, y, room, -1, line);
		if (word && st->line_private && word == line_of(st)) D.painted_private = true;
		return;
	}
	/* small: the mark above, its line at the right of it, the name under */
	{
		const int mk = in_square(t, st) ? SQUARE : BARE;

		mark_paint(r, t, st, &c, (float)(ox + SMALL_PAD), (float)(oy + SMALL_TOP), (float)mk, parts);
		/* at the mark's right: the switch, the meter, or a value's word */
		if (!gauge_paint(r, t, st, &c, ox + p->w - SMALL_PAD, oy + SMALL_TOP + mk / 2)) {
			text_in(r, f, line_of(st), ox + p->w - SMALL_PAD, oy + SMALL_TOP + mk / 2, p->w - 3 * SMALL_PAD - mk,
			        1, line);
			if (st->line_private && line_of(st)) D.painted_private = true;
		}
		text_in(r, f, v->name[i], ox + SMALL_PAD, oy + p->h - SMALL_TOP - LINE_H / 2, p->w - 2 * SMALL_PAD, -1,
		        c.name);
	}
}

static unsigned tile_key(const quick_view *v, int i, bool lit)
{
	const quick_place *p = &v->plan.at[i];
	const quick_tile *t = v->tile[i];
	const quick_state *st = &v->st[i];
	unsigned h = look_key();

	h = h_int(h, (unsigned)p->id);
	h = h_int(h, (unsigned)p->form);
	h = h_int(h, (unsigned)p->w);
	h = h_int(h, (unsigned)p->h);
	h = h_int(h, lit);
	h = h_str(h, v->name[i]);
	if (p->form == QUICK_FORM_PILL) return h;
	h = h_int(h, (unsigned)st->phase);
	h = h_str(h, line_of(st));
	if (t->kind == QUICK_KIND_SONG) h = h_str(h, st->buf);
	if (!steps_alone(t, st)) h = h_int(h, (unsigned)tile_sprite(t, st));
	return h;
}

/* ---- the textures ---------------------------------------------------- */

static unsigned page_key_of(const quick_view *v, int page)
{
	unsigned h = look_key();
	int i;

	for (i = 0; i < v->plan.n; i++) {
		const quick_place *p = &v->plan.at[i];

		if (p->page != page) continue;
		h = h_int(h, tile_key(v, i, false));
		h = h_int(h, (unsigned)p->x);
		h = h_int(h, (unsigned)p->y);
	}
	return h;
}

static bool page_make(SDL_Renderer *r, const quick_view *v, int page)
{
	const ds_theme *th = theme();
	kept s;
	int i;

	if (!target(r, &D.page[page], canvas_w, quick_page_room(canvas_h, v->plan.pages), false)) return false;
	if (!into(r, D.page[page], &s)) return false;
	SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
	SDL_SetRenderDrawColor(r, th->ground.r, th->ground.g, th->ground.b, 255);
	SDL_RenderClear(r);
	D.painted_private = false;
	for (i = 0; i < v->plan.n; i++)
		if (v->plan.at[i].page == page)
			tile_paint(r, v, i, v->plan.at[i].x, v->plan.at[i].y - QUICK_TOP_H, false);
	D.page_private[page] = D.painted_private;
	back(r, &s);
	return true;
}

static bool lit_make(SDL_Renderer *r, const quick_view *v, int i)
{
	const ds_theme *th = theme();
	const quick_place *p = &v->plan.at[i];
	kept s;

	if (p->form == QUICK_FORM_PILL) return true;   /* its box is the frame's */
	if (!target(r, &D.lit[i], p->w, p->h, false)) return false;
	if (!into(r, D.lit[i], &s)) return false;
	SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
	SDL_SetRenderDrawColor(r, th->ground.r, th->ground.g, th->ground.b, 255);
	SDL_RenderClear(r);
	D.painted_private = false;
	tile_paint(r, v, i, 0, 0, true);
	D.lit_private[i] = D.painted_private;
	back(r, &s);
	return true;
}

static int pill_of(quick_id id)
{
	return id == QUICK_BRIGHTNESS ? PILL_BRIGHT : PILL_VOLUME;
}

static unsigned h_share(unsigned h, float v)
{
	return h_int(h, (unsigned)lroundf(v * 4096));
}

static unsigned pill_key_of(const quick_view *v, int i, bool lit)
{
	const quick_state *st = &v->st[i];
	const osdbar_look *l = &st->bar;
	unsigned h = tile_key(v, i, lit);
	int k;

	h = h_int(h, (unsigned)st->level);
	h = h_int(h, (unsigned)st->max);
	/* the boost as it moves, and nothing of it while there is none to see */
	if (l->ncells > 0 && (l->grow > 0 || l->charge > 0 || l->fill[0] > 0)) {
		for (k = 0; k < l->ncells; k++) h = h_share(h, l->fill[k]);
		h = h_share(h, l->charge);
		h = h_share(h, l->grow);
		h = h_share(h, l->morph);
		h = h_share(h, l->tick);
	}
	return h;
}

/* A level's mark and steps as the keys' pill draws them (osdbar_render_tile),
 * for the pill of place `i`, its boost with them. Under the cursor they are
 * in the cursor's own ink: a step that is lit whole, one that is not at part
 * of it. */
static bool pill_make(SDL_Renderer *r, const quick_view *v, int i, bool lit)
{
	const quick_place *p = &v->plan.at[i];
	const quick_state *st = &v->st[i];
	const int which = pill_of(p->id), kind = which == PILL_BRIGHT ? OSDBAR_BRIGHT : OSDBAR_VOLUME;
	const int w = px_of(p->w - PILL_MARK_X - MARK_GAP - PILL_END), h = px_of(p->h);
	SDL_Texture **t = &D.pill[which][lit];
	osdbar_look look = st->bar;
	uint32_t *px;
	int tw = 0, th = 0;

	if (w < 1 || h < 1 || st->max < 1) return true;
	if (!(px = malloc((size_t)w * h * sizeof *px))) return false;
	look.kind = kind;
	look.level = st->level;
	look.max = st->max;
	osdbar_render_tile(px, w, h, w, D.k, theme_index(), &look, lit ? &theme()->on_accent : NULL, true, false);
	if (*t && (SDL_QueryTexture(*t, NULL, NULL, &tw, &th) != 0 || tw != w || th != h)) {
		SDL_DestroyTexture(*t);
		*t = NULL;
	}
	if (!*t) {
		*t = SDL_CreateTexture(r, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h);
		if (*t) {
			SDL_SetTextureBlendMode(*t, SDL_BLENDMODE_BLEND);
			SDL_SetTextureScaleMode(*t, SDL_ScaleModeNearest);
		}
	}
	if (*t) SDL_UpdateTexture(*t, NULL, px, w * (int)sizeof *px);
	free(px);
	D.pill_w[which] = w;
	D.pill_h[which] = h;
	return *t != NULL;
}

/* The days' and the months' names, by the clock's own numbers */
static const str_id DAYS[7] = {
	S_QUICK_DAY_0, S_QUICK_DAY_1, S_QUICK_DAY_2, S_QUICK_DAY_3, S_QUICK_DAY_4, S_QUICK_DAY_5, S_QUICK_DAY_6,
};
static const str_id MONTHS[12] = {
	S_QUICK_MONTH_1, S_QUICK_MONTH_2, S_QUICK_MONTH_3, S_QUICK_MONTH_4,  S_QUICK_MONTH_5,  S_QUICK_MONTH_6,
	S_QUICK_MONTH_7, S_QUICK_MONTH_8, S_QUICK_MONTH_9, S_QUICK_MONTH_10, S_QUICK_MONTH_11, S_QUICK_MONTH_12,
};

/* The date beside the clock, in the language's own order: with the year
 * where there is room, without it where not, and none where neither fits */
static void date_paint(SDL_Renderer *r, int left, int right)
{
	TTF_Font *f = page_font(PAGE_TOPBAR);
	time_t now = time(NULL);
	struct tm tm;
	char s[128];
	const char *day, *month;

	/* a shot's own day, and none where the shot has no clock */
	if (!shot_time(&now)) return;
	if (!f || right <= left || !localtime_r(&now, &tm) || tm.tm_year < 100) return;
	if (tm.tm_wday < 0 || tm.tm_wday > 6 || tm.tm_mon < 0 || tm.tm_mon > 11) return;
	day = T(DAYS[tm.tm_wday]);
	month = T(MONTHS[tm.tm_mon]);
	/* a month's first day is an ordinal in some languages (1er, 1º): its
	 * own two lines, with the year where there is room as on every day */
	snprintf(s, sizeof s, T(tm.tm_mday == 1 ? S_QUICK_DATE_YEAR_FIRST : S_QUICK_DATE_YEAR), day, month, tm.tm_mday,
	         tm.tm_year + 1900);
	if (ui_text_width(f, s) > right - left) {
		snprintf(s, sizeof s, T(tm.tm_mday == 1 ? S_QUICK_DATE_FIRST : S_QUICK_DATE), day, month, tm.tm_mday);
		if (ui_text_width(f, s) > right - left) return;
	}
	ui_text(r, f, s, left, ui_cap_y(f, TOPBAR_MID), -1, ui_col(theme()->text_soft, 255));
}

static int dots_w(int pages)
{
	return (pages - 1) * DOT_STEP + DOT;
}

static unsigned body_key_of(const quick_view *v)
{
	const time_t now = time(NULL);
	unsigned h = look_key();
	int i;

	h = h_int(h, (unsigned)v->plan.pages);
	h = h_int(h, (unsigned)(now / 60));
	h = h_int(h, (unsigned)(now / 10));
	/* a radio a tile just switched shows in the top line at once */
	for (i = 0; i < v->plan.n; i++)
		if (v->plan.at[i].id == QUICK_WIFI || v->plan.at[i].id == QUICK_BLUETOOTH)
			h = h_int(h, (unsigned)v->st[i].phase * 8u + (unsigned)v->st[i].mark_step);
	return h;
}

/* The sheet's ground, its edge and its handle, the top line, and the keys
 * at the two ends of the pages' dots */
static bool body_make(SDL_Renderer *r, const quick_view *v)
{
	const ds_theme *th = theme();
	const int W = canvas_w, H = sheet_h();
	const SDL_Color ground = ui_col(th->ground, 255), soft = ui_col(th->text_soft, 255);
	SDL_Rect q;
	kept s;
	int left, right;

	if (!target(r, &D.body, W, H, true)) return false;
	if (!into(r, D.body, &s)) return false;
	SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
	SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
	SDL_RenderClear(r);
	q = (SDL_Rect){ 0, H - 2 * DS_RADIUS_PANEL - 4, W, 2 * DS_RADIUS_PANEL + 4 };
	ui_round_rect(r, &q, DS_RADIUS_PANEL, ui_col(th->edge, 255));
	q.y -= 3;
	ui_round_rect(r, &q, DS_RADIUS_PANEL, ground);
	fill(r, 0, 0, (float)W, (float)(H - DS_RADIUS_PANEL - 3), ground);
	q = (SDL_Rect){ W / 2 - HANDLE_W / 2, H - 18 - HANDLE_H, HANDLE_W, HANDLE_H };
	ui_round_rect(r, &q, HANDLE_H / 2, mix(th->ground, th->text_dim, 0.55f));

	/* The top line is the top bar itself: its clock, its marks as the home
	 * shows them, and its battery, with the charge in it and the time left
	 * beside it whatever MENU's Battery Icon says. The date stands between
	 * the clock and the marks. */
	D.bar = (topbar_drawn){ 0 };
	draw_topbar_as(r, theme_index(), soft, false, BATT_BOTH, &D.bar);
	left = D.bar.clock.w > 0 ? D.bar.clock.x + D.bar.clock.w + DATE_GAP : TOPBAR_CLOCK_X;
	right = D.bar.marks.w > 0 ? D.bar.marks.x : TOPBAR_RIGHT;
	date_paint(r, left, right - DATE_GAP);

	if (v->plan.pages > 1) {
		const int cy = H - QUICK_DOTS_H / 2 - 8, half = dots_w(v->plan.pages) / 2 + DOT_NOW;
		const int lw = ui_button_width("L1", DS_HINT_GLYPH), rw = ui_button_width("R1", DS_HINT_GLYPH);

		ui_button(r, "L1", W / 2 - half - lw / 2, cy, DS_HINT_GLYPH, UI_BUTTON_PLAIN);
		ui_button(r, "R1", W / 2 + half + rw / 2, cy, DS_HINT_GLYPH, UI_BUTTON_PLAIN);
	}
	back(r, &s);
	return true;
}

void quick_measure(const char *name, int *name_w, int *two_w)
{
	TTF_Font *f = ui_font(UI_F_META);

	*name_w = *two_w = name && name[0] ? ui_text_width(f, name) : 0;
	if (*name_w) (void)name_break(f, name, two_w);
}

int quick_word_w(const char *s)
{
	return s && s[0] ? ui_text_width(ui_font(UI_F_META), s) : 0;
}

static void scale_read(SDL_Renderer *r);

bool quick_draw_open(quick_view *v, void (*under)(app *a))
{
	SDL_Renderer *r = v->a->r;
	kept k;

	quick_draw_close();
	scale_read(r);
	/* drawn straight into its picture: no way through the CPU, and its mark
	 * is this frame's */
	if (!target(r, &D.still, canvas_w, canvas_h, false)) return false;
	if (!into(r, D.still, &k)) {
		quick_draw_close();
		return false;
	}
	under(v->a);
	back(r, &k);
	D.still_private = private_marked();
	return true;
}

void quick_draw_close(void)
{
	if (D.still) SDL_DestroyTexture(D.still);
	D.still = NULL;
	D.still_private = false;
}

void quick_draw_forget(void)
{
	int i, j;

	quick_draw_close();
	if (D.scene) SDL_DestroyTexture(D.scene);
	D.scene = NULL;
	if (D.body) SDL_DestroyTexture(D.body);
	D.body = NULL;
	for (i = 0; i < QUICK_PAGES_MAX; i++) {
		if (D.page[i]) SDL_DestroyTexture(D.page[i]);
		D.page[i] = NULL;
	}
	for (i = 0; i < QUICK_TILES; i++) {
		if (D.lit[i]) SDL_DestroyTexture(D.lit[i]);
		D.lit[i] = NULL;
	}
	for (i = 0; i < PILLS; i++)
		for (j = 0; j < 2; j++) {
			if (D.pill[i][j]) SDL_DestroyTexture(D.pill[i][j]);
			D.pill[i][j] = NULL;
		}
	for (i = 0; i < SPRITE_N; i++) {
		if (D.mark[i]) SDL_DestroyTexture(D.mark[i]);
		D.mark[i] = NULL;
	}
	pts_free(&D.tape);
	D.r = NULL;
}

/* The renderer's pixels a unit and a mark's cell, read as a frame starts;
 * another renderer than the textures were made on drops them all */
static void scale_read(SDL_Renderer *r)
{
	float kx = 1.0f, ky = 1.0f;

	if (D.r && D.r != r) quick_draw_forget();
	D.r = r;
	SDL_RenderGetScale(r, &kx, &ky);
	D.k = kx > 0.0f ? kx : 1.0f;
	D.cell = osdbar_cell(D.k);
	if (D.cell < 1) D.cell = 1;
}

bool quick_draw_ready(quick_view *v, int most, quick_make what)
{
	SDL_Renderer *r = v->a->r;
	const int shown = (int)lroundf(v->turn.to);
	const int passes = what == QUICK_MAKE_ALL ? 2 : 1;
	int made = 0, pass, i;
	unsigned key;

	scale_read(r);
#define MAKE(tex, kept_key, want, call) \
	do { \
		key = (want); \
		if (!(tex) || (kept_key) != key) { \
			if (most && made >= most) return false; \
			if (call) (kept_key) = key; \
			made++; \
		} \
	} while (0)
	/* made again only for another style, cell or cover color */
	(void)pts_ready(r, &D.tape, D.cell, pts_band_now());
	/* ahead of an opening the top line is made once: its clock is made
	 * again in the frame that opens */
	if (what != QUICK_MAKE_AHEAD || !D.body) MAKE(D.body, D.body_key, body_key_of(v), body_make(r, v));
	/* the page shown and what is under the cursor, then the rest */
	for (pass = 0; pass < passes; pass++) {
		int p;

		for (p = 0; p < v->plan.pages && p < QUICK_PAGES_MAX; p++) {
			if ((p == shown) != (pass == 0)) continue;
			MAKE(D.page[p], D.page_key[p], page_key_of(v, p), page_make(r, v, p));
		}
		for (i = 0; i < v->plan.n; i++) {
			const quick_place *pl = &v->plan.at[i];
			const bool first = i == v->cur || i == v->was || pl->form == QUICK_FORM_PILL;

			if (first != (pass == 0)) continue;
			if (pl->form == QUICK_FORM_PILL) {
				const int which = pill_of(pl->id);

				MAKE(D.pill[which][0], D.pill_key[which][0], pill_key_of(v, i, false), pill_make(r, v, i, false));
				MAKE(D.pill[which][1], D.pill_key[which][1], pill_key_of(v, i, true), pill_make(r, v, i, true));
				continue;
			}
			MAKE(D.lit[i], D.lit_key[i], tile_key(v, i, true), lit_make(r, v, i));
		}
	}
#undef MAKE
	return true;
}

/* ---- a frame --------------------------------------------------------- */

static void copy_at(SDL_Renderer *r, SDL_Texture *t, float x, float y)
{
	SDL_FRect q;
	int w, h;

	if (!t || SDL_QueryTexture(t, NULL, NULL, &w, &h) != 0) return;
	q = (SDL_FRect){ snap(x), snap(y), (float)w / D.k, (float)h / D.k };
	SDL_RenderCopyF(r, t, NULL, &q);
}

/* The song's rail, which moves by itself: the frame's own two fills */
static void rail_paint(SDL_Renderer *r, const quick_view *v, int i, float ox, float oy, bool lit)
{
	const quick_place *p = &v->plan.at[i];
	const quick_state *st = &v->st[i];
	const tones c = tones_of(lit);
	const float x = ox + (float)SONG_TEXT_X, y = oy + (float)(p->h / 2 + 38);
	const float w = (float)(p->w - SONG_TEXT_X - SONG_RAIL_END);

	if (st->phase == QUICK_UNSET || st->max <= 0 || w < 8) return;
	fill(r, snap(x), snap(y), snap(w), snap((float)RAIL_H), c.rail);
	fill(r, snap(x), snap(y), snap(w * (float)st->level / (float)st->max), snap((float)RAIL_H), c.rail_on);
}

unsigned quick_draw_picture(quick_view *v, unsigned now)
{
	unsigned h = body_key_of(v);
	int i;

	h = h_int(h, (unsigned)lroundf(v->down * 4096.0f));
	h = h_int(h, (unsigned)lroundf(tween_at(&v->turn, now) * 4096.0f));
	h = h_int(h, (unsigned)lroundf(tween_at(&v->fx, now) * 16.0f));
	h = h_int(h, (unsigned)lroundf(tween_at(&v->fy, now) * 16.0f));
	h = h_int(h, (unsigned)lroundf(tween_at(&v->fw, now) * 16.0f));
	h = h_int(h, (unsigned)lroundf(tween_at(&v->fh, now) * 16.0f));
	h = h_int(h, (unsigned)v->cur);
	if (v->dip_at && now - v->dip_at < DS_MS_PRESS) h = h_int(h, now);
	for (i = 0; i < v->plan.n; i++) {
		const quick_state *st = &v->st[i];

		if (v->plan.at[i].form == QUICK_FORM_PILL) {
			h = h_int(h, pill_key_of(v, i, i == v->cur));
			continue;
		}
		h = h_int(h, tile_key(v, i, i == v->cur));
		if (st->phase == QUICK_BUSY) h = h_int(h, now / BUSY_STEP_MS);
		if (v->plan.at[i].form == QUICK_FORM_SONG) {
			h = h_int(h, (unsigned)st->level);
			h = h_int(h, v->played_ms / 380u);
		}
	}
	return h;
}

/* A level's picture is its mark and then its steps (osdbar_render_tile):
 * the steps stand MARK_GAP further, where the keys' pill has them */
static void pill_copy(SDL_Renderer *r, SDL_Texture *t, float x, float y)
{
	const int mark = 16 * D.cell;
	SDL_Rect src;
	SDL_FRect q;
	int w, h;

	if (!t || SDL_QueryTexture(t, NULL, NULL, &w, &h) != 0 || w <= mark) return;
	src = (SDL_Rect){ 0, 0, mark, h };
	q = (SDL_FRect){ snap(x), snap(y), (float)mark / D.k, (float)h / D.k };
	SDL_RenderCopyF(r, t, &src, &q);
	src = (SDL_Rect){ mark, 0, w - mark, h };
	q = (SDL_FRect){ snap(x + (float)mark / D.k + (float)MARK_GAP), snap(y), (float)(w - mark) / D.k, (float)h / D.k };
	SDL_RenderCopyF(r, t, &src, &q);
}

/* A busy tile's mark at its step, over the tile's picture at (x, y) */
static void busy_paint(SDL_Renderer *r, const quick_view *v, int i, float x, float y, bool lit)
{
	const quick_place *p = &v->plan.at[i];
	const quick_tile *t = v->tile[i];
	const quick_state *st = &v->st[i];
	const tones c = tones_of(lit);

	if (!steps_alone(t, st)) return;
	if (p->form == QUICK_FORM_WIDE)
		mark_paint(r, t, st, &c, x + (float)WIDE_PAD, y + (float)(p->h / 2 - SQUARE / 2), (float)SQUARE, MARK_SPRITE);
	else
		mark_paint(r, t, st, &c, x + (float)SMALL_PAD, y + (float)SMALL_TOP, (float)(in_square(t, st) ? SQUARE : BARE),
		           MARK_SPRITE);
}

void quick_draw_frame(quick_view *v, unsigned now)
{
	SDL_Renderer *r = v->a->r;
	const ds_theme *th = theme();
	const int W = canvas_w, H = sheet_h();
	const float sy = snap(-(1.0f - v->down) * (float)H);
	const float turn = tween_at(&v->turn, now);
	const bool gliding = tween_moving(&v->fx, now) || tween_moving(&v->fy, now) ||
	                     tween_moving(&v->fw, now) || tween_moving(&v->fh, now);
	const quick_place *cur = v->cur >= 0 && v->cur < v->plan.n ? &v->plan.at[v->cur] : NULL;
	SDL_FRect f = { 0, 0, 0, 0 };
	float px;
	int first, p, i, n;

	D.now = now;
	scale_read(r);

	/* the screen it came over, dim as far as the sheet is down */
	if (D.still) SDL_RenderCopy(r, D.still, NULL, NULL);
	if (D.still && D.still_private) frame_private();
	ui_scrim_k(r, v->where != QUICK_AT_HOME, v->down);
	copy_at(r, D.body, 0, sy);

	/* the page shown, and its neighbor while it turns */
	first = (int)floorf(turn);
	for (p = first; p <= first + 1; p++) {
		if (p < 0 || p >= v->plan.pages || p >= QUICK_PAGES_MAX) continue;
		px = ((float)p - turn) * (float)W;
		if (px <= (float)-W || px >= (float)W) continue;
		copy_at(r, D.page[p], px, sy + (float)QUICK_TOP_H);
		if (D.page[p] && D.page_private[p]) frame_private();
		for (i = 0; i < v->plan.n; i++) {
			const quick_place *pl = &v->plan.at[i];

			if (pl->page != p) continue;
			if (pl->form == QUICK_FORM_PILL)
				pill_copy(r, D.pill[pill_of(pl->id)][0], px + (float)(pl->x + PILL_MARK_X), sy + (float)pl->y);
			else if (pl->form == QUICK_FORM_SONG)
				rail_paint(r, v, i, px + (float)pl->x, sy + (float)pl->y, false);
			else
				busy_paint(r, v, i, px + (float)pl->x, sy + (float)pl->y, false);
		}
	}

	/* the cursor: its fill where it is on its way, and each tile it covers
	 * as that tile is under it, as far as it covers it */
	if (cur) {
		px = ((float)cur->page - turn) * (float)W;
		f = (SDL_FRect){ px + tween_at(&v->fx, now), sy + tween_at(&v->fy, now), tween_at(&v->fw, now),
		                 tween_at(&v->fh, now) };
		if (gliding) {
			const SDL_Rect q = { (int)lroundf(f.x), (int)lroundf(f.y), (int)lroundf(f.w), (int)lroundf(f.h) };

			ui_round_rect(r, &q, DS_RADIUS_CARD, ui_col(th->accent, 255));
		} else if (cur->form == QUICK_FORM_PILL) {
			pill_box(r, snap(f.x), snap(f.y), snap(f.w), snap(f.h), ui_col(th->accent, 255));
		}
		for (n = 0; n < 2; n++) {
			const int at = n ? v->cur : v->was;
			const quick_place *pl;
			SDL_Texture *t;
			SDL_Rect clip;
			float tx, ty, x0, y0, x1, y1;

			if (at < 0 || at >= v->plan.n || (!n && (at == v->cur || !gliding))) continue;
			pl = &v->plan.at[at];
			if (pl->page != cur->page) continue;
			tx = px + (float)pl->x;
			ty = sy + (float)pl->y;
			x0 = fmaxf(tx, f.x);
			y0 = fmaxf(ty, f.y);
			x1 = fminf(tx + (float)pl->w, f.x + f.w);
			y1 = fminf(ty + (float)pl->h, f.y + f.h);
			if (x1 <= x0 || y1 <= y0) continue;
			clip = (SDL_Rect){ (int)floorf(x0), (int)floorf(y0), (int)ceilf(x1) - (int)floorf(x0),
			                   (int)ceilf(y1) - (int)floorf(y0) };
			SDL_RenderSetClipRect(r, gliding ? &clip : NULL);
			if (pl->form == QUICK_FORM_PILL) {
				pill_copy(r, D.pill[pill_of(pl->id)][1], tx + (float)PILL_MARK_X, ty);
			} else if ((t = D.lit[at])) {
				Uint8 light = 255;

				if (n && v->dip_at && now - v->dip_at < DS_MS_PRESS)
					light = (Uint8)lroundf(255.0f * (DIP + (1.0f - DIP) * ds_out((float)(now - v->dip_at) / DS_MS_PRESS)));
				SDL_SetTextureColorMod(t, light, light, light);
				copy_at(r, t, tx, ty);
				if (D.lit_private[at]) frame_private();
				if (pl->form == QUICK_FORM_SONG) rail_paint(r, v, at, tx, ty, true);
				else busy_paint(r, v, at, tx, ty, true);
			}
			SDL_RenderSetClipRect(r, NULL);
		}
	}

	/* the song's tape, the same on the tile's ground and under the cursor:
	 * over both, in the middle of its box, its reels at the song's time */
	for (i = 0; i < v->plan.n; i++) {
		const quick_place *pl = &v->plan.at[i];
		int tw = 0, th = 0;

		if (pl->form != QUICK_FORM_SONG) continue;
		px = ((float)pl->page - turn) * (float)W;
		if (px <= (float)-W || px >= (float)W) continue;
		pts_size(D.cell, &tw, &th);
		pts_draw(r, &D.tape,
		         (int)lroundf((roundf((px + (float)(pl->x + WIDE_PAD)) * D.k) + (float)(px_of(TAPE_W) - tw) / 2.0f) / D.k),
		         (int)lroundf((roundf((sy + (float)(pl->y + pl->h / 2 - TAPE_H / 2)) * D.k) + (float)(px_of(TAPE_H) - th) / 2.0f) / D.k),
		         v->played_ms);
	}

	/* the pages' dots, the one of the page shown long and on its way */
	if (v->plan.pages > 1) {
		const float x0 = (float)(W / 2 - dots_w(v->plan.pages) / 2);
		const float y = sy + (float)(H - QUICK_DOTS_H / 2 - 8 - DOT / 2);
		const SDL_Rect q = { (int)lroundf(x0 + turn * DOT_STEP - (DOT_NOW - DOT) / 2.0f), (int)lroundf(y), DOT_NOW,
			             DOT };

		for (p = 0; p < v->plan.pages; p++) {
			const SDL_Rect d = { (int)lroundf(x0) + p * DOT_STEP, (int)lroundf(y), DOT, DOT };

			ui_round_rect(r, &d, DOT / 2, ui_col(th->track, 255));
		}
		ui_round_rect(r, &q, DOT / 2, ui_col(th->accent_ink, 255));
	}
}

void quick_draw_scene(quick_view *v, SDL_Rect stage, unsigned now)
{
	SDL_Renderer *r = v->a->r;
	kept k;

	scale_read(r);
	(void)quick_draw_ready(v, 0, QUICK_MAKE_ALL);
	/* the whole frame at the canvas's size, clear where the sheet is not,
	 * then set into the stage: what the caller drew there shows under the
	 * scrim and below the sheet's foot */
	if (!target(r, &D.scene, canvas_w, canvas_h, true) || !into(r, D.scene, &k)) return;
	SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
	SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
	SDL_RenderClear(r);
	SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
	quick_draw_frame(v, now);
	back(r, &k);
	SDL_SetTextureScaleMode(D.scene, SDL_ScaleModeLinear);
	SDL_RenderCopy(r, D.scene, NULL, &stage);
}
