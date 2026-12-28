/* SPDX-License-Identifier: GPL-3.0-only */
/* steamui: the screen while Steam is got ready (sd/rp5/steam/Steam.sh). Reads
 * lines from its input and shows the latest until the input ends:
 *
 *   PERCENT TEXT   the line, and a bar at PERCENT
 *   ! TEXT         what went wrong, which stays until a button is pressed
 *
 * Nothing on the display is anyone else's then: the launcher has ended and
 * gamescope has not started. SDL turns the picture (SDL_KMSDRM_ROTATION, set
 * by launch.sh). */
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FONT "/mnt/SDCARD/ZyperOS/menu.ttf"

static void words(SDL_Renderer *r, TTF_Font *f, const char *s, int w, int y)
{
	SDL_Color c = { 235, 235, 235, 255 };
	SDL_Surface *p = *s ? TTF_RenderUTF8_Blended_Wrapped(f, s, c, (Uint32)(w * 8 / 10)) : NULL;
	SDL_Texture *t = p ? SDL_CreateTextureFromSurface(r, p) : NULL;

	if (t) {
		SDL_Rect at = { (w - p->w) / 2, y, p->w, p->h };
		SDL_RenderCopy(r, t, NULL, &at);
		SDL_DestroyTexture(t);
	}
	SDL_FreeSurface(p);
}

static void draw(SDL_Renderer *r, TTF_Font *big, TTF_Font *small, const char *text, int pct, int bad)
{
	int w, h;

	SDL_GetRendererOutputSize(r, &w, &h);
	SDL_SetRenderDrawColor(r, 16, 16, 18, 255);
	SDL_RenderClear(r);
	words(r, big, "Steam", w, h * 28 / 100);
	words(r, small, text, w, h * 46 / 100);
	if (bad) {
		words(r, small, "Press a button to go back", w, h * 80 / 100);
	} else {
		SDL_Rect b = { w / 4, h * 62 / 100, w / 2, h / 90 };
		SDL_SetRenderDrawColor(r, 60, 60, 64, 255);
		SDL_RenderFillRect(r, &b);
		b.w = b.w * pct / 100;
		SDL_SetRenderDrawColor(r, 235, 235, 235, 255);
		SDL_RenderFillRect(r, &b);
	}
	SDL_RenderPresent(r);
}

int main(void)
{
	char in[512], text[512] = "";
	size_t n = 0;
	int pct = 0, bad = 0, open = 1, stale = 1, w, h;
	SDL_Window *win;
	SDL_Renderer *r;
	TTF_Font *big, *small;
	SDL_Event e;

	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) || TTF_Init()) goto fail;
	win = SDL_CreateWindow("Steam", 0, 0, 0, 0, SDL_WINDOW_FULLSCREEN_DESKTOP);
	r = win ? SDL_CreateRenderer(win, -1, 0) : NULL;
	if (!r) goto fail;
	SDL_ShowCursor(SDL_DISABLE);
	SDL_GetRendererOutputSize(r, &w, &h);
	big = TTF_OpenFont(FONT, h / 9);
	small = TTF_OpenFont(FONT, h / 22);
	if (!big || !small) goto fail;
	TTF_SetFontWrappedAlign(small, TTF_WRAPPED_ALIGN_CENTER);
	for (int i = 0; i < SDL_NumJoysticks(); i++) SDL_JoystickOpen(i);

	while (open || bad) {
		struct pollfd p = { open ? STDIN_FILENO : -1, POLLIN, 0 };

		if (stale) draw(r, big, small, text, pct, bad);
		stale = 0;
		if (poll(&p, 1, 50) > 0) {
			char c;
			/* a byte at a time: a line is whole only at its end */
			while (poll(&p, 1, 0) > 0) {
				if (read(STDIN_FILENO, &c, 1) != 1) { open = 0; break; }
				if (c != '\n') {
					if (n < sizeof in - 1) in[n++] = c;
					continue;
				}
				in[n] = 0;
				n = 0;
				char *t = strchr(in, ' ');
				if (!t) continue;
				if (in[0] == '!') bad = 1;
				else pct = SDL_clamp(atoi(in), 0, 100);
				snprintf(text, sizeof text, "%s", t + 1);
				stale = 1;
			}
		}
		while (SDL_PollEvent(&e)) {
			if (e.type == SDL_QUIT) goto done;
			if (e.type == SDL_JOYBUTTONDOWN && bad) goto done;
		}
	}
done:
	SDL_Quit();
	return 0;
fail:
	fprintf(stderr, "steamui: %s\n", SDL_GetError());
	SDL_Quit();
	return 1;
}
