/* SPDX-License-Identifier: GPL-3.0-only */
/* MP4's video pages (DESIGN.md 11.93): a show's page.
 *
 * A show was one card for each of its seasons, and a season a list of files.
 * Now it is one card, and its page has every season: a tab each, turned with
 * L1 and R1 as MENU's are, the season's episodes by number and title, and
 * beside them the focused one's picture and what is known of it. It opens on
 * the episode to watch, so A, A plays it.
 *
 * The queue is the whole show (src/mp4lib.h): a season's last episode is
 * followed by the next one's first.
 *
 * A page is src/mpage.h's; its keys are said there. */
#include "video_screen.h"

#include "app.h"
#include "ds/layout.h"
#include "ds/tabs.h"
#include "home.h"
#include "i18n.h"
#include "levels.h"
#include "mp4_screen.h"
#include "mp4c.h"
#include "mp4thumb.h"
#include "mpage.h"
#include "nowplaying_screen.h"
#include "panel.h"
#include "theme.h"
#include "ui.h"
#include "zyperdraw.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A pane's picture, pixels across */
#define PANE_PX 512

/* A panel as tall as it takes at 16:9 */
static int wide_h(int w) { return w * 9 / 16; }

/* What an episode is called on its show's page: its title, or Episode 3 */
static void episode_name(const ml_track *t, char *out, size_t n)
{
	if (t->titled || t->episode < 0) snprintf(out, n, "%s", t->name);
	else snprintf(out, n, T(S_MP4_EPISODE_N), t->episode);
}

static void season_name(int season, char *out, size_t n)
{
	if (season > 0) snprintf(out, n, T(S_MP4_SEASON_N), season);
	else snprintf(out, n, "%s", T(S_MP4_SPECIALS));
}

/* The place of `track` in album `al`, or -1 */
static int place_of(int al, const char *track)
{
	const ml_album *b = &g_mp4.albums[al];
	int i;

	for (i = 0; track && i < b->n; i++)
		if (!strcmp(g_mp4.tracks[b->first + i].path, track)) return i;
	return -1;
}

bool video_title(const char *track, char *out, size_t n)
{
	int al = ml_album_of(&g_mp4, track), i;
	const ml_track *t;
	size_t k = 0;

	if (al < 0 || g_mp4.albums[al].kind != ML_VIDEOS || (i = place_of(al, track)) < 0) return false;
	t = &g_mp4.tracks[g_mp4.albums[al].first + i];
	if (g_mp4.albums[al].show && t->episode >= 0) {
		/* As every player writes it, in every language */
		if (t->season > 0) k = (size_t)snprintf(out, n, "S%d E%d", t->season, t->episode);
		else k = (size_t)snprintf(out, n, T(S_MP4_EPISODE_N), t->episode);
		if (t->titled && k < n) snprintf(out + k, n - k, " \xc2\xb7 %s", t->name);
	} else {
		snprintf(out, n, "%s", t->name);
	}
	return true;
}

/* Album `al`'s videos as the queue, from its `i`th; then the player. The one
 * that plays already is only opened. */
static mp4_exit play_from(app *a, int al, int i)
{
	const ml_album *b = &g_mp4.albums[al];
	const char *track = g_mp4.tracks[b->first + i].path;

	if (!mpage_loaded() || strcmp(mp4c_path(), track)) {
		const char **paths = calloc((size_t)b->n, sizeof *paths);
		int k;

		if (!paths) return MP4_BACK;
		for (k = 0; k < b->n; k++) paths[k] = g_mp4.tracks[b->first + k].path;
		mp4_play_videos(paths, b->n, i, "", b->name);
		free(paths);
	}
	return mp4_now_screen(a);
}

/* ---- a show ----------------------------------------------------------------- */

#define SEASONS 64

typedef struct {
	int     al;
	int     season, first, n;     /* the tab's: its number, its episodes in the album */
	ds_tabs tabs;
	char    tab[SEASONS][32];
	char    name[160], no[16];
} show_ctx;

static show_ctx *g_show;          /* the page whose tabs are drawn (ds_tabs.name) */

static const char *tab_name(int i) { return g_show->tab[i]; }

static const ml_track *episode_at(const show_ctx *c, int i)
{
	return &g_mp4.tracks[g_mp4.albums[c->al].first + c->first + i];
}

/* The tab at `k`, the cursor on the album's `at`th episode where that is in
 * it, else on its first */
static void show_tab(mpage *p, int k, int at)
{
	show_ctx *c = p->ctx;

	c->tabs.at = k;
	ml_season(&g_mp4, c->al, k, &c->season, &c->first, &c->n);
	p->cursor = at >= c->first && at < c->first + c->n ? at - c->first : 0;
}

static int tab_of(int al, int at)
{
	int k, first, n;

	for (k = 0; ml_season(&g_mp4, al, k, NULL, &first, &n); k++)
		if (at < first + n) return k;
	return 0;
}

/* The episode to watch: the one that plays or is paused, else the first */
static int show_next(int al)
{
	int at = mpage_loaded() ? place_of(al, mp4c_path()) : -1;

	return at >= 0 ? at : 0;
}

static int show_count(mpage *p) { return ((show_ctx *)p->ctx)->n; }

static const char *show_name_of(void *ctx, int i)
{
	show_ctx *c = ctx;

	episode_name(episode_at(c, i), c->name, sizeof c->name);
	return c->name;
}

static int show_mark_of(void *ctx, int i)
{
	return mpage_loaded() && !strcmp(mp4c_path(), episode_at(ctx, i)->path) ? UI_GLYPH_PLAY : -1;
}

/* An episode's number at the end of its box; none for a file that has none */
static void show_lead(void *ctx, SDL_Renderer *r, int i, SDL_Rect box, bool focus, SDL_Color ink)
{
	show_ctx *c = ctx;
	TTF_Font *f = page_font(PAGE_CHROME);

	(void)focus;
	if (episode_at(c, i)->episode < 0) return;
	snprintf(c->no, sizeof c->no, "%d", episode_at(c, i)->episode);
	ink.a = (Uint8)(ink.a * 2 / 3);
	ui_text_tabular(r, f, c->no, box.x + DS_LOOK_LIST_NUM, ui_cap_y(f, box.y + box.h / 2), 1, ink);
}

static void show_layout(mpage *p, const shelf_frame *sf, const gl_boxes *b)
{
	p->col = (SDL_Rect){ sf->sys.x, b->list.y, sf->sys.w - DS_VIDEO_PANE - DS_SECTION - DS_ROWS_PLATE_OUT, 0 };
	p->rows = b->media.h / p->row_h;
}

/* A line under the pane's picture, sliding where it is longer than the pane */
static void pane_line(SDL_Renderer *r, TTF_Font *f, const char *s, const SDL_Rect *pic, int cy, SDL_Color ink,
                      int key, uint32_t *wait)
{
	int over = ui_text_width(f, s) - pic->w;

	if (over > 0) {
		unsigned phase = mq_phase(MQ_HEAD, key, (int)strlen(s)), next = ui_pingpong_wait(over, phase);

		ui_text_marquee(r, f, s, pic->x, ui_cap_y(f, cy), pic->w, phase, ink);
		if (next < *wait) *wait = next;
	} else {
		ui_text(r, f, s, pic->x, ui_cap_y(f, cy), -1, ink);
	}
}

/* A video's picture in `pic`, or the film's mark on the box's ground while it
 * has none */
static void picture(app *a, SDL_Texture *t, SDL_Rect pic)
{
	if (t) { SDL_RenderCopy(a->r, t, NULL, &pic); return; }
	ui_round_rect(a->r, &pic, DS_RELATED, ui_col(theme()->raised, 255));
	ui_glyph_draw(a->r, UI_GLYPH_FILM, pic.x + pic.w / 2, pic.y + pic.h / 2, DS_ROWS_THUMB, UI_TEXT_DIM);
}

/* The focused episode: its picture, its title, which one it is, and A's word */
static void show_side(app *a, mpage *p, const shelf_frame *sf, const gl_boxes *b, uint32_t *wait)
{
	show_ctx *c = p->ctx;
	const ml_track *t = episode_at(c, p->cursor);
	TTF_Font *meta = page_font(PAGE_META), *chrome = page_font(PAGE_CHROME);
	SDL_Rect pic = { sf->sys.x + sf->sys.w - DS_VIDEO_PANE, b->list.y, DS_VIDEO_PANE, wide_h(DS_VIDEO_PANE) };
	char name[160], say[80];
	int y = pic.y + pic.h + DS_RELATED;

	if (p->n <= 0) return;
	ui_lift(a->r, &pic, ZYPEROS_ACCENT, UI_LIFT_FOCUS_SMALL);
	picture(a, mp4thumb_video(a, g_mp4.albums[c->al].first + c->first + p->cursor, PANE_PX), pic);
	episode_name(t, name, sizeof name);
	pane_line(a->r, meta, name, &pic, y + DS_LINE_META / 2, UI_TEXT, c->first + p->cursor, wait);
	y += DS_LINE_META;
	/* Its number, where the line over it is its title */
	if (t->episode >= 0 && t->titled) {
		snprintf(say, sizeof say, T(S_MP4_EPISODE_N), t->episode);
		ui_text(a->r, chrome, say, pic.x, ui_cap_y(chrome, y + DS_LINE_CHROME / 2), -1, UI_TEXT_SOFT);
	}
	page_hint_fade(a->r, "A", T(S_MP4_HINT_PLAY), pic.x, b->media.y + b->media.h - DS_LINE_LABEL / 2, true, false, 255);
}

static int show_hints(mpage *p, key_hint *h)
{
	(void)p;
	h[0] = (key_hint){ "B", T(S_CONTROLS_BACK) };
	h[1] = (key_hint){ "MENU", T(S_HOME_SETTINGS) };
	return 2;
}

static bool show_turn(mpage *p, int dir)
{
	show_ctx *c = p->ctx;

	if (!ds_tabs_turn(&c->tabs, dir, plat_now_ms())) return false;
	show_tab(p, c->tabs.at, show_next(c->al));
	return true;
}

/* The page on the episode that plays: a season may have ended under the player */
static void show_follow(mpage *p)
{
	show_ctx *c = p->ctx;
	int at = show_next(c->al);

	c->tabs.t0 = 0;
	show_tab(p, tab_of(c->al, at), at);
	p->m.set = false;
}

static bool show_accept(app *a, mpage *p, mp4_exit *how)
{
	show_ctx *c = p->ctx;

	if (mpage_after(a, play_from(a, c->al, c->first + p->cursor), how)) return true;
	if (mpage_loaded() && place_of(c->al, mp4c_path()) >= 0) show_follow(p);
	return false;
}

mp4_exit video_show_page(app *a, int al, bool now)
{
	show_ctx c = { .al = al, .tabs = { .ends = true, .name = tab_name } };
	show_ctx *const was = g_show;
	mpage p = {
		.ctx = &c, .count = show_count, .name_of = show_name_of, .mark_of = show_mark_of, .lead = show_lead,
		.layout = show_layout, .side = show_side, .hints = show_hints, .accept = show_accept,
		.row_h = DS_LIST_ROW, .lead_w = DS_LOOK_LIST_NUM + DS_ROWS_LEAD_GAP,
	};
	mp4_exit how;
	int k, season, at;

	if (al < 0 || al >= g_mp4.nalbums || !g_mp4.albums[al].show || g_mp4.albums[al].n <= 0) return MP4_BACK;
	if (now && mpage_after(a, mp4_now_screen(a), &how)) return how;
	for (k = 0; k < SEASONS && ml_season(&g_mp4, al, k, &season, NULL, NULL); k++)
		season_name(season, c.tab[k], sizeof c.tab[k]);
	c.tabs.count = k;
	g_show = &c;
	if (k > 1) {
		p.tabs = &c.tabs;
		p.turn = show_turn;
		p.title = g_mp4.albums[al].name;
	}
	snprintf(p.heading, sizeof p.heading, "MP4 / %s / %s", T(S_SYSMENU_MP4_VIDEOS), g_mp4.albums[al].name);
	at = show_next(al);
	/* A shot's row counts through every season */
	if (g_mpage_shot >= 0) at = g_mpage_shot < g_mp4.albums[al].n ? g_mpage_shot : 0;
	show_tab(&p, tab_of(al, at), at);
	if (g_mpage_shot >= 0) g_mpage_shot = p.cursor;
	how = mpage_run(a, &p);
	g_show = was;
	return how;
}

/* ---- shots (--music video-PAGE [N [ROW]], tools/i18n-shots.py) ------------------------ */

void video_shot(app *a, const char *page, int arg, int row)
{
	int i;

	g_mpage_shot = row;
	/* A show by its number among the shows, whatever else is on the card */
	if (!strcmp(page, "show"))
		for (i = 0; i < g_mp4.nalbums; i++)
			if (g_mp4.albums[i].show && arg-- == 0) { video_show_page(a, i, false); break; }
	g_mpage_shot = -1;
}
