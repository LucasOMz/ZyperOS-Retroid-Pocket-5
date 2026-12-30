/* SPDX-License-Identifier: GPL-3.0-only */
#include "vkstart.h"

#include <stdio.h>
#include <string.h>

#include "db.h"

/* Each core's option that chooses what a game draws with: its value for
 * Vulkan, and the one that says what the core draws with where Diatom refuses
 * it Vulkan. The values are the cores' own: PPSSPP's, ARMSX2's (its
 * pcsx2-libretro/Main.cpp), SwanStation's (libretro_core_options.h),
 * Mupen64Plus-Next's, whose Vulkan renderer is paraLLEl-RDP, arqN64's
 * (mk/patches/arq_n64-shared-pictures.patch), and the two that have theirs
 * from a patch here (mk/patches/dolphin-renderer-choice.patch,
 * flycast-renderer-choice.patch). */
static const struct { const char *opt, *on, *off; } VK[] = {
	{ "ppsspp_backend",           "vulkan",   "opengl" },
	{ "armsx2_renderer",          "Vulkan",   "OpenGL" },
	{ "dolphin_renderer",         "Vulkan",   "OpenGL" },
	{ "reicast_renderer",         "vulkan",   "auto" },
	{ "swanstation_GPU_Renderer", "Vulkan",   "OpenGL" },
	{ "mupen64plus-rdp-plugin",   "parallel", "gliden64" },
	{ "arq_n64_renderer",         "vulkan",   "gl" },
};

static bool row(const char *tag, const char *file, char *key, size_t n)
{
	return tag && file && snprintf(key, n, "novulkan.%s.%s", tag, file) < (int)n;
}

void vkstart_note(const char *tag, const char *file, const char *version)
{
	char key[600];

	if (row(tag, file, key, sizeof key)) db_set_str(db_dev(), key, version);
}

bool vkstart_forget(const char *tag, const char *file)
{
	char key[600];

	return row(tag, file, key, sizeof key) && db_del(db_dev(), key);
}

bool vkstart_failed(const char *tag, const char *file, const char *version)
{
	char key[600], at[64];

	if (!row(tag, file, key, sizeof key)) return false;
	db_get_str(db_dev(), key, at, sizeof at, "");
	if (!at[0]) return false;
	if (!strcmp(at, version)) return true;
	db_del(db_dev(), key);
	return false;
}

/* What stands in for Vulkan where `opt`=`value` asks for it, else NULL */
static const char *instead(const char *opt, const char *value)
{
	size_t i;

	for (i = 0; opt && value && i < sizeof VK / sizeof VK[0]; i++)
		if (!strcmp(opt, VK[i].opt)) return strcmp(value, VK[i].on) ? NULL : VK[i].off;
	return NULL;
}

const char *vkstart_shown(const char *tag, const char *file, const char *version,
                          const char *opt, const char *value)
{
	const char *off = instead(opt, value);

	return off && vkstart_failed(tag, file, version) ? off : value;
}

bool vkstart_picked(const char *tag, const char *file, const char *opt, const char *value)
{
	return !instead(opt, value) || vkstart_forget(tag, file);
}
