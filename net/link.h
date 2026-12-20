/* SPDX-License-Identifier: MIT-0 */
/*
 * The Wi-Fi link under the supplicant: what the kernel's apple80211 interface does for us (scan, associate, carry
 * EAPOL frames, install keys) and the IP configuration after it. net/link_xnu.c is the phone's; the tests use fakes.
 *
 * Two ways to join (docs/DESIGN.md "Wi-Fi"):
 *   A (today's kernel): the recovery derives the PMK (wpa_psk_pmk) and hands it to the driver's own 4-way handshake
 *     with ASSOCIATE (cipher type PMK); join_pmk() is that.
 *   B (with the EAPOL gap filled, Scion-Project/xnu issue): the driver associates open-auth-for-RSN and passes EAPOL
 *     frames up; net/wpa.c runs the handshake (eapol_send/eapol_recv) and install_keys() gives the driver TK and GTK.
 */
#ifndef SXR_LINK_H
#define SXR_LINK_H
#include <stddef.h>
#include <stdint.h>
#include "wpa.h"

struct link_bss {
	char ssid[33];
	uint8_t bssid[6];
	int rssi;                       /* dBm */
	int channel;
	uint8_t rsne[WPA_RSNE_MAX];
	size_t rsne_len;                /* 0: open */
};

struct ip_config {
	uint32_t addr, mask, router, dns;       /* network order */
	uint32_t lease_s;
};

struct link_ops {
	void *ctx;
	int (*mac)(void *ctx, uint8_t out[6]);
	int (*scan)(void *ctx, struct link_bss *out, int max, int *n);
	/* mode A */
	int (*join_pmk)(void *ctx, const struct link_bss *b, const uint8_t pmk[32], int timeout_ms);
	/* mode B */
	int (*assoc_rsn)(void *ctx, const struct link_bss *b, const uint8_t *our_rsne, size_t len);
	int (*eapol_send)(void *ctx, const uint8_t *frame, size_t len);
	long (*eapol_recv)(void *ctx, uint8_t *buf, size_t cap, int timeout_ms);       /* 0: timeout */
	int (*install_keys)(void *ctx, const struct wpa_keys *k);
	/* IP: a broadcast UDP exchange on port 68/67 before there is an address, then the address itself */
	int (*dhcp_send)(void *ctx, const uint8_t *pkt, size_t len);
	long (*dhcp_recv)(void *ctx, uint8_t *buf, size_t cap, int timeout_ms);
	int (*configure)(void *ctx, const struct ip_config *c);
	void (*leave)(void *ctx);
};

#define DHCP_FRAME_MAX 1472

/* the phone's (net/link_xnu.c): 0, or -1 when there is no socket */
int link_xnu_init(struct link_ops *l);

/* mode B: the supplicant over the link's EAPOL path, until DONE, FAILED or the timeout. 0, or -1 with *why. */
int link_wpa_join(const struct link_ops *l, const struct link_bss *b, const uint8_t pmk[32],
    int (*random)(void *, uint8_t *, size_t), void *rctx, int timeout_ms, const char **why);
#endif
