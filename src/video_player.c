/* SPDX-License-Identifier: GPL-3.0-only */
/* What MP4's player has over a video (src/video_player.h) */
#include "video_player.h"

#include "cheevos.h"
#include "db.h"
#include "ds/caption.h"
#include "ds/mark.h"
#include "ds/pop.h"
#include "menu_runner.h"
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
#include "vidstate.h"
#include "vidsubs.h"

#include <math.h>

/* ---- Fit and Fill, and how fast ------------------------------------------------ */

#define FILL "videofill"

static struct { bool read, on, moving; unsigned t0; } g_fill;

bool vplay_filled(void)
{
	if (!g_fill.read) {
		g_fill.read = true;
		g_fill.on = db_get_int(db_dev(), FILL, 0) != 0;
	}
	return g_fill.on;
}

void vplay_fill_turn(unsigned now)
{
	g_fill.on = !vplay_filled();
	g_fill.moving = true;
	g_fill.t0 = now;
	db_set_int(db_dev(), FILL, g_fill.on);
}

float vplay_fill(void)
{
	const float to = vplay_filled() ? 1.0f : 0.0f;
	const unsigned since = plat_now_ms() - g_fill.t0;

	if (!g_fill.moving || since >= DS_MS_TURN) return to;
	return fabsf(1.0f - to - ds_turn((float)since / DS_MS_TURN));
}

/* True for each frame of the way, and for the one it ends on */
static bool fill_moves(unsigned now)
{
	const bool was = g_fill.moving;

	if (was && now - g_fill.t0 >= DS_MS_TURN) g_fill.moving = false;
	return was;
}

static const double SPEEDS[] = { 1.0, 1.25, 1.5, 2.0, 0.75 };
#define SPEEDS_N ((int)(sizeof SPEEDS / sizeof SPEEDS[0]))

/* By the show's or the film's folder and name: a folder may have many */
static bool speed_key(const char *track, char *out, size_t n)
{
	const int al = track ? ml_album_of(&g_mp4, track) : -1;

	if (al < 0) return false;
	snprintf(out, n, "videospeed.%.*s/%s", g_mp4.albums[al].dir, g_mp4.tracks[g_mp4.albums[al].first].path,
	         g_mp4.albums[al].name);
	return true;
}

static int speed_at(double x)
{
	int i;

	for (i = 0; i < SPEEDS_N; i++)
		if (fabs(SPEEDS[i] - x) < 0.01) return i;
	return 0;
}

double vplay_speed_of(const char *track)
{
	char key[LIB_PATH + 160], val[16];

	if (!speed_key(track, key, sizeof key)) return 1.0;
	db_get_str(db_dev(), key, val, sizeof val, "1");
	return SPEEDS[speed_at(atof(val))];
}

static void speed_turn(int dir)
{
	const double x = SPEEDS[(speed_at(mp4c_speed()) + dir + SPEEDS_N) % SPEEDS_N];
	char key[LIB_PATH + 160], val[16];

	mp4c_set_speed(x);
	if (!speed_key(mp4c_track(mp4c_now()->index), key, sizeof key)) return;
	snprintf(val, sizeof val, "%.2f", x);
	db_set_str(db_dev(), key, val);
}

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

	if (heard && vidsubs_step()) draw = true;
	if (fill_moves(now)) draw = true;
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
	/* In the seconds that pass, which at 2x are half the video's */
	g_vp.up = heard && nc_see(&g_vp.card, mn->index, mp4c_at_live() / mp4c_speed(), mn->len / mp4c_speed(),
	                          follows() != NULL);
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

#define CARD_PIC_H (DS_VIDEO_NEXT_PIC * 9 / 16)
#define CARD_PAD   (DS_GRID * 2)
/* The hints' row under the picture, the card's whole width for them */
static int card_row(float keys) { return (int)lroundf(keys * (DS_HINT_GLYPH + DS_RELATED)); }
static int card_h(float keys)   { return CARD_PAD + CARD_PIC_H + card_row(keys) + DS_RELATED + UI_BAR_H + CARD_PAD; }

/* Where the controls' band has its top, `k` of the way up */
static int over_band(int band, float k)
{
	const int foot = ZYPEROS_SCREEN_H - DS_INSET;

	return (int)lroundf(foot + (band - DS_INSET - foot) * k);
}

void vplay_said(app *a, const SDL_Rect *pic, int band, float k)
{
	/* The picture's foot, or where a 16:9 one has it: a wider one's words
	 * stand in the black under it. The controls push them up. */
	const int wide = (ZYPEROS_SCREEN_H + ZYPEROS_SCREEN_W * 9 / 16) / 2;
	const int low = (pic->y + pic->h > wide ? pic->y + pic->h : wide) - DS_INSET;
	int foot = low < ZYPEROS_SCREEN_H - DS_MARGIN / 2 ? low : ZYPEROS_SCREEN_H - DS_MARGIN / 2;
	const int up = over_band(band, k);

	/* Read as it is drawn: the lock and a panel draw the picture too */
	vidsubs_step();
	if (k > 0 && up < foot) foot = up;
	if (vplay_card() && over_band(band, k) - card_h(1 - k) - DS_RELATED < foot) foot = over_band(band, k) - card_h(1 - k) - DS_RELATED;
	ds_caption_draw(a->r, vidsubs_text(), (ds_caption_size)vidsubs_size(), foot);
}

void vplay_draw(app *a, int band, float k)
{
	const ds_theme *t = theme();
	SDL_Renderer *r = a->r;
	TTF_Font *small = page_font(PAGE_CHROME), *meta = page_font(PAGE_META);
	const float keys = 1 - k;
	const int pic_h = CARD_PIC_H, pad = CARD_PAD, h = card_h(keys), foot = over_band(band, k);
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

typedef enum { VM_SUBS, VM_AUDIO, VM_SPEED, VM_PICTURE, VM_SLEEP, VM_LOCK, VM_ROWS } vmore_row;

#define VSUBS_MAX  44      /* Off, the tracks, Size and Delay */
#define VAUDIO_MAX 40

typedef struct {
	void     (*under)(app *a, void *ctx);
	bool       lock;
	char       title[200], subs[128];
	char       audio[VAUDIO_MAX][128];
	const char *audio_name[VAUDIO_MAX];
	char       speed[SPEEDS_N][8];
	const char *speed_name[SPEEDS_N];
	menu_choice choice[VM_ROWS];
	menu_style st;
} vmore_ctx;

typedef struct {
	void     (*under)(app *a, void *ctx);
	char       name[VSUBS_MAX][128], value[VSUBS_MAX][96], late[32];
	const char *size[DS_CAPTION_SIZES];
	unsigned char sound[VSUBS_MAX];
	menu_choice choice[VSUBS_MAX];
	menu_style st;
} vsubs_ctx;

/* Off, each of them, how big and how late */
static int vsubs_build(void *ctx, menu_row *rows, int max, const char **heading)
{
	static const str_id SIZES[DS_CAPTION_SIZES] = { S_MP4_SUBS_SMALL, S_MP4_SUBS_MEDIUM, S_MP4_SUBS_LARGE };
	vsubs_ctx *c = ctx;
	int n = vidsubs_n(), i, k = 0;
	const int late = vidsubs_delay();
	char num[16];

	if (n > max - 3) n = max - 3;
	if (n > VSUBS_MAX - 3) n = VSUBS_MAX - 3;
	*heading = T(S_MP4_SUBS);
	memset(c->sound, 0, sizeof c->sound);
	memset(c->choice, 0, sizeof c->choice);
	rows[k++] = (menu_row){ T(S_MENU_OFF_TITLE), vidsubs_on() < 0 ? MENU_TICK : NULL, true };
	for (i = 0; i < n; i++, k++) {
		bool file;
		const bool drawn = vidsubs_name(i, c->name[i], sizeof c->name[i], &file);
		const char *from = !drawn ? T(S_MP4_SUBS_NO_FONT) : T(file ? S_MP4_SUBS_BESIDE : S_MP4_SUBS_INSIDE);

		if (vidsubs_on() == i) menu_glyph_value(UI_GLYPH_CHECK, from, c->value[i], sizeof c->value[i]);
		else snprintf(c->value[i], sizeof c->value[i], "%s", from);
		rows[k] = (menu_row){ c->name[i], c->value[i], drawn };
	}
	for (i = 0; i < DS_CAPTION_SIZES; i++) c->size[i] = T(SIZES[i]);
	c->sound[k] = MENU_SND_RING;
	c->choice[k] = (menu_choice){ .n = DS_CAPTION_SIZES, .cur = (unsigned char)vidsubs_size(), .labels = c->size };
	rows[k++] = (menu_row){ T(S_MP4_SUBS_SIZE), c->size[vidsubs_size()], true };
	snprintf(num, sizeof num, "%s%d.%02d", late > 0 ? "+" : late < 0 ? "-" : "", abs(late) / 4, abs(late) % 4 * 25);
	snprintf(c->late, sizeof c->late, T(S_MP4_SUBS_SECONDS), late ? num : "0");
	c->sound[k] = MENU_SND_NO_A;
	rows[k++] = (menu_row){ T(S_MP4_SUBS_DELAY), c->late, true };
	return k;
}

static menu_result vsubs_key(app *a, void *ctx, in_button key, int sel)
{
	const int d = key == IN_LEFT ? -1 : key == IN_RIGHT ? 1 : 0;
	int n = vidsubs_n();

	(void)a;
	(void)ctx;
	if (n > VSUBS_MAX - 3) n = VSUBS_MAX - 3;
	/* X closes what X or Up opened */
	if (key == IN_X) return MENU_DONE;
	if (key == IN_ACCEPT && sel <= n) { vidsubs_set(sel - 1); return MENU_CHANGED; }
	if (d && sel == n + 1) { vidsubs_size_turn(d); return MENU_CHANGED; }
	if (d && sel == n + 2) { vidsubs_delay_turn(d); return MENU_CHANGED; }
	return MENU_STAY;
}

/* The words go on under it, so a size and a delay are seen as they turn */
static void vsubs_backdrop(app *a, void *ctx, float scrim)
{
	vsubs_ctx *c = ctx;

	c->under(a, NULL);
	ui_scrim_k(a->r, 0, scrim);
}

static void vsubs_run(app *a, void (*under)(app *a, void *ctx))
{
	static vsubs_ctx c;

	c.under = under;
	c.st = (menu_style){ .accent = ZYPEROS_ACCENT, .fixed_w = menu_std_width(a), .backdrop = vsubs_backdrop,
	                     .sound = c.sound, .choices = c.choice, .start_sel = vidsubs_on() + 1 };
	menu_run(a, &c.st, vsubs_build, vsubs_key, &c);
}

void vplay_subs(app *a, void (*under)(app *a, void *ctx))
{
	if (vidsubs_n() == 0) { ds_pop_say(UI_GLYPH_CAPTIONS, T(S_MP4_SUBS_NONE_HERE), plat_now_ms()); return; }
	vsubs_run(a, under);
}

static int vmore_build(void *ctx, menu_row *rows, int max, const char **heading)
{
	vmore_ctx *c = ctx;

	(void)max;
	*heading = c->title;
	const int n = vidsubs_n(), on = vidsubs_on();
	int sounds = vidsubs_sounds(), i;
	bool file;

	snprintf(c->subs, sizeof c->subs, "%s", T(n ? S_MENU_OFF_TITLE : S_MP4_SUBS_NONE));
	if (on >= 0) vidsubs_name(on, c->subs, sizeof c->subs, &file);
	rows[VM_SUBS] = (menu_row){ T(S_MP4_SUBS), c->subs, n > 0 };
	if (sounds > VAUDIO_MAX) sounds = VAUDIO_MAX;
	for (i = 0; i < sounds; i++) {
		vidsubs_sound_name(i, c->audio[i], sizeof c->audio[i]);
		c->audio_name[i] = c->audio[i];
	}
	i = vidsubs_sound_on() < 0 ? 0 : vidsubs_sound_on();
	c->choice[VM_AUDIO] = sounds > 1 ? (menu_choice){ .n = (unsigned char)sounds, .cur = (unsigned char)i, .labels = c->audio_name }
	                                 : (menu_choice){ 0 };
	/* Nothing known of its sound: one track, which it does not name */
	if (!sounds) snprintf(c->audio[0], sizeof c->audio[0], T(S_MP4_TRACK_N), 1);
	rows[VM_AUDIO] = (menu_row){ T(S_MP4_AUDIO), c->audio[i], sounds > 1 };
	for (i = 0; i < SPEEDS_N; i++) {
		snprintf(c->speed[i], sizeof c->speed[i], "%gx", SPEEDS[i]);
		c->speed_name[i] = c->speed[i];
	}
	i = speed_at(mp4c_speed());
	c->choice[VM_SPEED] = (menu_choice){ .n = SPEEDS_N, .cur = (unsigned char)i, .labels = c->speed_name };
	rows[VM_SPEED] = (menu_row){ T(S_MP4_SPEED), c->speed[i], true };
	rows[VM_PICTURE] = (menu_row){ T(S_MP4_PICTURE), T(vplay_filled() ? S_MP4_FILL : S_MP4_FIT), true };
	rows[VM_SLEEP] = (menu_row){ T(S_MP4_SLEEP), music_sleep_text(), true };
	rows[VM_LOCK] = (menu_row){ T(S_SYSMENU_MP4_LOCK), NULL, true };
	return VM_ROWS;
}

static menu_result vmore_key(app *a, void *ctx, in_button key, int sel)
{
	vmore_ctx *c = ctx;
	const int d = key == IN_LEFT ? -1 : key == IN_RIGHT || key == IN_ACCEPT ? 1 : 0;

	/* X closes what X opened */
	if (key == IN_X) return MENU_DONE;
	if (!d) return MENU_STAY;
	if (sel == VM_SUBS && key == IN_ACCEPT) { vsubs_run(a, c->under); return MENU_CHANGED; }
	if (sel == VM_AUDIO && key != IN_ACCEPT) { vidsubs_sound_turn(d); return MENU_CHANGED; }
	if (sel == VM_SPEED && key != IN_ACCEPT) { speed_turn(d); return MENU_CHANGED; }
	if (sel == VM_PICTURE) { vplay_fill_turn(plat_now_ms()); return MENU_CHANGED; }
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
	c.st.choices = c.choice;
	menu_run(a, &c.st, vmore_build, vmore_key, &c);
	return c.lock && a->running && !g_mp4_gone;
}

/* ---- the ways out of the picture ------------------------------------------------ */

/* Up's word and Down's, each in a pill of its own at the picture's top right,
 * with the controls: the d-pad's other two keys seek, in the band */
void vplay_ways(SDL_Renderer *r, int top, Uint8 al, bool episodes)
{
	const char *const key[2] = { "^", "v" }, *const word[2] = { T(S_MP4_SUBS), T(S_MP4_EPISODES) };
	const int h = DS_HINT_GLYPH + DS_GRID * 2, pad = DS_GRID * 2;
	int i, y = top + DS_RELATED;

	for (i = 0; i < (episodes ? 2 : 1); i++, y += h + DS_RELATED) {
		const int w = page_hint_width(key[i], word[i], false) + 2 * pad;
		const SDL_Rect box = { ZYPEROS_SCREEN_W - DS_MARGIN - w, y, w, h };

		ui_round_rect(r, &box, h / 2, ui_col(theme()->surface, (Uint8)(al * 0.92f)));
		page_hint_fade(r, key[i], word[i], box.x + pad, box.y + h / 2, false, false, al);
	}
}

/* ---- Down: the season's episodes -------------------------------------------------- */

typedef struct { char name[200], end[80]; } veps_row;

typedef struct {
	void     (*under)(app *a, void *ctx);
	char       season[48];
	veps_row  *row;
	int        first, n;      /* its episodes among the library's tracks */
	int        now;           /* the one that plays */
	int        from;          /* the first in the panel, of a season with more than it holds */
	int        picked;        /* the track to play, -1 */
	menu_style st;
} veps_ctx;

static int veps_build(void *ctx, menu_row *rows, int max, const char **heading)
{
	veps_ctx *c = ctx;
	int i;

	*heading = c->season;
	for (i = 0; i < c->n - c->from && i < max; i++) {
		veps_row *r = &c->row[c->from + i];

		video_row_words(c->first + c->from + i, r->name, sizeof r->name, r->end, sizeof r->end);
		if (c->from + i == c->now) snprintf(r->end, sizeof r->end, "%s", T(S_MP4_EP_PLAYING));
		rows[i] = (menu_row){ r->name, r->end[0] ? r->end : MENU_TICK, true };
	}
	return i;
}

static menu_result veps_key(app *a, void *ctx, in_button key, int sel)
{
	veps_ctx *c = ctx;

	(void)a;
	if (key != IN_ACCEPT) return MENU_STAY;
	if (c->from + sel != c->now) c->picked = c->first + c->from + sel;
	return MENU_DONE;
}

static void veps_backdrop(app *a, void *ctx, float scrim)
{
	veps_ctx *c = ctx;

	c->under(a, NULL);
	ui_scrim_k(a->r, 0, scrim);
}

/* `max` rows of it, about the one that plays where it has more */
static bool veps_open(veps_ctx *c, int max)
{
	const char *track = mp4c_track(mp4c_now()->index);

	c->picked = -1;
	c->n = video_season_tracks(track, &c->first, c->season, sizeof c->season);
	c->now = video_index(track) - c->first;
	c->from = c->n <= max || c->now < max / 2 ? 0 : c->now - max / 2 > c->n - max ? c->n - max : c->now - max / 2;
	c->row = c->n > 0 ? calloc((size_t)c->n, sizeof *c->row) : NULL;
	return c->row != NULL;
}

void vplay_episodes(app *a, void (*under)(app *a, void *ctx))
{
	veps_ctx c = { .under = under };
	const unsigned gen = g_mp4_gen;

	if (!veps_open(&c, MENU_RUN_ROWS)) return;
	c.st = (menu_style){ .accent = ZYPEROS_ACCENT, .fixed_w = menu_std_width(a), .backdrop = veps_backdrop,
	                     .start_sel = c.now - c.from };
	menu_run(a, &c.st, veps_build, veps_key, &c);
	free(c.row);
	/* A card read again under it has other tracks */
	if (c.picked >= 0 && gen == g_mp4_gen && a->running && !g_mp4_gone) video_play(c.picked);
}

/* ---- shots -------------------------------------------------------------------- */

#define SHOT_ROWS 32

void vplay_shot(app *a, int al, int ep, int what)
{
	const ml_album *b = &g_mp4.albums[al];
	const char **paths = calloc((size_t)b->n + 1, sizeof *paths);
	mu_now mn = { .state = MU_PLAYING, .at = what <= 1 ? 1388.0 : 560.0, .len = 1400.0, .vw = 640, .vh = 360 };
	static const char *const SAID[] = {
		"The tide is out.", "- Did you hear the bell?\n- Not from here.",
		"Whoever rang it wanted us to come down to the harbor before the ferry left without us.",
		"\xe2\x99\xaa Low tide, slow tide \xe2\x99\xaa", "The tide is out.\nWe walk from here.",
		"\xe6\xbd\xae\xe3\x81\x8c\xe5\xbc\x95\xe3\x81\x84\xe3\x81\x9f\xe3\x80\x82\n\xe3\x81\x93\xe3\x81\x93\xe3\x81\x8b\xe3\x82\x89\xe6\xad\xa9\xe3\x81\x8f\xe3\x82\x88\xe3\x80\x82",
		"\xec\x8d\xb0\xeb\xac\xbc\xec\x9d\xb4\xec\x95\xbc.\n\xec\x97\xac\xea\xb8\xb0\xec\x84\x9c\xeb\xb6\x80\xed\x84\xb0 \xea\xb1\xb8\xec\x9e\x90.",
		"\xe9\x80\x80\xe6\xbd\xae\xe4\xba\x86\xe3\x80\x82\n\xe6\x88\x91\xe4\xbb\xac\xe4\xbb\x8e\xe8\xbf\x99\xe9\x87\x8c\xe8\xb5\xb0\xe3\x80\x82",
		"\xd0\x9e\xd1\x82\xd0\xbb\xd0\xb8\xd0\xb2.\n\xd0\x94\xd0\xb0\xd0\xbb\xd1\x8c\xd1\x88\xd0\xb5 \xd0\xbf\xd0\xbe\xd0\xb9\xd0\xb4\xd1\x91\xd0\xbc \xd0\xbf\xd0\xb5\xd1\x88\xd0\xba\xd0\xbe\xd0\xbc.",
	};
	int i;

	if (!paths) return;
	for (i = 0; i < b->n; i++) paths[i] = g_mp4.tracks[b->first + i].path;
	if (ep >= b->n) ep = b->n - 1;
	video_title(paths[ep], mn.title, sizeof mn.title);
	mp4c_shot_videos(paths, b->n, ep, &mn);
	free(paths);
	mp4v_test_picture(a->r, 640, 360);
	{
		int sound, subs;

		vidsubs_play(mp4c_track(ep), &sound, &subs);
		mp4c_sound(sound >= 0 ? sound : 1);
		if (what >= 5 && what <= 14) {
			while (vidsubs_size() != (what >= 6 && what <= 8 ? what - 6 : 1)) vidsubs_size_turn(1);
			vidsubs_said(mp4c_track(ep), subs, mn.at - 1, 0, SAID[what >= 11 ? what - 6 : what == 9 ? 3 : what == 10 ? 4 : what >= 6 ? what - 6 : 0]);
			vidsubs_step();
		}
	}
	if (what <= 1 || what == 10) {
		g_vp.index = mp4c_now()->index;
		g_vp.card.left = 12;
		g_vp.up = true;
		g_vp.up_at = plat_now_ms() - DS_MS_QUICK;
	}
	if (what >= 17) {
		if (!vplay_filled()) vplay_fill_turn(plat_now_ms() - DS_MS_TURN);
		while (speed_at(mp4c_speed()) != 2) speed_turn(1);
	}
	if (what == 3) while (!music_sleep_at_end()) music_sleep_turn(1);
	if (what == 4) say_from(mn.at, plat_now_ms() - DS_MS_FADE_OUT);
	if (what == 15) ds_pop_say(UI_GLYPH_CAPTIONS, T(S_MP4_SUBS_NONE_HERE), plat_now_ms() - DS_MS_FADE_OUT);
	{
		const bool alone = what == 0 || what == 18 || (what >= 6 && what <= 14 && what != 9);

		np_draw_video(a, mp4c_now(), alone ? 0.0f : 1.0f, alone ? 1.0f : 0.0f);
	}
	if (what == 16) {
		static veps_ctx c;
		menu_row rows[SHOT_ROWS];
		const char *heading = "";

		if (!veps_open(&c, SHOT_ROWS)) return;
		i = veps_build(&c, rows, SHOT_ROWS, &heading);
		ui_scrim(a->r, 0);
		menu_draw(a, heading, rows, i, c.now - c.from, menu_std_width(a), ZYPEROS_ACCENT);
		free(c.row);
	}
	if (what == 5) {
		static vsubs_ctx c;
		menu_row rows[VSUBS_MAX];
		const char *heading = "";

		i = vsubs_build(&c, rows, VSUBS_MAX, &heading);
		ui_scrim(a->r, 0);
		menu_draw(a, heading, rows, i, vidsubs_on() + 1, menu_std_width(a), ZYPEROS_ACCENT);
	}
	if (what == 2 || what == 3) {
		static vmore_ctx c;
		menu_row rows[VM_ROWS];
		const char *heading = "";

		vmore_open(&c);
		i = vmore_build(&c, rows, VM_ROWS, &heading);
		ui_scrim(a->r, 0);
		menu_draw(a, heading, rows, i, 0, menu_std_width(a), ZYPEROS_ACCENT);
	}
}
