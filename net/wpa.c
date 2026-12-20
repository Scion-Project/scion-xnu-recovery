/* SPDX-License-Identifier: MIT-0 */
/* See wpa.h. Clause numbers are IEEE Std 802.11-2016's. */
#include "wpa.h"
#include "../common/crypto.h"
#include "../common/mutate.h"

#include <string.h>

static const uint8_t OUI_IEEE[3] = { 0x00, 0x0f, 0xac };
#define SUITE_CCMP 4
#define SUITE_TKIP 2
#define AKM_PSK 2
#define KDE_GTK 1

/* 12.7.1.2: R = HMAC-SHA1(K, A || 0 || B || i) for i = 0, 1, ... */
void wpa_prf(const uint8_t *key, size_t klen, const char *label, const uint8_t *data, size_t dlen, uint8_t *out, size_t outlen)
{
	uint8_t zero = 0, i = 0, block[SHA1_LEN];

	while (outlen) {
		struct piece v[4] = { { label, strlen(label) }, { &zero, 1 }, { data, dlen }, { &i, 1 } };
		size_t take = outlen < SHA1_LEN ? outlen : SHA1_LEN;
		hmac_sha1_v(key, klen, v, 4, block);
		memcpy(out, block, take);
		out += take;
		outlen -= take;
		i++;
	}
}

/* J.4: PSK = PBKDF2(passphrase, ssid, 4096, 256 bits) */
void wpa_psk_pmk(const char *passphrase, const uint8_t *ssid, size_t ssid_len, uint8_t pmk[WPA_PMK_LEN])
{
	pbkdf2_sha1((const uint8_t *)passphrase, strlen(passphrase), ssid, ssid_len, 4096, pmk, WPA_PMK_LEN);
}

static int lt(const uint8_t *a, const uint8_t *b, size_t n)
{
	return memcmp(a, b, n) < 0;
}

/* 12.7.1.3: PTK = PRF-384(PMK, "Pairwise key expansion", Min(AA,SPA) || Max(AA,SPA) || Min(ANonce,SNonce) || Max(...)) */
void wpa_ptk(const uint8_t pmk[WPA_PMK_LEN], const uint8_t aa[6], const uint8_t spa[6], const uint8_t anonce[32],
    const uint8_t snonce[32], uint8_t ptk[WPA_PTK_LEN])
{
	uint8_t b[6 + 6 + 32 + 32];

	memcpy(b, lt(aa, spa, 6) ? aa : spa, 6);
	memcpy(b + 6, lt(aa, spa, 6) ? spa : aa, 6);
	memcpy(b + 12, lt(anonce, snonce, 32) ? anonce : snonce, 32);
	memcpy(b + 44, lt(anonce, snonce, 32) ? snonce : anonce, 32);
	wpa_prf(pmk, WPA_PMK_LEN, "Pairwise key expansion", b, sizeof(b), ptk, WPA_PTK_LEN);
}

void wpa_mic(const uint8_t kck[16], const uint8_t *frame, size_t len, uint8_t mic[16])
{
	uint8_t full[SHA1_LEN];
	hmac_sha1(kck, 16, frame, len, full);
	memcpy(mic, full, 16);
}

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static void put_be16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

int eapol_key_parse(const uint8_t *f, size_t len, struct eapol_key *k)
{
	size_t body;

	if (len < 99 || f[1] != 3 || f[4] != 2) {       /* EAPOL-Key, RSN descriptor */
		return -1;
	}
	body = be16(f + 2);
	if (body + 4 > len || body < 95) {
		return -1;
	}
	k->info = be16(f + 5);
	k->key_len = be16(f + 7);
	memcpy(k->replay, f + 9, 8);
	memcpy(k->nonce, f + 17, 32);
	memcpy(k->mic, f + EAPOL_MIC_OFF, 16);
	k->data_len = be16(f + 97);
	if ((size_t)k->data_len + 99 > body + 4) {
		return -1;
	}
	k->data = f + 99;
	k->frame_len = body + 4;
	return 0;
}

size_t eapol_key_build(uint8_t *out, size_t cap, uint16_t info, uint16_t key_len, const uint8_t replay[8],
    const uint8_t nonce[32], const uint8_t *data, uint16_t data_len)
{
	size_t len = 99 + (size_t)data_len;

	if (len > cap) {
		return 0;
	}
	memset(out, 0, 99);
	out[0] = 1;                     /* 802.1X-2001: what every access point accepts */
	out[1] = 3;
	put_be16(out + 2, (uint16_t)(len - 4));
	out[4] = 2;
	put_be16(out + 5, info);
	put_be16(out + 7, key_len);
	memcpy(out + 9, replay, 8);
	if (nonce) {
		memcpy(out + 17, nonce, 32);
	}
	put_be16(out + 97, data_len);
	if (data_len) {
		memcpy(out + 99, data, data_len);
	}
	return len;
}

static int suite_is(const uint8_t *s, uint8_t type)
{
	return memcmp(s, OUI_IEEE, 3) == 0 && s[3] == type;
}

int rsne_check(const uint8_t *ie, size_t len, const char **why)
{
	size_t n, off;
	int ccmp = 0, psk = 0;

	if (len < 2 || ie[0] != 0x30 || (size_t)ie[1] + 2 != len || len < 2 + 2 + 4 + 2 + 4 + 2 + 4) {
		*why = "the network's RSN element is malformed (or it is not a WPA2 network)";
		return -1;
	}
	if (ie[2] != 1 || ie[3] != 0) {
		*why = "RSN version is not 1";
		return -1;
	}
	if (!suite_is(ie + 4, SUITE_CCMP)) {
		*why = "the network's group cipher is not CCMP (TKIP networks are not supported)";
		return -1;
	}
	n = (size_t)(ie[8] | ie[9] << 8);
	off = 10;
	if (n == 0 || off + 4 * n + 2 > len) {
		*why = "the RSN element's pairwise list is malformed";
		return -1;
	}
	for (size_t i = 0; i < n; i++) {
		ccmp |= suite_is(ie + off + 4 * i, SUITE_CCMP);
	}
	off += 4 * n;
	n = (size_t)(ie[off] | ie[off + 1] << 8);
	off += 2;
	if (n == 0 || off + 4 * n > len) {
		*why = "the RSN element's AKM list is malformed";
		return -1;
	}
	for (size_t i = 0; i < n; i++) {
		psk |= suite_is(ie + off + 4 * i, AKM_PSK);
	}
	off += 4 * n;
	if (!ccmp) {
		*why = "the network offers no CCMP pairwise cipher";
		return -1;
	}
	if (!psk) {
		*why = "the network is not WPA2-Personal (PSK): WPA3-only and enterprise networks are not supported";
		return -1;
	}
	if (off + 2 <= len && (ie[off] & 0x40)) {
		*why = "the network requires protected management frames, which this supplicant does not do";
		return -1;
	}
	return 0;
}

size_t rsne_ours(uint8_t out[WPA_RSNE_MAX])
{
	static const uint8_t ie[] = {
		0x30, 0x14, 0x01, 0x00,                 /* RSN, version 1 */
		0x00, 0x0f, 0xac, SUITE_CCMP,           /* group */
		0x01, 0x00, 0x00, 0x0f, 0xac, SUITE_CCMP,       /* one pairwise: CCMP */
		0x01, 0x00, 0x00, 0x0f, 0xac, AKM_PSK,  /* one AKM: PSK */
		0x00, 0x00,                             /* capabilities */
	};
	memcpy(out, ie, sizeof(ie));
	return sizeof(ie);
}

void wpa_sm_init(struct wpa_sm *sm, const uint8_t pmk[32], const uint8_t aa[6], const uint8_t spa[6],
    const uint8_t *ap_rsne, size_t ap_rsne_len, int (*random)(void *, uint8_t *, size_t), void *random_ctx)
{
	memset(sm, 0, sizeof(*sm));
	memcpy(sm->pmk, pmk, 32);
	memcpy(sm->aa, aa, 6);
	memcpy(sm->spa, spa, 6);
	if (ap_rsne_len > WPA_RSNE_MAX) {
		ap_rsne_len = 0;                /* rsne_check refuses it later */
	}
	memcpy(sm->ap_rsne, ap_rsne, ap_rsne_len);
	sm->ap_rsne_len = ap_rsne_len;
	sm->random = random;
	sm->random_ctx = random_ctx;
	sm->state = WPA_IDLE;
}

static int replay_newer(const struct wpa_sm *sm, const uint8_t r[8])
{
	return !sm->have_replay || memcmp(r, sm->replay, 8) > 0;
}

static int mic_ok(const uint8_t kck[16], const uint8_t *frame, const struct eapol_key *k)
{
	uint8_t copy[EAPOL_MAX], mic[16];

	if (k->frame_len > sizeof(copy)) {
		return 0;
	}
	memcpy(copy, frame, k->frame_len);
	memset(copy + EAPOL_MIC_OFF, 0, 16);
	wpa_mic(kck, copy, k->frame_len, mic);
	return ct_equal(mic, k->mic, 16);
}

static size_t sign(const uint8_t kck[16], uint8_t *frame, size_t len)
{
	uint8_t mic[16];
	if (len) {
		wpa_mic(kck, frame, len, mic);
		memcpy(frame + EAPOL_MIC_OFF, mic, 16);
	}
	return len;
}

/* the key data of message 3 or the group message: its GTK KDE (and, for message 3, the RSN element to compare) */
static int key_data(struct wpa_sm *sm, const uint8_t *d, size_t n, int need_rsne)
{
	int rsne_seen = 0, gtk_seen = 0;

	for (size_t off = 0; off + 2 <= n;) {
		uint8_t type = d[off], len = d[off + 1];
		if (off + 2 + len > n) {
			sm->why = "the key data is malformed";
			return -1;
		}
		if (type == 0x30) {
			if (SXR_CHECK(23) && (sm->ap_rsne_len != (size_t)len + 2 || memcmp(sm->ap_rsne, d + off, sm->ap_rsne_len) != 0)) {
				sm->why = "message 3's RSN element differs from the network's beacon: a downgrade is refused";
				return -1;
			}
			rsne_seen = 1;
		} else if (type == 0xdd && len == 0) {
			break;                  /* padding */
		} else if (type == 0xdd && len >= 6 && memcmp(d + off + 2, OUI_IEEE, 3) == 0 && d[off + 5] == KDE_GTK) {
			unsigned glen = len - 6u;
			if (glen < 16 || glen > WPA_GTK_MAX) {
				sm->why = "the group key's length is wrong";
				return -1;
			}
			sm->keys.gtk_index = d[off + 6] & 3;
			memcpy(sm->keys.gtk, d + off + 8, glen);
			sm->keys.gtk_len = glen;
			gtk_seen = 1;
		}
		off += 2 + (size_t)len;
	}
	if (SXR_CHECK(26) && need_rsne && !rsne_seen) {
		sm->why = "message 3 has no RSN element";
		return -1;
	}
	if (!gtk_seen) {
		sm->why = "no group key was sent";
		return -1;
	}
	return 0;
}

static size_t fail(struct wpa_sm *sm, const char *why)
{
	sm->why = why;
	sm->state = WPA_FAILED;
	return 0;
}

size_t wpa_sm_rx(struct wpa_sm *sm, const uint8_t *frame, size_t len, uint8_t *out, size_t cap)
{
	struct eapol_key k;
	uint8_t rsne[WPA_RSNE_MAX], plain[EAPOL_MAX];
	const char *why;

	if (sm->state == WPA_FAILED) {
		return 0;
	}
	if (eapol_key_parse(frame, len, &k) != 0 || len > EAPOL_MAX) {
		sm->why = "not an RSN EAPOL-Key frame: dropped";
		return 0;
	}
	if ((k.info & KI_VERSION_MASK) != KI_VERSION_AES_HMAC_SHA1) {
		return fail(sm, "the access point uses another key descriptor version (not WPA2 CCMP)");
	}
	if (!(k.info & KI_ACK) || (k.info & KI_REQUEST)) {
		sm->why = "not a frame from the authenticator: dropped";
		return 0;
	}
	if (SXR_CHECK(20) && !replay_newer(sm, k.replay)) {
		sm->why = "an old replay counter: dropped";
		return 0;
	}
	if (k.info & KI_PAIRWISE) {
		if (!(k.info & KI_MIC)) {
			/* message 1: the ANonce. A repeated message 1 starts over with a fresh SNonce. */
			if (SXR_CHECK(25) && rsne_check(sm->ap_rsne, sm->ap_rsne_len, &why) != 0) {
				return fail(sm, why);
			}
			memcpy(sm->anonce, k.nonce, 32);
			if (sm->random(sm->random_ctx, sm->snonce, 32) != 0) {
				return fail(sm, "no random numbers for the SNonce");
			}
			wpa_ptk(sm->pmk, sm->aa, sm->spa, sm->anonce, sm->snonce, sm->ptk);
			sm->have_ptk = 1;
			memcpy(sm->replay, k.replay, 8);
			sm->have_replay = 1;
			sm->state = WPA_WAIT_M3;
			size_t rl = rsne_ours(rsne);
			size_t n = eapol_key_build(out, cap, KI_VERSION_AES_HMAC_SHA1 | KI_PAIRWISE | KI_MIC, 0, k.replay,
			    sm->snonce, rsne, (uint16_t)rl);
			return sign(sm->ptk, out, n);
		}
		/* message 3 */
		if (sm->state != WPA_WAIT_M3 && sm->state != WPA_DONE) {
			sm->why = "message 3 before message 1: dropped";
			return 0;
		}
		if (SXR_CHECK(21) && memcmp(k.nonce, sm->anonce, 32) != 0) {
			sm->why = "message 3's ANonce is not message 1's: dropped";
			return 0;
		}
		if (SXR_CHECK(22) && !mic_ok(sm->ptk, frame, &k)) {
			sm->why = "message 3's MIC is wrong (a wrong passphrase, or a forged frame): dropped";
			return 0;
		}
		if (!(k.info & KI_INSTALL) || !(k.info & KI_ENCRYPTED) || !(k.info & KI_SECURE)) {
			return fail(sm, "message 3 does not ask for the keys to be installed");
		}
		if (k.key_len != WPA_TK_LEN) {
			return fail(sm, "message 3's key length is not CCMP's");
		}
		if (k.data_len < 24 || k.data_len % 8 || (size_t)k.data_len - 8 > sizeof(plain) ||
		    aes_key_unwrap(sm->ptk + WPA_KCK_LEN, k.data, k.data_len, plain) != 0) {
			return fail(sm, "message 3's key data does not decrypt");
		}
		if (key_data(sm, plain, k.data_len - 8u, 1) != 0) {
			return fail(sm, sm->why);
		}
		memcpy(sm->replay, k.replay, 8);
		memcpy(sm->keys.tk, sm->ptk + WPA_KCK_LEN + WPA_KEK_LEN, WPA_TK_LEN);
		sm->state = WPA_DONE;
		size_t n = eapol_key_build(out, cap, KI_VERSION_AES_HMAC_SHA1 | KI_PAIRWISE | KI_MIC | KI_SECURE, 0,
		    k.replay, NULL, NULL, 0);
		return sign(sm->ptk, out, n);
	}
	/* the group key handshake, message 1 (a new GTK) */
	if (SXR_CHECK(27) && sm->state != WPA_DONE) {
		sm->why = "a group key before the pairwise handshake: dropped";
		return 0;
	}
	if (SXR_CHECK(24) && (!(k.info & KI_MIC) || !mic_ok(sm->ptk, frame, &k))) {
		sm->why = "the group message's MIC is wrong: dropped";
		return 0;
	}
	if (!(k.info & KI_ENCRYPTED) || k.data_len < 24 || k.data_len % 8 || (size_t)k.data_len - 8 > sizeof(plain) ||
	    aes_key_unwrap(sm->ptk + WPA_KCK_LEN, k.data, k.data_len, plain) != 0 ||
	    key_data(sm, plain, k.data_len - 8u, 0) != 0) {
		sm->why = "the group message's key data does not decrypt: dropped";
		return 0;
	}
	memcpy(sm->replay, k.replay, 8);
	size_t n = eapol_key_build(out, cap, KI_VERSION_AES_HMAC_SHA1 | KI_MIC | KI_SECURE, 0, k.replay, NULL, NULL, 0);
	return sign(sm->ptk, out, n);
}
