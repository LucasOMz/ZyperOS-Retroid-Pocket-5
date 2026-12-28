/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_CODEPAGE_H
#define ZYPEROS_CODEPAGE_H

/* The page with a code to scan, one component for every screen that lets a
 * phone or a computer in (DESIGN.md 11.16): Zyper at the top left with the
 * title and what the page waits for beside him, the code's large tile, and
 * beside it down to the tile's foot a column of parts, each what the page
 * gives it. Share Screen's (src/sharepanel.c), Wi-Fi File Transfer's
 * (src/xfer_screen.c) and Private Network's sign-in (src/mesh_screen.c). */

#include <SDL.h>
#include <stdbool.h>

#include "app.h"
#include "ds/page.h"
#include "hotfit.h"

/* What the line under the title does: nothing, three dots going round after
 * it as the page waits, one dot, still, as somebody is there, or in
 * **warning** what went wrong */
typedef enum { CODEPAGE_STILL, CODEPAGE_WAITS, CODEPAGE_HERE, CODEPAGE_WARN } codepage_state;

typedef struct {
	const char *title;
	const char *sub;             /* the line under it, or "" */
	codepage_state state;
	const char *qr;              /* the code's text; "" before there is one: the same tile, empty */
	bool open;                   /* the page's own marks hide it (Share Screen's); any other is hidden
	                              * whole from a recording and from who watches */
	codepage_part part[CODEPAGE_PARTS];   /* the column beside the code, top to bottom (hotfit.h) */
	int n;
	const char *legend;          /* the keys, packed (keyhints_legend) */
} codepage;

/* The whole page, ground and all, at rest; `now` is its clock */
void codepage_draw(app *a, const codepage *p, unsigned now);

/* ---- the pages of a code and three steps, and their flow's others ---- */

/* The page's top (page_top), and its frame with one edge for the whole page:
 * what stands under Zyper begins where he does, and ends as far from the right */
ds_page_frame codepage_top(app *a, float smile);

/* The heading and its line, which waits with the dots or does not */
void codepage_head(SDL_Renderer *r, const ds_page_frame *pf, const char *title, const char *sub, codepage_state st,
                   unsigned now);

/* The code's tile at the page's left, from the body's top; its side. `url` ""
 * before there is a code: its tile, as large as most of them. `open` for a code
 * that is anybody's; any
 * other is hidden from a recording and from who watches. */
int codepage_code(SDL_Renderer *r, const ds_page_frame *pf, const char *url, bool open);
/* Where what stands beside a tile of `side` begins */
int codepage_beside(const ds_page_frame *pf, int side);

/* A PIN, a key a digit, from (x, y): **raised** in an **edge** frame, the digit
 * in **title** **text**, as the browser's four boxes take it (its size, and
 * the places of the page: src/hotfit.h) */
void codepage_pin(SDL_Renderer *r, int x, int y, const char *pin);
int codepage_pin_w(const char *pin);

/* The page "What You Need" (DESIGN.md 11.98), for whatever needs something of
 * the player's own first: a code at the left and three steps beside it, and
 * where the line under the code goes; and that line, `warn` in the warning's
 * color */
int  need_steps_draw(SDL_Renderer *r, const ds_page_frame *pf, const char *url, bool open, char text[3][160]);
void need_line_draw(SDL_Renderer *r, const ds_page_frame *pf, const char *line, int cy, bool warn);

#endif
