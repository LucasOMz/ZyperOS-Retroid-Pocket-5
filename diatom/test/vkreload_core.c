/* A core for vkreload_test.c: NAME is its library_name, and it says how many
 * times it was initialized and loaded since it was opened. */
#include <string.h>

#include "libretro.h"

extern int g_seen_init, g_seen_load, g_seen_env;
static int g_static;   /* what an unload alone puts back */

void retro_init(void) { g_seen_init = ++g_static; }
void retro_deinit(void) {}
unsigned retro_api_version(void) { return RETRO_API_VERSION; }
void retro_get_system_info(struct retro_system_info *i)
{
	memset(i, 0, sizeof *i);
	i->library_name = NAME;
	i->library_version = "1";
	i->valid_extensions = "x";
	i->need_fullpath = true;
}
void retro_get_system_av_info(struct retro_system_av_info *a) { memset(a, 0, sizeof *a); }
void retro_set_environment(retro_environment_t f) { (void)f; g_seen_env++; }
void retro_set_video_refresh(retro_video_refresh_t f) { (void)f; }
void retro_set_audio_sample(retro_audio_sample_t f) { (void)f; }
void retro_set_audio_sample_batch(retro_audio_sample_batch_t f) { (void)f; }
void retro_set_input_poll(retro_input_poll_t f) { (void)f; }
void retro_set_input_state(retro_input_state_t f) { (void)f; }
void retro_set_controller_port_device(unsigned p, unsigned d) { (void)p; (void)d; }
void retro_reset(void) {}
void retro_run(void) {}
size_t retro_serialize_size(void) { return 0; }
bool retro_serialize(void *d, size_t n) { (void)d; (void)n; return false; }
bool retro_unserialize(const void *d, size_t n) { (void)d; (void)n; return false; }
void retro_cheat_reset(void) {}
void retro_cheat_set(unsigned i, bool e, const char *c) { (void)i; (void)e; (void)c; }
bool retro_load_game(const struct retro_game_info *g) { (void)g; g_seen_load++; return true; }
bool retro_load_game_special(unsigned t, const struct retro_game_info *g, size_t n) { (void)t; (void)g; (void)n; return false; }
void retro_unload_game(void) {}
unsigned retro_get_region(void) { return 0; }
void *retro_get_memory_data(unsigned i) { (void)i; return NULL; }
size_t retro_get_memory_size(unsigned i) { (void)i; return 0; }
