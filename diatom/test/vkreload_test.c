/* A game whose Vulkan start failed, loaded once more (src/core.c,
 * diatom_core_start): a core that stays open is initialized again, one that
 * runs one game per load is opened again too, with its callbacks given to it
 * anew, or the game never started. argv: the two cores (vkreload_core.c). */
#include <stdio.h>
#include <string.h>

#include "corefail.h"
#include "diatom.h"
#include "loading.h"
#include "procstate.h"

int g_seen_init, g_seen_load, g_seen_env;   /* the core's (-rdynamic) */
static int g_fails, g_starts, g_forgot;
static bool g_vk_failed;

void diatom_hw_load_begin(void) { g_vk_failed = false; }
bool diatom_hw_vulkan_failed(void) { return g_vk_failed; }
bool diatom_hw_active(void) { return true; }
void diatom_hw_unload(void) {}
void diatom_hw_end(void) {}
/* The first start is on Vulkan and fails as hw.c leaves it: the core ended */
bool diatom_hw_start(diatom_core *c)
{
	if (g_starts++) return true;
	c->unload_game();
	c->deinit();
	c->initialized = false;
	g_vk_failed = true;
	return false;
}
void diatom_options_forget(const void *o) { (void)o; g_forgot++; }
void diatom_env_rebind(diatom_core *c) { c->set_environment(NULL); }
void diatom_env_pixfmt_begin(void) {}
void diatom_env_pixfmt_settle(diatom_core *c) { (void)c; }
void diatom_env_rotation_begin(void) {}
void diatom_env_set_game_info_ext(const struct retro_game_info_ext *e) { (void)e; }
void diatom_cheevos_reset(void) {}
void diatom_cheevos_resolve(diatom_core *c) { (void)c; }
void diatom_gbclock_note(const uint8_t *r, size_t n) { (void)r; (void)n; }
void diatom_loading_progress(double p) { (void)p; }
void diatom_loading_stage(loadpic_stage s) { (void)s; }
void ps_before_start(void) {}
void pc_starts(void) {}
void pc_ended(void) {}
const char *diatom_options_get(const char *key) { (void)key; return NULL; }
void diatom_zip_on_progress(void (*fn)(double)) { (void)fn; }
bool diatom_zip_load(const char *p, void **o, size_t *n, char *m, size_t k)
{
	(void)p; (void)o; (void)n; (void)m; (void)k;
	return false;
}
void diatom_mic_reset(void) {}
void diatom_rumble_reset(void) {}
void diatom_sgb_apply(const uint8_t *r, size_t n) { (void)r; (void)n; }
bool diatom_zip_damaged(void) { return false; }
bool diatom_zip_is(const char *p) { (void)p; return false; }

static void check(const char *name, bool ok)
{
	printf("  %s %s\n", ok ? "ok  " : "FAIL", name);
	if (!ok) g_fails++;
}

static void one(const char *path, bool reopened)
{
	diatom_core *c;

	g_seen_init = g_seen_load = g_seen_env = g_starts = g_forgot = 0;
	c = diatom_core_resident(path);
	check("the core opens", c != NULL);
	if (!c) return;
	check("the game starts, the second time", diatom_core_start(c, "/dev/null"));
	check("it was loaded twice", g_seen_load == 2 && c->game_loaded && c->initialized);
	check(reopened ? "from a core opened again" : "from the core that stayed open",
	      g_seen_init == (reopened ? 1 : 2) && g_forgot == reopened);
	check(reopened ? "which has its callbacks" : "with the callbacks it had", g_seen_env == reopened);
	diatom_core_stop(c);
}

int main(int argc, char **argv)
{
	if (argc < 3) return 2;
	printf("a core that stays open\n");
	one(argv[1], false);
	printf("a core of one game per load\n");
	one(argv[2], true);
	printf(g_fails ? "vkreload: %d failed\n" : "ok: a failed Vulkan start loads again\n", g_fails);
	return g_fails != 0;
}
