/* SPDX-License-Identifier: MIT-0 */
/*
 * The recovery's program: started by init (init/init.c), it owns the panel and the keys, and runs everything that
 * takes time in a child process (a "job") so that the screen keeps answering: a scan, a join, fetching a MANIFEST, an
 * install, the root's identity. The USB protocol has a child of its own for as long as the recovery runs. Children
 * tell the app what happens as lines on a pipe:
 *
 *   L <level> <text>                    a log line
 *   S <key> <value>                     a result (the network joined, a MANIFEST field, the root's identity ...)
 *   N <bars> <secure> <supported> <ssid> one network heard by a scan
 *   P <phase> <chunk> <chunks> <bytes> <total> <hash state>   install progress (net/channel.h)
 *   E <why>                             the job failed
 *   D                                   the job is done
 *
 * Writes need a confirm on the screen: the install's dialog for Wi-Fi, and for USB the "allow writes" dialog, which
 * creates the flag file the USB child's may_write() looks for. flash/ is the only writer either way.
 */
#include "ui.h"
#include "../common/crypto.h"
#include "../common/log.h"
#include "../flash/flash.h"
#include "../net/channel_flash.h"
#include "../net/dhcp.h"
#include "../net/link.h"
#include "../net/wpa.h"
#include "../plat/plat.h"
#include "../usb/server.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define FONT_DIR "/usr/share/sxr/fonts/"
#define USB_ARMED "/var/run/sxr-usb-armed"
#define LOG_FILE "/var/run/sxr.log"
#define VERSION "v0.1"

extern const struct blkdev_ops blkdev_xnu_ops;

static struct ui_state S;
static struct canvas C;
static struct plat_fb FB;
static struct ui_fonts F;
static int redraw_all = 1;

/* ---- what the app keeps between jobs ---------------------------------------------------------------------- */

static struct {
	char ssid[33], pass[64];
	uint32_t dns;
	int editing;                    /* the keyboard is for: 1 the passphrase, 2 the URL */
	int log_fd;
} A = { .log_fd = -1 };

struct job {
	pid_t pid;
	int fd;
	char buf[1024];
	size_t have;
	const char *name;
};
static struct job J = { -1, -1, { 0 }, 0, 0 }, U = { -1, -1, { 0 }, 0, 0 };

/* ---- the child's side ------------------------------------------------------------------------------------- */

static int out_fd = -1;

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
	char line[512];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(line, sizeof(line) - 1, fmt, ap);
	va_end(ap);
	if (n < 0) {
		return;
	}
	if ((size_t)n > sizeof(line) - 2) {
		n = (int)sizeof(line) - 2;
	}
	for (int i = 0; i < n; i++) {
		if (line[i] == '\n') {
			line[i] = ' ';
		}
	}
	line[n++] = '\n';
	write(out_fd, line, (size_t)n);
}

/* the radio's firmware is on the phone's root: init mounts it read only (fd 3 is init's control pipe) */
static void ask_root(void)
{
	if (access("/var/run/sxr-root-mounted", F_OK) == 0 || write(3, "mount-root\n", 11) != 11) {
		return;
	}
	for (int i = 0; i < 50 && access("/var/run/sxr-root-mounted", F_OK) != 0; i++) {
		usleep(100000);
	}
}

static int bars(int rssi) { return rssi >= -69 ? 3 : rssi >= -84 ? 2 : 1; }     /* iOS 27's thresholds */

static int job_scan(void)
{
	static struct link_bss b[32];
	struct link_ops l;
	int n = 0;
	ask_root();
	if (link_xnu_init(&l) != 0 || l.scan(l.ctx, b, 32, &n) != 0) {
		say("E the radio did not scan (is its firmware on the root? see Logs)");
		return 1;
	}
	for (int i = 0; i < n; i++) {
		const char *w = 0;
		int open = b[i].rsne_len == 0, ok = open || rsne_check(b[i].rsne, b[i].rsne_len, &w) == 0;
		say("N %d %d %d %s", bars(b[i].rssi), !open, ok, b[i].ssid);
	}
	say("L 0 a scan heard %d networks", n);
	return 0;
}

static int job_join(const char *ssid, const char *pass)
{
	static struct link_bss b[32];
	struct link_ops l;
	struct ip_config ip;
	uint8_t pmk[32];
	const char *why = 0;
	int n = 0, best = -1;

	ask_root();
	if (link_xnu_init(&l) != 0 || l.scan(l.ctx, b, 32, &n) != 0) {
		say("E the radio did not scan");
		return 1;
	}
	for (int i = 0; i < n; i++) {
		if (strcmp(b[i].ssid, ssid) == 0 && (best < 0 || b[i].rssi > b[best].rssi)) {
			best = i;
		}
	}
	if (best < 0) {
		say("E \"%s\" is not in range", ssid);
		return 1;
	}
	if (b[best].rsne_len && rsne_check(b[best].rsne, b[best].rsne_len, &why) != 0) {
		say("E %s", why);
		return 1;
	}
	say("L 0 joining %s (%d dBm)", ssid, b[best].rssi);
	wpa_psk_pmk(pass, (const uint8_t *)ssid, strlen(ssid), pmk);
	int r = l.join_pmk(l.ctx, &b[best], b[best].rsne_len ? pmk : 0, 30000);
	memset(pmk, 0, sizeof(pmk));
	if (r != 0) {
		say("E %s", r == -21 ? "the passphrase is wrong" : r == -9 ? "the access point did not answer in time" :
		    "the access point refused the join");
		return 1;
	}
	if (dhcp_run(&l, (uint32_t)plat_ms() * 2654435761u, &ip, &why) != 0 || l.configure(l.ctx, &ip) != 0) {
		say("E joined, but no address: %s", why ? why : "the interface refused it");
		return 1;
	}
	const uint8_t *a = (const uint8_t *)&ip.addr;
	say("S wifi %s", ssid);
	say("S bars %d", bars(b[best].rssi));
	say("S detail Connected · %s · %u.%u.%u.%u", b[best].rsne_len ? "WPA2" : "open", a[0], a[1], a[2], a[3]);
	say("S dns %u", ip.dns);
	say("L 1 joined %s as %u.%u.%u.%u", ssid, a[0], a[1], a[2], a[3]);
	return 0;
}

static int job_manifest(const char *base)
{
	static char text[16384];
	struct net_dialer d;
	struct url u, mu;
	struct http_body body;
	struct manifest m;
	const char *why = 0;
	char hex[65];

	plat_dialer(&d, A.dns);
	if (url_parse(base, &u, &why) != 0 || url_join(&u, "MANIFEST", &mu) != 0) {
		say("E %s", why ? why : "that is not a channel URL");
		return 1;
	}
	if (http_get(&d, &mu, 0, 0, &body, &why) != 0) {
		say("E MANIFEST: %s", why);
		return 1;
	}
	long n = 0, r;
	while ((r = http_read(&body, text + n, sizeof(text) - 1 - (size_t)n)) > 0) {
		n += r;
	}
	http_close(&body);
	if (r < 0 || manifest_parse(text, (size_t)n, &m, &why) != 0) {
		say("E MANIFEST refused: %s", why ? why : "it could not be read whole");
		return 1;
	}
	say("S m_name %s", m.name);
	hex_encode(m.boot_sha256, 32, hex);
	say("S m_boot %s", hex);
	if (m.has_root) {
		hex_encode(m.root_chunks_sha256, 32, hex);
	}
	say("S m_root %s", m.has_root ? hex : "");
	say("S m_sk %s", m.sk_commit);
	say("S m_xnu %s", m.xnu_commit);
	say("S m_note %s", m.note);
	say("S manifest 1");
	return 0;
}

static void install_progress(void *ctx, const struct channel_progress *p)
{
	(void)ctx;
	say("P %d %u %u %llu %llu %s", p->phase, p->chunk, p->chunks, (unsigned long long)p->bytes,
	    (unsigned long long)p->total, p->hash_state ? p->hash_state : "");
}

static int job_install(const char *base)
{
	static uint8_t hashes[4096][32];
	struct net_dialer d;
	struct channel_flash cf;
	struct channel_target t;
	struct manifest m;
	char why[160];
	struct channel_bufs bufs = { malloc(64u << 20), 64u << 20, malloc(ROOT_CHUNK_BYTES), ROOT_CHUNK_BYTES, hashes, 4096 };

	if (!bufs.boot || !bufs.chunk) {
		say("E not enough memory for a 64 MiB chunk");
		return 1;
	}
	plat_dialer(&d, A.dns);
	if (channel_flash_target(&cf, &blkdev_xnu_ops, 0, ROOT_CHUNK_BYTES, &t) != 0) {
		say("E %s", cf.why);
		return 1;
	}
	int r = channel_install(&d, base, &t, &bufs, install_progress, 0, &m, why);
	channel_flash_close(&cf);
	if (r != 0) {
		say("E %s%s%s", why, cf.why[0] ? " — " : "", cf.why);
		return 1;
	}
	say("L 1 %s installed: BOOT and USERDATA written and read back", m.name);
	return 0;
}

static int job_identity(void)
{
	struct flash f;
	static uint8_t h[2048][32];
	struct chunk_list cl = { 0, h, 2048 };
	uint8_t id[32];
	char hex[65];

	if (flash_open(&f, &blkdev_xnu_ops, 0, "USERDATA") != FLASH_OK) {
		say("E USERDATA: %s", f.why);
		return 1;
	}
	uint64_t size = f.part.blocks * f.part.block_size - (64ull << 20);
	cl.count = (uint32_t)(size / ROOT_CHUNK_BYTES);
	struct part p = f.part;
	flash_close(&f);
	for (uint32_t i = 0; i < cl.count && i < cl.capacity; i++) {
		if (flash_hash_range(&blkdev_xnu_ops, 0, &p, (uint64_t)i * ROOT_CHUNK_BYTES, ROOT_CHUNK_BYTES, h[i]) != FLASH_OK) {
			say("E chunk %u could not be read", i);
			return 1;
		}
		say("P %d %u %u 0 0 hashing", CH_VERIFY, i + 1, cl.count);
	}
	chunks_identity(&cl, id);
	hex_encode(id, 32, hex);
	say("S identity %s", hex);
	say("S root_detail %u chunks of 64 MiB, the console tail left out", cl.count);
	return 0;
}

/* ---- the USB child ---------------------------------------------------------------------------------------- */

static int usb_fd = -1;
static long u_write(void *c, const void *b, size_t n)
{
	(void)c;
	size_t done = 0;
	while (done < n) {
		struct pollfd p = { usb_fd, POLLOUT, 0 };
		if (poll(&p, 1, 10000) <= 0) {
			return -1;
		}
		ssize_t w = write(usb_fd, (const uint8_t *)b + done, n - done);
		if (w < 0 && errno != EAGAIN) {
			return -1;
		}
		done += w > 0 ? (size_t)w : 0;
	}
	return (long)n;
}
static int u_reboot(void *c, int t) { (void)c; say("S reboot %d", t); usleep(200000); return plat_reboot(t); }
static const char *u_log(void *c)
{
	static char tail[16384];
	(void)c;
	int fd = open(LOG_FILE, O_RDONLY);
	if (fd < 0) {
		return "";
	}
	off_t end = lseek(fd, 0, SEEK_END), from = end > (off_t)sizeof(tail) - 1 ? end - (off_t)sizeof(tail) + 1 : 0;
	ssize_t n = pread(fd, tail, sizeof(tail) - 1, from);
	close(fd);
	tail[n > 0 ? n : 0] = 0;
	return tail;
}
static void u_progress(void *c, const char *what, uint64_t done, uint64_t total)
{
	(void)c;
	say("S usb_last %s: %llu of %llu MiB", what, (unsigned long long)(done >> 20), (unsigned long long)(total >> 20));
}
static int u_may_write(void *c) { (void)c; return access(USB_ARMED, F_OK) == 0; }

static int job_usb(void)
{
	static struct usb_server srv;
	static uint8_t buf[65536];
	struct usb_env env = { &blkdev_xnu_ops, 0, ROOT_CHUNK_BYTES, malloc(ROOT_CHUNK_BYTES), ROOT_CHUNK_BYTES,
		plat_device(), VERSION, 0, u_write, u_reboot, u_log, u_progress, u_may_write };
	usb_fd = plat_usb_fd();
	if (usb_fd < 0 || !env.piece) {
		say("S usb_status No USB channel in this kernel");
		say("L 2 no USB protocol: the kernel has no USB serial pipe for user space");
		return 1;
	}
	usb_server_init(&srv, &env);
	say("S usb_status Waiting for the host");
	uint64_t frames = 0;
	for (;;) {
		struct pollfd p = { usb_fd, POLLIN, 0 };
		if (poll(&p, 1, -1) <= 0) {
			continue;
		}
		ssize_t n = read(usb_fd, buf, sizeof(buf));
		if (n <= 0) {
			usleep(100000);
			continue;
		}
		usb_server_feed(&srv, buf, (size_t)n);
		if (srv.frames != frames) {
			if (frames == 0) {
				say("S usb_status A host is talking to this phone");
			}
			frames = srv.frames;
		}
	}
}

static int job_usb_headless(void)
{
	out_fd = 2;     /* no app to tell: the console */
	return job_usb();
}

/* ---- the parent's side ------------------------------------------------------------------------------------- */

static int start(struct job *j, const char *name, int (*fn)(void *), void *arg)
{
	int p[2];
	if (j->pid > 0 || pipe(p) != 0) {
		return -1;
	}
	pid_t pid = fork();
	if (pid < 0) {
		close(p[0]), close(p[1]);
		return -1;
	}
	if (pid == 0) {
		close(p[0]);
		out_fd = p[1];
		_exit(fn(arg));
	}
	close(p[1]);
	fcntl(p[0], F_SETFL, O_NONBLOCK);
	j->pid = pid, j->fd = p[0], j->have = 0, j->name = name;
	return 0;
}

static int f_scan(void *a) { (void)a; return job_scan(); }
static int f_join(void *a) { (void)a; return job_join(A.ssid, A.pass); }
static int f_manifest(void *a) { (void)a; return job_manifest(S.url); }
static int f_install(void *a) { (void)a; return job_install(S.url); }
static int f_identity(void *a) { (void)a; return job_identity(); }
static int f_usb(void *a) { (void)a; return job_usb(); }

static void log_sink(const char *line, size_t n)
{
	plat_console(line, n);
	if (A.log_fd < 0) {
		A.log_fd = open(LOG_FILE, O_WRONLY | O_CREAT | O_APPEND, 0644);
	}
	if (A.log_fd >= 0) {
		write(A.log_fd, line, n);
	}
}

static void refresh_logs(void)
{
	static struct log_line l[64];
	int n = log_since(0, l, LOG_LINES);
	int from = n > 64 ? n - 64 : 0;
	S.nlogs = 0;
	for (int i = n - 1; i >= from; i--) {      /* newest first */
		struct ui_log *u = &S.logs[S.nlogs++];
		snprintf(u->time, sizeof(u->time), "%ld.%01lds", l[i].t_ms / 1000, l[i].t_ms % 1000 / 100);
		snprintf(u->text, sizeof(u->text), "%s", l[i].text);
		u->level = l[i].level;
	}
}

static void progress_steps(void)
{
	static const char *const t[6] = { "MANIFEST fetched and parsed", "boot.img matches boot_sha256",
		"root.chunks matches the identity", "Root chunks written and read back", "USERDATA verified",
		"BOOT written and read back" };
	S.nsteps = 6;
	for (int i = 0; i < 6; i++) {
		snprintf(S.steps[i].title, sizeof(S.steps[i].title), "%s", t[i]);
		S.steps[i].detail[0] = 0;
		S.steps[i].st = ST_PENDING;
	}
}

/* "a b c ..." integers, as many as asked; *used: where the text after them starts. 0, or -1 */
static int ints(const char *s, unsigned long long *v, int n, int *used)
{
	const char *p = s;
	for (int i = 0; i < n; i++) {
		char *e;
		while (*p == ' ') p++;
		int neg = *p == '-';
		v[i] = strtoull(p + neg, &e, 10);
		if (e == p + neg) return -1;
		if (neg) v[i] = (unsigned long long)-(long long)v[i];
		p = e;
	}
	while (*p == ' ') p++;
	*used = (int)(p - s);
	return 0;
}

static int sscanf_lite(const char *s, int *phase, unsigned *chunk, unsigned *chunks, unsigned long long *bytes,
    unsigned long long *total, int *used)
{
	unsigned long long v[5];
	if (ints(s, v, 5, used) != 0) return -1;
	*phase = (int)v[0], *chunk = (unsigned)v[1], *chunks = (unsigned)v[2], *bytes = v[3], *total = v[4];
	return 0;
}

static int sscanf_net(const char *s, int *bars_, int *sec, int *sup, int *used)
{
	unsigned long long v[3];
	if (ints(s, v, 3, used) != 0) return -1;
	*bars_ = (int)v[0], *sec = (int)v[1], *sup = (int)v[2];
	return 0;
}

static void on_progress(const char *rest)
{
	int phase;
	unsigned chunk, chunks;
	unsigned long long bytes, total;
	int used = 0;
	if (sscanf_lite(rest, &phase, &chunk, &chunks, &bytes, &total, &used) != 0) {
		return;
	}
	const char *state = rest + used;
	/* phases: manifest, boot fetch, chunks, root, verify, boot write, done */
	static const int step_of[] = { 0, 1, 2, 3, 4, 5, 5 };
	int st = phase >= 0 && phase <= CH_DONE ? step_of[phase] : 0;
	for (int i = 0; i < S.nsteps; i++) {
		if (i < st || phase == CH_DONE) {
			S.steps[i].st = S.steps[i].st == ST_SKIPPED ? ST_SKIPPED : ST_DONE;
		} else if (i == st) {
			S.steps[i].st = ST_ACTIVE;
		}
	}
	if (phase == CH_ROOT || phase == CH_VERIFY) {
		snprintf(S.steps[st].detail, sizeof(S.steps[st].detail), "chunk %u of %u · %s", chunk, chunks, state);
		S.p_frac = chunks ? (float)chunk / (float)chunks : -1;
		snprintf(S.p_bytes, sizeof(S.p_bytes), "%u of %u chunks", chunk, chunks);
	} else {
		snprintf(S.steps[st].detail, sizeof(S.steps[st].detail), "%s", state);
		S.p_frac = total ? (float)bytes / (float)total : -1;
		snprintf(S.p_bytes, sizeof(S.p_bytes), "%.1f of %.1f MiB", (double)bytes / 1048576.0, (double)total / 1048576.0);
	}
	snprintf(S.p_sub, sizeof(S.p_sub), "%s", state);
}

static void set_field(const char *key, const char *v)
{
	struct { const char *k; char *dst; size_t n; } f[] = {
		{ "wifi", S.wifi, sizeof(S.wifi) }, { "detail", S.wifi_detail, sizeof(S.wifi_detail) },
		{ "m_name", S.m_name, sizeof(S.m_name) }, { "m_boot", S.m_boot, sizeof(S.m_boot) },
		{ "m_root", S.m_root, sizeof(S.m_root) }, { "m_sk", S.m_sk, sizeof(S.m_sk) },
		{ "m_xnu", S.m_xnu, sizeof(S.m_xnu) }, { "m_note", S.m_note, sizeof(S.m_note) },
		{ "usb_status", S.usb_status, sizeof(S.usb_status) }, { "usb_last", S.usb_last, sizeof(S.usb_last) },
		{ "identity", S.root_identity, sizeof(S.root_identity) }, { "root_detail", S.root_detail, sizeof(S.root_detail) },
	};
	for (size_t i = 0; i < sizeof(f) / sizeof(f[0]); i++) {
		if (strcmp(key, f[i].k) == 0) {
			snprintf(f[i].dst, f[i].n, "%s", v);
			return;
		}
	}
	if (strcmp(key, "bars") == 0) S.wifi_bars = atoi(v);
	else if (strcmp(key, "dns") == 0) A.dns = (uint32_t)strtoull(v, 0, 10);
	else if (strcmp(key, "manifest") == 0) {
		S.have_manifest = 1;
		S.m_has_root = S.m_root[0] != 0;
		snprintf(S.m_size, sizeof(S.m_size), "%s", S.m_has_root ? "BOOT and the root (USERDATA)" : "BOOT only");
	}
}

static void on_line(struct job *j, char *line)
{
	char *rest = line + (line[0] && line[1] ? 2 : 1);
	switch (line[0]) {
	case 'L': logf_(atoi(rest), "%s", rest + (rest[0] && rest[1] ? 2 : 1)); break;
	case 'S': {
		char *sp = strchr(rest, ' ');
		if (sp) {
			*sp = 0;
			set_field(rest, sp + 1);
		}
		break;
	}
	case 'N':
		if (S.nnets < (int)(sizeof(S.nets) / sizeof(S.nets[0]))) {
			struct ui_network *n = &S.nets[S.nnets];
			int b, sec, sup, used = 0;
			if (sscanf_net(rest, &b, &sec, &sup, &used) == 0 && rest[used]) {
				n->bars = b, n->secure = sec, n->supported = sup;
				snprintf(n->ssid, sizeof(n->ssid), "%s", rest + used);
				S.nnets++;
			}
		}
		break;
	case 'P': on_progress(rest); break;
	case 'E':
		log_error("%s: %s", j->name, rest);
		if (S.page == PG_PROGRESS) {
			S.p_failed = 1;
			snprintf(S.p_error, sizeof(S.p_error), "%s", rest);
			for (int i = 0; i < S.nsteps; i++) {
				if (S.steps[i].st == ST_ACTIVE) {
					S.steps[i].st = ST_FAILED;
				}
			}
		} else {
			snprintf(S.wifi_detail, sizeof(S.wifi_detail), "%s", rest);
		}
		break;
	}
	redraw_all = 1;
}

static void drain(struct job *j)
{
	if (j->fd < 0) {
		return;
	}
	for (;;) {
		ssize_t n = read(j->fd, j->buf + j->have, sizeof(j->buf) - 1 - j->have);
		if (n <= 0) {
			if (n == 0 || errno != EAGAIN) {        /* the child is gone */
				int st = 0;
				close(j->fd);
				j->fd = -1;
				waitpid(j->pid, &st, 0);
				j->pid = -1;
				S.scanning = S.fetching = S.identity_busy = 0;
				if (S.page == PG_PROGRESS && !S.p_failed) {
					S.p_done = WIFEXITED(st) && WEXITSTATUS(st) == 0;
					S.p_failed = !S.p_done;
					if (S.p_done) {
						S.p_frac = 1;
						snprintf(S.p_title, sizeof(S.p_title), "Installed");
					}
				}
				redraw_all = 1;
			}
			return;
		}
		j->have += (size_t)n;
		j->buf[j->have] = 0;
		char *nl;
		while ((nl = memchr(j->buf, '\n', j->have)) != 0) {
			*nl = 0;
			on_line(j, j->buf);
			size_t used = (size_t)(nl - j->buf) + 1;
			memmove(j->buf, nl + 1, j->have - used);
			j->have -= used;
		}
		if (j->have == sizeof(j->buf) - 1) {
			j->have = 0;    /* a line too long: dropped */
		}
	}
}

/* ---- actions ---------------------------------------------------------------------------------------------- */

static void dialog(const char *title, const char *yes, int danger, enum action a, int lines, ...)
{
	va_list ap;
	S.dialog = 1, S.d_danger = danger, S.d_action = a, S.d_lines = lines;
	snprintf(S.d_title, sizeof(S.d_title), "%s", title);
	snprintf(S.d_yes, sizeof(S.d_yes), "%s", yes);
	va_start(ap, lines);
	for (int i = 0; i < lines && i < 4; i++) {
		snprintf(S.d_body[i], sizeof(S.d_body[i]), "%s", va_arg(ap, const char *));
	}
	va_end(ap);
	S.focus = -1;
}

static void keyboard(const char *title, const char *text, int secret, int what)
{
	S.page = PG_KEYBOARD;
	snprintf(S.kb_title, sizeof(S.kb_title), "%s", title);
	snprintf(S.kb_text, sizeof(S.kb_text), "%s", text);
	S.kb_secret = secret, S.kb_shift = 0, S.kb_symbols = 0;
	A.editing = what;
}

static void go(enum page p) { S.page = p; S.focus = 0; S.dialog = 0; }

static void act(enum action a, int arg)
{
	switch (a) {
	case A_NONE: break;
	case A_BACK:
		if (S.page == PG_NETWORKS || S.page == PG_KEYBOARD) go(PG_WIFI);
		else if (S.page == PG_PROGRESS && J.pid > 0) break;      /* an install is not left half done from here */
		else go(PG_HOME);
		break;
	case A_GO_WIFI: go(PG_WIFI); break;
	case A_GO_USB:
		go(PG_USB);
		if (U.pid <= 0) start(&U, "usb", f_usb, 0);
		if (access(USB_ARMED, F_OK) != 0)
			dialog("Allow writes over USB?", "Allow", 1, A_CONFIRM_YES, 3, "The computer on the cable may then write",
			    "BOOT and USERDATA through this recovery.", "Every piece is hashed and read back.");
		break;
	case A_GO_BACKUP: go(PG_BACKUP); break;
	case A_GO_LOGS: refresh_logs(); go(PG_LOGS); break;
	case A_GO_REBOOT: go(PG_REBOOT); break;
	case A_GO_NETWORKS:
	case A_RESCAN:
		go(PG_NETWORKS);
		if (J.pid <= 0) {
			S.nnets = 0, S.scanning = 1;
			start(&J, "scan", f_scan, 0);
		}
		break;
	case A_PICK_NETWORK:
		if (arg >= 0 && arg < S.nnets) {
			snprintf(A.ssid, sizeof(A.ssid), "%s", S.nets[arg].ssid);
			if (S.nets[arg].secure) {
				char t[48];
				snprintf(t, sizeof(t), "%.40s", A.ssid);
				keyboard(t, "", 1, 1);
			} else {
				A.pass[0] = 0;
				go(PG_WIFI);
				snprintf(S.wifi_detail, sizeof(S.wifi_detail), "Joining %s…", A.ssid);
				start(&J, "join", f_join, 0);
			}
		}
		break;
	case A_EDIT_URL: keyboard("Channel server", S.url, 0, 2); break;
	case A_KEY: {
		size_t n = strlen(S.kb_text);
		if (arg == 1) S.kb_shift = !S.kb_shift;
		else if (arg == 2) S.kb_symbols = !S.kb_symbols;
		else if (arg == 8) { if (n) S.kb_text[n - 1] = 0; }
		else if (arg >= 32 && arg < 127 && n + 1 < sizeof(S.kb_text)) {
			S.kb_text[n] = (char)arg, S.kb_text[n + 1] = 0;
			S.kb_shift = 0;
		}
		break;
	}
	case A_KEY_DONE:
		if (A.editing == 1) {
			size_t n = strlen(S.kb_text);
			if (n < 8 || n > 63) break;             /* the page says 8 to 63 */
			snprintf(A.pass, sizeof(A.pass), "%s", S.kb_text);
			memset(S.kb_text, 0, sizeof(S.kb_text));
			go(PG_WIFI);
			snprintf(S.wifi_detail, sizeof(S.wifi_detail), "Joining %s…", A.ssid);
			start(&J, "join", f_join, 0);
		} else {
			snprintf(S.url, sizeof(S.url), "%s", S.kb_text);
			S.have_manifest = 0;
			go(PG_WIFI);
		}
		break;
	case A_FETCH:
		if (J.pid <= 0) {
			S.fetching = 1, S.have_manifest = 0;
			start(&J, "manifest", f_manifest, 0);
		}
		break;
	case A_INSTALL:
		dialog("Install this channel?", "Install", 1, A_INSTALL, 3, S.m_name,
		    S.m_has_root ? "Writes BOOT and USERDATA (the root)." : "Writes BOOT only.",
		    "Nothing else is written. USERDATA is not wiped.");
		break;
	case A_CONFIRM_NO: S.dialog = 0; S.focus = 0; break;
	case A_CONFIRM_YES: {
		enum action what = S.d_action;
		S.dialog = 0;
		S.focus = 0;
		if (what == A_INSTALL && J.pid <= 0) {
			go(PG_PROGRESS);
			snprintf(S.p_title, sizeof(S.p_title), "Installing %.50s", S.m_name);
			S.p_done = S.p_failed = 0, S.p_frac = -1, S.p_error[0] = 0, S.p_bytes[0] = S.p_sub[0] = 0;
			progress_steps();
			if (!S.m_has_root) S.steps[2].st = S.steps[3].st = S.steps[4].st = ST_SKIPPED;
			log_info("install of %s from %s", S.m_name, S.url);
			start(&J, "install", f_install, 0);
		} else if (what == A_CONFIRM_YES) {     /* the USB page's "allow writes" */
			int fd = open(USB_ARMED, O_WRONLY | O_CREAT, 0600);
			if (fd >= 0) close(fd);
			log_warn("writes over USB allowed until the next reboot");
		} else if (what == A_REBOOT_SYSTEM || what == A_REBOOT_RECOVERY || what == A_REBOOT_DOWNLOAD || what == A_DONE_REBOOT) {
			int t = what == A_REBOOT_RECOVERY ? 1 : what == A_REBOOT_DOWNLOAD ? 2 : 0;
			log_info("rebooting to %s", t == 1 ? "recovery" : t == 2 ? "download mode" : "Scion");
			if (plat_reboot(t) != 0) log_error("the kernel cannot reset to that target (KERNEL-GAPS.md, reboot)");
		}
		break;
	}
	case A_REBOOT_SYSTEM: dialog("Reboot to Scion?", "Reboot", 0, A_REBOOT_SYSTEM, 1, "The system starts from BOOT."); break;
	case A_REBOOT_RECOVERY: dialog("Reboot to recovery?", "Reboot", 0, A_REBOOT_RECOVERY, 1, "This recovery starts again."); break;
	case A_REBOOT_DOWNLOAD:
		dialog("Reboot to download mode?", "Reboot", 1, A_REBOOT_DOWNLOAD, 2, "Samsung's download mode, for a cable",
		    "flash from a computer. Hold power to leave it.");
		break;
	case A_DONE_REBOOT: dialog("Reboot to Scion?", "Reboot", 0, A_DONE_REBOOT, 1, "The new BOOT starts the system."); break;
	case A_ROOT_IDENTITY:
		if (J.pid <= 0) {
			S.identity_busy = 1;
			start(&J, "identity", f_identity, 0);
		}
		break;
	case A_LOG_FILTER: S.log_filter = arg; break;
	}
	redraw_all = 1;
}

/* ---- drawing ---------------------------------------------------------------------------------------------- */

static uint32_t *back;  /* drawn here, then the dirty rectangles copied to the panel's memory */

static void present(struct rect r)
{
	r = rect_intersect(r, (struct rect){ 0, 0, FB.w, FB.h });
	if (rect_empty(r)) return;
	for (int y = r.y; y < r.y + r.h; y++) {
		memcpy(FB.px + (size_t)y * (size_t)FB.stride + r.x, back + (size_t)y * (size_t)FB.w + r.x, (size_t)r.w * 4);
	}
	plat_fb_present(r.x, r.y, r.w, r.h);
}

static void draw(int all)
{
	struct rect r = all ? (struct rect){ 0, 0, FB.w, FB.h } : ui_anim_rect(&C, &S);
	if (rect_empty(r)) return;
	C.ndirty = 0;
	canvas_clip(&C, r);
	canvas_mark(&C, r);
	ui_draw(&C, &F, &S);
	canvas_noclip(&C);
	for (int i = 0; i < C.ndirty; i++) present(C.dirty[i]);
}

static uint8_t *slurp(const char *path, size_t *len)
{
	int fd = open(path, O_RDONLY);
	struct stat st;
	if (fd < 0 || fstat(fd, &st) != 0) return 0;
	uint8_t *b = malloc((size_t)st.st_size);
	ssize_t n = b ? read(fd, b, (size_t)st.st_size) : -1;
	close(fd);
	*len = n > 0 ? (size_t)n : 0;
	return n == st.st_size ? b : 0;
}

static long ms_clock(void) { return plat_ms(); }

int main(void)
{
	const char *why = 0;
	size_t l1 = 0, l2 = 0;

	log_set_sink(log_sink);
	log_set_clock(ms_clock);
	log_info("Scion recovery %s on %s", VERSION, plat_device());
	unlink(USB_ARMED);
	if (plat_fb_open(&FB, &why) != 0) {
		log_error("%s", why);
		log_warn("no screen: the USB protocol alone (sxr_usb.py), writes allowed only from a screen");
		return job_usb_headless();
	}
	uint8_t *r = slurp(FONT_DIR "Inter-Regular.ttf", &l1), *b = slurp(FONT_DIR "Inter-SemiBold.ttf", &l2);
	F.regular = r ? font_open(r, l1) : 0;
	F.semibold = b ? font_open(b, l2) : 0;
	back = calloc((size_t)FB.w * (size_t)FB.h, 4);
	if (!F.regular || !F.semibold || !back) {
		log_error("the fonts in " FONT_DIR " or the memory for a frame are missing");
		return 1;
	}
	canvas_init(&C, back, FB.w, FB.h, FB.w);
	ui_init(&S);
	snprintf(S.device, sizeof(S.device), "%s", plat_device());
	snprintf(S.version, sizeof(S.version), VERSION " · MIT-0");
	snprintf(S.url, sizeof(S.url), "http://");
	snprintf(S.usb_status, sizeof(S.usb_status), "Not started");
	plat_battery(&S.battery, &S.charging);
	start(&U, "usb", f_usb, 0);

	long last_status = 0;
	for (;;) {
		struct pollfd p[3];
		int n = 0, in = plat_input_fd();
		if (in >= 0) p[n++] = (struct pollfd){ in, POLLIN, 0 };
		if (J.fd >= 0) p[n++] = (struct pollfd){ J.fd, POLLIN, 0 };
		if (U.fd >= 0) p[n++] = (struct pollfd){ U.fd, POLLIN, 0 };
		int animating = S.scanning || S.fetching || S.identity_busy || J.pid > 0 || (S.page == PG_PROGRESS && !S.p_done);
		poll(p, (unsigned)n, animating ? 33 : 1000);

		struct plat_event ev[16];
		int ne = plat_input_read(ev, 16), arg = 0;
		for (int i = 0; i < ne; i++) {
			enum action a = A_NONE;
			if (ev[i].type == PE_KEY_UP) a = ui_key(&S, K_UP, &arg);
			else if (ev[i].type == PE_KEY_DOWN) a = ui_key(&S, K_DOWN, &arg);
			else if (ev[i].type == PE_KEY_SELECT) a = ui_key(&S, K_SELECT, &arg);
			else if (ev[i].type == PE_TOUCH_UP) a = ui_touch(&S, ev[i].x, ev[i].y, &arg);
			else continue;
			act(a, arg);
			redraw_all = 1;
		}
		drain(&J);
		drain(&U);
		if (U.pid <= 0 && U.fd < 0 && plat_usb_fd() >= 0) start(&U, "usb", f_usb, 0);
		S.t = (float)plat_ms() / 1000.0f;
		if (plat_ms() - last_status > 10000) {
			plat_battery(&S.battery, &S.charging);
			last_status = plat_ms();
			redraw_all = 1;
		}
		if (S.page == PG_LOGS && redraw_all) refresh_logs();
		if (redraw_all) {
			draw(1);
			redraw_all = 0;
		} else if (animating) {
			draw(0);
		}
	}
}
