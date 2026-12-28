/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_HOTFIT_H
#define ZYPEROS_HOTFIT_H

/* The places of the page with a code to scan (src/codepage.c, DESIGN.md
 * 11.16) and how its column fits: an address that a person copies by eye is
 * whole and still, never cut, faded or sliding, and so are the words. And the
 * line under the title of Share Screen's other pages (src/sharepanel.c), which
 * keeps the same rule. No drawing here and no font, so tools/hotfit-check.c
 * holds it. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "design.h"
#include "ds/layout.h"
#include "linebreak.h"

/* The page with a code to scan (codepage_draw, DESIGN.md 11.16): as far in
 * from the left as from the right, Zyper at the top left with the title and
 * its line beside him (their middles), the code's tile under them, and the
 * column from the tile's right to the page's edge, as tall as the tile */
#define HOT_LEFT     (6 * DS_GRID)
#define HOT_ZYPER_H  (25 * DS_GRID / 2)  /* 100, draw_zyper's; his cells are 14 grid steps tall */
#define HOT_ZYPER_Y  (14 * DS_GRID)
#define HOT_TITLE_Y  (10 * DS_GRID + DS_GRID / 2)
#define HOT_SUB_Y    (19 * DS_GRID)
#define HOT_CODE_Y   (26 * DS_GRID)
#define HOT_BODY_Y   (29 * DS_GRID)      /* a page's of the same flow with no code (codepage_page) */
/* From the tile's foot to the keys' middle, at least */
#define HOT_FOOT     (8 * DS_GRID + DS_GRID / 2)
#define HOT_QUIET    4                   /* modules of light round a code, as the standard asks */
#define HOT_GAP      (8 * DS_GRID)
/* The least the column has: the 4:3 block's beside a tile as tall as its body */
#define HOT_COLUMN   420
/* The least air between two of the column's parts */
#define HOT_AIR      12
/* A PIN's cell, one a digit across the column, and the air between two and
 * over them */
#define HOT_CELL_H   (12 * DS_GRID)
#define HOT_CELL_LOW (9 * DS_GRID)       /* ...in a column too full for them, a panel's */
#define HOT_CELL_GAP (2 * DS_GRID)
#define HOT_CELL_TOP DS_GRID
/* A step's number on its disc, and the air after it */
#define HOT_DISC     DS_LINE_META
#define HOT_DISC_GAP (3 * DS_GRID / 2)
#define HOT_ROW_GAP   (2 * DS_GRID)  /* a row's name to its value, at the least */

/* The tile, its side the same whatever its code is and before there is one:
 * all of the body's height the column leaves it, in the middle of what is
 * over on a tall canvas. 444 on 1024 x 768, where 12 units a module (5.5 cm
 * on the Pixel 2) are read from arm's length. */
static inline int hotfit_tile(int canvas_w, int foot_y)
{
	const int tall = foot_y - HOT_FOOT - HOT_CODE_Y, wide = canvas_w - 2 * HOT_LEFT - HOT_GAP - HOT_COLUMN;

	return tall < wide ? tall : wide;
}
static inline int hotfit_tile_y(int canvas_w, int foot_y)
{
	return HOT_CODE_Y + (foot_y - HOT_FOOT - HOT_CODE_Y - hotfit_tile(canvas_w, foot_y)) / 2;
}
/* The column's width, and a module's whole units on the tile */
static inline int hotfit_room(int canvas_w, int foot_y)
{
	return canvas_w - 2 * HOT_LEFT - HOT_GAP - hotfit_tile(canvas_w, foot_y);
}
static inline int hotfit_module(int canvas_w, int foot_y, int modules)
{
	return hotfit_tile(canvas_w, foot_y) / (modules + 2 * HOT_QUIET);
}

/* A PIN's key where it stands alone (the cable's way in), one a digit, and the
 * gap between two */
#define CODEPAGE_KEY_W   (10 * DS_GRID)
#define CODEPAGE_KEY_H   (12 * DS_GRID)
#define CODEPAGE_KEY_GAP (2 * DS_GRID)

/* How wide `s` is with its digits tabular, in **menu** or, `small`, in **meta** */
typedef int (*hotfit_width)(void *ctx, bool small, const char *s);

typedef struct {
	bool small;                  /* in **meta** */
	int  lines;                  /* 1 or 2 */
	char line[2][64];
} hotfit;

/* An address "host:port" in `room`: one line in **menu**; else two there,
 * the host and then ":port"; else the same two in **meta**, the smallest
 * a value is, which one with no port is at once. */
static inline hotfit hotfit_address(const char *s, int room, hotfit_width width, void *ctx)
{
	const char *port = strrchr(s, ':');
	hotfit f = { .lines = 1 };

	snprintf(f.line[0], sizeof f.line[0], "%s", s);
	if (width(ctx, false, s) <= room) return f;
	if (!port || port == s) {
		f.small = true;
		return f;
	}
	f.lines = 2;
	snprintf(f.line[0], sizeof f.line[0], "%.*s", (int)(port - s), s);
	snprintf(f.line[1], sizeof f.line[1], "%s", port);
	f.small = width(ctx, false, f.line[0]) > room || width(ctx, false, f.line[1]) > room;
	return f;
}

/* The height those lines take */
static inline int hotfit_height(const hotfit *f)
{
	return f->small ? f->lines * DS_LINE_META : f->lines == 1 ? DS_TYPE_MENU : f->lines * DS_LINE_MENU;
}

/* No text here takes more lines than this */
#define HOT_LINES 2

/* Whether `lines` hold all of `text`: lb_fill puts dots where a word or the
 * last line did not fit. Spaces are not compared, a break takes one. */
static inline bool hotfit_all(const char *text, char lines[][LB_LINE], int n)
{
	for (int i = 0; i < n; i++)
		for (const char *p = lines[i]; *p; p++) {
			if (*p == ' ') continue;
			while (*text == ' ') text++;
			if (*text++ != *p) return false;
		}
	while (*text == ' ') text++;
	return !*text;
}

/* ---- the column beside a code ---- */

/* The column's parts, top to bottom, with the same air between each two */
typedef enum {
	CODEPAGE_NAME,      /* `name` over `value` in **menu**: a network, a password; one too long slides */
	CODEPAGE_ADDRESS,   /* the same for an address a person types: whole and still (hotfit_address),
	                     * and `more`, the other way there, in words under it */
	CODEPAGE_CELLS,     /* `name` over a PIN, a cell a digit across the column; "" for empty cells */
	CODEPAGE_STEP,      /* `value` beside its number on a disc; the steps count themselves */
	CODEPAGE_WORDS,     /* `value` as words, on as many lines as they need */
	CODEPAGE_LINK,      /* `name` as words, and under it `value`, a page's address, whole
	                     * (hotfit_link); neither where it is too long for anybody to type */
	CODEPAGE_ROW,       /* `name` at the left and `value` at the right margin; rows one after another
	                     * stand close, as a list */
} codepage_kind;

typedef struct {
	codepage_kind kind;
	const char *name, *value, *more;
} codepage_part;

#define CODEPAGE_PARTS 6
#define PART_LINES 8

/* The fonts, of whoever asks: an address's width; and words in **meta** or,
 * `small`, in **support**, a text's width and its lines, `cap` at most */
typedef struct {
	hotfit_width address, words;
	int (*lines)(void *ctx, bool small, const char *text, int room, int cap, char lines[][LB_LINE]);
	void *ctx;
} hotfit_face;

/* A part as it stands: its words on their lines, its place and its height */
typedef struct {
	char line[PART_LINES][LB_LINE];
	int  n, y, h;
	hotfit at;
} hotfit_part;

typedef struct {
	hotfit_part part[CODEPAGE_PARTS];
	int  n;                      /* the parts that stand; the last is left out where it is a link too long */
	bool small;                  /* the words in **support** */
	int  cell;                   /* a PIN's cells' height */
	bool whole;                  /* nothing is cut, and no two parts closer than HOT_AIR */
} hotfit_column;

/* An address of a page, "host/path/name", in `room`: whole on one line, else
 * broken after a slash, both halves whole. Its lines, 0 where neither fits,
 * one nobody would type. */
static inline int hotfit_link(const char *s, int room, bool small, const hotfit_face *f, char line[2][LB_LINE])
{
	const char *cut = NULL;

	snprintf(line[0], LB_LINE, "%s", s);
	if (f->words(f->ctx, small, s) <= room) return 1;
	for (const char *p = s; (p = strchr(p, '/')); p++) {
		snprintf(line[0], LB_LINE, "%.*s", (int)(p + 1 - s), s);
		if (f->words(f->ctx, small, line[0]) > room) break;
		cut = p + 1;
	}
	if (!cut) return 0;
	snprintf(line[0], LB_LINE, "%.*s", (int)(cut - s), s);
	snprintf(line[1], LB_LINE, "%s", cut);
	return f->words(f->ctx, small, line[1]) <= room ? 2 : 0;
}

/* `text` on the part's lines: whether they hold all of it */
static inline bool hotfit_words(hotfit_part *p, const char *text, int room, bool small, const hotfit_face *f)
{
	p->n = text && *text ? f->lines(f->ctx, small, text, room, PART_LINES, p->line) : 0;
	return !p->n || hotfit_all(text, p->line, p->n);
}

/* The parts' heights in one size of words; their sum */
static inline int hotfit_parts(const codepage_part *q, int n, int room, bool small, int cell, const hotfit_face *f, hotfit_column *c)
{
	const int lh = small ? DS_LINE_SUPPORT : DS_LINE_META;
	char at[2][LB_LINE];
	int i, k, sum = 0;

	c->n = n;
	c->small = small;
	c->cell = cell;
	c->whole = true;
	for (i = 0; i < n; i++, q++) {
		hotfit_part *p = &c->part[i];

		p->n = p->h = 0;
		switch (q->kind) {
		case CODEPAGE_NAME:
			p->h = DS_LINE_META + DS_LINE_MENU;
			break;
		case CODEPAGE_ADDRESS:
			p->at = hotfit_address(q->value, room, f->address, f->ctx);
			/* a column too full: whole on one line in **meta** */
			if (small && p->at.lines == 2 && f->address(f->ctx, true, q->value) <= room) {
				p->at = (hotfit){ .small = true, .lines = 1 };
				snprintf(p->at.line[0], sizeof p->at.line[0], "%s", q->value);
			}
			if (!hotfit_words(p, q->more, room, small, f)) c->whole = false;
			p->h = DS_LINE_META + p->at.lines * (p->at.small ? DS_LINE_META : DS_LINE_MENU) + p->n * lh;
			break;
		case CODEPAGE_CELLS:
			p->h = DS_LINE_META + HOT_CELL_TOP + cell;
			break;
		case CODEPAGE_STEP:
			if (!hotfit_words(p, q->value, room - HOT_DISC - HOT_DISC_GAP, small, f)) c->whole = false;
			p->h = p->n * lh < HOT_DISC ? HOT_DISC : p->n * lh;
			break;
		case CODEPAGE_WORDS:
			if (!hotfit_words(p, q->value, room, small, f)) c->whole = false;
			p->h = p->n * lh;
			break;
		case CODEPAGE_LINK:
			k = hotfit_link(q->value, room, small, f, at);
			if (!k || !hotfit_words(p, q->name, room, small, f) || p->n + k > PART_LINES) {
				p->n = 0;
				c->whole = false;
				break;
			}
			for (int l = 0; l < k; l++) snprintf(p->line[p->n++], LB_LINE, "%s", at[l]);
			p->h = p->n * lh;
			break;
		case CODEPAGE_ROW:
			p->h = lh;
			break;
		}
		sum += p->h;
	}
	return sum;
}

/* Whether there is air between part `i` and the one over it */
static inline bool hotfit_apart(const codepage_part *q, int i)
{
	return i > 0 && !(q[i].kind == CODEPAGE_ROW && q[i - 1].kind == CODEPAGE_ROW);
}

/* `n` parts in a column `room` wide, from the tile's top to its foot, `tall`
 * under it: the words in **meta**, or in **support** where they are too many
 * or one is too wide, and a PIN's cells lower where that is still too much;
 * and what is over shared out between the parts. */
static inline void hotfit_column_of(const codepage_part *q, int n, int room, int tall, const hotfit_face *f, hotfit_column *c)
{
	int meta, sum, over, i, gaps = 0, k = 0, y = 0;

	/* The last line of words stands on the tile's edge with its letters and
	 * not its box; a cell with its frame */
	if (n > 0 && q[n - 1].kind != CODEPAGE_CELLS) tall += DS_GRID;
	for (i = 0; i < n; i++) gaps += hotfit_apart(q, i);
	meta = sum = hotfit_parts(q, n, room, false, HOT_CELL_H, f, c);
	if (!c->whole || sum + gaps * HOT_AIR > tall) {
		sum = hotfit_parts(q, n, room, true, HOT_CELL_H, f, c);
		if (sum + gaps * HOT_AIR > tall) sum = hotfit_parts(q, n, room, true, HOT_CELL_LOW, f, c);
		/* smaller words did not make it whole: an address that is left out */
		if (!c->whole && meta + gaps * HOT_AIR <= tall) sum = hotfit_parts(q, n, room, false, HOT_CELL_H, f, c);
	}
	if (n > 0 && !c->part[n - 1].h) {
		gaps -= hotfit_apart(q, n - 1);
		c->n = --n;
	}
	over = tall - sum;
	if (over < gaps * HOT_AIR) c->whole = false;
	if (over < 0) over = 0;
	for (i = 0; i < n; y += c->part[i++].h) {
		k += hotfit_apart(q, i);
		c->part[i].y = y + (gaps ? over * k / gaps : 0);
	}
}

/* A panel's column that is too full: its first name and value stand on one
 * line, as a row, where that is what makes it whole */
static inline void hotfit_close_up(codepage_part *q, int n, int room, int tall, const hotfit_face *f, hotfit_column *c)
{
	hotfit_column_of(q, n, room, tall, f, c);
	if (n > 0 && !c->whole && q[0].kind == CODEPAGE_NAME) q[0].kind = CODEPAGE_ROW;
}

/* `say`, a sentence with a TV's `name` at its %s, into `out`, for `most` lines
 * `room` wide: the name whole where all of it fits, else the name alone
 * shortened, with dots at its end, by as little as makes it fit. The sentence
 * round it is never cut. The name's start stays, and with it the tag that
 * marks the frame (src/private.h). True when all of `out` fits. */
static inline bool hotfit_named(char *out, size_t size, const char *say, const char *name, int room, int most,
                                lb_width_fn width, void *ctx)
{
	char lines[LB_MAX_LINES][LB_LINE], cut[LB_LINE];
	size_t n;

	snprintf(cut, sizeof cut, "%s", name);
	n = strlen(cut);
	for (;;) {
		snprintf(out, size, say, cut);
		if (hotfit_all(out, lines, lb_fill(out, room, most, width, ctx, lines))) return true;
		/* A character less, and no space or mark before the dots, as lb_fit has them */
		if (n) n--;
		while (n && ((unsigned char)name[n] & 0xC0) == 0x80) n--;
		while (n && strchr(" ,;:-", name[n - 1])) n--;
		if (n < 2) return false;
		snprintf(cut, sizeof cut, "%.*s...", (int)(n < sizeof cut - 4 ? n : sizeof cut - 4), name);
	}
}

#endif
