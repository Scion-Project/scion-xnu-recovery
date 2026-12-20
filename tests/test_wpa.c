/* SPDX-License-Identifier: MIT-0 */
/*
 * The supplicant: the 802.11 PRF vectors, PMK/PTK/MIC known answers (cross-checked by tests/wpa_crossref.py), and
 * whole 4-way and group handshakes against a simulated access point written here from the standard's authenticator
 * side, including the frames a supplicant must refuse.
 */
#include "../net/wpa.h"
#include "../common/crypto.h"
#include "check.h"

static const uint8_t AA[6] = { 0xa0, 0xa1, 0xa1, 0xa3, 0xa4, 0xa5 };
static const uint8_t SPA[6] = { 0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb5 };
static uint8_t ANONCE[32], SNONCE_SEQ[32];

static int fixed_random(void *ctx, uint8_t *buf, size_t n)
{
	(void)ctx;
	memcpy(buf, SNONCE_SEQ, n);
	return 0;
}

/* the AP's beacon RSN element: CCMP/CCMP/PSK, capabilities 0 */
static const uint8_t AP_RSNE[] = { 0x30, 0x14, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac, 2,
	0, 0 };
static const uint8_t TKIP_RSNE[] = { 0x30, 0x14, 1, 0, 0, 0x0f, 0xac, 2, 1, 0, 0, 0x0f, 0xac, 4, 1, 0, 0, 0x0f, 0xac,
	2, 0, 0 };

struct ap {
	uint8_t pmk[32], ptk[48], snonce[32];
	uint8_t gtk[16];
	uint64_t replay;
};

static void put_replay(uint8_t r[8], uint64_t v)
{
	for (int i = 7; i >= 0; i--, v >>= 8) {
		r[i] = (uint8_t)v;
	}
}

static size_t ap_msg1(struct ap *ap, uint8_t *out)
{
	uint8_t r[8];
	put_replay(r, ++ap->replay);
	return eapol_key_build(out, EAPOL_MAX, KI_VERSION_AES_HMAC_SHA1 | KI_PAIRWISE | KI_ACK, 16, r, ANONCE, NULL, 0);
}

/* key data: [the RSN element] + the GTK KDE, padded (0xdd 0x00...) and wrapped with the KEK */
static uint16_t ap_keydata(const struct ap *ap, const uint8_t *rsne, size_t rl, int gtk, uint8_t *out)
{
	uint8_t plain[128];
	size_t n = 0;
	if (rl) {
		memcpy(plain, rsne, rl);
		n = rl;
	}
	if (gtk) {
		const uint8_t kde[] = { 0xdd, 22, 0x00, 0x0f, 0xac, 1, 1, 0 };
		memcpy(plain + n, kde, sizeof(kde));
		memcpy(plain + n + sizeof(kde), ap->gtk, 16);
		n += sizeof(kde) + 16;
	}
	if (n % 8 || n < 16) {
		plain[n++] = 0xdd;
		while (n % 8 || n < 16) {
			plain[n++] = 0;
		}
	}
	aes_key_wrap(ap->ptk + 16, plain, n, out);
	return (uint16_t)(n + 8);
}

static size_t ap_sign(const struct ap *ap, uint8_t *f, size_t n)
{
	uint8_t mic[16];
	wpa_mic(ap->ptk, f, n, mic);
	memcpy(f + EAPOL_MIC_OFF, mic, 16);
	return n;
}

static size_t ap_msg3(struct ap *ap, uint8_t *out, const uint8_t *rsne, size_t rl, const uint8_t *anonce, int bad_mic)
{
	uint8_t r[8], kd[160];
	uint16_t kl = ap_keydata(ap, rsne, rl, 1, kd);
	put_replay(r, ++ap->replay);
	size_t n = eapol_key_build(out, EAPOL_MAX, KI_VERSION_AES_HMAC_SHA1 | KI_PAIRWISE | KI_INSTALL | KI_ACK | KI_MIC |
	    KI_SECURE | KI_ENCRYPTED, 16, r, anonce, kd, kl);
	ap_sign(ap, out, n);
	if (bad_mic) {
		out[EAPOL_MIC_OFF] ^= 1;
	}
	return n;
}

static size_t ap_group(struct ap *ap, uint8_t *out, int bad_mic)
{
	uint8_t r[8], kd[160];
	uint16_t kl = ap_keydata(ap, NULL, 0, 1, kd);
	put_replay(r, ++ap->replay);
	size_t n = eapol_key_build(out, EAPOL_MAX, KI_VERSION_AES_HMAC_SHA1 | KI_ACK | KI_MIC | KI_SECURE |
	    KI_ENCRYPTED, 16, r, NULL, kd, kl);
	ap_sign(ap, out, n);
	if (bad_mic) {
		out[EAPOL_MIC_OFF + 3] ^= 0x80;
	}
	return n;
}

/* the authenticator's check of message 2 or 4: parse, MIC; for message 2 derive the PTK from its SNonce first */
static int ap_check(struct ap *ap, const uint8_t *f, size_t n, int msg2)
{
	struct eapol_key k;
	uint8_t copy[EAPOL_MAX], mic[16];
	if (eapol_key_parse(f, n, &k) != 0) {
		return -1;
	}
	if (msg2) {
		memcpy(ap->snonce, k.nonce, 32);
		wpa_ptk(ap->pmk, AA, SPA, ANONCE, ap->snonce, ap->ptk);
		uint8_t ours[WPA_RSNE_MAX];
		size_t ol = rsne_ours(ours);
		if (k.data_len != ol || memcmp(k.data, ours, ol) != 0) {
			return -2;
		}
	}
	memcpy(copy, f, k.frame_len);
	memset(copy + EAPOL_MIC_OFF, 0, 16);
	wpa_mic(ap->ptk, copy, k.frame_len, mic);
	if (memcmp(mic, k.mic, 16) != 0) {
		return -3;
	}
	if (!(k.info & KI_MIC) || (k.info & KI_ACK)) {
		return -4;
	}
	if (!msg2 && !(k.info & KI_SECURE)) {
		return -5;
	}
	return 0;
}

static void setup(struct ap *ap, struct wpa_sm *sm, const uint8_t *beacon_rsne, size_t bl)
{
	memset(ap, 0, sizeof(*ap));
	wpa_psk_pmk("radiustest", (const uint8_t *)"linksys", 7, ap->pmk);
	for (int i = 0; i < 16; i++) {
		ap->gtk[i] = (uint8_t)(0xc0 + i);
	}
	wpa_sm_init(sm, ap->pmk, AA, SPA, beacon_rsne, bl, fixed_random, NULL);
}

/* the pairwise handshake up to and including message 4 */
static void handshake(struct ap *ap, struct wpa_sm *sm)
{
	uint8_t f[EAPOL_MAX], out[EAPOL_MAX];
	size_t n = ap_msg1(ap, f), r = wpa_sm_rx(sm, f, n, out, sizeof(out));
	CHECK(r > 0 && ap_check(ap, out, r, 1) == 0);
	n = ap_msg3(ap, f, AP_RSNE, sizeof(AP_RSNE), ANONCE, 0);
	r = wpa_sm_rx(sm, f, n, out, sizeof(out));
	CHECK(r > 0 && ap_check(ap, out, r, 0) == 0);
	CHECK(sm->state == WPA_DONE);
}

int main(void)
{
	uint8_t out[128];

	for (int i = 0; i < 32; i++) {
		ANONCE[i] = (uint8_t)(0x10 + i);
		SNONCE_SEQ[i] = (uint8_t)(0x40 + i);
	}

	/* the PRF: IEEE 802.11 (12.7.1.2) test vectors */
	{
		uint8_t k[20];
		memset(k, 0x0b, 20);
		wpa_prf(k, 20, "prefix", (const uint8_t *)"Hi There", 8, out, 64);
		CHECK_HEX(out, 64, "bcd4c650b30b9684951829e0d75f9d54b862175ed9f00606e17d8da35402ffee"
		    "75df78c3d31e0f889f012120c0862beb67753e7439ae242edb8373698356cf5a");
		wpa_prf((const uint8_t *)"Jefe", 4, "prefix-2", (const uint8_t *)"what do ya want for nothing?", 28, out, 64);
		CHECK_HEX(out, 64, "47c4908e30c947521ad20be9053450ecbea23d3aa604b77326d8b3825ff7475c"
		    "06f51fb9c5313d1e9f90d897d134b72e090fc23150bc8414382043418678e700");
	}
	/* PMK (J.4 vectors), PTK and MIC */
	{
		uint8_t pmk[32], ptk[48], mic[16], f[99];
		wpa_psk_pmk("password", (const uint8_t *)"IEEE", 4, pmk);
		CHECK_HEX(pmk, 32, "f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e");
		wpa_psk_pmk("radiustest", (const uint8_t *)"linksys", 7, pmk);
		CHECK_HEX(pmk, 32, "ffba0f8b74920fca014f29ba5868c0618cd601f7691982f256fa00e0d91a4337");
		wpa_ptk(pmk, AA, SPA, ANONCE, SNONCE_SEQ, ptk);
		CHECK_HEX(ptk, 48, "6270b68499e01198825c72bb8f35a1398e9ffb64e1512c4962d7007555cde9cb"
		    "6f3c79dd9affa60c3a464795a8149c64");
		uint8_t ptk2[48];
		wpa_ptk(pmk, SPA, AA, SNONCE_SEQ, ANONCE, ptk2);        /* the order of the inputs does not matter */
		CHECK(memcmp(ptk, ptk2, 48) == 0);
		memset(f, 0, sizeof(f));
		hex_decode("0103005f02010a0010000000000000000101", f, 18);
		wpa_mic(ptk, f, sizeof(f), mic);
		CHECK_HEX(mic, 16, "c67de0fddef677af1d5fea0fc87f614a");
	}
	/* the RSN element */
	{
		const char *why = NULL;
		uint8_t ours[WPA_RSNE_MAX], e[sizeof(AP_RSNE)];
		size_t ol = rsne_ours(ours);
		CHECK(rsne_check(ours, ol, &why) == 0);
		CHECK(rsne_check(AP_RSNE, sizeof(AP_RSNE), &why) == 0);
		CHECK(rsne_check(TKIP_RSNE, sizeof(TKIP_RSNE), &why) != 0);
		memcpy(e, AP_RSNE, sizeof(e));
		e[19] = 8;                      /* SAE (WPA3) only */
		CHECK(rsne_check(e, sizeof(e), &why) != 0);
		memcpy(e, AP_RSNE, sizeof(e));
		e[20] = 0x40;                   /* MFP required */
		CHECK(rsne_check(e, sizeof(e), &why) != 0);
		CHECK(rsne_check(AP_RSNE, sizeof(AP_RSNE) - 1, &why) != 0);
	}
	/* EAPOL-Key frames: build, then parse; truncated and inconsistent frames refused */
	{
		uint8_t f[EAPOL_MAX], r[8] = { 0, 0, 0, 0, 0, 0, 0, 7 };
		struct eapol_key k;
		size_t n = eapol_key_build(f, sizeof(f), 0x10a, 16, r, ANONCE, (const uint8_t *)"abcd", 4);
		CHECK(n == 103 && eapol_key_parse(f, n, &k) == 0 && k.info == 0x10a && k.data_len == 4 &&
		    memcmp(k.data, "abcd", 4) == 0 && k.frame_len == 103 && k.replay[7] == 7);
		CHECK(eapol_key_parse(f, n - 1, &k) != 0);
		f[98] = 200;
		CHECK(eapol_key_parse(f, n, &k) != 0);
		CHECK(eapol_key_build(f, 100, 0, 0, r, NULL, (const uint8_t *)"abcd", 4) == 0);
	}

	struct ap ap;
	struct wpa_sm sm;
	uint8_t f[EAPOL_MAX], o[EAPOL_MAX];
	size_t n, r;

	/* a whole handshake: both sides agree on the PTK; the TK and GTK are what the AP has */
	setup(&ap, &sm, AP_RSNE, sizeof(AP_RSNE));
	handshake(&ap, &sm);
	CHECK(memcmp(sm.keys.tk, ap.ptk + 32, 16) == 0);
	CHECK(sm.keys.gtk_len == 16 && memcmp(sm.keys.gtk, ap.gtk, 16) == 0 && sm.keys.gtk_index == 1);
	/* a group rekey */
	ap.gtk[0] ^= 0xff;
	n = ap_group(&ap, f, 0);
	r = wpa_sm_rx(&sm, f, n, o, sizeof(o));
	CHECK(r > 0 && ap_check(&ap, o, r, 0) == 0 && memcmp(sm.keys.gtk, ap.gtk, 16) == 0);
	/* (check 24) a group message with a bad MIC: dropped, the old GTK kept */
	uint8_t was = ap.gtk[1];
	ap.gtk[1] ^= 0xff;
	n = ap_group(&ap, f, 1);
	CHECK(wpa_sm_rx(&sm, f, n, o, sizeof(o)) == 0 && sm.keys.gtk[1] == was && sm.state == WPA_DONE);
	/* (check 20) an old message 3 replayed: dropped */
	{
		struct ap old = ap;
		old.replay = 1;                 /* the counter message 3 had */
		n = ap_msg3(&old, f, AP_RSNE, sizeof(AP_RSNE), ANONCE, 0);
		CHECK(wpa_sm_rx(&sm, f, n, o, sizeof(o)) == 0);
	}

	/* (check 22) a wrong passphrase: message 3's MIC does not verify, no keys */
	setup(&ap, &sm, AP_RSNE, sizeof(AP_RSNE));
	n = ap_msg1(&ap, f);
	CHECK(wpa_sm_rx(&sm, f, n, o, sizeof(o)) > 0);
	n = ap_msg3(&ap, f, AP_RSNE, sizeof(AP_RSNE), ANONCE, 0);    /* the AP never saw msg 2: its PTK is zero */
	CHECK(wpa_sm_rx(&sm, f, n, o, sizeof(o)) == 0 && sm.state == WPA_WAIT_M3);
	/* the same with a right PTK but a flipped MIC bit */
	setup(&ap, &sm, AP_RSNE, sizeof(AP_RSNE));
	n = ap_msg1(&ap, f);
	r = wpa_sm_rx(&sm, f, n, o, sizeof(o));
	CHECK(ap_check(&ap, o, r, 1) == 0);
	n = ap_msg3(&ap, f, AP_RSNE, sizeof(AP_RSNE), ANONCE, 1);
	CHECK(wpa_sm_rx(&sm, f, n, o, sizeof(o)) == 0 && sm.state == WPA_WAIT_M3);
	/* (check 21) message 3 with another ANonce (and a MIC made with the real PTK): dropped */
	{
		uint8_t other[32];
		memcpy(other, ANONCE, 32);
		other[5] ^= 1;
		n = ap_msg3(&ap, f, AP_RSNE, sizeof(AP_RSNE), other, 0);
		CHECK(wpa_sm_rx(&sm, f, n, o, sizeof(o)) == 0 && sm.state == WPA_WAIT_M3);
	}
	/* (check 23) message 3's RSN element is not the beacon's: a downgrade, the handshake fails */
	n = ap_msg3(&ap, f, TKIP_RSNE, sizeof(TKIP_RSNE), ANONCE, 0);
	CHECK(wpa_sm_rx(&sm, f, n, o, sizeof(o)) == 0 && sm.state == WPA_FAILED);
	/* (check 26) message 3 without an RSN element */
	setup(&ap, &sm, AP_RSNE, sizeof(AP_RSNE));
	n = ap_msg1(&ap, f);
	r = wpa_sm_rx(&sm, f, n, o, sizeof(o));
	CHECK(ap_check(&ap, o, r, 1) == 0);
	n = ap_msg3(&ap, f, NULL, 0, ANONCE, 0);
	CHECK(wpa_sm_rx(&sm, f, n, o, sizeof(o)) == 0 && sm.state == WPA_FAILED);
	/* (check 25) a TKIP network is refused at message 1, before anything is sent */
	setup(&ap, &sm, TKIP_RSNE, sizeof(TKIP_RSNE));
	n = ap_msg1(&ap, f);
	CHECK(wpa_sm_rx(&sm, f, n, o, sizeof(o)) == 0 && sm.state == WPA_FAILED);
	/* (check 27) a group message before the pairwise handshake, signed with the all-zero KCK the supplicant has
	 * before message 1: dropped */
	setup(&ap, &sm, AP_RSNE, sizeof(AP_RSNE));
	n = ap_group(&ap, f, 0);
	CHECK(wpa_sm_rx(&sm, f, n, o, sizeof(o)) == 0 && sm.state == WPA_IDLE && sm.keys.gtk_len == 0);
	/* a repeated message 1 (the AP timed out) restarts with the same result */
	setup(&ap, &sm, AP_RSNE, sizeof(AP_RSNE));
	n = ap_msg1(&ap, f);
	CHECK(wpa_sm_rx(&sm, f, n, o, sizeof(o)) > 0);
	handshake(&ap, &sm);

	return CHECK_DONE("wpa");
}
