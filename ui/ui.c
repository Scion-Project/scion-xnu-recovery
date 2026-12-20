/* SPDX-License-Identifier: MIT-0 */
#include "ui.h"
#include "icons.h"
#include "theme.h"

#include <stdio.h>
#include <string.h>

#define PI 3.14159265358979f

struct ctx {
	struct canvas *c;
	const struct ui_fonts *f;
	struct ui_state *s;
	float dp;
	int W, H;
};
#define D(v) ((v) * x->dp)
#define DI(v) ((int)((v) * x->dp + 0.5f))

static int target(struct ctx *x, float rx, float ry, float rw, float rh, enum action a, int arg)
{
	struct ui_state *s = x->s;
	if (s->ntargets >= UI_TARGETS) {
		return 0;
	}
	s->targets[s->ntargets] = (struct ui_target){ { (int)rx, (int)ry, (int)rw, (int)rh }, a, arg };
	return s->focus == s->ntargets++;
}

static void text(struct ctx *x, int semibold, float size, float px, float py, uint32_t col, const char *t)
{
	draw_text(x->c, semibold ? x->f->semibold : x->f->regular, D(size), (int)px, (int)py, col, t);
}

static void text_fit(struct ctx *x, int semibold, float size, float px, float py, float maxw, uint32_t col, const char *t)
{
	draw_text_fit(x->c, semibold ? x->f->semibold : x->f->regular, D(size), (int)px, (int)py, (int)maxw, col, t);
}

static int twidth(struct ctx *x, int semibold, float size, const char *t)
{
	return text_width(semibold ? x->f->semibold : x->f->regular, D(size), t);
}

/* a label in spaced capitals */
static void section(struct ctx *x, float y, const char *t)
{
	char buf[64];
	size_t n = 0;
	for (const char *p = t; *p && n + 2 < sizeof(buf); p++) {
		buf[n++] = *p;
		if (p[1]) buf[n++] = ' ';
	}
	buf[n] = 0;
	(void)buf;
	text(x, 1, 12, D(DP_MARGIN + 4), y, C_TEXT3, t);
}

static void card(struct ctx *x, float cx, float cy, float w, float h, float r, int focused)
{
	fill_rrect(x->c, cx, cy, w, h, r, solid(focused ? C_SURFACE2 : C_SURFACE));
	if (focused) {
		stroke_rrect(x->c, cx - D(1), cy - D(1), w + D(2), h + D(2), r + D(1), D(2), C_ACCENT);
	} else {
		stroke_rrect(x->c, cx, cy, w, h, r, D(1), C_STROKE);
	}
}

static void icon_tile(struct ctx *x, float cx, float cy, float size, enum icon ic, uint32_t col)
{
	fill_rrect(x->c, cx - size / 2, cy - size / 2, size, size, size * 0.32f, solid(with_alpha(col, 0.14f)));
	icon(x->c, ic, cx, cy, size * 0.56f, col);
}

/* a list card: icon tile, title, subtitle, chevron */
static float row(struct ctx *x, float y, enum icon ic, const char *title, const char *sub, enum action a, int arg,
    uint32_t tint)
{
	float m = D(DP_MARGIN), w = (float)x->W - 2 * m, h = D(DP_ROW_H);
	int f = target(x, m, y, w, h, a, arg);
	card(x, m, y, w, h, D(DP_CARD_R), f);
	icon_tile(x, m + D(40), y + h / 2, D(44), ic, tint);
	float tx = m + D(76), maxw = w - D(76) - D(44);
	text_fit(x, 1, 17, tx, y + h / 2 - D(4), maxw, C_TEXT, title);
	text_fit(x, 0, 13.5f, tx, y + h / 2 + D(17), maxw, C_TEXT2, sub);
	icon(x->c, IC_CHEVRON_R, m + w - D(24), y + h / 2, D(22), f ? C_ACCENT : C_TEXT3);
	return y + h + D(10);
}

static void button(struct ctx *x, float bx, float by, float w, float h, const char *label, int primary, enum action a,
    int arg)
{
	int f = target(x, bx, by, w, h, a, arg);
	float r = h * 0.32f;
	if (primary) {
		struct paint g = { C_ACCENT_LO, C_ACCENT_HI, bx, by, bx + w, by + h, 1 };
		fill_rrect(x->c, bx, by, w, h, r, g);
		if (f) {
			stroke_rrect(x->c, bx - D(4), by - D(4), w + D(8), h + D(8), r + D(4), D(2), C_ACCENT);
		}
	} else {
		fill_rrect(x->c, bx, by, w, h, r, solid(f ? C_SURFACE2 : C_SURFACE));
		stroke_rrect(x->c, bx, by, w, h, r, D(f ? 2 : 1), f ? C_ACCENT : C_STROKE);
	}
	int cap = font_cap_height(x->f->semibold, D(16.5f));
	int tw = twidth(x, 1, 16.5f, label);
	text(x, 1, 16.5f, bx + (w - (float)tw) / 2, by + h / 2 + (float)cap / 2, primary ? C_ON_ACCENT : C_TEXT, label);
}

/* a pill with an icon and a label */
static float chip(struct ctx *x, float cx, float cy, int kind, const char *label)
{
	float h = D(34), tw = (float)twidth(x, 1, 13, label), w = D(12 + 24 + 8 + 14) + tw;
	fill_rrect(x->c, cx, cy, w, h, h / 2, solid(C_SURFACE));
	stroke_rrect(x->c, cx, cy, w, h, h / 2, D(1), C_STROKE);
	float ix = cx + D(12 + 12), iy = cy + h / 2;
	struct ui_state *s = x->s;
	if (kind == 0) {
		icon_battery(x->c, ix, iy, D(22), s->battery, s->charging, C_TEXT2);
	} else if (kind == 1) {
		icon_wifi_level(x->c, ix, iy - D(2), D(20), s->wifi[0] ? s->wifi_bars : 0, C_ACCENT, C_TEXT3);
	} else {
		icon(x->c, IC_USB, ix, iy, D(20), s->usb_host ? C_ACCENT : C_TEXT3);
	}
	int cap = font_cap_height(x->f->semibold, D(13));
	text(x, 1, 13, ix + D(20), iy + (float)cap / 2, C_TEXT2, label);
	return cx + w + D(8);
}

static void status_chips(struct ctx *x, float y)
{
	struct ui_state *s = x->s;
	char b[24];
	float cx = D(DP_MARGIN);
	if (s->battery >= 0) {
		snprintf(b, sizeof(b), "%d%%", s->battery);
	} else {
		snprintf(b, sizeof(b), "—");
	}
	cx = chip(x, cx, y, 0, b);
	cx = chip(x, cx, y, 1, s->wifi[0] ? s->wifi : "Not connected");
	chip(x, cx, y, 2, s->usb_host ? "Host" : "USB");
}

static void header(struct ctx *x)
{
	float y = D(28);
	scion_mark(x->c, D(DP_MARGIN), y, D(56));
	text(x, 1, 26, D(DP_MARGIN + 52), y + D(28), C_TEXT, "Scion Recovery");
	text(x, 0, 14, D(DP_MARGIN + 52), y + D(50), C_TEXT2, x->s->device);
	status_chips(x, D(100));
}

/* the bar at the top of every other page: back, title, the status icons */
static void appbar(struct ctx *x, const char *title)
{
	float y = D(28), sz = D(48);
	int f = target(x, D(DP_MARGIN - 6), y - D(6), sz + D(12), sz + D(12), A_BACK, 0);
	fill_circle(x->c, D(DP_MARGIN) + sz / 2, y + sz / 2, sz / 2, solid(f ? C_SURFACE2 : C_SURFACE));
	if (f) {
		stroke_arc(x->c, D(DP_MARGIN) + sz / 2, y + sz / 2, sz / 2 + D(1), D(2), 0, 2 * PI, solid(C_ACCENT));
	}
	icon(x->c, IC_CHEVRON_L, D(DP_MARGIN) + sz / 2 - D(1), y + sz / 2, D(24), C_TEXT);
	int cap = font_cap_height(x->f->semibold, D(22));
	text(x, 1, 22, D(DP_MARGIN) + sz + D(14), y + sz / 2 + (float)cap / 2, C_TEXT, title);
	/* status at the right: Wi-Fi and the battery, small */
	float rx = (float)x->W - D(DP_MARGIN);
	icon_battery(x->c, rx - D(14), y + sz / 2, D(24), x->s->battery, x->s->charging, C_TEXT2);
	icon_wifi_level(x->c, rx - D(46), y + sz / 2 - D(2), D(20), x->s->wifi[0] ? x->s->wifi_bars : 0, C_TEXT2, C_TEXT3);
}

static void footer(struct ctx *x, const char *hint)
{
	float y = (float)x->H - D(40);
	/* the key hints: two small key caps and the words */
	float kx = D(DP_MARGIN + 4);
	for (int i = 0; i < 2; i++) {
		fill_rrect(x->c, kx, y - D(15), D(22), D(20), D(6), solid(C_SURFACE2));
		icon(x->c, i ? IC_CHEVRON_D : IC_CHEVRON_U, kx + D(11), y - D(5), D(16), C_TEXT2);
		kx += D(26);
	}
	text(x, 0, 12.5f, kx + D(4), y, C_TEXT3, hint);
	char v[64];
	snprintf(v, sizeof(v), "%s", x->s->version);
	text(x, 0, 12.5f, (float)x->W - D(DP_MARGIN + 4) - (float)twidth(x, 0, 12.5f, v), y, C_TEXT3, v);
}

/* ---- pages ---- */
static void page_home(struct ctx *x)
{
	header(x);
	float y = D(166);
	section(x, y, "INSTALL");
	y += D(12);
	y = row(x, y, IC_WIFI, "Install over Wi-Fi", "Fetch a channel image, check every hash", A_GO_WIFI, 0, C_ACCENT);
	y = row(x, y, IC_USB, "Install over USB", "From the host: sxr_usb.py install", A_GO_USB, 0, C_ACCENT);
	y += D(12);
	section(x, y, "MANAGE");
	y += D(12);
	y = row(x, y, IC_ARCHIVE, "Back up & restore root", "USERDATA, chunk by chunk, hashed", A_GO_BACKUP, 0, C_ACCENT);
	y = row(x, y, IC_LOGS, "Logs", "What this recovery did, and why", A_GO_LOGS, 0, C_ACCENT);
	y = row(x, y, IC_POWER, "Reboot", "Scion, recovery or download mode", A_GO_REBOOT, 0, C_ACCENT);
	/* what this recovery will and will not do */
	y += D(4);
	float m = D(DP_MARGIN), w = (float)x->W - 2 * m;
	fill_rrect(x->c, m, y, w, D(66), D(DP_CARD_R), solid(with_alpha(C_ACCENT, 0.07f)));
	icon(x->c, IC_SHIELD, m + D(30), y + D(33), D(28), C_ACCENT);
	text(x, 1, 14, m + D(56), y + D(28), C_TEXT, "Writes BOOT and USERDATA. Nothing else.");
	text(x, 0, 12.5f, m + D(56), y + D(48), C_TEXT2, "Hashed first, read back after. No wipe, ever.");
	footer(x, "Volume to move · Power to select");
}

static void kv(struct ctx *x, float y, const char *k, const char *v, int check)
{
	float m = D(DP_MARGIN + 20);
	text(x, 0, 13, m, y, C_TEXT2, k);
	float vx = m + D(118), maxw = (float)x->W - vx - D(DP_MARGIN + 20) - (check ? D(24) : 0);
	text_fit(x, 1, 13.5f, vx, y, maxw, C_TEXT, v);
	if (check) {
		icon(x->c, IC_CHECK, (float)x->W - D(DP_MARGIN + 28), y - D(5), D(18), C_ACCENT);
	}
}

static void short_hash(char out[24], const char *h)
{
	if (strlen(h) < 64) {
		snprintf(out, 24, "%.23s", h);
		return;
	}
	snprintf(out, 24, "%.8s…%.8s", h, h + 56);
}

static void page_wifi(struct ctx *x)
{
	struct ui_state *s = x->s;
	char b[96];
	appbar(x, "Install over Wi-Fi");
	float y = D(104);
	section(x, y, "NETWORK");
	y += D(14);
	y = row(x, y, IC_WIFI, s->wifi[0] ? s->wifi : "Choose a network", s->wifi[0] ? s->wifi_detail : "WPA2-Personal networks",
	    A_GO_NETWORKS, 0, s->wifi[0] ? C_ACCENT : C_TEXT2);
	y += D(14);
	section(x, y, "CHANNEL");
	y += D(14);
	y = row(x, y, IC_SERVER, "Channel server", s->url, A_EDIT_URL, 0, C_ACCENT);
	if (s->have_manifest) {
		y += D(14);
		section(x, y, "MANIFEST");
		y += D(14);
		float m = D(DP_MARGIN), w = (float)x->W - 2 * m, h = D(184);
		card(x, m, y, w, h, D(DP_CARD_R), 0);
		text_fit(x, 1, 18, m + D(20), y + D(36), w - D(40), C_TEXT, s->m_name);
		text_fit(x, 0, 13, m + D(20), y + D(58), w - D(40), C_TEXT2, s->m_size);
		short_hash(b, s->m_boot);
		kv(x, y + D(90), "boot.img", b, 0);
		if (s->m_has_root) {
			short_hash(b, s->m_root);
			kv(x, y + D(114), "root identity", b, 0);
		} else {
			kv(x, y + D(114), "root", "none: BOOT only", 0);
		}
		snprintf(b, sizeof(b), "sk %.10s · xnu %.10s", s->m_sk, s->m_xnu);
		kv(x, y + D(138), "built from", b, 0);
		kv(x, y + D(162), "note", s->m_note, 0);
		y += h + D(18);
		snprintf(b, sizeof(b), "Install %s", s->m_name);
		button(x, m, y, w, D(DP_BUTTON_H), b, 1, A_INSTALL, 0);
		y += D(DP_BUTTON_H) + D(16);
		text(x, 0, 12.5f, m + D(4), y, C_TEXT3, "You will be asked to confirm. Every hash is checked first.");
	} else {
		y += D(8);
		float m = D(DP_MARGIN), w = (float)x->W - 2 * m;
		if (s->fetching) {
			card(x, m, y, w, D(64), D(DP_CARD_R), 0);
			spinner(x->c, m + D(34), y + D(32), D(11), D(3.5f), s->t, C_ACCENT);
			text(x, 1, 15, m + D(58), y + D(38), C_TEXT, "Fetching the MANIFEST…");
		} else {
			button(x, m, y, w, D(DP_BUTTON_H), "Fetch the MANIFEST", 1, A_FETCH, 0);
		}
	}
	footer(x, "Volume to move · Power to select");
}

static void page_networks(struct ctx *x)
{
	struct ui_state *s = x->s;
	appbar(x, "Wi-Fi networks");
	float y = D(104);
	section(x, y, s->scanning ? "SCANNING…" : "NEARBY");
	if (s->scanning) {
		spinner(x->c, (float)x->W - D(DP_MARGIN + 16), y - D(5), D(8), D(2.5f), s->t, C_ACCENT);
	}
	y += D(14);
	float m = D(DP_MARGIN), w = (float)x->W - 2 * m, h = D(64);
	for (int i = 0; i < s->nnets && y + h < (float)x->H - D(130); i++) {
		const struct ui_network *n = &s->nets[i];
		int f = target(x, m, y, w, h, n->supported ? A_PICK_NETWORK : A_NONE, i);
		card(x, m, y, w, h, D(18), f);
		icon_wifi_level(x->c, m + D(30), y + h / 2 - D(3), D(22), n->bars, n->supported ? C_ACCENT : C_TEXT3, C_STROKE);
		int joined = strcmp(n->ssid, s->wifi) == 0;
		text_fit(x, 1, 16, m + D(58), y + h / 2 + (joined || !n->supported ? -D(2) : D(6)), w - D(120),
		    n->supported ? C_TEXT : C_TEXT3, n->ssid);
		if (joined) {
			text(x, 0, 12.5f, m + D(58), y + h / 2 + D(16), C_ACCENT, "Connected");
		} else if (!n->supported) {
			text(x, 0, 12.5f, m + D(58), y + h / 2 + D(16), C_TEXT3, "WPA3 or enterprise: not supported");
		}
		if (n->secure) {
			icon(x->c, IC_LOCK, m + w - D(28), y + h / 2, D(18), C_TEXT3);
		}
		y += h + D(8);
	}
	y += D(6);
	button(x, m, y, w, D(52), "Scan again", 0, A_RESCAN, 0);
	footer(x, "Volume to move · Power to select");
}

static const char *const kb_rows[3] = { "qwertyuiop", "asdfghjkl", "zxcvbnm" };
static const char *const kb_sym[3] = { "1234567890", "-/:;()&@\"", ".,?!'#%" };

static void page_keyboard(struct ctx *x)
{
	struct ui_state *s = x->s;
	appbar(x, s->kb_title);
	float m = D(DP_MARGIN), w = (float)x->W - 2 * m;
	float y = D(112);
	/* the field */
	fill_rrect(x->c, m, y, w, D(64), D(18), solid(C_SURFACE));
	stroke_rrect(x->c, m - D(1), y - D(1), w + D(2), D(66), D(19), D(2), C_ACCENT);
	char shown[100];
	size_t n = strlen(s->kb_text);
	if (s->kb_secret) {
		size_t k = 0;
		for (size_t i = 0; i < n && k + 3 < sizeof(shown); i++) {
			memcpy(shown + k, "•", 3);
			k += 3;
		}
		shown[k] = 0;
		if (n) {                /* the last character typed stays readable */
			memcpy(shown + k - 3, s->kb_text + n - 1, 1);
			shown[k - 2] = 0;
		}
	} else {
		snprintf(shown, sizeof(shown), "%s", s->kb_text);
	}
	int cap = font_cap_height(x->f->regular, D(18));
	int tw = twidth(x, 0, 18, shown);
	float maxw = w - D(40);
	float tx = m + D(20) - ((float)tw > maxw ? (float)tw - maxw : 0);
	struct rect old = x->c->clip;
	canvas_clip(x->c, rect_intersect(old, (struct rect){ (int)(m + D(16)), (int)y, (int)(w - D(32)), (int)D(64) }));
	text(x, 0, 18, tx, y + D(32) + (float)cap / 2, C_TEXT, shown);
	x->c->clip = old;
	float cx = tx + (float)tw + D(3);
	if (cx > m + w - D(18)) cx = m + w - D(18);
	fill_rect(x->c, (int)cx, (int)(y + D(18)), DI(2), DI(28), C_ACCENT);
	text(x, 0, 12.5f, m + D(4), y + D(90), C_TEXT3, s->kb_secret ? "8 to 63 characters. It is kept in RAM only." :
	    "An http:// URL: the images are checked by their hashes.");

	/* the keys: 10 a row, 48 dp tall (192 px on the S9) */
	float kw = (w + D(6)) / 10 - D(6), kh = D(52), gap = D(6), ky = (float)x->H - D(80) - 4 * (kh + D(10));
	fill_rrect(x->c, 0, ky - D(14), (float)x->W, (float)x->H - ky + D(14), 0, solid(0xff10141au));
	const char *const *rows = s->kb_symbols ? kb_sym : kb_rows;
	for (int r = 0; r < 3; r++) {
		int len = (int)strlen(rows[r]);
		float rw = (float)len * (kw + gap) - gap;
		float rx = (float)x->W / 2 - rw / 2;
		for (int i = 0; i < len; i++) {
			char ch = rows[r][i];
			if (s->kb_shift && ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
			/* the touch target takes the gaps too: 33 dp = 133 px on the S9 */
			int f = target(x, rx - gap / 2, ky - D(5), kw + gap, kh + D(10), A_KEY, (unsigned char)ch);
			fill_rrect(x->c, rx, ky, kw, kh, D(10), solid(f ? C_ACCENT : C_SURFACE2));
			char t[2] = { ch, 0 };
			int c2 = font_cap_height(x->f->regular, D(20));
			text(x, 0, 20, rx + kw / 2 - (float)twidth(x, 0, 20, t) / 2, ky + kh / 2 + (float)c2 / 2,
			    f ? C_ON_ACCENT : C_TEXT, t);
			rx += kw + gap;
		}
		if (r == 2) {
			/* shift at the left, backspace at the right of the last row */
			float sw = kw * 1.4f;
			float lx = (float)x->W / 2 - rw / 2 - gap - sw;
			int f = target(x, lx, ky, sw, kh, A_KEY, 1);
			fill_rrect(x->c, lx, ky, sw, kh, D(10), solid(f || s->kb_shift ? with_alpha(C_ACCENT, f ? 1 : 0.3f) : C_STROKE));
			icon(x->c, IC_SHIFT, lx + sw / 2, ky + kh / 2, D(22), f ? C_ON_ACCENT : C_TEXT);
			float bx = (float)x->W / 2 + rw / 2 + gap;
			f = target(x, bx, ky, sw, kh, A_KEY, 8);
			fill_rrect(x->c, bx, ky, sw, kh, D(10), solid(f ? C_ACCENT : C_STROKE));
			icon(x->c, IC_BACKSPACE, bx + sw / 2, ky + kh / 2, D(24), f ? C_ON_ACCENT : C_TEXT);
		}
		ky += kh + D(10);
	}
	/* the bottom row: symbols, space, done */
	float bw = kw * 2 + gap, sx = m;
	int f = target(x, sx, ky, bw, kh, A_KEY, 2);
	fill_rrect(x->c, sx, ky, bw, kh, D(10), solid(f ? C_ACCENT : C_STROKE));
	text(x, 1, 15, sx + bw / 2 - (float)twidth(x, 1, 15, s->kb_symbols ? "abc" : "?123") / 2, ky + kh / 2 + D(5),
	    f ? C_ON_ACCENT : C_TEXT, s->kb_symbols ? "abc" : "?123");
	float spx = sx + bw + gap, spw = w - 2 * bw - 2 * gap - (kw * 0.6f);
	f = target(x, spx, ky, spw, kh, A_KEY, ' ');
	fill_rrect(x->c, spx, ky, spw, kh, D(10), solid(f ? C_ACCENT : C_SURFACE2));
	text(x, 0, 14, spx + spw / 2 - (float)twidth(x, 0, 14, "space") / 2, ky + kh / 2 + D(5), f ? C_ON_ACCENT : C_TEXT2,
	    "space");
	float dx = spx + spw + gap, dw = m + w - dx;
	f = target(x, dx, ky, dw, kh, A_KEY_DONE, 0);
	struct paint g = { C_ACCENT_LO, C_ACCENT_HI, dx, ky, dx + dw, ky + kh, 1 };
	fill_rrect(x->c, dx, ky, dw, kh, D(10), g);
	if (f) stroke_rrect(x->c, dx - D(3), ky - D(3), dw + D(6), kh + D(6), D(13), D(2), C_ACCENT);
	text(x, 1, 15, dx + dw / 2 - (float)twidth(x, 1, 15, "Join") / 2, ky + kh / 2 + D(5), C_ON_ACCENT,
	    s->kb_secret ? "Join" : "Done");
}

static void page_usb(struct ctx *x)
{
	struct ui_state *s = x->s;
	appbar(x, "Install over USB");
	float m = D(DP_MARGIN), w = (float)x->W - 2 * m;
	/* the picture: the phone, the cable, the host */
	float y = D(110), h = D(170);
	card(x, m, y, w, h, D(DP_CARD_R + 4), 0);
	float cy = y + h / 2 - D(10);
	icon(x->c, IC_PHONE, m + w * 0.26f, cy, D(72), C_TEXT);
	icon(x->c, IC_LAPTOP, m + w * 0.74f, cy, D(84), C_TEXT);
	for (int i = 0; i < 7; i++) {
		float dx = m + w * 0.36f + (w * 0.28f) * (float)i / 6;
		fill_circle(x->c, dx, cy, D(3), solid(s->usb_host ? C_ACCENT : C_TEXT3));
	}
	icon_tile(x, m + w / 2, cy - D(34), D(36), IC_USB, s->usb_host ? C_ACCENT : C_TEXT2);
	draw_text_center(x->c, x->f->regular, D(13), (int)(m + w / 2), (int)(y + h - D(22)), C_TEXT2,
	    "USB-C · the line the kernel console uses");
	y += h + D(16);
	/* status */
	card(x, m, y, w, D(76), D(DP_CARD_R), 0);
	if (s->usb_host) {
		icon_tile(x, m + D(38), y + D(38), D(40), IC_CHECK, C_ACCENT);
	} else {
		spinner(x->c, m + D(38), y + D(38), D(13), D(4), s->t, C_ACCENT);
	}
	text_fit(x, 1, 16.5f, m + D(72), y + D(34), w - D(90), C_TEXT, s->usb_status);
	text_fit(x, 0, 13, m + D(72), y + D(56), w - D(90), C_TEXT2, s->usb_last);
	y += D(76) + D(24);
	section(x, y, "ON THE HOST");
	y += D(14);
	float bh = D(110);
	fill_rrect(x->c, m, y, w, bh, D(16), solid(0xff080b0fu));
	stroke_rrect(x->c, m, y, w, bh, D(16), D(1), C_STROKE);
	text(x, 0, 13, m + D(18), y + D(30), C_TEXT3, "# from scion-xnu-recovery/host");
	text(x, 1, 13.5f, m + D(18), y + D(54), C_ACCENT, "./sxr_usb.py --port /dev/cu.usbmodem*");
	text(x, 1, 13.5f, m + D(30), y + D(76), C_TEXT, "install CHANNEL-DIR");
	text(x, 0, 13, m + D(18), y + D(98), C_TEXT3, "# hello · prot · backup · log · reboot");
	y += bh + D(18);
	text(x, 0, 13, m + D(4), y, C_TEXT2, "The host sends pieces; this phone checks each sha256,");
	text(x, 0, 13, m + D(4), y + D(20), C_TEXT2, "writes it, and reads it back before it answers.");
	footer(x, "Volume to move · Power to select");
}

static void page_backup(struct ctx *x)
{
	struct ui_state *s = x->s;
	char b[64];
	appbar(x, "Back up & restore");
	float m = D(DP_MARGIN), w = (float)x->W - 2 * m, y = D(104);
	section(x, y, "THE ROOT ON THIS PHONE");
	y += D(14);
	card(x, m, y, w, D(118), D(DP_CARD_R), 0);
	icon_tile(x, m + D(40), y + D(42), D(44), IC_ARCHIVE, C_ACCENT);
	text(x, 1, 17, m + D(76), y + D(38), C_TEXT, "USERDATA (the HFS+ root)");
	text_fit(x, 0, 13, m + D(76), y + D(60), w - D(90), C_TEXT2, s->root_detail);
	if (s->identity_busy) {
		spinner(x->c, m + D(30), y + D(92), D(8), D(2.5f), s->t, C_ACCENT);
		text(x, 0, 13, m + D(48), y + D(97), C_TEXT2, "Hashing every chunk…");
	} else if (s->root_identity[0]) {
		short_hash(b, s->root_identity);
		text(x, 0, 13, m + D(20), y + D(97), C_TEXT2, "identity");
		text(x, 1, 13.5f, m + D(90), y + D(97), C_TEXT, b);
	} else {
		text(x, 0, 13, m + D(20), y + D(97), C_TEXT3, "identity not computed");
	}
	y += D(118) + D(12);
	button(x, m, y, w, D(54), "Compute the root's identity", 0, A_ROOT_IDENTITY, 0);
	y += D(54) + D(26);
	section(x, y, "BACK UP");
	y += D(14);
	card(x, m, y, w, D(92), D(DP_CARD_R), 0);
	icon_tile(x, m + D(40), y + D(46), D(44), IC_UPLOAD, C_ACCENT);
	text(x, 1, 16, m + D(76), y + D(38), C_TEXT, "To the host, over USB");
	text(x, 0, 13, m + D(76), y + D(58), C_TEXT2, "sxr_usb.py backup root.img CHUNKS");
	text(x, 0, 12.5f, m + D(76), y + D(77), C_TEXT3, "Read only: each chunk checked against the phone");
	y += D(92) + D(22);
	section(x, y, "RESTORE");
	y += D(14);
	card(x, m, y, w, D(92), D(DP_CARD_R), 0);
	icon_tile(x, m + D(40), y + D(46), D(44), IC_DOWNLOAD, C_ACCENT);
	text(x, 1, 16, m + D(76), y + D(38), C_TEXT, "A backup is a channel image");
	text(x, 0, 13, m + D(76), y + D(58), C_TEXT2, "Install it over USB or Wi-Fi: the same checks,");
	text(x, 0, 13, m + D(76), y + D(77), C_TEXT2, "only the chunks that differ are written.");
	footer(x, "Volume to move · Power to select");
}

static void page_logs(struct ctx *x)
{
	struct ui_state *s = x->s;
	appbar(x, "Logs");
	float m = D(DP_MARGIN), w = (float)x->W - 2 * m, y = D(100);
	static const char *const filters[] = { "All", "Install", "Wi-Fi", "USB" };
	float fx = m;
	for (int i = 0; i < 4; i++) {
		float fw = (float)twidth(x, 1, 13.5f, filters[i]) + D(32), fh = D(40);
		int f = target(x, fx, y, fw, fh, A_LOG_FILTER, i);
		int on = s->log_filter == i;
		fill_rrect(x->c, fx, y, fw, fh, fh / 2, solid(on ? with_alpha(C_ACCENT, 0.16f) : C_SURFACE));
		stroke_rrect(x->c, fx, y, fw, fh, fh / 2, D(f ? 2 : 1), f || on ? C_ACCENT : C_STROKE);
		text(x, 1, 13.5f, fx + D(16), y + fh / 2 + D(5), on ? C_ACCENT : C_TEXT2, filters[i]);
		fx += fw + D(8);
	}
	y += D(56);
	float h = (float)x->H - y - D(70);
	card(x, m, y, w, h, D(DP_CARD_R), 0);
	float ly = y + D(30);
	static const uint32_t lc[4] = { C_TEXT3, C_ACCENT, C_WARN, C_DANGER };
	for (int i = 0; i < s->nlogs && ly < y + h - D(10); i++) {
		const struct ui_log *l = &s->logs[i];
		fill_circle(x->c, m + D(20), ly - D(5), D(3.5f), solid(lc[l->level & 3]));
		text(x, 0, 12, m + D(32), ly, C_TEXT3, l->time);
		text_fit(x, 0, 13, m + D(98), ly, w - D(110), l->level == 3 ? C_DANGER : C_TEXT, l->text);
		ly += D(26);
	}
	footer(x, "Volume to move · Power to select");
}

static void page_reboot(struct ctx *x)
{
	appbar(x, "Reboot");
	float y = D(104);
	section(x, y, "REBOOT TO");
	y += D(14);
	y = row(x, y, IC_PHONE, "Scion", "Start the system from BOOT", A_REBOOT_SYSTEM, 0, C_ACCENT);
	y = row(x, y, IC_REFRESH, "Recovery", "Come back to this recovery", A_REBOOT_RECOVERY, 0, C_ACCENT);
	y = row(x, y, IC_DOWNLOAD, "Download mode", "Samsung's own, for a cable flash", A_REBOOT_DOWNLOAD, 0, C_WARN);
	y += D(8);
	float m = D(DP_MARGIN);
	icon(x->c, IC_INFO, m + D(14), y + D(6), D(18), C_TEXT3);
	text(x, 0, 12.5f, m + D(32), y + D(11), C_TEXT3, "Each asks first. Nothing is written by a reboot.");
	footer(x, "Volume to move · Power to select");
}

static void page_progress(struct ctx *x)
{
	struct ui_state *s = x->s;
	float m = D(DP_MARGIN), w = (float)x->W - 2 * m;
	float y = D(40);
	text(x, 1, 13, m + D(4), y + D(14), C_TEXT3, s->p_failed ? "STOPPED" : s->p_done ? "DONE" : "INSTALLING");
	text_fit(x, 1, 24, m + D(4), y + D(46), w, C_TEXT, s->p_title);
	/* the ring */
	float cx = (float)x->W / 2, cy = D(206), r = D(76), rw = D(12);
	stroke_arc(x->c, cx, cy, r, rw, 0, 2 * PI, solid(C_SURFACE2));
	uint32_t ring = s->p_failed ? C_DANGER : C_ACCENT;
	if (s->p_frac < 0) {
		float a = s->t * 2 * PI * 0.8f;
		stroke_arc(x->c, cx, cy, r, rw, a, a + 1.4f, solid(ring));
	} else if (s->p_frac > 0.001f) {
		struct paint g = { C_ACCENT_LO, C_ACCENT_HI, cx - r, cy + r, cx + r, cy - r, 1 };
		stroke_arc(x->c, cx, cy, r, rw, 0, 2 * PI * (s->p_frac > 1 ? 1 : s->p_frac), s->p_failed ? solid(ring) : g);
	}
	char pc[16];
	if (s->p_done || s->p_failed) {
		fill_circle(x->c, cx, cy - D(14), D(30), solid(with_alpha(ring, 0.16f)));
		icon(x->c, s->p_failed ? IC_CROSS : IC_CHECK, cx, cy - D(14), D(48), ring);
		draw_text_center(x->c, x->f->semibold, D(15), (int)cx, (int)(cy + D(42)), C_TEXT,
		    s->p_failed ? "Stopped safely" : "Installed");
	} else {
		snprintf(pc, sizeof(pc), "%d%%", s->p_frac < 0 ? 0 : (int)(s->p_frac * 100));
		if (s->p_frac >= 0) {
			draw_text_center(x->c, x->f->semibold, D(44), (int)cx, (int)(cy + D(10)), C_TEXT, pc);
		}
		draw_text_center(x->c, x->f->regular, D(13), (int)cx, (int)(cy + D(36)), C_TEXT2, s->p_bytes);
	}
	/* the steps */
	y = D(312);
	float sh = D(46);
	float ch = (float)s->nsteps * sh + D(16);
	card(x, m, y, w, ch, D(DP_CARD_R), 0);
	y += D(8);
	for (int i = 0; i < s->nsteps; i++) {
		const struct ui_step *st = &s->steps[i];
		float iy = y + sh / 2, ix = m + D(30);
		if (i + 1 < s->nsteps) {
			stroke_line(x->c, ix, iy + D(13), ix, iy + sh - D(13), D(2),
			    solid(st->st == ST_DONE || st->st == ST_SKIPPED ? with_alpha(C_ACCENT, 0.5f) : C_STROKE));
		}
		switch (st->st) {
		case ST_DONE:
			fill_circle(x->c, ix, iy, D(11), solid(C_ACCENT));
			icon(x->c, IC_CHECK, ix, iy, D(17), C_ON_ACCENT);
			break;
		case ST_SKIPPED:
			fill_circle(x->c, ix, iy, D(11), solid(C_SURFACE2));
			fill_rect(x->c, (int)(ix - D(5)), (int)(iy - D(1)), DI(10), DI(2), C_TEXT2);
			break;
		case ST_ACTIVE:
			spinner(x->c, ix, iy, D(9), D(3), s->t, C_ACCENT);
			break;
		case ST_FAILED:
			fill_circle(x->c, ix, iy, D(11), solid(C_DANGER));
			icon(x->c, IC_CROSS, ix, iy, D(14), C_BG);
			break;
		default:
			stroke_arc(x->c, ix, iy, D(9), D(2), 0, 2 * PI, solid(C_STROKE));
		}
		uint32_t tc = st->st == ST_PENDING ? C_TEXT3 : st->st == ST_FAILED ? C_DANGER : C_TEXT;
		text_fit(x, st->st == ST_ACTIVE, 15, m + D(56), iy - (st->detail[0] ? D(2) : -D(5)), w - D(70), tc, st->title);
		if (st->detail[0]) {
			text_fit(x, 0, 12.5f, m + D(56), iy + D(16), w - D(70), st->st == ST_ACTIVE ? C_ACCENT : C_TEXT2,
			    st->detail);
		}
		y += sh;
	}
	y += D(14);
	float bh = D(54), by = (float)x->H - bh - D(12);
	if (s->p_failed) {
		fill_rrect(x->c, m, y, w, D(62), D(18), solid(with_alpha(C_DANGER, 0.1f)));
		icon(x->c, IC_WARNING, m + D(28), y + D(31), D(24), C_DANGER);
		text_fit(x, 1, 14, m + D(52), y + D(27), w - D(66), C_TEXT, s->p_error);
		text_fit(x, 0, 12.5f, m + D(52), y + D(47), w - D(66), C_TEXT2, s->p_sub);
		button(x, m, by, w, bh, "Back", 0, A_BACK, 0);
	} else if (s->p_done) {
		text_fit(x, 0, 13, m + D(4), y + D(8), w, C_TEXT2, s->p_sub);
		button(x, m, by, w, bh, "Reboot to Scion", 1, A_DONE_REBOOT, 0);
	} else {
		text_fit(x, 0, 13, m + D(4), y + D(8), w, C_TEXT2, s->p_sub);
		icon(x->c, IC_INFO, m + D(14), (float)x->H - D(42), D(18), C_TEXT3);
		text(x, 0, 12.5f, m + D(32), (float)x->H - D(37), C_TEXT3, "Keep the cable in. Do not hold the power key.");
	}
}

static void dialog(struct ctx *x)
{
	struct ui_state *s = x->s;
	fill_rect(x->c, 0, 0, x->W, x->H, C_SCRIM);
	/* the dialog's own targets replace the page's */
	s->ntargets = 0;
	float m = D(24), w = (float)x->W - 2 * m, h = D(196) + D(22) * (float)s->d_lines;
	float y = (float)x->H / 2 - h / 2;
	fill_rrect(x->c, m, y, w, h, D(28), solid(C_SURFACE));
	stroke_rrect(x->c, m, y, w, h, D(28), D(1), C_STROKE);
	uint32_t tint = s->d_danger ? C_WARN : C_ACCENT;
	icon_tile(x, m + D(44), y + D(48), D(48), s->d_danger ? IC_WARNING : IC_SHIELD, tint);
	text_fit(x, 1, 20, m + D(80), y + D(56), w - D(100), C_TEXT, s->d_title);
	float ty = y + D(100);
	for (int i = 0; i < s->d_lines; i++) {
		text_fit(x, 0, 13.5f, m + D(24), ty, w - D(48), i == s->d_lines - 1 ? C_TEXT2 : C_TEXT, s->d_body[i]);
		ty += D(22);
	}
	float by = y + h - D(24) - D(54), bw = (w - D(24) * 2 - D(12)) / 2;
	button(x, m + D(24), by, bw, D(54), "Cancel", 0, A_CONFIRM_NO, 0);
	button(x, m + D(24) + bw + D(12), by, bw, D(54), s->d_yes, 1, A_CONFIRM_YES, 0);
}

void ui_init(struct ui_state *s)
{
	memset(s, 0, sizeof(*s));
	s->battery = -1;
	s->focus = 0;
	snprintf(s->device, sizeof(s->device), "Galaxy S9");
	snprintf(s->version, sizeof(s->version), "scion-xnu-recovery");
	snprintf(s->url, sizeof(s->url), "http://");
	snprintf(s->usb_status, sizeof(s->usb_status), "Waiting for the host");
	snprintf(s->usb_last, sizeof(s->usb_last), "Nothing received yet");
}

void ui_draw(struct canvas *c, const struct ui_fonts *f, struct ui_state *s)
{
	struct ctx x = { c, f, s, c->dp, c->w, c->h };
	s->ntargets = 0;
	fill_rect(c, 0, 0, c->w, c->h, C_BG);
	/* a faint glow of the accent behind the header */
	fill_circle(c, (float)c->w * 0.9f, -(float)c->w * 0.35f, (float)c->w * 0.6f, solid(with_alpha(C_ACCENT, 0.05f)));
	switch (s->page) {
	case PG_HOME: page_home(&x); break;
	case PG_WIFI: page_wifi(&x); break;
	case PG_NETWORKS: page_networks(&x); break;
	case PG_KEYBOARD: page_keyboard(&x); break;
	case PG_USB: page_usb(&x); break;
	case PG_BACKUP: page_backup(&x); break;
	case PG_LOGS: page_logs(&x); break;
	case PG_REBOOT: page_reboot(&x); break;
	case PG_PROGRESS: page_progress(&x); break;
	}
	if (s->dialog) {
		dialog(&x);
	}
	if (s->focus >= s->ntargets) {
		s->focus = s->ntargets ? s->ntargets - 1 : -1;
	}
}

enum action ui_key(struct ui_state *s, enum key k, int *arg)
{
	*arg = 0;
	if (s->ntargets == 0) {
		return A_NONE;
	}
	if (k == K_UP) {
		s->focus = s->focus <= 0 ? s->ntargets - 1 : s->focus - 1;
		return A_NONE;
	}
	if (k == K_DOWN) {
		s->focus = s->focus < 0 || s->focus >= s->ntargets - 1 ? 0 : s->focus + 1;
		return A_NONE;
	}
	if (s->focus < 0 || s->focus >= s->ntargets) {
		return A_NONE;
	}
	*arg = s->targets[s->focus].arg;
	return s->targets[s->focus].a;
}

enum action ui_touch(struct ui_state *s, int x, int y, int *arg)
{
	*arg = 0;
	for (int i = s->ntargets - 1; i >= 0; i--) {
		if (rect_contains(s->targets[i].r, x, y)) {
			s->focus = i;
			*arg = s->targets[i].arg;
			return s->targets[i].a;
		}
	}
	return A_NONE;
}

struct rect ui_anim_rect(const struct canvas *c, const struct ui_state *s)
{
	/* the progress page's ring and steps, or the whole page for the small spinners elsewhere */
	if (s->page == PG_PROGRESS && !s->dialog) {
		int top = (int)(120 * c->dp);
		return (struct rect){ 0, top, c->w, (int)(600 * c->dp) - top };
	}
	return (struct rect){ 0, 0, c->w, c->h };
}
