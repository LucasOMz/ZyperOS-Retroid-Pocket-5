/* SPDX-License-Identifier: GPL-3.0-only */
/* MP4's video pages (DESIGN.md 11.93): the Videos page, its lists and a
 * show's page.
 *
 * The Videos page is to Videos/ what the Library is to the music: Continue
 * Watching, Shows, Films and Recently Added, each with what it holds shown
 * beside it, and each a list with a picture a row.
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
#include "hometoast.h"
#include "i18n.h"
#include "levels.h"
#include "mp4_screen.h"
#include "mp4c.h"
#include "mp4idx.h"
#include "mp4thumb.h"
#include "mpage.h"
#include "nowplaying_screen.h"
#include "keyboard.h"
#include "panel.h"
#include "private.h"
#include "search.h"
#include "theme.h"
#include "ui.h"
#include "video_player.h"
#include "vidstate.h"
#include "vidsubs.h"
#include "zyperdraw.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A pane's picture, pixels across */
#define PANE_PX 512
/* A row's, on any panel */
#define THUMB_PX 160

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

/* Which episode of its show, as the player says it: S1 E3 */
static void episode_tag(const ml_track *t, char *out, size_t n)
{
	out[0] = '\0';
	if (t->episode < 0) return;
	if (t->season > 0) snprintf(out, n, "S%d E%d", t->season, t->episode);
	else snprintf(out, n, T(S_MP4_EPISODE_N), t->episode);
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

/* The films (albums) of the list that is open, in its order: into `al`, how
 * many. 0 with none open. */
static int list_films(int *al);

void video_films(const int *al, int n, int film)
{
	const char **paths = calloc((size_t)n + 1, sizeof *paths);
	int i, k = 0, start = -1;

	if (!paths) return;
	for (i = 0; i < n; i++) {
		if (al[i] < 0 || al[i] >= g_mp4.nalbums || !g_mp4.albums[al[i]].solo) continue;
		if (al[i] == film) start = k;
		paths[k++] = g_mp4.tracks[g_mp4.albums[al[i]].first].path;
	}
	/* In none of them it is a list of itself */
	if (start < 0) { start = 0; k = 1; paths[0] = g_mp4.tracks[g_mp4.albums[film].first].path; }
	mp4_play_films(paths, k, start);
	free(paths);
}

/* Album `al`'s videos as the queue, from its `i`th; a film with the others of
 * the list it is in */
static void queue_from(int al, int i)
{
	const ml_album *b = &g_mp4.albums[al];
	const char **paths;
	int k;

	if (b->solo) {
		int *films = calloc((size_t)g_mp4.nalbums + (size_t)g_mp4.ntracks + 1, sizeof *films);

		if (films) video_films(films, list_films(films), al);
		free(films);
		return;
	}
	if (!(paths = calloc((size_t)b->n, sizeof *paths))) return;
	for (k = 0; k < b->n; k++) paths[k] = g_mp4.tracks[b->first + k].path;
	mp4_play_videos(paths, b->n, i, "", b->name);
	free(paths);
}

/* ...and then the player. The one that plays already is only opened. */
static mp4_exit play_from(app *a, int al, int i)
{
	if (!mpage_loaded() || strcmp(mp4c_path(), g_mp4.tracks[g_mp4.albums[al].first + i].path)) queue_from(al, i);
	return mp4_now_screen(a);
}

void video_play(int track)
{
	const int al = track >= 0 && track < g_mp4.ntracks ? ml_album_of(&g_mp4, g_mp4.tracks[track].path) : -1;

	if (al >= 0) queue_from(al, track - g_mp4.albums[al].first);
}

/* ---- what is said of a video ------------------------------------------------ */

static int track_of(int al, int ep) { return g_mp4.albums[al].first + ep; }

static const vw_state *state_of(int track)
{
	const vw_state *all = vidstate_all();

	return all ? &all[track] : NULL;
}

/* How long the video plays, in ms; 0 while the index has not read it */
static int length_of(int track)
{
	const mi_video *v = mp4idx_video(g_mp4.tracks[track].path);

	return v ? v->ms : 0;
}

/* At a row's end: what is left of one that is started, that it is too big to
 * play well here, or how long it is; nothing for a watched one, whose tick
 * says it. Returns the tone (ds_rows). */
static int status_in(int track, str_id left, char *out, size_t n)
{
	const vw_state *w = state_of(track);
	const int ms = length_of(track);
	char len[48];

	out[0] = '\0';
	if (w && w->at > 0) {
		mpage_length(ms - (int)(w->at * 1000), len, sizeof len);
		/* No length known yet: where it is */
		if (len[0]) snprintf(out, n, T(left), len);
		else mmss(out, n, w->at);
		return DS_ROWS_LIVE;
	}
	if (w && w->watched) return DS_ROWS_DIM;
	if (vidstate_too_big(track)) {
		snprintf(out, n, "%s", T(S_MP4_VID_BIG));
		return DS_ROWS_WARN;
	}
	mpage_length(ms, out, n);
	return DS_ROWS_DIM;
}

static int status(int track, char *out, size_t n) { return status_in(track, S_MP4_LEFT, out, n); }

static bool watched(int track)
{
	const vw_state *w = state_of(track);

	return w && w->watched && w->at <= 0;
}

/* What Y makes of it */
static const char *mark_word(int track)
{
	return T(watched(track) ? S_MP4_SAID_UNWATCHED : S_MP4_WATCHED);
}

static int row_mark(int track)
{
	if (mpage_loaded() && !strcmp(mp4c_path(), g_mp4.tracks[track].path)) return UI_GLYPH_PLAY;
	return watched(track) ? UI_GLYPH_CHECK : -1;
}

/* A's word on a video */
static const char *play_word(int track)
{
	const vw_state *w = state_of(track);

	return T(w && w->at > 0 ? S_MP4_HINT_CONTINUE : S_MP4_HINT_PLAY);
}

/* What a press did to a video, or what its end says: heard already as the
 * press's own sound */
static void say(bool done, const char *text)
{
	hometoast_say(TOASTART_TV, done ? TOAST_DONE : TOAST_PLAIN, text, true);
}

/* Y: watched, or not any more */
static void flip_watched(int track)
{
	const bool now = !watched(track);

	vidstate_mark(track, 1, now);
	say(now, T(now ? S_MP4_WATCHED : S_MP4_SAID_UNWATCHED));
}

int video_index(const char *track)
{
	const int al = track ? ml_album_of(&g_mp4, track) : -1;
	const int i = al >= 0 && g_mp4.albums[al].kind == ML_VIDEOS ? place_of(al, track) : -1;

	return i < 0 ? -1 : track_of(al, i);
}

bool video_is_episode(const char *track)
{
	return video_index(track) >= 0 && g_mp4.albums[ml_album_of(&g_mp4, track)].show;
}

bool video_season_of(const char *track, char *out, size_t n)
{
	int al, k, season, first, count;

	if (!video_is_episode(track)) return false;
	al = ml_album_of(&g_mp4, track);
	for (k = 0; ml_season(&g_mp4, al, k, &season, &first, &count); k++)
		if (place_of(al, track) < first + count) { season_name(season, out, n); return k > 0 || season > 0; }
	return false;
}

int video_season_tracks(const char *track, int *first, char *name, size_t n)
{
	int al, k, season, count;

	if (!video_is_episode(track)) return 0;
	al = ml_album_of(&g_mp4, track);
	for (k = 0; ml_season(&g_mp4, al, k, &season, first, &count); k++)
		if (place_of(al, track) < *first + count) {
			season_name(season, name, n);
			*first = track_of(al, *first);
			return count;
		}
	return 0;
}

void video_row_words(int track, char *name, size_t n, char *end, size_t en)
{
	const ml_track *t = &g_mp4.tracks[track];

	if (t->episode >= 0 && t->titled) snprintf(name, n, "%d \xc2\xb7 %s", t->episode, t->name);
	else episode_name(t, name, n);
	status_in(track, S_MP4_EP_LEFT, end, en);
	if (watched(track)) end[0] = '\0';
}

void video_next_name(const char *track, const char *now, char *out, size_t n)
{
	const int i = video_index(track);
	char was[48] = "", is[48] = "";
	const ml_track *t;
	size_t k = 0;

	out[0] = '\0';
	if (i < 0) return;
	t = &g_mp4.tracks[i];
	video_season_of(now, was, sizeof was);
	if (video_season_of(track, is, sizeof is) && strcmp(is, was))
		k = (size_t)snprintf(out, n, "%s \xc2\xb7 ", is);
	if (k >= n) return;
	if (t->episode >= 0 && t->titled) snprintf(out + k, n - k, "%d \xc2\xb7 %s", t->episode, t->name);
	else episode_name(t, out + k, n - k);
}

void video_about(int track, video_words *w)
{
	const ml_track *t = &g_mp4.tracks[track];
	const ml_album *al = &g_mp4.albums[ml_album_of(&g_mp4, t->path)];
	char tag[48] = "";

	if (al->show) {
		episode_name(t, w->title, sizeof w->title);
		episode_tag(t, tag, sizeof tag);
		snprintf(w->by, sizeof w->by, "%s%s%s", al->name, tag[0] ? " \xc2\xb7 " : "", tag);
	} else {
		snprintf(w->title, sizeof w->title, "%s", al->name);
		w->by[0] = '\0';
		if (al->year) snprintf(w->by, sizeof w->by, "%d", al->year);
	}
	if (watched(track)) snprintf(w->facts, sizeof w->facts, "%s", T(S_MP4_WATCHED));
	else status(track, w->facts, sizeof w->facts);
}

void video_about_head(ds_bottom_menu *m, const video_words *w)
{
	m->title = w->title;
	m->nlines = 0;
	if (w->by[0]) m->line[m->nlines++] = w->by;
	if (w->facts[0]) m->line[m->nlines++] = w->facts;
}

void video_end_words(const char *track, char *out, size_t n)
{
	const int i = video_index(track), al = i < 0 ? -1 : ml_album_of(&g_mp4, track);
	char name[160];
	int next;

	if (al < 0 || !g_mp4.albums[al].show) { snprintf(out, n, "%s", T(S_MP4_VID_FINISHED)); return; }
	next = vidstate_of(al) ? vw_next(vidstate_of(al), g_mp4.albums[al].n) : -1;
	if (next < 0) { snprintf(out, n, T(S_MP4_SAID_FINISHED), g_mp4.albums[al].name); return; }
	video_next_name(g_mp4.tracks[track_of(al, next)].path, track, name, sizeof name);
	snprintf(out, n, T(S_MP4_NEXT), name);
}

/* ---- a video's Details ------------------------------------------------------- */

typedef enum { MORE_START, MORE_MARK, MORE_SEASON, MORE_ROWS } more_row;

/* Its words are copies: the library can be read again while they are up */
typedef struct {
	more_row      row[MORE_ROWS];
	ds_bottom_row out[MORE_ROWS];
	video_words   words;
} more_ctx;

/* Which season episode `ep` of album `al` is in: its first episode and how
 * many it has */
static bool season_of(int al, int ep, int *season, int *first, int *n)
{
	int k;

	for (k = 0; ml_season(&g_mp4, al, k, season, first, n); k++)
		if (ep < *first + *n) return true;
	return false;
}

/* The video from its start: the one that plays goes back to it */
static mp4_exit play_from_start(app *a, int al, int ep)
{
	const char *track = g_mp4.tracks[track_of(al, ep)].path;

	vidstate_place(track, "");
	if (mpage_loaded() && !strcmp(mp4c_path(), track)) {
		mp4c_seek_by(-mp4c_now()->at);
		if (!mp4c_playing()) mp4c_toggle();
	}
	return play_from(a, al, ep);
}

/* The rows Details have for the video, and what they are of */
static void more_fill(more_ctx *c, bottom_run *b, int al, int ep)
{
	const int track = track_of(al, ep);
	const vw_state *w = state_of(track);
	int n = 0;

	if (w && w->at > 0) {
		c->row[n] = MORE_START;
		c->out[n++] = (ds_bottom_row){ .word = T(S_MP4_MORE_START) };
	}
	c->row[n] = MORE_MARK;
	c->out[n++] = (ds_bottom_row){ .word = T(watched(track) ? S_MP4_MORE_UNWATCHED : S_MP4_MORE_WATCHED) };
	if (g_mp4.albums[al].show) {
		c->row[n] = MORE_SEASON;
		c->out[n++] = (ds_bottom_row){ .word = T(S_MP4_MORE_SEASON) };
	}
	b->m.row = c->out;
	b->m.nrows = n;
	video_about(track, &c->words);
	video_about_head(&b->m, &c->words);
}

/* X on a video of a page: true to leave the page, `how` said */
static bool more_run(app *a, mpage *p, int al, int ep, mp4_exit *how)
{
	more_ctx c;
	bottom_run b = { .under = mpage_under, .under_ctx = p };
	const unsigned gen = g_mp4_gen;
	const int track = track_of(al, ep);
	int season, first, n, picked;
	char name[32], said[96];

	more_fill(&c, &b, al, ep);
	picked = bottom_menu_run(a, &b, true);
	if (picked == BOTTOM_GONE || !a->running || g_mp4_gone) { *how = MP4_CLOSE; return true; }
	if (gen != g_mp4_gen) { *how = MP4_REBUILT; return true; }
	if (picked < 0) return false;
	switch (c.row[picked]) {
	case MORE_START: return mpage_after(a, play_from_start(a, al, ep), how);
	case MORE_MARK:  flip_watched(track); break;
	case MORE_SEASON:
		if (!season_of(al, ep, &season, &first, &n)) break;
		vidstate_mark(track_of(al, first), n, true);
		season_name(season, name, sizeof name);
		snprintf(said, sizeof said, T(S_MP4_SAID_SEASON), name);
		say(true, said);
		break;
	default: break;
	}
	return false;
}

/* ---- a panel's picture and its lines ------------------------------------------ */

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

/* A picture in `pic`, or the mark `g` on the box's ground while there is none */
static void picture(app *a, SDL_Texture *t, SDL_Rect pic, ui_glyph g)
{
	if (t) { SDL_RenderCopy(a->r, t, NULL, &pic); return; }
	ui_round_rect(a->r, &pic, DS_RELATED, ui_col(theme()->raised, 255));
	ui_glyph_draw(a->r, g, pic.x + pic.w / 2, pic.y + pic.h / 2, pic.h > 2 * DS_ROWS_THUMB ? DS_ROWS_THUMB : DS_HINT_GLYPH,
	              UI_TEXT_DIM);
}

/* The pane's lines, and A's word on the last row's line */
static void pane_words(app *a, const SDL_Rect *pic, const gl_boxes *b, const char *name, const char *line,
                       int mark, const char *dim, const char *word, int key, uint32_t *wait)
{
	TTF_Font *meta = page_font(PAGE_META), *chrome = page_font(PAGE_CHROME);
	int y = pic->y + pic->h + DS_RELATED;

	pane_line(a->r, meta, name, pic, y + DS_LINE_META / 2, UI_TEXT, key, wait);
	y += DS_LINE_META;
	if (line && line[0]) {
		pane_line(a->r, chrome, line, pic, y + DS_LINE_CHROME / 2, UI_TEXT_SOFT, key, wait);
		y += DS_LINE_CHROME;
	}
	if (dim && dim[0]) {
		SDL_Rect at = *pic;

		if (mark >= 0) {
			ui_glyph_draw(a->r, (ui_glyph)mark, at.x + DS_LINE_CHROME / 2, y + DS_LINE_CHROME / 2, DS_LINE_CHROME, UI_TEXT_DIM);
			at.x += DS_LINE_CHROME + DS_GRID;
			at.w -= DS_LINE_CHROME + DS_GRID;
		}
		pane_line(a->r, chrome, dim, &at, y + DS_LINE_CHROME / 2, UI_TEXT_DIM, key, wait);
	}
	if (word)
		page_hint_fade(a->r, "A", word, pic->x, b->media.y + b->media.h - DS_LINE_LABEL / 2, true, false, 255);
}

/* ---- a show ----------------------------------------------------------------- */

typedef struct {
	int     al;
	int     season, first, n;     /* the tab's: its number, its episodes in the album */
	ds_tabs tabs;
	char  (*tab)[32];             /* the seasons' names, as many as it has */
	char    name[160], no[16], end[64];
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

/* The episode to watch: the one that plays or is paused, else the show's next
 * (vw_next), the first of one that is finished */
static int show_next(int al)
{
	const vw_state *w = vidstate_of(al);
	int at = mpage_loaded() ? place_of(al, mp4c_path()) : -1;

	if (at < 0 && w) at = vw_next(w, g_mp4.albums[al].n);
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
	show_ctx *c = ctx;

	return row_mark(track_of(c->al, c->first + i));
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
	/* Under tabs the list stands lower by its own up mark, which would
	 * touch the focused tab's line */
	p->col = (SDL_Rect){ sf->sys.x, b->list.y + (p->tabs ? DS_MORE_H : 0),
	                     sf->sys.w - DS_VIDEO_PANE - DS_SECTION - DS_ROWS_PLATE_OUT, 0 };
	p->rows = (b->media.h - (p->tabs ? DS_MORE_H : 0)) / p->row_h;
}

/* The focused episode: its picture, its title, which one it is and what is
 * left of it, and A's word */
static void show_side(app *a, mpage *p, const shelf_frame *sf, const gl_boxes *b, uint32_t *wait)
{
	show_ctx *c = p->ctx;
	const ml_track *t = episode_at(c, p->cursor);
	const int track = track_of(c->al, c->first + p->cursor);
	SDL_Rect pic = { sf->sys.x + sf->sys.w - DS_VIDEO_PANE, p->col.y, DS_VIDEO_PANE, wide_h(DS_VIDEO_PANE) };
	char name[160], say[160] = "", end[64], subs[160];

	if (p->n <= 0) return;
	ui_lift(a->r, &pic, ZYPEROS_ACCENT, UI_LIFT_FOCUS_SMALL);
	picture(a, mp4thumb_video(a, track, PANE_PX), pic, UI_GLYPH_FILM);
	episode_name(t, name, sizeof name);
	status(track, end, sizeof end);
	if (watched(track)) snprintf(end, sizeof end, "%s", T(S_MP4_WATCHED));
	/* Its number, where the line over it is its title */
	if (t->episode >= 0 && t->titled) snprintf(say, sizeof say, T(S_MP4_EPISODE_N), t->episode);
	if (say[0] && end[0]) snprintf(say + strlen(say), sizeof say - strlen(say), " \xc2\xb7 ");
	snprintf(say + strlen(say), sizeof say - strlen(say), "%s", end);
	vidsubs_of(g_mp4.tracks[track].path, subs, sizeof subs);
	pane_words(a, &pic, b, name, say, UI_GLYPH_CAPTIONS, subs, play_word(track), c->first + p->cursor, wait);
}

static int show_hints(mpage *p, key_hint *h)
{
	const show_ctx *c = p->ctx;

	h[0] = (key_hint){ "B", T(S_CONTROLS_BACK) };
	h[1] = (key_hint){ "X", T(S_GAMES_DETAILS) };
	h[2] = (key_hint){ "Y", mark_word(track_of(c->al, c->first + p->cursor)) };
	return 3;
}

static bool show_x(app *a, mpage *p, mp4_exit *how)
{
	show_ctx *c = p->ctx;

	return p->n > 0 && more_run(a, p, c->al, c->first + p->cursor, how);
}

static void show_y(app *a, mpage *p)
{
	show_ctx *c = p->ctx;

	(void)a;
	if (p->n > 0) flip_watched(track_of(c->al, c->first + p->cursor));
}

static const char *show_end_of(void *ctx, int i)
{
	show_ctx *c = ctx;

	status(track_of(c->al, c->first + i), c->end, sizeof c->end);
	return c->end;
}

static int show_tone_of(void *ctx, int i)
{
	show_ctx *c = ctx;
	char end[64];

	return status(track_of(c->al, c->first + i), end, sizeof end);
}

static bool show_done_of(void *ctx, int i)
{
	show_ctx *c = ctx;

	return watched(track_of(c->al, c->first + i));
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
	const unsigned gen = g_mp4_gen;
	const vw_state *w;

	if (mpage_after(a, play_from(a, c->al, c->first + p->cursor), how)) return true;
	/* Read again under the player: this show may be another's number now */
	if (gen != g_mp4_gen) return false;
	/* A show played to its end stays on its last episode */
	w = vidstate_of(c->al);
	if ((mpage_loaded() && place_of(c->al, mp4c_path()) >= 0) || (w && vw_next(w, g_mp4.albums[c->al].n) >= 0))
		show_follow(p);
	return false;
}

mp4_exit video_show_page(app *a, int al, bool now)
{
	show_ctx c = { .al = al, .tabs = { .ends = true, .name = tab_name } };
	show_ctx *const was = g_show;
	mpage p = {
		.ctx = &c, .videos = true, .count = show_count, .name_of = show_name_of, .end_of = show_end_of, .mark_of = show_mark_of,
		.tone_of = show_tone_of, .done_of = show_done_of, .lead = show_lead, .x_key = show_x, .y_key = show_y,
		.layout = show_layout, .side = show_side, .hints = show_hints, .accept = show_accept,
		.row_h = DS_LIST_ROW, .lead_w = DS_LOOK_LIST_NUM + DS_ROWS_LEAD_GAP,
	};
	mp4_exit how;
	int k, season, at;

	if (al < 0 || al >= g_mp4.nalbums || !g_mp4.albums[al].show || g_mp4.albums[al].n <= 0) return MP4_BACK;
	mp4idx_open();
	if (now && mpage_after(a, mp4_now_screen(a), &how)) return how;
	if (!(c.tab = calloc((size_t)ml_seasons(&g_mp4, al) + 1, sizeof *c.tab))) return MP4_BACK;
	for (k = 0; ml_season(&g_mp4, al, k, &season, NULL, NULL); k++)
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
	free(c.tab);
	g_show = was;
	return how;
}

/* ---- the lists: Continue Watching, Shows, Films, Recently Added ----------------- */

typedef enum { VL_CONTINUE, VL_SHOWS, VL_FILMS, VL_ADDED, VL_SEARCH, VL_KINDS } list_kind;

static const str_id LIST_NAME[VL_KINDS] = { S_MP4_VID_CONTINUE, S_MP4_VID_SHOWS, S_MP4_VID_FILMS, S_MP4_VID_ADDED,
                                          S_MP4_SEARCH };

/* Recently Added's rows at most, as the music's */
#define ADDED_ROWS 50

typedef struct { int al, ep; } list_item;    /* a show as itself has ep -1 */

typedef struct {
	list_kind  kind;
	list_item *item;
	int        n;
	unsigned   lib, idx, seen;               /* what it was built from */
	char       name[200], end[256];
	const char *query;                       /* VL_SEARCH's: what was typed */
} list_ctx;

static const list_ctx *g_list;               /* the list that is open */

static int list_films(int *al)
{
	int i, n = 0;

	/* Of a library that is gone the numbers are others' */
	if (!g_list || !g_list->item || g_list->lib != (unsigned)g_mp4_gen) return 0;
	for (i = 0; i < g_list->n; i++)
		if (g_mp4.albums[g_list->item[i].al].solo) al[n++] = g_list->item[i].al;
	return n;
}

typedef struct { long long at; list_item it; } added_row;

static int by_added(const void *a, const void *b)
{
	const added_row *x = a, *y = b;

	if (x->at != y->at) return x->at > y->at ? -1 : 1;
	return x->it.al != y->it.al ? x->it.al - y->it.al : x->it.ep - y->it.ep;
}

static int fill_added(list_item *out)
{
	added_row *r = calloc((size_t)g_mp4.ntracks + 1, sizeof *r);
	int n = 0, i, k;

	if (!r) return 0;
	for (i = 0; i < g_mp4.nalbums; i++)
		for (k = 0; g_mp4.albums[i].kind == ML_VIDEOS && k < g_mp4.albums[i].n; k++) {
			const mi_video *v = mp4idx_video(g_mp4.tracks[track_of(i, k)].path);

			/* By the time each file has in the index; one it has not read
			 * yet is not here yet */
			if (v && v->mtime > 0) r[n++] = (added_row){ v->mtime, { i, k } };
		}
	qsort(r, (size_t)n, sizeof *r, by_added);
	if (n > ADDED_ROWS) n = ADDED_ROWS;
	for (i = 0; i < n; i++) out[i] = r[i].it;
	free(r);
	return n;
}

static int fill_continue(list_item *out)
{
	vw_row *r = calloc((size_t)g_mp4.nalbums + 1, sizeof *r);
	int n = 0, i;

	if (!r) return 0;
	for (i = 0; vidstate_all() && i < g_mp4.nalbums; i++)
		if (g_mp4.albums[i].kind == ML_VIDEOS &&
		    vw_continue(vidstate_of(i), g_mp4.albums[i].n, g_mp4.albums[i].show, i, &r[n]))
			n++;
	vw_sort(r, n);
	for (i = 0; i < n; i++) out[i] = (list_item){ r[i].item, r[i].episode };
	free(r);
	return n;
}

/* What `query` finds, best first (src/search.h): a show or a film by its
 * name, and an episode by its title, or by its show's name, its title and
 * which it is together ("night ferry tide", "night s1 e3") */
static int fill_found(const char *query, list_item *out)
{
	const int most = g_mp4.nalbums + g_mp4.ntracks;
	sr_item *item = calloc((size_t)most + 1, sizeof *item), *hit = calloc((size_t)most + 1, sizeof *hit);
	char (*title)[160] = calloc((size_t)most + 1, sizeof *title), (*words)[400] = calloc((size_t)most + 1, sizeof *words);
	int n = 0, found = 0, i, k;

	for (i = 0; query && item && hit && title && words && i < g_mp4.nalbums; i++) {
		const ml_album *al = &g_mp4.albums[i];

		if (al->kind != ML_VIDEOS) continue;
		item[n] = (sr_item){ al->name, al->name, i, al->show ? -1 : 0 };
		n++;
		for (k = 0; al->show && k < al->n; k++, n++) {
			char tag[48];

			episode_name(&g_mp4.tracks[al->first + k], title[n], sizeof title[n]);
			episode_tag(&g_mp4.tracks[al->first + k], tag, sizeof tag);
			snprintf(words[n], sizeof words[n], "%s %s %s", al->name, title[n], tag);
			item[n] = (sr_item){ title[n], words[n], i, k };
		}
	}
	if (n > 0) found = sr_search(query, item, n, hit, n);
	if (found > n) found = n;
	for (i = 0; i < found; i++) out[i] = (list_item){ hit[i].shelf, hit[i].game };
	free(item);
	free(hit);
	free(title);
	free(words);
	return found;
}

/* The list built again where what it is from has changed */
static void list_fill(list_ctx *c)
{
	int i;

	if (c->item && c->lib == (unsigned)g_mp4_gen && c->idx == mp4idx_gen() && c->seen == vidstate_gen()) return;
	free(c->item);
	c->n = 0;
	c->lib = (unsigned)g_mp4_gen;
	c->idx = mp4idx_gen();
	c->seen = vidstate_gen();
	c->item = calloc((size_t)g_mp4.nalbums + (size_t)g_mp4.ntracks + 1, sizeof *c->item);
	if (!c->item) return;
	if (c->kind == VL_CONTINUE) c->n = fill_continue(c->item);
	else if (c->kind == VL_ADDED) c->n = fill_added(c->item);
	else if (c->kind == VL_SEARCH) c->n = fill_found(c->query, c->item);
	else
		for (i = 0; i < g_mp4.nalbums; i++)
			if (g_mp4.albums[i].kind == ML_VIDEOS && g_mp4.albums[i].show == (c->kind == VL_SHOWS))
				c->item[c->n++] = (list_item){ i, c->kind == VL_SHOWS ? -1 : 0 };
}

static int list_count(mpage *p)
{
	list_ctx *c = p->ctx;

	list_fill(c);
	return c->n;
}

static const char *list_name_of(void *ctx, int i)
{
	list_ctx *c = ctx;
	const list_item it = c->item[i];

	/* What was looked for is an episode's own title */
	if (c->kind == VL_SEARCH && it.ep >= 0 && g_mp4.albums[it.al].show) {
		episode_name(&g_mp4.tracks[track_of(it.al, it.ep)], c->name, sizeof c->name);
		return c->name;
	}
	return g_mp4.albums[it.al].name;
}

static const char *list_end_of(void *ctx, int i)
{
	list_ctx *c = ctx;
	const list_item it = c->item[i];
	const ml_album *al = &g_mp4.albums[it.al];
	char tag[48] = "", st[64];

	if (it.ep < 0) {
		const vw_state *w = vidstate_of(it.al);
		const int seen = w ? vw_watched(w, al->n) : 0;

		if (seen) snprintf(c->end, sizeof c->end, "%d / %d", seen, al->n);
		else snprintf(c->end, sizeof c->end, TN(S_MP4_N_EPISODES, al->n), al->n);
		return c->end;
	}
	if (c->kind == VL_SEARCH && al->show) {
		episode_tag(&g_mp4.tracks[track_of(it.al, it.ep)], tag, sizeof tag);
		snprintf(c->end, sizeof c->end, "%s%s%s", al->name, tag[0] ? " \xc2\xb7 " : "", tag);
		return c->end;
	}
	status(track_of(it.al, it.ep), st, sizeof st);
	if (al->show) episode_tag(&g_mp4.tracks[track_of(it.al, it.ep)], tag, sizeof tag);
	else if ((c->kind == VL_FILMS || c->kind == VL_SEARCH) && al->year) snprintf(tag, sizeof tag, "%d", al->year);
	snprintf(c->end, sizeof c->end, "%s%s%s", tag, tag[0] && st[0] ? " \xc2\xb7 " : "", st);
	return c->end;
}

static int list_tone_of(void *ctx, int i)
{
	list_ctx *c = ctx;
	char st[64];

	/* Which show it is of, at an episode found's end */
	if (c->kind == VL_SEARCH && g_mp4.albums[c->item[i].al].show) return DS_ROWS_DIM;
	return c->item[i].ep < 0 ? DS_ROWS_DIM : status(track_of(c->item[i].al, c->item[i].ep), st, sizeof st);
}

static int list_mark_of(void *ctx, int i)
{
	list_ctx *c = ctx;

	return c->item[i].ep < 0 ? -1 : row_mark(track_of(c->item[i].al, c->item[i].ep));
}

static bool list_done_of(void *ctx, int i)
{
	list_ctx *c = ctx;

	return c->item[i].ep >= 0 && watched(track_of(c->item[i].al, c->item[i].ep));
}

/* A show is seen by its own picture, or its next episode's; a video by its own */
static SDL_Texture *item_picture(app *a, list_item it, int px)
{
	SDL_Texture *t;

	if (it.ep >= 0 && g_mp4.albums[it.al].show) return mp4thumb_video(a, track_of(it.al, it.ep), px);
	t = mp4thumb_wide(a, it.al, px);
	return t ? t : mp4thumb_video(a, track_of(it.al, it.ep < 0 ? show_next(it.al) : it.ep), px);
}

static void list_lead(void *ctx, SDL_Renderer *r, int i, SDL_Rect box, bool focus, SDL_Color ink)
{
	list_ctx *c = ctx;
	const SDL_Rect pic = { box.x, box.y + (box.h - DS_ROWS_THUMB) / 2, DS_VIDEO_THUMB, DS_ROWS_THUMB };

	(void)r; (void)focus; (void)ink;
	picture(g_mpage_app, item_picture(g_mpage_app, c->item[i], THUMB_PX), pic, UI_GLYPH_FILM);
}

static int vl_hints(mpage *p, key_hint *h)
{
	list_ctx *c = p->ctx;
	int n = 0;

	if (p->n > 0) {
		const list_item it = c->item[p->cursor];

		h[n++] = (key_hint){ "A", it.ep < 0 ? T(S_GAMES_OPEN) : play_word(track_of(it.al, it.ep)) };
	}
	h[n++] = (key_hint){ "B", T(S_CONTROLS_BACK) };
	if (p->n > 0 && c->item[p->cursor].ep >= 0) {
		h[n++] = (key_hint){ "X", T(S_GAMES_DETAILS) };
		h[n++] = (key_hint){ "Y", mark_word(track_of(c->item[p->cursor].al, c->item[p->cursor].ep)) };
	}
	return n;
}

static bool list_accept(app *a, mpage *p, mp4_exit *how)
{
	list_ctx *c = p->ctx;
	const list_item it = c->item[p->cursor];
	const mp4_exit got = it.ep < 0 ? video_show_page(a, it.al, false) : play_from(a, it.al, it.ep);

	/* What played is the newest, at the list's top; in the others the cursor
	 * is on the film the player reached */
	if (c->kind == VL_CONTINUE) p->cursor = 0;
	else if (it.ep >= 0 && c->lib == (unsigned)g_mp4_gen) {
		const int now = video_index(mp4c_track(mp4c_now()->index));
		int i;

		for (i = 0; i < c->n; i++)
			if (c->item[i].ep >= 0 && track_of(c->item[i].al, c->item[i].ep) == now) p->cursor = i;
	}
	return mpage_after(a, got, how);
}

/* A show's row has no Details, and is not marked whole */
static bool list_keys_on(const mpage *p)
{
	const list_ctx *c = p->ctx;

	return c->item[p->cursor].ep >= 0;
}

static bool list_x(app *a, mpage *p, mp4_exit *how)
{
	list_ctx *c = p->ctx;

	return p->n > 0 && c->item[p->cursor].ep >= 0 && more_run(a, p, c->item[p->cursor].al, c->item[p->cursor].ep, how);
}

static void list_y(app *a, mpage *p)
{
	list_ctx *c = p->ctx;

	(void)a;
	if (p->n > 0 && c->item[p->cursor].ep >= 0) flip_watched(track_of(c->item[p->cursor].al, c->item[p->cursor].ep));
}

/* A list under the tabs of a page it is one of: lower, as a show's */
static void tabbed_wide(mpage *p, const shelf_frame *sf, const gl_boxes *b)
{
	mpage_wide(p, sf, b);
	p->col.y += DS_MORE_H;
	p->rows = (b->media.h - DS_MORE_H) / p->row_h;
}

static mp4_exit list_page(app *a, list_kind kind, const char *query, const video_tabs *tabs)
{
	list_ctx c = { .kind = kind, .query = query };
	const list_ctx *const was = g_list;
	mpage p = {
		.ctx = &c, .videos = true, .count = list_count, .name_of = list_name_of, .end_of = list_end_of, .mark_of = list_mark_of,
		.tone_of = list_tone_of, .done_of = list_done_of, .lead = list_lead, .layout = mpage_wide,
		.hints = vl_hints, .accept = list_accept, .x_key = list_x, .y_key = list_y, .keys_on = list_keys_on,
		.row_h = DS_LIST_ROW, .lead_w = DS_VIDEO_THUMB + DS_ROWS_LEAD_GAP,
	};
	mp4_exit how;

	/* By name where they are in its order */
	if (kind == VL_SHOWS || kind == VL_FILMS) p.letter_of = list_name_of;
	if (kind == VL_CONTINUE) {
		p.empty = T(S_MP4_VID_NONE);
		p.empty_why = T(S_MP4_VID_NONE_WHY);
	}
	snprintf(p.heading, sizeof p.heading, "MP4 / %s / %s", T(S_SYSMENU_MP4_VIDEOS), T(LIST_NAME[kind]));
	if (tabs) {
		p.tabs = tabs->tabs;
		p.turn = tabs->turn;
		p.title = private_name(query);
		p.layout = tabbed_wide;
	}
	if (g_mpage_shot >= 0) p.cursor = g_mpage_shot;
	g_list = &c;
	how = mpage_run(a, &p);
	g_list = was;
	free(c.item);
	return how;
}

/* ---- Search ------------------------------------------------------------------------- */

int video_found(const char *query)
{
	list_ctx c = { .kind = VL_SEARCH, .query = query };
	int n;

	list_fill(&c);
	n = c.n;
	free(c.item);
	return n;
}

mp4_exit video_found_page(app *a, const char *query, const video_tabs *tabs)
{
	g_mpage_app = a;
	return list_page(a, VL_SEARCH, query, tabs);
}

/* The keyboard, then what it found; B there is the keyboard again with the
 * words still in it, and B on that the Videos page, as the Library's */
static mp4_exit front_search(app *a)
{
	static char query[64];
	mp4_exit got = MP4_BACK;

	while (got == MP4_BACK && a->running && !want_quit && !g_mp4_gone) {
		const unsigned gen = g_mp4_gen;
		kb_result kr = keyboard_search(a, T(S_MP4_SEARCH), query, (int)sizeof query);

		if (kr == KB_POWER) { power_off(a); return MP4_CLOSE; }
		if (kr != KB_ACCEPT || !query[0]) break;
		if (g_mp4_gen != gen) return MP4_REBUILT;
		if (!video_found(query)) {
			char msg[192];

			uisound_play(DS_SOUND_DENY);
			snprintf(msg, sizeof msg, T(S_MP4_VID_SEARCH_NONE), private_name(query));
			result_message(a, T(S_MP4_SEARCH), msg);
			continue;
		}
		got = video_found_page(a, query, NULL);
	}
	return got;
}

/* ---- the Videos page ---------------------------------------------------------------- */

typedef struct {
	list_kind row[VL_KINDS];
	int       n;
	list_ctx  list[VL_KINDS];         /* what each row holds */
	char      end[24];
} front_ctx;

static int front_count(mpage *p)
{
	front_ctx *c = p->ctx;
	const list_kind at = c->n > 0 && p->cursor < c->n ? c->row[p->cursor] : VL_CONTINUE;
	int k;

	c->n = 0;
	for (k = 0; k < VL_KINDS; k++) {
		c->list[k].kind = (list_kind)k;
		list_fill(&c->list[k]);
		/* A kind the card has none of has no row; Continue Watching says
		 * what will be there */
		if (c->list[k].n > 0 || k == VL_CONTINUE || k == VL_SEARCH) c->row[c->n++] = (list_kind)k;
	}
	for (k = 0; k < c->n; k++)
		if (c->row[k] == at) p->cursor = k;
	return c->n;
}

static const char *front_name_of(void *ctx, int i) { return T(LIST_NAME[((front_ctx *)ctx)->row[i]]); }

static const char *front_end_of(void *ctx, int i)
{
	front_ctx *c = ctx;
	const list_kind k = c->row[i];

	c->end[0] = '\0';
	if (k != VL_ADDED && c->list[k].n > 0) snprintf(c->end, sizeof c->end, "%d", c->list[k].n);
	return c->end;
}

static void front_lead(void *ctx, SDL_Renderer *r, int i, SDL_Rect box, bool focus, SDL_Color ink)
{
	static const ui_glyph MARK[VL_KINDS] = { UI_GLYPH_PLAY, UI_GLYPH_SHELF, UI_GLYPH_FILM, UI_GLYPH_PLUS, UI_GLYPH_SEARCH };

	(void)focus;
	ui_glyph_draw(r, MARK[((front_ctx *)ctx)->row[i]], box.x + DS_HINT_GLYPH / 2, box.y + box.h / 2, DS_HINT_GLYPH, ink);
}

static void front_layout(mpage *p, const shelf_frame *sf, const gl_boxes *b)
{
	p->col = (SDL_Rect){ sf->sys.x, b->list.y, sf->sys.w - DS_VIDEO_FRONT - DS_SECTION - DS_ROWS_PLATE_OUT, 0 };
	p->rows = b->media.h / p->row_h;
}

/* Up to four of a list's pictures, spread over it, or its first whole */
static void front_pictures(app *a, const list_ctx *l, SDL_Rect pic)
{
	int i;

	if (l->n < 4) { picture(a, item_picture(a, l->item[0], PANE_PX), pic, UI_GLYPH_FILM); return; }
	for (i = 0; i < 4; i++)
		picture(a, item_picture(a, l->item[i * l->n / 4], MPAGE_QUAD_PX),
		        (SDL_Rect){ pic.x + (i % 2) * (pic.w / 2), pic.y + (i / 2) * (pic.h / 2), pic.w / 2, pic.h / 2 },
		        UI_GLYPH_FILM);
}

/* What the focused row holds: the first of Continue Watching and of Recently
 * Added, and how many shows and films there are */
static void front_side(app *a, mpage *p, const shelf_frame *sf, const gl_boxes *b, uint32_t *wait)
{
	front_ctx *c = p->ctx;
	const SDL_Rect pic = { sf->sys.x + sf->sys.w - DS_VIDEO_FRONT, b->list.y, DS_VIDEO_FRONT, wide_h(DS_VIDEO_FRONT) };
	char name[200] = "", line[256] = "", dim[160] = "";
	const list_kind k = c->row[p->cursor];
	const list_ctx *l = &c->list[k];
	int i;

	ui_lift(a->r, &pic, ZYPEROS_ACCENT, UI_LIFT_FOCUS_SMALL);
	if (k == VL_SEARCH) {
		picture(a, NULL, pic, UI_GLYPH_SEARCH);
		pane_words(a, &pic, b, T(S_MP4_SEARCH), T(S_MP4_VID_SEARCH), -1, NULL, T(S_GAMES_OPEN), (int)k, wait);
		return;
	}
	if (l->n == 0) {
		picture(a, NULL, pic, UI_GLYPH_PLAY);
		pane_words(a, &pic, b, T(S_MP4_VID_NONE), T(S_MP4_VID_NONE_WHY), -1, NULL, NULL, 0, wait);
		return;
	}
	if (k == VL_SHOWS || k == VL_FILMS) {
		long long ms = 0;
		int eps = 0;

		for (i = 0; i < l->n; i++) {
			eps += g_mp4.albums[l->item[i].al].n;
			if (k == VL_FILMS) ms += length_of(track_of(l->item[i].al, 0));
		}
		front_pictures(a, l, pic);
		if (k == VL_SHOWS) {
			snprintf(name, sizeof name, TN(S_MP4_N_SHOWS, l->n), l->n);
			snprintf(line, sizeof line, TN(S_MP4_N_EPISODES, eps), eps);
		} else {
			snprintf(name, sizeof name, TN(S_MP4_N_FILMS, l->n), l->n);
			mpage_length(ms, line, sizeof line);
		}
	} else {
		const list_item it = l->item[0];
		const ml_album *al = &g_mp4.albums[it.al];

		picture(a, item_picture(a, it, PANE_PX), pic, UI_GLYPH_FILM);
		snprintf(name, sizeof name, "%s", al->name);
		if (al->show) video_title(g_mp4.tracks[track_of(it.al, it.ep)].path, line, sizeof line);
		else if (al->year) snprintf(line, sizeof line, "%d", al->year);
		if (k == VL_CONTINUE) {
			status(track_of(it.al, it.ep), dim, sizeof dim);
			if (l->n > 1) {
				if (dim[0]) snprintf(dim + strlen(dim), sizeof dim - strlen(dim), " \xc2\xb7 ");
				snprintf(dim + strlen(dim), sizeof dim - strlen(dim), TN(S_MP4_AND_MORE, l->n - 1), l->n - 1);
			}
		}
	}
	pane_words(a, &pic, b, name, line, -1, dim, T(S_GAMES_OPEN), (int)k, wait);
}

static int front_hints(mpage *p, key_hint *h)
{
	(void)p;
	h[0] = (key_hint){ "B", T(S_CONTROLS_BACK) };
	h[1] = (key_hint){ "MENU", T(S_HOME_SETTINGS) };
	return 2;
}

static bool front_accept(app *a, mpage *p, mp4_exit *how)
{
	front_ctx *c = p->ctx;

	const list_kind k = c->row[p->cursor];

	if (k != VL_SEARCH && c->list[k].n == 0) { uisound_play(DS_SOUND_DENY); return false; }
	/* A library read again under a page of this one: the rows are built
	 * again each pass */
	if ((k == VL_SEARCH ? front_search(a) : list_page(a, k, NULL, NULL)) == MP4_CLOSE) { *how = MP4_CLOSE; return true; }
	return false;
}

mp4_exit video_library(app *a, bool now)
{
	front_ctx c = { .n = 0 };
	mpage p = {
		.ctx = &c, .videos = true, .count = front_count, .name_of = front_name_of, .end_of = front_end_of, .lead = front_lead,
		.layout = front_layout, .side = front_side, .hints = front_hints, .accept = front_accept,
		.row_h = DS_LIST_ROW, .lead_w = DS_HINT_GLYPH + DS_SECTION,
	};
	const bool paged = g_mp4_paged;
	mp4_exit how = MP4_BACK;
	int k;

	g_mpage_app = a;
	mp4idx_open();
	snprintf(p.heading, sizeof p.heading, "MP4 / %s", T(S_SYSMENU_MP4_VIDEOS));
	/* Opened on something playing, straight to it, as the Library
	 * (music_library) */
	if (now && mpage_loaded()) how = mp4_now_screen(a);
	if (how != MP4_CLOSE) {
		g_mp4_paged = g_mpage_shot < 0;
		do { how = mpage_run(a, &p); } while (how == MP4_REBUILT && a->running && !want_quit);
		g_mp4_paged = paged;
	}
	for (k = 0; k < VL_KINDS; k++) free(c.list[k].item);
	return how;
}

/* ---- shots (--music video-PAGE [N [ROW]], tools/i18n-shots.py) ------------------------ */

void video_shot(app *a, const char *page, int arg, int row)
{
	int i, show = -1;

	for (i = 0; i < g_mp4.nalbums && show < 0; i++)
		if (g_mp4.albums[i].show) show = i;
	g_mpage_app = a;
	g_mpage_shot = row;
	if (!strcmp(page, "library")) { g_mpage_shot = arg; video_library(a, false); }
	else if (!strcmp(page, "list")) list_page(a, (list_kind)arg, NULL, NULL);
	else if (!strcmp(page, "found")) list_page(a, VL_SEARCH, arg ? "night" : "the", NULL);
	/* A show by its number among the shows, whatever else is on the card */
	else if (!strcmp(page, "show")) {
		for (i = 0; i < g_mp4.nalbums; i++)
			if (g_mp4.albums[i].show && arg-- == 0) { video_show_page(a, i, false); break; }
	}
	/* X on episode `row` of the first show */
	else if (!strcmp(page, "more") && show >= 0) {
		more_ctx c;
		bottom_run b = { 0 };

		more_fill(&c, &b, show, row);
		video_show_page(a, show, false);
		ds_bottom_menu_draw(a->r, &b.m, anim_now());
	}
	/* The player on episode `row` of the first show (vplay_shot) */
	else if (!strcmp(page, "player") && show >= 0) vplay_shot(a, show, row, arg);
	/* What Y (0 and 1) and Mark Season as Watched (2) said, and the end of an episode (3, 4 the
	 * show's last), over its page */
	else if (!strcmp(page, "said") && show >= 0) {
		char name[32], text[256];

		season_name(1, name, sizeof name);
		if (arg == 2) snprintf(text, sizeof text, T(S_MP4_SAID_SEASON), name);
		else if (arg == 3) video_end_words(g_mp4.tracks[track_of(show, 1)].path, text, sizeof text);
		else if (arg == 4) snprintf(text, sizeof text, T(S_MP4_SAID_FINISHED), g_mp4.albums[show].name);
		else snprintf(text, sizeof text, "%s", T(arg ? S_MP4_SAID_UNWATCHED : S_MP4_WATCHED));
		g_mpage_shot = 0;
		video_show_page(a, show, false);
		say(arg != 1, text);
		hometoast_shot(a->r);
	}
	g_mpage_shot = -1;
}
