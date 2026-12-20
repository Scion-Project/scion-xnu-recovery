/* SPDX-License-Identifier: MIT-0 */
/*
 * The phone's Wi-Fi link (struct link_ops) on Scion's kernel, with no wifid and no configd.
 *
 * Joining is Apple80211's requests on a socket (SIOCSA80211/SIOCGA80211), which Scion's kernel answers itself
 * (drivers/wifi/hakios.apple80211.c in scion-kernel): POWER (19) on, SCAN_REQ (10), the state (13) until the scan is
 * over, SCAN_RESULT (11) once per access point until EIO, ASSOCIATE (20) with the PMK (cipher 6, 32 bytes: the
 * passphrase never leaves this process), ASSOCIATE_RESULT (21) until it is not 0: 1 joined, 21 wrong key, 9 timed out.
 * The layouts are iOS 27's (the kernel's HAKIOS_APPLE80211_27): ASSOCIATE 656 bytes with the key at 0x4c, SCAN_REQ 5528
 * bytes, SCAN_RESULT 2280 bytes with the elements at 0x8c. This is mode A of link.h: the kernel's station runs the 4-way
 * handshake. Mode B (net/wpa.c on the EAPOL frames) waits for the kernel to pass EAPOL up (docs/KERNEL-GAPS.md).
 *
 * Then IP: DHCP sent as whole Ethernet frames through BPF (there is no address to send from yet), the replies taken on
 * a UDP socket on port 68 (they are broadcast: the request asks for that), the address set with SIOCAIFADDR and the
 * default route with a routing socket. Only for the phone: CI compiles it for arm64 and runs none of it.
 */
#include "link.h"
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <unistd.h>

#define IFNAME "en0"

struct a80211req {
	char ifname[16];
	int32_t type, val;
	uint32_t len;
	uint64_t data __attribute__((aligned(8)));
};
_Static_assert(sizeof(struct a80211req) == 40, "struct apple80211req");
#define SIOCSA80211 0x802869c8ul
#define SIOCGA80211 0xc02869c9ul

enum { RQ_STATE = 13, RQ_POWER = 19, RQ_SCAN = 10, RQ_RESULT = 11, RQ_ASSOC = 20, RQ_ASSOC_RESULT = 21, RQ_LEAVE = 22 };
#define SCAN_REQ_SIZE 5528
#define RESULT_SIZE 2280
#define RESULT_SSID_LEN 0x60
#define RESULT_RSSI 0x16
#define RESULT_CHANNEL 0x08
#define RESULT_BSSID 0x1c
#define RESULT_ELEMS_LEN 0x8a
#define RESULT_ELEMS 0x8c
#define ASSOC_SIZE 656
#define ASSOC_SSID_LEN 0x10
#define ASSOC_SSID 0x14
#define ASSOC_BSSID 0x34
#define ASSOC_KEY_LEN 0x40
#define ASSOC_CIPHER 0x44
#define ASSOC_KEY 0x4c
#define CIPHER_PMK 6

struct xnu_link {
	int sock;               /* any socket: Apple80211's requests and SIOCAIFADDR go through one */
	int bpf, udp;
	uint8_t mac[6];
	int have_mac;
};
static struct xnu_link X = { -1, -1, -1, { 0 }, 0 };

static int a80211(unsigned long cmd, int type, int val, void *data, uint32_t len, int32_t *val_out)
{
	struct a80211req r;
	memset(&r, 0, sizeof(r));
	memcpy(r.ifname, IFNAME, sizeof(IFNAME));
	r.type = type, r.val = val, r.len = len, r.data = (uint64_t)(uintptr_t)data;
	if (ioctl(X.sock, cmd, &r) != 0) {
		return errno ? errno : EIO;
	}
	if (val_out) {
		*val_out = r.val;
	}
	return 0;
}

static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }       /* the kernel's own order: arm64, little */
static uint16_t get16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }

static int x_mac(void *ctx, uint8_t out[6])
{
	(void)ctx;
	if (!X.have_mac) {
		/* the interface list, as getifaddrs reads it: find en0's link-level address (struct sockaddr_dl) */
		int mib[6] = { CTL_NET, AF_ROUTE, 0, AF_LINK, NET_RT_IFLIST, 0 };
		static uint8_t buf[16384];
		size_t len = sizeof(buf);
		if (sysctl(mib, 6, buf, &len, 0, 0) != 0) {
			return -1;
		}
		for (size_t m = 0; m + 4 <= len;) {
			size_t ml = get16(buf + m);
			if (ml < 4 || m + ml > len) {
				break;
			}
			for (size_t o = m + 16; o + 8 + 3 + 6 <= m + ml; o += 4) {
				const uint8_t *s = buf + o;
				if (s[1] == AF_LINK && s[5] == 3 && s[6] == 6 && memcmp(s + 8, IFNAME, 3) == 0) {
					memcpy(X.mac, s + 8 + 3, 6);
					X.have_mac = 1;
					break;
				}
			}
			if (X.have_mac) {
				break;
			}
			m += ml;
		}
		if (!X.have_mac) {
			return -1;
		}
	}
	memcpy(out, X.mac, 6);
	return 0;
}

static int x_scan(void *ctx, struct link_bss *out, int max, int *n)
{
	static uint8_t req[SCAN_REQ_SIZE], res[RESULT_SIZE];
	struct { uint32_t version, radios, state[4]; } power = { 1, 1, { 1, 0, 0, 0 } };
	int32_t v = 0;
	(void)ctx;
	*n = 0;
	a80211(SIOCSA80211, RQ_POWER, 0, &power, sizeof(power), 0);
	memset(req, 0, sizeof(req));
	put32(req + 0, 1);              /* version */
	put32(req + 4, 3);              /* any kind of network */
	put32(req + 0x34, 1);           /* scan_type: asking (probe requests); channel_count 0: every channel */
	for (int tries = 0;; tries++) {
		int e = a80211(SIOCSA80211, RQ_SCAN, 0, req, sizeof(req), 0);
		if (e == 0) {
			break;
		}
		if (e != EBUSY || tries > 60) {
			return -1;      /* EBUSY: the radio is still coming up (its firmware is read from the root) */
		}
		usleep(1000000);
	}
	usleep(300000);
	for (int i = 0; i < 100; i++) {         /* the state: 1 while the scan runs */
		if (a80211(SIOCGA80211, RQ_STATE, 0, 0, 0, &v) != 0 || v != 1) {
			break;
		}
		usleep(100000);
	}
	while (*n < max) {
		memset(res, 0, sizeof(res));
		put32(res, 1);
		res[RESULT_ELEMS_LEN] = (uint8_t)(2048 & 0xff), res[RESULT_ELEMS_LEN + 1] = (uint8_t)(2048 >> 8);
		if (a80211(SIOCGA80211, RQ_RESULT, 0, res, sizeof(res), 0) != 0) {
			break;          /* EIO: that was all */
		}
		struct link_bss *b = &out[*n];
		memset(b, 0, sizeof(*b));
		size_t sl = res[RESULT_SSID_LEN] > 32 ? 32 : res[RESULT_SSID_LEN];
		memcpy(b->ssid, res + RESULT_SSID_LEN + 1, sl);
		memcpy(b->bssid, res + RESULT_BSSID, 6);
		b->rssi = (int16_t)get16(res + RESULT_RSSI);
		uint32_t ch;
		memcpy(&ch, res + RESULT_CHANNEL, 4);
		b->channel = (int)ch;
		size_t el = get16(res + RESULT_ELEMS_LEN);
		if (el > 2048) {
			el = 2048;
		}
		for (size_t i = 0; i + 2 <= el && i + 2 + res[RESULT_ELEMS + i + 1] <= el; i += 2 + res[RESULT_ELEMS + i + 1]) {
			const uint8_t *ie = res + RESULT_ELEMS + i;
			if (ie[0] == 48 && (size_t)ie[1] + 2 <= sizeof(b->rsne)) {
				memcpy(b->rsne, ie, (size_t)ie[1] + 2);
				b->rsne_len = (size_t)ie[1] + 2;
			}
		}
		if (sl) {
			(*n)++;
		}
	}
	return 0;
}

static int x_join_pmk(void *ctx, const struct link_bss *b, const uint8_t pmk[32], int timeout_ms)
{
	static uint8_t a[ASSOC_SIZE];
	size_t sl = strlen(b->ssid);
	int32_t r = 0;
	(void)ctx;
	memset(a, 0, sizeof(a));
	put32(a + 0, 1);
	put32(a + ASSOC_SSID_LEN, (uint32_t)sl);
	memcpy(a + ASSOC_SSID, b->ssid, sl);
	memcpy(a + ASSOC_BSSID, b->bssid, 6);
	put32(a + ASSOC_KEY_LEN, 32);
	put32(a + ASSOC_CIPHER, CIPHER_PMK);
	memcpy(a + ASSOC_KEY, pmk, 32);
	int e = a80211(SIOCSA80211, RQ_ASSOC, 0, a, sizeof(a), 0);
	memset(a, 0, sizeof(a));
	if (e != 0) {
		return -1;
	}
	for (int waited = 0; waited < timeout_ms; waited += 200) {
		usleep(200000);
		if (a80211(SIOCGA80211, RQ_ASSOC_RESULT, 0, 0, 0, &r) == 0 && r != 0) {
			return r == 1 ? 0 : -(int)r;   /* -21: the key is wrong; -9: timed out */
		}
	}
	return -9;
}

static void x_leave(void *ctx)
{
	(void)ctx;
	a80211(SIOCSA80211, RQ_LEAVE, 0, 0, 0, 0);
}

/* mode B needs the kernel to pass EAPOL up (KERNEL-GAPS.md); until then these say so */
static int x_assoc_rsn(void *c, const struct link_bss *b, const uint8_t *r, size_t l) { (void)c, (void)b, (void)r, (void)l; return -1; }
static int x_eapol_send(void *c, const uint8_t *f, size_t l) { (void)c, (void)f, (void)l; return -1; }
static long x_eapol_recv(void *c, uint8_t *b, size_t cap, int t) { (void)c, (void)b, (void)cap, (void)t; return -1; }
static int x_install_keys(void *c, const struct wpa_keys *k) { (void)c, (void)k; return -1; }

/* ---- DHCP's frames -------------------------------------------------------------------------------- */

static uint16_t csum(const uint8_t *p, size_t n)
{
	uint32_t s = 0;
	for (size_t i = 0; i + 1 < n; i += 2) {
		s += (uint32_t)p[i] << 8 | p[i + 1];
	}
	if (n & 1) {
		s += (uint32_t)p[n - 1] << 8;
	}
	while (s >> 16) {
		s = (s & 0xffff) + (s >> 16);
	}
	return (uint16_t)~s;
}

#define BIOCSETIF _IOW('B', 108, struct ifreq)
#define BIOCSHDRCMPLT _IOW('B', 117, unsigned)

static int x_dhcp_send(void *ctx, const uint8_t *pkt, size_t len)
{
	static uint8_t f[14 + 20 + 8 + DHCP_FRAME_MAX];
	(void)ctx;
	if (len > DHCP_FRAME_MAX || x_mac(0, X.mac) != 0) {
		return -1;
	}
	if (X.bpf < 0) {
		char path[16] = "/dev/bpf0";
		for (int i = 0; i < 10 && X.bpf < 0; i++) {
			path[8] = (char)('0' + i);
			X.bpf = open(path, O_RDWR);
		}
		struct ifreq ifr;
		unsigned one = 1;
		memset(&ifr, 0, sizeof(ifr));
		memcpy(ifr.ifr_name, IFNAME, sizeof(IFNAME));
		if (X.bpf < 0 || ioctl(X.bpf, BIOCSETIF, &ifr) != 0 || ioctl(X.bpf, BIOCSHDRCMPLT, &one) != 0) {
			return -1;
		}
	}
	memset(f, 0xff, 6);
	memcpy(f + 6, X.mac, 6);
	f[12] = 0x08, f[13] = 0x00;
	uint8_t *ip = f + 14, *udp = ip + 20;
	size_t ulen = 8 + len, tlen = 20 + ulen;
	memset(ip, 0, 20);
	ip[0] = 0x45, ip[2] = (uint8_t)(tlen >> 8), ip[3] = (uint8_t)tlen, ip[8] = 64, ip[9] = 17;
	memset(ip + 16, 0xff, 4);
	uint16_t c = csum(ip, 20);
	ip[10] = (uint8_t)(c >> 8), ip[11] = (uint8_t)c;
	udp[0] = 0, udp[1] = 68, udp[2] = 0, udp[3] = 67, udp[4] = (uint8_t)(ulen >> 8), udp[5] = (uint8_t)ulen;
	udp[6] = udp[7] = 0;            /* no UDP checksum: allowed over IPv4 */
	memcpy(udp + 8, pkt, len);
	return write(X.bpf, f, 14 + tlen) == (ssize_t)(14 + tlen) ? 0 : -1;
}

static long x_dhcp_recv(void *ctx, uint8_t *buf, size_t cap, int timeout_ms)
{
	(void)ctx;
	if (X.udp < 0) {
		struct sockaddr_in a;
		int one = 1;
		X.udp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
		memset(&a, 0, sizeof(a));
		a.sin_len = sizeof(a), a.sin_family = AF_INET, a.sin_port = htons(68);
		if (X.udp < 0 || setsockopt(X.udp, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one)) != 0 ||
		    setsockopt(X.udp, SOL_SOCKET, SO_BROADCAST, &one, sizeof(one)) != 0 ||
		    bind(X.udp, (struct sockaddr *)&a, sizeof(a)) != 0) {
			return -1;
		}
	}
	struct pollfd p = { X.udp, POLLIN, 0 };
	if (poll(&p, 1, timeout_ms) <= 0) {
		return 0;
	}
	return recvfrom(X.udp, buf, cap, 0, 0, 0);
}

/* ---- the address and the route ------------------------------------------------------------------------- */

static void sin(struct sockaddr *s, uint32_t a)
{
	struct sockaddr_in *i = (struct sockaddr_in *)s;
	memset(i, 0, sizeof(*i));
	i->sin_len = sizeof(*i), i->sin_family = AF_INET, i->sin_addr.s_addr = a;
}

static int x_configure(void *ctx, const struct ip_config *c)
{
	struct ifaliasreq ifra;
	(void)ctx;
	memset(&ifra, 0, sizeof(ifra));
	memcpy(ifra.ifra_name, IFNAME, sizeof(IFNAME));
	sin(&ifra.ifra_addr, c->addr);
	sin(&ifra.ifra_mask, c->mask);
	sin(&ifra.ifra_broadaddr, (c->addr & c->mask) | ~c->mask);
	if (ioctl(X.sock, SIOCAIFADDR, &ifra) != 0) {
		return -1;
	}
	if (!c->router) {
		return 0;
	}
	/* RTM_ADD of the default route: struct rt_msghdr (92 bytes), then destination, gateway, netmask */
	uint8_t m[92 + 3 * 16];
	memset(m, 0, sizeof(m));
	m[0] = sizeof(m), m[2] = 5 /* RTM_VERSION */, m[3] = 1 /* RTM_ADD */;
	put32(m + 8, 0x1 | 0x2 | 0x800);       /* RTF_UP | RTF_GATEWAY | RTF_STATIC */
	put32(m + 12, 0x1 | 0x2 | 0x4);        /* RTA_DST | RTA_GATEWAY | RTA_NETMASK */
	put32(m + 20, 1);                      /* seq */
	sin((struct sockaddr *)(m + 92), 0);
	sin((struct sockaddr *)(m + 108), c->router);
	sin((struct sockaddr *)(m + 124), 0);
	int rs = socket(AF_ROUTE, SOCK_RAW, 0);
	if (rs < 0) {
		return -1;
	}
	ssize_t w = write(rs, m, sizeof(m));
	int e = errno;
	close(rs);
	return w == (ssize_t)sizeof(m) || e == EEXIST ? 0 : -1;
}

int link_xnu_init(struct link_ops *l)
{
	if (X.sock < 0 && (X.sock = socket(AF_INET, SOCK_DGRAM, 0)) < 0) {
		return -1;
	}
	struct ifreq ifr;
	memset(&ifr, 0, sizeof(ifr));
	memcpy(ifr.ifr_name, IFNAME, sizeof(IFNAME));
	if (ioctl(X.sock, SIOCGIFFLAGS, &ifr) == 0 && !(ifr.ifr_u.ifru_flags & IFF_UP)) {
		ifr.ifr_u.ifru_flags |= IFF_UP;
		ioctl(X.sock, SIOCSIFFLAGS, &ifr);
	}
	memset(l, 0, sizeof(*l));
	l->ctx = &X;
	l->mac = x_mac, l->scan = x_scan, l->join_pmk = x_join_pmk, l->assoc_rsn = x_assoc_rsn;
	l->eapol_send = x_eapol_send, l->eapol_recv = x_eapol_recv, l->install_keys = x_install_keys;
	l->dhcp_send = x_dhcp_send, l->dhcp_recv = x_dhcp_recv, l->configure = x_configure, l->leave = x_leave;
	return 0;
}
