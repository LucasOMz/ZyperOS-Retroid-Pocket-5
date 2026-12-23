/* SPDX-License-Identifier: GPL-3.0-only */
/* Graphics, a port's own row: src/portgfx.h */
#include "portgfx.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "card2io.h"
#include "portinfo.h"

#define FNA3D_LIB "libFNA3D.so.0"
#define FNA3D_SYSTEM "/usr/lib/fna3d"

/* A port goes here with a measure, same scene and picture checked:
 * - Celeste.sh: title screen 38.7 fps, 28.2 with OpenGL ES (GKD Pixel 2,
 *   2026-12-22)
 * TMNT: Shredder's Revenge stays out: 56.7 fps against 59.4. */
static const char *const MEASURED[] = { "Celeste.sh" };

bool portgfx_system(void)
{
	const char *dir = getenv("ZYPEROS_FNA3D");
	char path[512];
	struct stat st;

	snprintf(path, sizeof path, "%s/%s", dir && dir[0] ? dir : FNA3D_SYSTEM, FNA3D_LIB);
	return stat(path, &st) == 0 && st.st_size > 0;
}

static bool has_lib(const char *folder, char *lib, size_t n)
{
	char path[2048];

	snprintf(path, sizeof path, "%s/%s", folder, FNA3D_LIB);
	if (card2io_access(path, F_OK) != 0) return false;
	if (lib) snprintf(lib, n, "%s", path);
	return true;
}

bool portgfx_fna(const char *dir, const char *script, char *lib, size_t n)
{
	char (*mine)[PI_NAME] = malloc(PI_ITEMS * sizeof *mine);
	pi_port *ports = malloc(PI_MAX * sizeof *ports);
	bool found = false;
	int np, nm, i;

	if (mine && ports && !pi_runtime(script)) {
		np = pi_scan(dir, ports, PI_MAX);
		nm = pi_folders(dir, ports, np, script, mine, PI_ITEMS);
		for (i = 0; i < nm && !found; i++) {
			char folder[1024], sub[1024 + 256 + 2];
			struct dirent *e;
			DIR *d;

			snprintf(folder, sizeof folder, "%s/%s", dir, mine[i]);
			if (has_lib(folder, lib, n)) { found = true; break; }
			if (!(d = card2io_opendir(folder))) continue;
			while (!found && (e = readdir(d))) {
				if (e->d_name[0] == '.') continue;
				snprintf(sub, sizeof sub, "%s/%s", folder, e->d_name);
				found = has_lib(sub, lib, n);
			}
			closedir(d);
		}
	}
	free(mine);
	free(ports);
	return found;
}

bool portgfx_measured(const char *script)
{
	size_t i;

	for (i = 0; i < sizeof MEASURED / sizeof MEASURED[0]; i++)
		if (!strcmp(script, MEASURED[i])) return true;
	return false;
}

const char *portgfx_word(const char *kept, const char *script)
{
	if (kept && !strcmp(kept, PORTGFX_VULKAN)) return PORTGFX_VULKAN;
	if (kept && !strcmp(kept, PORTGFX_OPENGL)) return PORTGFX_OPENGL;
	return portgfx_measured(script) ? PORTGFX_VULKAN : PORTGFX_OPENGL;
}

const char *portgfx_other(const char *word)
{
	return !strcmp(word, PORTGFX_VULKAN) ? PORTGFX_OPENGL : PORTGFX_VULKAN;
}

const char *portgfx_name(const char *word)
{
	return !strcmp(word, PORTGFX_VULKAN) ? "Vulkan" : "OpenGL";
}

#define KEY_START "graphics."

void portgfx_key(const char *tag, const char *file, char *out, size_t n)
{
	snprintf(out, n, KEY_START "%s.%s", tag, file);
}

bool portgfx_failed_key(const char *path, char *out, size_t n)
{
	FILE *f = fopen(path, "r");
	bool ok;

	if (!f) return false;
	ok = fgets(out, (int)n, f) != NULL;
	fclose(f);
	if (!ok) return false;
	out[strcspn(out, "\r\n")] = '\0';
	return !strncmp(out, KEY_START, strlen(KEY_START)) && out[strlen(KEY_START)];
}
