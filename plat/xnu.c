/* SPDX-License-Identifier: MIT-0 */
/* plat.h on Scion's kernel (plat/abi.h). Compiled for arm64 in CI; runs only on the phone. */
#include "plat.h"
#include "abi.h"
#include "../net/dns.h"
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/reboot.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <unistd.h>

static int fb_fd = -1, in_fd = -2, usb_fd = -2;
static struct plat_fb the_fb;
static long t0_ms = -1;

long plat_ms(void)
{
	struct timeval tv;
	gettimeofday(&tv, 0);
	long now = (long)tv.tv_sec * 1000 + (long)tv.tv_usec / 1000;
	if (t0_ms < 0) {
		t0_ms = now;
	}
	return now - t0_ms;
}

void plat_console(const char *s, size_t n) { write(2, s, n); }

int plat_fb_open(struct plat_fb *fb, const char **why)
{
	struct abi_fb_info info;
	fb_fd = open(ABI_FB_DEVICE, O_RDWR);
	if (fb_fd < 0) {
		*why = "no " ABI_FB_DEVICE ": the kernel has no panel for user space (KERNEL-GAPS.md, fb)";
		return -1;
	}
	if (ioctl(fb_fd, ABI_FB_INFO, &info) != 0 || info.format != 1 || info.stride < info.width * 4 ||
	    info.size < (uint64_t)info.stride * info.height) {
		*why = ABI_FB_DEVICE " describes a panel this recovery cannot draw on";
		return -1;
	}
	void *p = mmap(0, (size_t)info.size, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
	if (p == MAP_FAILED) {
		*why = ABI_FB_DEVICE " could not be mapped";
		return -1;
	}
	the_fb.px = p, the_fb.w = (int)info.width, the_fb.h = (int)info.height, the_fb.stride = (int)(info.stride / 4);
	*fb = the_fb;
	return 0;
}

void plat_fb_present(int x, int y, int w, int h)
{
	struct abi_fb_rect r = { x, y, w, h };
	if (fb_fd >= 0) {
		ioctl(fb_fd, ABI_FB_PRESENT, &r);
	}
}

int plat_input_fd(void)
{
	if (in_fd == -2) {
		in_fd = open(ABI_TOUCH_DEVICE, O_RDONLY | O_NONBLOCK);
	}
	return in_fd;
}

int plat_input_read(struct plat_event *ev, int max)
{
	struct abi_touch t[16];
	int n = 0;
	if (plat_input_fd() < 0 || max <= 0) {
		return 0;
	}
	ssize_t r = read(in_fd, t, sizeof(t));
	for (ssize_t i = 0; r > 0 && i < r / (ssize_t)sizeof(t[0]) && n < max; i++) {
		struct plat_event *e = &ev[n];
		e->x = (int)((uint64_t)t[i].x * (uint64_t)(the_fb.w ? the_fb.w : 1440) / 65536);
		e->y = (int)((uint64_t)t[i].y * (uint64_t)(the_fb.h ? the_fb.h : 2960) / 65536);
		switch (t[i].type) {
		case ABI_TOUCH_DOWN: e->type = t[i].finger == 0 ? PE_TOUCH_DOWN : PE_NONE; break;
		case ABI_TOUCH_MOVE: e->type = t[i].finger == 0 ? PE_TOUCH_MOVE : PE_NONE; break;
		case ABI_TOUCH_UP: e->type = t[i].finger == 0 ? PE_TOUCH_UP : PE_NONE; break;
		case ABI_BUTTON_DOWN:   /* acted on when pressed; held keys do not repeat */
			e->type = t[i].finger == ABI_BUTTON_VOLUME_UP ? PE_KEY_UP : t[i].finger == ABI_BUTTON_VOLUME_DOWN ?
			    PE_KEY_DOWN : t[i].finger == ABI_BUTTON_LOCK || t[i].finger == ABI_BUTTON_HOME ? PE_KEY_SELECT : PE_NONE;
			break;
		default: e->type = PE_NONE; break;
		}
		if (e->type != PE_NONE) {
			n++;
		}
	}
	return n;
}

int plat_usb_fd(void)
{
	if (usb_fd == -2) {
		usb_fd = open(ABI_USBSER_DEVICE, O_RDWR | O_NONBLOCK);
	}
	return usb_fd;
}

int plat_reboot(int target)
{
	int v = target;
	sync();
	if (sysctlbyname(ABI_REBOOT_SYSCTL, 0, 0, &v, sizeof(v)) != 0 && target != ABI_REBOOT_SYSTEM) {
		return -1;      /* without the sysctl only a plain reset (to the system) is possible */
	}
	reboot(RB_AUTOBOOT);
	return -1;
}

void plat_battery(int *percent, int *charging)
{
	int v = -1;
	size_t l = sizeof(v);
	*percent = sysctlbyname(ABI_BATTERY_SYSCTL, &v, &l, 0, 0) == 0 && v >= 0 && v <= 100 ? v : -1;
	l = sizeof(v);
	*charging = sysctlbyname(ABI_CHARGING_SYSCTL, &v, &l, 0, 0) == 0 ? v != 0 : -1;
}

const char *plat_device(void)
{
	static char model[48];
	size_t l = sizeof(model) - 1;
	if (!model[0] && (sysctlbyname("hw.model", model, &l, 0, 0) != 0 || !model[0])) {
		strcpy(model, "Galaxy S9");
	}
	return model;
}

/* ---- TCP ---------------------------------------------------------------------------------------------------- */

static uint32_t dns_server;
struct tcp { int fd; };
static struct tcp tcps[2] = { { -1 }, { -1 } };

static long t_read(void *c, void *b, size_t n)
{
	struct tcp *t = c;
	struct pollfd p = { t->fd, POLLIN, 0 };
	if (poll(&p, 1, 30000) <= 0) {
		return -1;      /* 30 s without a byte: the transfer is dead */
	}
	return read(t->fd, b, n);
}

static long t_write(void *c, const void *b, size_t n)
{
	struct tcp *t = c;
	size_t done = 0;
	while (done < n) {
		struct pollfd p = { t->fd, POLLOUT, 0 };
		if (poll(&p, 1, 30000) <= 0) {
			return -1;
		}
		ssize_t w = write(t->fd, (const uint8_t *)b + done, n - done);
		if (w <= 0 && errno != EAGAIN) {
			return -1;
		}
		done += w > 0 ? (size_t)w : 0;
	}
	return (long)n;
}

static void t_close(void *c)
{
	struct tcp *t = c;
	if (t->fd >= 0) {
		close(t->fd);
	}
	t->fd = -1;
}

static int resolve(const char *host, uint32_t *addr)
{
	uint8_t q[DNS_MAX], r[DNS_MAX];
	if (dns_is_ipv4(host, addr)) {
		return 0;
	}
	if (!dns_server) {
		return -1;
	}
	int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	if (s < 0) {
		return -1;
	}
	struct sockaddr_in a;
	memset(&a, 0, sizeof(a));
	a.sin_len = sizeof(a), a.sin_family = AF_INET, a.sin_port = htons(53), a.sin_addr.s_addr = dns_server;
	int ok = -1;
	for (int tries = 0; tries < 3 && ok != 0; tries++) {
		uint16_t id = (uint16_t)(plat_ms() * 7919 + tries);
		size_t ql = dns_query(q, sizeof(q), id, host);
		if (!ql || sendto(s, q, ql, 0, (struct sockaddr *)&a, sizeof(a)) != (ssize_t)ql) {
			break;
		}
		struct pollfd p = { s, POLLIN, 0 };
		while (poll(&p, 1, 2000) > 0) {
			ssize_t n = recvfrom(s, r, sizeof(r), 0, 0, 0);
			if (n > 0 && dns_answer(r, (size_t)n, id, addr) == 0) {
				ok = 0;
				break;
			}
		}
	}
	close(s);
	return ok;
}

static int dial(void *ctx, const char *host, uint16_t port, struct net_stream *out)
{
	uint32_t addr;
	struct tcp *t = 0;
	(void)ctx;
	for (unsigned i = 0; i < 2; i++) {
		if (tcps[i].fd < 0) {
			t = &tcps[i];
		}
	}
	if (!t || resolve(host, &addr) != 0) {
		return -1;
	}
	t->fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (t->fd < 0) {
		return -1;
	}
	fcntl(t->fd, F_SETFL, O_NONBLOCK);
	struct sockaddr_in a;
	memset(&a, 0, sizeof(a));
	a.sin_len = sizeof(a), a.sin_family = AF_INET, a.sin_port = htons(port), a.sin_addr.s_addr = addr;
	if (connect(t->fd, (struct sockaddr *)&a, sizeof(a)) != 0 && errno != EINPROGRESS) {
		t_close(t);
		return -1;
	}
	struct pollfd p = { t->fd, POLLOUT, 0 };
	int err = 0;
	socklen_t el = sizeof(err);
	if (poll(&p, 1, 10000) <= 0 || getsockopt(t->fd, SOL_SOCKET, SO_ERROR, &err, &el) != 0 || err) {
		t_close(t);
		return -1;
	}
	out->ctx = t, out->read = t_read, out->write = t_write, out->close = t_close;
	return 0;
}

void plat_dialer(struct net_dialer *d, uint32_t dns)
{
	dns_server = dns;
	tcps[0].fd = tcps[1].fd = -1;
	d->ctx = 0;
	d->dial = dial;
}
