/* SPDX-License-Identifier: GPL-3.0-only */
/* See btjob.h. */
#include "btjob.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/types.h>
#include <unistd.h>

#include "i18n.h"
#include "spawn.h"

static char g_file[256]    = BTJOB_FILE;
static char g_program[256] = "/proc/self/exe";
static char g_adapter[256] = "/sys/class/bluetooth/hci0";
static char g_lock[256]    = BTJOB_LOCK;

static btjob g_job;          /* the last one known of */
static long  g_pid;          /* its process, from its start or its file */
static bool  g_read;         /* a job from before this launcher was looked for */

void btjob_paths(const char *file, const char *program, const char *adapter,
                 const char *lock)
{
	if (file)    snprintf(g_file, sizeof g_file, "%s", file);
	if (program) snprintf(g_program, sizeof g_program, "%s", program);
	if (adapter) snprintf(g_adapter, sizeof g_adapter, "%s", adapter);
	if (lock)    snprintf(g_lock, sizeof g_lock, "%s", lock);
	memset(&g_job, 0, sizeof g_job);
	g_pid = 0;
	g_read = false;
}

/* One line: id, kind, running, connecting, err, count, pid, address or "-".
 * Written beside and renamed over, so a reader never has half of it. */
static bool put(const btjob *j, long pid)
{
	char tmp[300];
	FILE *f;

	snprintf(tmp, sizeof tmp, "%s.tmp", g_file);
	if (!(f = fopen(tmp, "w"))) return false;
	fprintf(f, "%ld %d %d %d %d %d %ld %s\n", j->id, (int)j->kind, j->running ? 1 : 0,
	        j->connecting ? 1 : 0, (int)j->err, j->count, pid, j->mac[0] ? j->mac : "-");
	if (fclose(f) != 0) { unlink(tmp); return false; }
	return rename(tmp, g_file) == 0;
}

static bool get(btjob *j, long *pid)
{
	int kind, running, connecting, err, n;
	char mac[BT_MAC_MAX];
	FILE *f = fopen(g_file, "r");

	if (!f) return false;
	memset(j, 0, sizeof *j);
	n = fscanf(f, "%ld %d %d %d %d %d %ld %17s", &j->id, &kind, &running, &connecting, &err,
	           &j->count, pid, mac);
	fclose(f);
	if (n != 8 || kind <= BTJOB_NONE || kind > BTJOB_OTHERS || err < BT_OK || err > BT_DIED)
		return false;
	j->kind = (btjob_kind)kind;
	j->running = running != 0;
	j->connecting = connecting != 0;
	j->err = (bt_err)err;
	if (bt_mac_valid(mac)) snprintf(j->mac, sizeof j->mac, "%s", mac);
	return true;
}

/* Whether `pid` is still the job. On Linux by its own arguments too, since a
 * number can be another program's by now. */
static bool alive(long pid)
{
	if (pid <= 0 || (kill((pid_t)pid, 0) != 0 && errno == ESRCH)) return false;
#ifdef __linux__
	{
		char path[64], args[512];
		size_t n, i;
		FILE *f;

		snprintf(path, sizeof path, "/proc/%ld/cmdline", pid);
		if (!(f = fopen(path, "r"))) return false;
		n = fread(args, 1, sizeof args - 1, f);
		fclose(f);
		args[n] = '\0';
		for (i = 0; i < n; i += strlen(args + i) + 1)
			if (!strcmp(args + i, BTJOB_ARG)) return true;
		return false;
	}
#else
	return true;
#endif
}

btjob btjob_look(void)
{
	btjob j;
	long pid = 0;
	bool here;

	if (!g_read) {
		/* A job another launcher started, still at work or just done */
		g_read = true;
		if (get(&j, &pid)) { g_job = j; g_pid = pid; }
	}
	if (!g_job.running) return g_job;

	/* The process first and the file after it: a job writes its end and then
	 * goes, so one that is gone has said all it ever will */
	here = alive(g_pid);
	if (get(&j, &pid) && j.id == g_job.id) g_job = j;
	if (g_job.running && !here) {
		fprintf(stderr, "bt: job %d ended with nothing said\n", (int)g_job.kind);
		g_job.running = false;
		g_job.err = BT_DIED;
		put(&g_job, 0);
	}
	return g_job;
}

bool btjob_start(btjob_kind kind, const char *mac, const char *root, const char *userdata)
{
	static int made;
	char id[32], what[16];
	char *argv[9];
	btjob j = { 0 };
	long pid;

	if (kind <= BTJOB_NONE || kind > BTJOB_OTHERS || btjob_look().running) return false;
	if (kind != BTJOB_ON && kind != BTJOB_OFF && !bt_mac_valid(mac)) return false;
	/* No other job's: this launcher's number and one more each time */
	j.id = (long)getpid() * 1000 + ++made % 1000;
	j.kind = kind;
	j.running = true;
	if (mac) snprintf(j.mac, sizeof j.mac, "%s", mac);
	snprintf(id, sizeof id, "%ld", j.id);
	snprintf(what, sizeof what, "%d", (int)kind);
	argv[0] = g_program;
	argv[1] = (char *)BTJOB_ARG;
	argv[2] = g_file;
	argv[3] = id;
	argv[4] = what;
	argv[5] = (char *)(j.mac[0] ? j.mac : "-");
	argv[6] = (char *)(root ? root : "");
	argv[7] = (char *)(userdata ? userdata : "");
	argv[8] = NULL;
	pid = spawn_detached(argv, NULL, NULL);
	if (pid < 0) {
		fprintf(stderr, "bt: job %d could not start: %s\n", (int)kind, strerror(errno));
		j.running = false;
		j.err = BT_DIED;
	}
	g_job = j;
	g_pid = pid;
	return pid >= 0;
}

const char *btjob_why(const btjob *j)
{
	bt_err e = j->running ? BT_OK : j->err;

	if (e == BT_DIED)
		e = j->kind == BTJOB_ON      ? BT_NOT_UP
		  : j->kind == BTJOB_PAIR    ? (j->connecting ? BT_NO_CONNECT : BT_PAIR_FAILED)
		  : j->kind == BTJOB_CONNECT ? BT_NO_CONNECT
		  : j->kind == BTJOB_FORGET  ? BT_NOT_UNPAIRED : BT_OK;
	return bt_err_text(e);
}

/* What the system's script does now, whoever started it: BT_TURN_UP or DOWN,
 * or OFF when nobody runs it. The lock goes with its process, so a script that
 * was killed leaves none. Ours is given back at once: a script that comes in
 * between waits that long. */
static bt_turn_state script_now(void)
{
	char word[8] = "";
	bool held;
	int fd = open(g_lock, O_RDONLY | O_CLOEXEC);

	if (fd < 0) return BT_TURN_OFF;
	held = flock(fd, LOCK_SH | LOCK_NB) != 0 && errno == EWOULDBLOCK;
	if (held && read(fd, word, sizeof word - 1) < 0) word[0] = '\0';
	close(fd);
	return !held ? BT_TURN_OFF : !strncmp(word, "stop", 4) ? BT_TURN_DOWN : BT_TURN_UP;
}

bt_turn_state bt_turn_now(const char **why)
{
	const btjob j = btjob_look();
	bt_turn_state script;

	if (why) *why = NULL;
	if (j.running && j.kind == BTJOB_ON)  return BT_TURN_UP;
	if (j.running && j.kind == BTJOB_OFF) return BT_TURN_DOWN;
	if ((script = script_now()) != BT_TURN_OFF) return script;
	/* The adapter comes with the stack and goes with it (bt_up, bt_down) */
	if (access(g_adapter, F_OK) == 0) return BT_TURN_ON;
	if (j.kind == BTJOB_ON && j.err != BT_OK) {
		if (why) *why = btjob_why(&j);
		return BT_TURN_FAILED;
	}
	return BT_TURN_OFF;
}

/* ---- in the job's own process -------------------------------------------- */

static btjob g_me;

static void me_connecting(void)
{
	g_me.connecting = true;
	put(&g_me, (long)getpid());
}

int btjob_main(int argc, char *argv[], btjob_work work)
{
	if (argc < 8) return 2;
	snprintf(g_file, sizeof g_file, "%s", argv[2]);
	g_me.id = atol(argv[3]);
	g_me.kind = (btjob_kind)atoi(argv[4]);
	g_me.running = true;
	if (bt_mac_valid(argv[5])) snprintf(g_me.mac, sizeof g_me.mac, "%s", argv[5]);
	put(&g_me, (long)getpid());
	g_me.err = work(g_me.kind, g_me.mac, argv[6], argv[7], me_connecting, &g_me.count);
	g_me.running = false;
	return put(&g_me, (long)getpid()) ? 0 : 1;
}
