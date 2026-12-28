/* SPDX-License-Identifier: GPL-3.0-only */
/* See codepage.h. */
#include "codepage.h"

#include <stdio.h>
#include <string.h>

#include "design.h"
#include "ds/layout.h"
#include "ds/panel.h"      /* ds_panel_legend */
#include "hotpanel.h"      /* the code's tile */
#include "linebreak.h"
#include "look.h"
#include "platform.h"
#include "private.h"
#include "theme.h"
#include "ui.h"
#include "usbdrive_screen.h"   /* page_top, draw_background */
#include "zyperdraw.h"

#define STEP_DISC  (ui_font_line(UI_F_META) + DS_GRID)
#define DOT        (3 * DS_GRID / 2)

/* What the page waits for: three dots going round (src/linkpanel.c's), or
 * one, still, for somebody who is there; from x, their middle at cy, none
 * past x1 */
static void dots_draw(SDL_Renderer *r, int x, int cy, int x1, codepage_state st, unsigned now)
{
	static const float A[3] = { 1.0f, 0.6f, 0.3f };
	const int n = st == CODEPAGE_WAITS ? 3 : st == CODEPAGE_HERE ? 1 : 0;
	int i;

	for (i = 0; i < n && x + DOT <= x1; i++, x += DOT + DS_GRID)
		ui_round_rect(r, &(SDL_Rect){ x, cy - DOT / 2, DOT, DOT }, DOT / 2,
		              ui_col(theme()->accent_ink, n == 1 ? 255 : (Uint8)(255.0f * A[(i - (int)(now / 300 % 3) + 3) % 3])));
}

/* ---- the page ------------------------------------------------------------- */

static TTF_Font *words_font(bool small)
{
	TTF_Font *f = small ? ui_face_at(DS_TYPE_SUPPORT, false) : NULL;

	return f ? f : ui_font(UI_F_META);
}

static int address_width(void *ctx, bool small, const char *s)
{
	(void)ctx;
	return ui_text_tabular_width(ui_font(small ? UI_F_META : UI_F_MENU), s);
}

static int words_width(void *ctx, bool small, const char *s)
{
	(void)ctx;
	return ui_text_width(words_font(small), s);
}

static int words_lines(void *ctx, bool small, const char *text, int room, int cap, char lines[][LB_LINE])
{
	(void)ctx;
	return ui_balance_lines(words_font(small), text, room, cap, lines);
}

/* An address, whole and still: on one line where the room lets it, else
 * broken after the host, and smaller only then (hotfit.h) */
static void address_draw(SDL_Renderer *r, int x, int y, const hotfit *f)
{
	const ui_font_role role = f->small ? UI_F_META : UI_F_MENU;

	for (int i = 0; i < f->lines; i++)
		ui_text_tabular(r, ui_font(role), f->line[i], x, ui_line_y(role, y + i * (f->small ? DS_LINE_META : DS_LINE_MENU)), -1, UI_TEXT);
}

/* A PIN's four cells, side by side across `room`: **raised** in an **edge**
 * frame, a digit each in **title**, as the browser's four boxes take it */
static void cells_draw(SDL_Renderer *r, int x, int y, int room, const char *pin)
{
	const ds_theme *t = theme();
	TTF_Font *f = ui_font(UI_F_TITLE);
	const int n = *pin ? (int)strlen(pin) : 4, w = (room - (n - 1) * HOT_CELL_GAP) / n;

	for (int i = 0; i < n; i++, x += w + HOT_CELL_GAP) {
		SDL_Rect k = { x, y, w, HOT_CELL_H };
		char d[2] = { *pin ? pin[i] : '\0', '\0' };

		ui_round_rect(r, &k, DS_RADIUS_KEY, ui_col(t->edge, 255));
		ui_round_rect(r, &(SDL_Rect){ k.x + DS_FRAME, k.y + DS_FRAME, k.w - DS_FRAME * 2, k.h - DS_FRAME * 2 },
		              DS_RADIUS_KEY - DS_FRAME, ui_col(t->raised, 255));
		if (d[0]) ui_text(r, f, d, k.x + k.w / 2, ui_cap_y(f, k.y + k.h / 2), 0, UI_TEXT);
	}
}

/* A value where it fits, sliding where it is wider (a network's name of 32
 * letters); an address never comes here */
static void value_draw(SDL_Renderer *r, ui_font_role role, const char *s, int x, int y, int room, int align, unsigned now, SDL_Color c)
{
	TTF_Font *f = ui_font(role);

	if (ui_text_tabular_width(f, s) <= room) ui_text_tabular(r, f, s, align > 0 ? x + room : x, ui_line_y(role, y), align, c);
	else ui_text_marquee(r, f, s, x, ui_line_y(role, y), room, now, c);
}

/* The parts, from the tile's top to its foot (hotfit_column_of) */
static void column_draw(SDL_Renderer *r, const codepage *p, int x, int top, int room, int tall, unsigned now)
{
	static const hotfit_face FACE = { address_width, words_width, words_lines, NULL };
	hotfit_column c;
	TTF_Font *fm = ui_font(UI_F_META), *fn = ui_face_at(DS_TYPE_SUPPORT, true), *fw;
	int i, k, step = 0, lh, y;

	hotfit_column_of(p->part, p->n, room, tall, &FACE, &c);
	fw = words_font(c.small);
	lh = c.small ? DS_LINE_SUPPORT : DS_LINE_META;
	for (i = 0; i < c.n; i++) {
		const codepage_part *q = &p->part[i];
		const hotfit_part *f = &c.part[i];

		y = top + f->y;
		switch (q->kind) {
		case CODEPAGE_NAME:
		case CODEPAGE_ADDRESS:
		case CODEPAGE_CELLS:
			ui_text(r, fm, q->name, x, ui_line_y(UI_F_META, y), -1, UI_TEXT_DIM);
			if (q->kind == CODEPAGE_NAME) value_draw(r, UI_F_MENU, q->value, x, y + DS_LINE_META, room, -1, now, UI_TEXT);
			else if (q->kind == CODEPAGE_ADDRESS) address_draw(r, x, y + DS_LINE_META, &f->at);
			else cells_draw(r, x, y + DS_LINE_META + HOT_CELL_TOP, room, q->value);
			break;
		case CODEPAGE_STEP: {
			char no[8];

			snprintf(no, sizeof no, "%d", ++step);
			ui_round_rect(r, &(SDL_Rect){ x, y + (lh - HOT_DISC) / 2, HOT_DISC, HOT_DISC }, HOT_DISC / 2, ui_col(theme()->raised, 255));
			if (fn) ui_text(r, fn, no, x + HOT_DISC / 2, ui_cap_y(fn, y + lh / 2), 0, UI_TEXT);
			break;
		}
		case CODEPAGE_ROW:
			k = ui_text(r, fm, q->name, x, ui_line_y(UI_F_META, y), -1, UI_TEXT_SOFT) + HOT_ROW_GAP;
			value_draw(r, UI_F_META, q->value, x + k, y, room - k, 1, now, UI_TEXT_DIM);
			break;
		case CODEPAGE_WORDS:
		case CODEPAGE_LINK:
			break;
		}
		if (q->kind == CODEPAGE_ADDRESS) y += f->h - f->n * lh;
		for (k = 0; k < f->n; k++)
			ui_text(r, fw, f->line[k], q->kind == CODEPAGE_STEP ? x + HOT_DISC + HOT_DISC_GAP : x,
			        ui_cap_y(fw, y + k * lh + lh / 2), -1, UI_TEXT_SOFT);
		/* drawn in lines, said whole to the host's check */
		if (f->n > 1) ui_fit_drawn(private_plain(q->kind == CODEPAGE_ADDRESS ? q->more : q->kind == CODEPAGE_LINK ? q->name : q->value));
	}
}

/* Zyper, and beside him the title and its line: each smaller where it is
 * wider than the page, and cut only past that */
static void head_draw(SDL_Renderer *r, const codepage *p, unsigned now)
{
	TTF_Font *ft = ui_font(UI_F_TITLE), *fs = ui_font(UI_F_META);
	const int x1 = ZYPEROS_SCREEN_W - HOT_LEFT;
	const int dots = p->state == CODEPAGE_WAITS ? 3 * DOT + 2 * DS_GRID : p->state == CODEPAGE_HERE ? DOT : 0;
	int x = HOT_LEFT, room;
	char fit[192];

	if (!look_zyper_off()) {
		const float smile = p->state == CODEPAGE_WARN ? 0.0f : 1.0f;
		const int cx = HOT_LEFT + HOT_ZYPER_H / 2;
		float sc = 1.0f, sy;
		SDL_Rect q;
		int cell, w = HOT_ZYPER_H, dx = 0;

		/* his cells' left on the page's own, whatever a cell is there */
		SDL_RenderGetScale(r, &sc, &sy);
		if (sc > 0.0f && zyper_cells_box(r, (float)cx, HOT_ZYPER_Y, HOT_ZYPER_H, ZYPER_TILT_DEG, smile, &q, &cell)) {
			w = (int)((float)q.w / sc + 0.5f);
			dx = HOT_LEFT - (int)((float)q.x / sc + 0.5f);
		}
		draw_zyper(r, (float)(cx + dx), HOT_ZYPER_Y, HOT_ZYPER_H, ZYPER_TILT_DEG, smile, 0.0f, 255);
		x += w + 3 * DS_GRID;
	}
	room = x1 - x;
	if (ui_text_width(ft, p->title) > room) ft = ui_font(UI_F_LABEL);
	ui_fit_text(ft, p->title, fit, sizeof fit, room);
	ui_text(r, ft, fit, x, ui_cap_y(ft, HOT_TITLE_Y), -1, UI_TEXT);
	if (!p->sub || !*p->sub) return;
	room -= dots ? dots + 2 * DS_GRID : 0;
	if (ui_text_width(fs, p->sub) > room) fs = words_font(true);
	ui_fit_text(fs, p->sub, fit, sizeof fit, room);
	ui_text(r, fs, fit, x, ui_cap_y(fs, HOT_SUB_Y), -1, p->state == CODEPAGE_WARN ? ui_col(theme()->warning, 255) : UI_TEXT_SOFT);
	dots_draw(r, x + ui_text_width(fs, fit) + 2 * DS_GRID, HOT_SUB_Y, x1, p->state, now);
}

void codepage_draw(app *a, const codepage *p, unsigned now)
{
	SDL_Renderer *r = a->r;
	const int w = ZYPEROS_SCREEN_W, foot = canvas_foot_y();
	const int side = hotfit_tile(w, foot), top = hotfit_tile_y(w, foot), room = hotfit_room(w, foot);

	/* The whole page, before its code is there too */
	if (!p->open) private_mark();
	draw_background(a);
	head_draw(r, p, now);
	if (p->qr && *p->qr) hotpanel_code_in_open(r, HOT_LEFT, top, side, hotfit_module(w, foot, hotpanel_code_modules(p->qr)), p->qr);
	else hotpanel_code_none(r, HOT_LEFT, top, side);
	column_draw(r, p, w - HOT_LEFT - room, top, room, side, now);
	ds_panel_legend(r, p->legend, DS_INSET, w - DS_INSET, foot);
}

/* ---- the pages of a code and three steps ---------------------------------- */

ds_page_frame codepage_top(app *a, float smile)
{
	ds_page_frame pf = page_top(a, smile);

	pf.x0 = CODEPAGE_EDGE;
	pf.x1 = ZYPEROS_SCREEN_W - CODEPAGE_EDGE;
	pf.body.x = pf.x0;
	pf.body.w = pf.x1 - pf.x0;
	pf.body.y += 2 * DS_GRID;
	pf.body.h -= 2 * DS_GRID;
	return pf;
}

void codepage_head(SDL_Renderer *r, const ds_page_frame *pf, const char *title, const char *sub, codepage_state st,
                   unsigned now)
{
	ds_page_head(r, pf, *sub ? DS_HEAD_SUB : DS_HEAD_BALANCED, title, sub, UI_GLYPH_COUNT, now);
	dots_draw(r, pf->head_x + ui_text_width(ui_font(UI_F_META), sub) + 2 * DS_GRID, DS_PAGE_SUB_Y, pf->x1, st, now);
}

int codepage_code(SDL_Renderer *r, const ds_page_frame *pf, const char *url, bool open)
{
	const int modules = hotpanel_code_modules(url[0] ? url : "https://login.tailscale.com/a/1a2b3c4d5e6f");
	const int side = hotfit_code_side(modules), cell = side / (modules + 2 * HOT_QUIET), top = pf->body.y;

	if (url[0] && open) hotpanel_code_in_open(r, pf->x0, top, 0, cell, url);
	else if (url[0]) hotpanel_code(r, pf->x0, top, cell, url);
	else hotpanel_code_none(r, pf->x0, top, (modules + 2 * HOT_QUIET) * cell);
	return side;
}

int codepage_beside(const ds_page_frame *pf, int side) { return pf->x0 + side + CODEPAGE_GAP; }

int codepage_pin_w(const char *pin)
{
	const int n = (int)strlen(pin);

	return n * CODEPAGE_KEY_W + (n - 1) * CODEPAGE_KEY_GAP;
}

void codepage_pin(SDL_Renderer *r, int x, int y, const char *pin)
{
	const ds_theme *t = theme();
	TTF_Font *f = ui_font(UI_F_TITLE);

	for (; *pin; pin++, x += CODEPAGE_KEY_W + CODEPAGE_KEY_GAP) {
		SDL_Rect k = { x, y, CODEPAGE_KEY_W, CODEPAGE_KEY_H };
		char d[2] = { *pin, '\0' };

		ui_round_rect(r, &k, DS_RADIUS_KEY, ui_col(t->edge, 255));
		ui_round_rect(r, &(SDL_Rect){ k.x + DS_FRAME, k.y + DS_FRAME, k.w - DS_FRAME * 2, k.h - DS_FRAME * 2 },
		              DS_RADIUS_KEY - DS_FRAME, ui_col(t->raised, 255));
		ui_text(r, f, d, k.x + k.w / 2, ui_cap_y(f, k.y + k.h / 2), 0, UI_TEXT);
	}
}

/* A code at the left and three steps beside it; where the line under the code
 * goes. Before the code is there its tile is, as large as most of them. */
int need_steps_draw(SDL_Renderer *r, const ds_page_frame *pf, const char *url, bool open, char text[3][160])
{
	TTF_Font *fm = ui_font(UI_F_META), *fn = ui_face_at(DS_TYPE_SUPPORT, true);
	const int side = codepage_code(r, pf, url, open), top = pf->body.y, line_h = STEP_DISC;
	const int x = codepage_beside(pf, side), tx = x + STEP_DISC + 2 * DS_GRID;
	char lines[3][2][LB_LINE], line[8];
	int n[3], i, k, y, gap = side;

	/* The steps from the code's top to its foot, the same air between each
	 * two; a line is as tall as its number's disc, so the words' first line
	 * is always level with the number */
	for (i = 0; i < 3; i++) {
		n[i] = ui_balance_lines(fm, text[i], pf->x1 - tx, 2, lines[i]);
		if (n[i] < 1) n[i] = 1;
		if (n[i] > 1) ui_fit_drawn(text[i]);
		gap -= n[i] * line_h;
	}
	gap /= 2;
	for (i = 0, y = top; i < 3; y += n[i] * line_h + gap, i++) {
		snprintf(line, sizeof line, "%d", i + 1);
		ui_round_rect(r, &(SDL_Rect){ x, y, STEP_DISC, STEP_DISC }, STEP_DISC / 2, ui_col(theme()->raised, 255));
		if (fn) ui_text(r, fn, line, x + STEP_DISC / 2, ui_cap_y(fn, y + STEP_DISC / 2), 0, UI_TEXT);
		for (k = 0; k < n[i]; k++)
			ui_text(r, fm, lines[i][k], tx, ui_cap_y(fm, y + k * line_h + STEP_DISC / 2), -1, UI_TEXT_SOFT);
	}
	return top + side + 5 * DS_GRID;
}

/* The line under the code, from its left edge: smaller where it is wider than
 * the page, and none where it still is, one nobody would type */
void need_line_draw(SDL_Renderer *r, const ds_page_frame *pf, const char *line, int cy, bool warn)
{
	TTF_Font *f = ui_font(UI_F_META);

	if (ui_text_width(f, line) > pf->x1 - pf->x0 && ui_face_at(DS_TYPE_SUPPORT, false)) f = ui_face_at(DS_TYPE_SUPPORT, false);
	if (ui_text_width(f, line) > pf->x1 - pf->x0) return;
	ui_text(r, f, line, pf->x0, ui_cap_y(f, cy), -1, warn ? ui_col(theme()->warning, 255) : UI_TEXT_DIM);
}
