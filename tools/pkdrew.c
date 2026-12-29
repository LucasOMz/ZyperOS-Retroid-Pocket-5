/* SPDX-License-Identifier: GPL-3.0-only */
/* Whether the port has drawn. See tools/pkdrew.h. */
#include "pkdrew.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* The session of process `pid`, 0 when it is gone or over (a zombie) */
static int session_of(const char *proc, int pid)
{
	char path[300], line[512], state, *p;
	int parent, group, session = 0;
	size_t n;
	FILE *f;

	snprintf(path, sizeof path, "%s/%d/stat", proc, pid);
	if (!(f = fopen(path, "r"))) return 0;
	n = fread(line, 1, sizeof line - 1, f);
	fclose(f);
	line[n] = 0;
	/* After the name, which may hold spaces and parentheses */
	if (!(p = strrchr(line, ')')) ||
	    sscanf(p + 1, " %c %d %d %d", &state, &parent, &group, &session) != 4) return 0;
	return state == 'Z' || state == 'X' ? 0 : session;
}

static bool has_graphics(const char *proc, int pid)
{
	char dir[300], link[600], target[64];
	bool has = false;
	struct dirent *e;
	DIR *d;

	snprintf(dir, sizeof dir, "%s/%d/fd", proc, pid);
	if (!(d = opendir(dir))) return false;
	while (!has && (e = readdir(d))) {
		ssize_t n;

		if (e->d_name[0] == '.') continue;
		snprintf(link, sizeof link, "%s/%s", dir, e->d_name);
		if ((n = readlink(link, target, sizeof target - 1)) <= 0) continue;
		target[n] = 0;
		has = !strncmp(target, "/dev/dri/", 9) || !strcmp(target, "/dev/fb0");
	}
	closedir(d);
	return has;
}

long pk_drew_wait(const pk_drew *d, long now)
{
	return d->next > now ? d->next - now : 0;
}

bool pk_drew_on(const pk_drew *d, const char *proc)
{
	return d->drew && session_of(proc, d->group) != 0;
}

int pk_drew_look(pk_drew *d, const char *proc, int group, long now)
{
	int pid[PK_DREW_PIDS], n = 0, session, found = 0;
	struct dirent *e;
	DIR *p;

	d->next = now + PK_DREW_MS;
	if (group != d->group) {
		d->group = group;
		d->drew = false;
		d->n = 0;
	}
	if (group <= 1 || d->drew || !(session = session_of(proc, group)) || !(p = opendir(proc))) return 0;
	while (!found && n < PK_DREW_PIDS && (e = readdir(p))) {
		int one = atoi(e->d_name), i;

		if (one <= 1 || session_of(proc, one) != session || !has_graphics(proc, one)) continue;
		pid[n++] = one;
		for (i = 0; i < d->n; i++)
			if (d->pid[i] == one) found = one;
	}
	closedir(p);
	memcpy(d->pid, pid, sizeof pid[0] * (size_t)n);
	d->n = n;
	d->drew = found != 0;
	return found;
}
