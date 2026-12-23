/* A port's Graphics (src/portgfx.h): which ports have the choice, what each
 * starts with, and the system's library, over made-up ports in a folder of
 * its own. No SDL, no device.
 *
 *     make check-portgfx */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/portgfx.h"

static int fails;

#define CHECK(cond, what) do { if (!(cond)) { printf("  FAIL %s\n", what); fails++; } else printf("  ok   %s\n", what); } while (0)

static void put(const char *dir, const char *rel, const char *text)
{
	char path[1024], *slash;
	FILE *f;

	snprintf(path, sizeof path, "%s/%s", dir, rel);
	for (slash = strchr(path + strlen(dir) + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
		*slash = '\0';
		mkdir(path, 0755);
		*slash = '/';
	}
	if (!(f = fopen(path, "w"))) { printf("  FAIL cannot write %s\n", path); fails++; return; }
	fputs(text, f);
	fclose(f);
}

int main(void)
{
	char dir[] = "/tmp/portgfx-check-XXXXXX", sys[1100], key[128], cmd[1200], lib[2048];

	if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
	printf("check-portgfx: a port's Graphics row\n");

	/* An FNA port as PortMaster installs it: port.json names its script
	 * and its folder, its FNA3D one folder down */
	put(dir, "Celeste.sh", "#!/bin/bash\n");
	put(dir, "celeste/port.json", "{\"items\": [\"Celeste.sh\", \"celeste/\"], \"attr\": {\"title\": \"Celeste\"}}\n");
	put(dir, "celeste/libs/libFNA3D.so.0", "so");
	/* One with the library at its folder's top, and no port.json: its
	 * script names the folder */
	put(dir, "Brawl.sh", "#!/bin/bash\nGAMEDIR=\"/$directory/ports/brawl\"\n");
	put(dir, "brawl/libFNA3D.so.0", "so");
	/* A port that is no FNA game */
	put(dir, "Star Farm.sh", "#!/bin/bash\n");
	put(dir, "starfarm/port.json", "{\"items\": [\"Star Farm.sh\", \"starfarm/\"], \"attr\": {\"title\": \"Star Farm\"}}\n");
	put(dir, "starfarm/libs/libSDL2-2.0.so.0", "so");
	/* PortMaster's own folder is no port's, whatever is in it */
	put(dir, "PortMaster.sh", "#!/bin/bash\n");
	put(dir, "PortMaster/libs/libFNA3D.so.0", "so");

	CHECK(portgfx_fna(dir, "Celeste.sh", lib, sizeof lib) && strstr(lib, "/celeste/libs/libFNA3D.so.0"), "a port with libFNA3D.so.0 in its libs folder is an FNA game");
	CHECK(portgfx_fna(dir, "Brawl.sh", lib, sizeof lib) && strstr(lib, "/brawl/libFNA3D.so.0"), "one with it at its folder's top, the folder named by its script, too");
	CHECK(!portgfx_fna(dir, "Star Farm.sh", NULL, 0), "a port without one is not");
	CHECK(!portgfx_fna(dir, "PortMaster.sh", NULL, 0), "PortMaster is no port");
	CHECK(!portgfx_fna(dir, "Gone.sh", NULL, 0), "nor a script that is not there");

	CHECK(!strcmp(portgfx_word(NULL, "Celeste.sh"), PORTGFX_VULKAN), "Celeste, measured faster, starts with Vulkan");
	CHECK(!strcmp(portgfx_word("", "Brawl.sh"), PORTGFX_OPENGL), "a port not measured starts with OpenGL");
	CHECK(!strcmp(portgfx_word("opengl", "Celeste.sh"), PORTGFX_OPENGL), "the player's OpenGL over Celeste's start");
	CHECK(!strcmp(portgfx_word("vulkan", "Brawl.sh"), PORTGFX_VULKAN), "the player's Vulkan for another port");
	CHECK(!strcmp(portgfx_word("metal", "Brawl.sh"), PORTGFX_OPENGL), "a word that is neither is the port's start");
	CHECK(!strcmp(portgfx_other(PORTGFX_OPENGL), PORTGFX_VULKAN) && !strcmp(portgfx_other(PORTGFX_VULKAN), PORTGFX_OPENGL),
	      "each steps to the other");
	CHECK(!strcmp(portgfx_name(PORTGFX_VULKAN), "Vulkan") && !strcmp(portgfx_name(PORTGFX_OPENGL), "OpenGL"), "their names");
	portgfx_key("PRT", "Celeste.sh", key, sizeof key);
	CHECK(!strcmp(key, "graphics.PRT.Celeste.sh"), "kept as graphics.<TAG>.<file>");

	/* The note of a start with Vulkan that drew nothing */
	snprintf(sys, sizeof sys, "%s/failed", dir);
	CHECK(!portgfx_failed_key(sys, key, sizeof key), "no file: no port's Vulkan failed");
	put(dir, "failed", "graphics.PRT.Celeste.sh\n");
	CHECK(portgfx_failed_key(sys, key, sizeof key) && !strcmp(key, "graphics.PRT.Celeste.sh"), "its key, without the line's end");
	put(dir, "failed", "display.PRT\n");
	CHECK(!portgfx_failed_key(sys, key, sizeof key), "a line that is no Graphics key is none");
	put(dir, "failed", "graphics.\n");
	CHECK(!portgfx_failed_key(sys, key, sizeof key), "nor the key's start alone");
	put(dir, "failed", "");
	CHECK(!portgfx_failed_key(sys, key, sizeof key), "nor an empty file");

	/* The system's library, by $ZYPEROS_FNA3D here */
	snprintf(sys, sizeof sys, "%s/sys", dir);
	setenv("ZYPEROS_FNA3D", sys, 1);
	CHECK(!portgfx_system(), "a system without ZyperOS's FNA3D has no choice to offer");
	put(dir, "sys/libFNA3D.so.0", "");
	CHECK(!portgfx_system(), "nor one where the file is empty");
	put(dir, "sys/libFNA3D.so.0", "so");
	CHECK(portgfx_system(), "one with it has");

	snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
	if (system(cmd) != 0) printf("  (left %s)\n", dir);
	if (fails) { printf("check-portgfx: %d failure(s)\n", fails); return 1; }
	printf("check-portgfx: ok\n");
	return 0;
}
