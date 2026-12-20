/* SPDX-License-Identifier: MIT-0 */
/*
 * The recovery's PID 1, at /sbin/launchd in the RAM disk (the kernel starts that path; there is no launchd here).
 *
 *   1. The console on fds 0-2. devfs on /dev if the kernel has not mounted it.
 *   2. The RAM disk (the root, rd=md0) made writable: /var/run and /var/log live there and go with the next reset.
 *   3. The app (/sbin/sxr-app) started with a control pipe on fd 3, and started again if it dies (a crash loop backs
 *      off to one start every 10 s; the console says why each time).
 *   4. On "mount-root" from the app: the phone's HFS+ root (the USERDATA partition's block node) mounted READ ONLY at
 *      /mnt/root, which is where the Wi-Fi firmware is (/mnt/root/private/var/hakios/wifi). "umount-root" undoes it.
 *      Nothing in init writes to the phone's storage, and the root is never mounted writable.
 *   5. Every orphan reaped.
 */
#include <errno.h>
#include <stdarg.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "../plat/abi.h"

#define APP "/sbin/sxr-app"
#define ROOT_MNT "/mnt/root"
#define ROOT_FLAG "/var/run/sxr-root-mounted"

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
	char b[256];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(b, sizeof(b) - 1, fmt, ap);
	va_end(ap);
	if (n > (int)sizeof(b) - 2) n = (int)sizeof(b) - 2;
	if (n < 0) return;
	b[n++] = '\n';
	write(2, b, (size_t)n);
}

static void console(void)
{
	int fd = open("/dev/console", O_RDWR | O_NOCTTY);
	if (fd >= 0) {
		dup2(fd, 0), dup2(fd, 1), dup2(fd, 2);
		if (fd > 2) close(fd);
	}
}

static int mount_root(void)
{
	static char dev[64];
	struct sxr_hfs_args a;
	struct stat st;
	snprintf(dev, sizeof(dev), "%sUSERDATA", ABI_BLOCK_PREFIX);
	if (stat(ROOT_FLAG, &st) == 0) return 0;
	if (stat(dev, &st) != 0 || !S_ISBLK(st.st_mode)) {
		say("init: no %s: the kernel has no recovery storage (KERNEL-GAPS.md, rufs)", dev);
		return -1;
	}
	mkdir("/mnt", 0755);
	mkdir(ROOT_MNT, 0755);
	memset(&a, 0, sizeof(a));
	a.fspec = dev;
	a.journal_disable = 1;
	if (mount("hfs", ROOT_MNT, MNT_RDONLY | MNT_NOSUID | MNT_NODEV, &a) != 0) {
		say("init: the root did not mount read only: errno %d", errno);
		return -1;
	}
	int fd = open(ROOT_FLAG, O_WRONLY | O_CREAT, 0644);
	if (fd >= 0) close(fd);
	say("init: the root is mounted read only at " ROOT_MNT);
	return 0;
}

static void umount_root(void)
{
	if (unmount(ROOT_MNT, 0) == 0) {
		unlink(ROOT_FLAG);
		say("init: the root is unmounted");
	}
}

static pid_t start_app(int *ctl)
{
	int p[2];
	if (pipe(p) != 0) return -1;
	pid_t pid = fork();
	if (pid == 0) {
		close(p[0]);
		if (p[1] != 3) {
			dup2(p[1], 3);
			close(p[1]);
		}
		setsid();
		char *argv[] = { APP, 0 }, *envp[] = { "PATH=/sbin:/bin", 0 };
		execve(APP, argv, envp);
		say("init: %s could not be started: errno %d", APP, errno);
		_exit(127);
	}
	close(p[1]);
	*ctl = pid > 0 ? p[0] : -1;
	if (pid < 0) close(p[0]);
	return pid;
}

int main(void)
{
	struct stat st;
	console();
	say("init: Scion recovery's init, pid %d", getpid());
	if (stat("/dev/null", &st) != 0 && mount("devfs", "/dev", 0, "devfs") != 0) {
		say("init: devfs did not mount: errno %d", errno);
	}
	console();
	/* the RAM disk writable (it is RAM: nothing reaches the phone's storage) */
	if (mount("hfs", "/", MNT_UPDATE, 0) != 0) {
		say("init: the RAM disk stays read only (errno %d): no log file, no lock file", errno);
	}
	mkdir("/var", 0755), mkdir("/var/run", 0755), mkdir("/var/log", 0755);
	unlink(ROOT_FLAG);

	int ctl = -1, fast_deaths = 0;
	long started = 0, now = 0;
	char cmd[128];
	size_t have = 0;
	pid_t app = start_app(&ctl);
	for (;;) {
		struct pollfd p = { ctl, POLLIN, 0 };
		int r = poll(&p, ctl >= 0 ? 1 : 0, 1000);
		now++;
		if (r > 0 && ctl >= 0) {
			ssize_t n = read(ctl, cmd + have, sizeof(cmd) - 1 - have);
			if (n <= 0) {
				close(ctl);
				ctl = -1;
			} else {
				have += (size_t)n;
				cmd[have] = 0;
				char *nl;
				while ((nl = strchr(cmd, '\n')) != 0) {
					*nl = 0;
					if (strcmp(cmd, "mount-root") == 0) mount_root();
					else if (strcmp(cmd, "umount-root") == 0) umount_root();
					else say("init: unknown request \"%.40s\"", cmd);
					size_t used = (size_t)(nl - cmd) + 1;
					memmove(cmd, nl + 1, have - used + 1);
					have -= used;
				}
				if (have == sizeof(cmd) - 1) have = 0;
			}
		}
		int status;
		pid_t dead;
		while ((dead = waitpid(-1, &status, WNOHANG)) > 0) {
			if (dead != app) continue;
			say("init: the app ended (%s %d)", WIFEXITED(status) ? "exit" : "signal",
			    WIFEXITED(status) ? WEXITSTATUS(status) : WTERMSIG(status));
			app = -1;
			fast_deaths = now - started < 10 ? fast_deaths + 1 : 0;
		}
		if (app < 0 && (fast_deaths < 3 || now - started >= 10)) {
			if (ctl >= 0) close(ctl);
			ctl = -1;
			app = start_app(&ctl);
			started = now;
		}
	}
}
