/* SPDX-License-Identifier: MIT-0 */
/*
 * The recovery's own WPA2-Personal supplicant (RSN, PSK, CCMP), written from IEEE Std 802.11-2016 clause 12.7
 * (the PRF, the PTK hierarchy, EAPOL-Key frames, the 4-way and group key handshakes). Not derived from any other
 * supplicant. Portable C, no I/O: the link layer (net/link.h) carries the EAPOL frames and installs the keys.
 *
 * What it supports: WPA2-PSK (AKM 00-0F-AC:2), CCMP-128 pairwise and group ciphers, key descriptor version 2
 * (HMAC-SHA1-128 MIC, AES key wrap). Anything else an access point offers is refused rather than half-done:
 * TKIP, WPA1, SAE (WPA3), 802.1X/EAP and PMF-required networks.
 */
#ifndef SXR_WPA_H
#define SXR_WPA_H

#include <stddef.h>
#include <stdint.h>

#define WPA_PMK_LEN 32
#define WPA_NONCE_LEN 32
#define WPA_KCK_LEN 16
#define WPA_KEK_LEN 16
#define WPA_TK_LEN 16
#define WPA_PTK_LEN 48
#define WPA_GTK_MAX 32
#define WPA_RSNE_MAX 64
#define EAPOL_MAX 512

/* key information bits (802.11-2016 Figure 12-33) */
#define KI_VERSION_MASK 0x0007
#define KI_VERSION_AES_HMAC_SHA1 2
#define KI_PAIRWISE 0x0008
#define KI_INSTALL 0x0040
#define KI_ACK 0x0080
#define KI_MIC 0x0100
#define KI_SECURE 0x0200
#define KI_ERROR 0x0400
#define KI_REQUEST 0x0800
#define KI_ENCRYPTED 0x1000

/* 802.11-2016 12.7.1.2: PRF-n with HMAC-SHA1 */
void wpa_prf(const uint8_t *key, size_t klen, const char *label, const uint8_t *data, size_t dlen, uint8_t *out, size_t outlen);
void wpa_psk_pmk(const char *passphrase, const uint8_t *ssid, size_t ssid_len, uint8_t pmk[WPA_PMK_LEN]);
/* "Pairwise key expansion": KCK | KEK | TK */
void wpa_ptk(const uint8_t pmk[WPA_PMK_LEN], const uint8_t aa[6], const uint8_t spa[6], const uint8_t anonce[32],
    const uint8_t snonce[32], uint8_t ptk[WPA_PTK_LEN]);
/* the MIC of an EAPOL-Key frame whose MIC field is zero */
void wpa_mic(const uint8_t kck[16], const uint8_t *frame, size_t len, uint8_t mic[16]);

/* An EAPOL-Key frame, parsed (offsets into the 802.1X frame: version, type, length, then the descriptor) */
struct eapol_key {
	uint16_t info, key_len, data_len;
	uint8_t replay[8];
	uint8_t nonce[32];
	uint8_t mic[16];
	const uint8_t *data;
	size_t frame_len;               /* header + body, what the MIC covers */
};
#define EAPOL_MIC_OFF (4 + 77)          /* the MIC field in the 802.1X frame */
int eapol_key_parse(const uint8_t *f, size_t len, struct eapol_key *k);
size_t eapol_key_build(uint8_t *out, size_t cap, uint16_t info, uint16_t key_len, const uint8_t replay[8],
    const uint8_t nonce[32], const uint8_t *data, uint16_t data_len);

/* the RSN element: 0 when it is WPA2-PSK with CCMP for both ciphers (and not PMF-required), else -1 with *why */
int rsne_check(const uint8_t *ie, size_t len, const char **why);
/* our own RSN element: version 1, CCMP group, CCMP pairwise, PSK; returns its length */
size_t rsne_ours(uint8_t out[WPA_RSNE_MAX]);

enum wpa_state { WPA_IDLE, WPA_WAIT_M3, WPA_DONE, WPA_FAILED };

struct wpa_keys {
	uint8_t tk[WPA_TK_LEN];
	uint8_t gtk[WPA_GTK_MAX];
	unsigned gtk_len, gtk_index;
	uint8_t gtk_rsc[8];
};

struct wpa_sm {
	enum wpa_state state;
	uint8_t pmk[WPA_PMK_LEN];
	uint8_t aa[6], spa[6];
	uint8_t ap_rsne[WPA_RSNE_MAX];  /* what the AP's beacon/probe response said: msg 3 must say the same */
	size_t ap_rsne_len;
	uint8_t anonce[32], snonce[32];
	uint8_t ptk[WPA_PTK_LEN];
	uint8_t replay[8];
	int have_replay, have_ptk;
	struct wpa_keys keys;
	const char *why;                /* the reason when FAILED, or the last frame dropped */
	int (*random)(void *ctx, uint8_t *buf, size_t n);       /* the SNonce's source */
	void *random_ctx;
};

void wpa_sm_init(struct wpa_sm *sm, const uint8_t pmk[32], const uint8_t aa[6], const uint8_t spa[6],
    const uint8_t *ap_rsne, size_t ap_rsne_len, int (*random)(void *, uint8_t *, size_t), void *random_ctx);

/*
 * One EAPOL frame from the access point. Returns the length of the reply written to out (0: no reply; the frame was
 * dropped, and sm->why says why, or the handshake failed: state WPA_FAILED). When the state becomes WPA_DONE the
 * keys in sm->keys are to be installed (the pairwise key after the reply to message 3 has gone out).
 */
size_t wpa_sm_rx(struct wpa_sm *sm, const uint8_t *frame, size_t len, uint8_t *out, size_t cap);

#endif
