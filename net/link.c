/* SPDX-License-Identifier: MIT-0 */
#include "link.h"
#include <string.h>

int link_wpa_join(const struct link_ops *l, const struct link_bss *b, const uint8_t pmk[32],
    int (*random)(void *, uint8_t *, size_t), void *rctx, int timeout_ms, const char **why)
{
	static struct wpa_sm sm;
	uint8_t spa[6], ours[WPA_RSNE_MAX], in[EAPOL_MAX], out[EAPOL_MAX];
	size_t ol = rsne_ours(ours);

	if (rsne_check(b->rsne, b->rsne_len, why) != 0) {
		return -1;
	}
	if (l->mac(l->ctx, spa) != 0 || l->assoc_rsn(l->ctx, b, ours, ol) != 0) {
		*why = "the access point did not take the association";
		return -1;
	}
	wpa_sm_init(&sm, pmk, b->bssid, spa, b->rsne, b->rsne_len, random, rctx);
	for (int waited = 0; waited < timeout_ms; waited += 500) {
		long n = l->eapol_recv(l->ctx, in, sizeof(in), 500);
		if (n <= 0) {
			continue;
		}
		size_t r = wpa_sm_rx(&sm, in, (size_t)n, out, sizeof(out));
		if (r && l->eapol_send(l->ctx, out, r) != 0) {
			*why = "an EAPOL frame could not be sent";
			return -1;
		}
		if (sm.state == WPA_FAILED) {
			*why = sm.why;
			l->leave(l->ctx);
			return -1;
		}
		if (sm.state == WPA_DONE && r) {
			if (l->install_keys(l->ctx, &sm.keys) != 0) {
				*why = "the driver did not take the keys";
				return -1;
			}
			return 0;
		}
	}
	*why = sm.why ? sm.why : "the access point did not finish the handshake (a wrong passphrase?)";
	l->leave(l->ctx);
	return -1;
}
