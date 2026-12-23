/* SPDX-License-Identifier: GPL-3.0-only */
/* What MP4's player has over a video (src/video_player.h) */
#include "video_player.h"

#include "ds/mark.h"
#include "ds/pop.h"
#include "mp4_screen.h"
#include "mp4c.h"
#include "mp4thumb.h"
#include "mp4video.h"
#include "music_screen.h"
#include "nextcard.h"
#include "nowplaying_screen.h"
#include "panel.h"
#include "ui.h"
#include "video_screen.h"
#include "vidplace.h"

/* ---- the next card, and the pill --------------------------------------------- */

static struct {
	nextcard card;
	unsigned up_at;         /* when the card came up: it slides in over quick */
	bool     up, pop;       /* as last drawn */
	bool     still;         /* ...and the card in its place */
	int      left;
	double   from;          /* where the video started, 0 for its start or said already */
	int      index;         /* the queue's place at the last pass, -1 none */
} g_vp = { .index = -1 };

void vplay_from(double at) { g_vp.from = at; g_vp.index = -1; }

void vplay_still(void)
{
	nc_reset(&g_vp.card);
	g_vp.up = false;
}

/* What plays after this one by itself, NULL for nothing or itself again */
static const char *follows(void)
{
	const char *now = mp4c_track(mp4c_now()->index), *next = mp4c_upcoming();

	return now && next && strcmp(now, next) && !music_sleep_at_end() ? next : NULL;
}

static void say_from(double at, unsigned now)
{
	char when[16], said[64];

	mmss(when, sizeof when, at);
	snprintf(said, sizeof said, T(S_MP4_FROM_PLACE), when);
	ds_pop_say_key(-1, said, "L1", T(S_MP4_START_OVER), now);
}

bool vplay_step(unsigned now)
{
	const mu_now *mn = mp4c_now();
	const bool heard = mn->state == MU_PLAYING || mn->state == MU_PAUSED;
	const bool was = g_vp.up, pop = ds_pop_up(now);
	bool draw = pop || g_vp.pop;

	g_vp.pop = pop;
	/* Going on from where it was left, said once the video is open; L1
	 * plays it from its start, as L1 does anywhere in one */
	if (g_vp.from > 0 && mn->len > 0) {
		if (g_vp.from >= VIDPLACE_EDGE) say_from(g_vp.from, now);
		g_vp.from = 0;
	}
	/* Another season begins: said as its first episode comes */
	if (mn->index != g_vp.index) {
		char is[48], before[48] = "";

		if (g_vp.index >= 0 && video_season_of(mp4c_track(mn->index), is, sizeof is)) {
			video_season_of(mp4c_track(g_vp.index), before, sizeof before);
			if (strcmp(is, before)) ds_pop_say(-1, is, now);
		}
		g_vp.index = mn->index;
	}
	g_vp.up = heard && nc_see(&g_vp.card, mn->index, mp4c_at_live(), mn->len, follows() != NULL);
	mp4c_stop_at_end(g_vp.card.hidden);
	if (g_vp.up && !was) { g_vp.up_at = now; g_vp.still = false; }
	if (g_vp.up != was || g_vp.card.left != g_vp.left || (g_vp.up && !g_vp.still)) draw = true;
	/* Its last frame is the one drawn once its time is up, in its place */
	if (g_vp.up) g_vp.still = now - g_vp.up_at >= DS_MS_QUICK;
	g_vp.left = g_vp.card.left;
	return draw;
}

/* Of the video it came up on alone: a key can turn the queue within a pass,
 * and what follows then is another */
bool vplay_card(void) { return g_vp.up && g_vp.index == mp4c_now()->index; }

void vplay_card_hide(void)
{
	nc_hide(&g_vp.card);
	g_vp.up = false;
	mp4c_stop_at_end(g_vp.card.hidden);
	fprintf(stderr, "mp4: next card hidden, stops at its end\n");
}

void vplay_draw(app *a, int foot, float keys)
{
	const ds_theme *t = theme();
	SDL_Renderer *r = a->r;
	TTF_Font *small = page_font(PAGE_CHROME), *meta = page_font(PAGE_META);
	const int pic_h = DS_VIDEO_NEXT_PIC * 9 / 16, pad = DS_GRID * 2;
	/* The hints' row under the picture, the card's whole width for them */
	const int row = (int)lroundf(keys * (DS_HINT_GLYPH + DS_RELATED));
	const int h = pad + pic_h + row + DS_RELATED + UI_BAR_H + pad;
	const unsigned since = plat_now_ms() - g_vp.up_at;
	const float in = since >= DS_MS_QUICK ? 1.0f : ds_out((float)since / DS_MS_QUICK);
	const char *next = follows();
	char left[48], name[200];
	SDL_Rect box, pic;
	SDL_Texture *tex;
	SDL_Color soft = UI_TEXT_SOFT;
	int x, y, room, over;

	if (!vplay_card() || !next) { ds_pop_draw(r, plat_now_ms()); return; }
	box = (SDL_Rect){ ZYPEROS_SCREEN_W - DS_MARGIN - DS_VIDEO_NEXT, foot - h, DS_VIDEO_NEXT, h };
	/* In from the right edge */
	box.x += (int)lroundf((1.0f - in) * (DS_VIDEO_NEXT + DS_MARGIN));
	ui_lift(r, &box, CFG_NO_COLOR, UI_LIFT_FOCUS_SMALL);
	ui_round_rect(r, &box, DS_RADIUS_PANEL, ui_col(t->edge, 255));
	ui_round_rect(r, &(SDL_Rect){ box.x + DS_FRAME, box.y + DS_FRAME, box.w - 2 * DS_FRAME, box.h - 2 * DS_FRAME },
	              DS_RADIUS_PANEL - DS_FRAME, ui_col(t->surface, 255));
	pic = (SDL_Rect){ box.x + pad, box.y + pad, DS_VIDEO_NEXT_PIC, pic_h };
	tex = video_index(next) >= 0 ? mp4thumb_video(a, video_index(next), DS_VIDEO_NEXT_PIC * 2) : NULL;
	if (tex) {
		SDL_RenderCopy(r, tex, NULL, &pic);
	} else {
		ui_round_rect(r, &pic, DS_RELATED, ui_col(t->raised, 255));
		ui_glyph_draw(r, UI_GLYPH_FILM, pic.x + pic.w / 2, pic.y + pic.h / 2, DS_HINT_GLYPH, UI_TEXT_DIM);
	}

	x = pic.x + pic.w + pad;
	room = box.x + box.w - pad - x;
	/* Its two lines at the picture's middle */
	y = pic.y + (pic.h - DS_LINE_CHROME - DS_LINE_META) / 2;
	snprintf(left, sizeof left, T(S_MP4_NEXT_IN), g_vp.card.left);
	ui_text(r, small, left, x, ui_cap_y(small, y + DS_LINE_CHROME / 2), -1, UI_TEXT_DIM);
	y += DS_LINE_CHROME;
	video_next_name(next, mp4c_track(mp4c_now()->index), name, sizeof name);
	over = ui_text_width(meta, name) - room;
	if (over > 0)
		ui_text_marquee(r, meta, name, x, ui_cap_y(meta, y + DS_LINE_META / 2), room,
		                mq_phase(MQ_HEAD, g_vp.index, (int)strlen(name)), UI_TEXT);
	else ui_text(r, meta, name, x, ui_cap_y(meta, y + DS_LINE_META / 2), -1, UI_TEXT);
	if (keys > 0) {
		const Uint8 al = (Uint8)(255 * keys + 0.5f);
		const int cy = pic.y + pic.h + DS_RELATED + DS_HINT_GLYPH / 2;

		page_hint_fade(r, "A", T(S_MP4_HINT_PLAY_NEXT), pic.x, cy, false, false, al);
		page_hint_fade(r, "B", T(S_KEYHINT_HIDE),
		               pic.x + page_hint_width("A", T(S_MP4_HINT_PLAY_NEXT), false) + DS_HINTS_GAP, cy, false, false, al);
	}
	/* How far to the next one, along the card's foot */
	soft.a = 255;
	ds_bar_in(r, &(SDL_Rect){ box.x + pad, box.y + box.h - pad - UI_BAR_H, box.w - 2 * pad, UI_BAR_H },
	          (box.w - 2 * pad) * (NC_BEFORE_S - g_vp.card.left) / NC_BEFORE_S, ui_col(t->track, 255),
	          ui_col(t->accent_ink, 255));
	ds_pop_draw(r, plat_now_ms());
}

void vplay_ended(void)
{
	char said[256];

	video_end_words(mp4c_track(mp4c_now()->index), said, sizeof said);
	ds_pop_say(UI_GLYPH_CHECK, said, plat_now_ms());
}

/* ---- X: More ------------------------------------------------------------------ */

typedef enum { VM_SLEEP, VM_LOCK, VM_ROWS } vmore_row;

typedef struct {
	void     (*under)(app *a, void *ctx);
	bool       lock;
	char       title[200];
	menu_style st;
} vmore_ctx;

static int vmore_build(void *ctx, menu_row *rows, int max, const char **heading)
{
	vmore_ctx *c = ctx;

	(void)max;
	*heading = c->title;
	rows[VM_SLEEP] = (menu_row){ T(S_MP4_SLEEP), music_sleep_text(), true };
	rows[VM_LOCK] = (menu_row){ T(S_SYSMENU_MP4_LOCK), NULL, true };
	return VM_ROWS;
}

static menu_result vmore_key(app *a, void *ctx, in_button key, int sel)
{
	vmore_ctx *c = ctx;
	const int d = key == IN_LEFT ? -1 : key == IN_RIGHT || key == IN_ACCEPT ? 1 : 0;

	(void)a;
	/* X closes what X opened */
	if (key == IN_X) return MENU_DONE;
	if (!d) return MENU_STAY;
	if (sel == VM_SLEEP) { music_sleep_turn(d); return MENU_CHANGED; }
	if (sel == VM_LOCK && key == IN_ACCEPT) { c->lock = true; return MENU_DONE; }
	return MENU_STAY;
}

static void vmore_backdrop(app *a, void *ctx, float scrim)
{
	vmore_ctx *c = ctx;

	c->under(a, NULL);
	ui_scrim_k(a->r, 0, scrim);
}

static void vmore_open(vmore_ctx *c)
{
	const char *track = mp4c_track(mp4c_now()->index);

	if (!video_title(track, c->title, sizeof c->title))
		snprintf(c->title, sizeof c->title, "%s", mp4c_now()->title);
}

bool vplay_more(app *a, void (*under)(app *a, void *ctx))
{
	vmore_ctx c = { .under = under };

	vmore_open(&c);
	c.st.accent = ZYPEROS_ACCENT;
	c.st.fixed_w = menu_std_width(a);
	c.st.backdrop = vmore_backdrop;
	menu_run(a, &c.st, vmore_build, vmore_key, &c);
	return c.lock && a->running && !g_mp4_gone;
}

/* ---- shots -------------------------------------------------------------------- */

void vplay_shot(app *a, int al, int ep, int what)
{
	const ml_album *b = &g_mp4.albums[al];
	const char **paths = calloc((size_t)b->n + 1, sizeof *paths);
	mu_now mn = { .state = MU_PLAYING, .at = what <= 1 ? 1388.0 : 560.0, .len = 1400.0, .vw = 640, .vh = 360 };
	int i;

	if (!paths) return;
	for (i = 0; i < b->n; i++) paths[i] = g_mp4.tracks[b->first + i].path;
	if (ep >= b->n) ep = b->n - 1;
	video_title(paths[ep], mn.title, sizeof mn.title);
	mp4c_shot_videos(paths, b->n, ep, &mn);
	free(paths);
	mp4v_test_picture(a->r, 640, 360);
	if (what <= 1) {
		g_vp.index = mp4c_now()->index;
		g_vp.card.left = 12;
		g_vp.up = true;
		g_vp.up_at = plat_now_ms() - DS_MS_QUICK;
	}
	if (what == 3) while (!music_sleep_at_end()) music_sleep_turn(1);
	if (what == 4) say_from(mn.at, plat_now_ms() - DS_MS_FADE_OUT);
	np_draw_video(a, mp4c_now(), what == 0 ? 0.0f : 1.0f, what == 0 ? 1.0f : 0.0f);
	if (what == 2 || what == 3) {
		vmore_ctx c = { 0 };
		menu_row rows[VM_ROWS];
		const char *heading = "";

		vmore_open(&c);
		i = vmore_build(&c, rows, VM_ROWS, &heading);
		ui_scrim(a->r, 0);
		menu_draw(a, heading, rows, i, 0, menu_std_width(a), ZYPEROS_ACCENT);
	}
}
