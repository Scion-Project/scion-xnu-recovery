/* SPDX-License-Identifier: MIT-0 */
#include "icons.h"
#include "theme.h"

#define PI 3.14159265358979f
#define D2R(d) ((d) * PI / 180.0f)

static void L(struct canvas *c, float x0, float y0, float x1, float y1, float w, uint32_t col)
{
	stroke_line(c, x0, y0, x1, y1, w, solid(col));
}

void icon_wifi_level(struct canvas *c, float x, float y, float s, int bars, uint32_t on, uint32_t off)
{
	float w = s * 0.1f, by = y + s * 0.30f;
	for (int i = 0; i < 3; i++) {
		float r = s * (0.22f + 0.19f * (float)i);
		stroke_arc(c, x, by, r, w, D2R(-42), D2R(42), solid(i < bars ? on : off));
	}
	fill_circle(c, x, by, s * 0.075f, solid(bars > 0 ? on : off));
}

void icon_battery(struct canvas *c, float x, float y, float s, int level, int charging, uint32_t color)
{
	float w = s * 0.86f, h = s * 0.46f, x0 = x - s * 0.48f, y0 = y - h / 2, t = s * 0.07f;
	stroke_rrect(c, x0, y0, w, h, h * 0.28f, t, color);
	fill_rrect(c, x0 + w + t * 0.6f, y - h * 0.18f, t * 1.4f, h * 0.36f, t * 0.6f, solid(color));
	float in = t * 2.0f, fw = (w - 2 * in) * (float)(level < 0 ? 0 : level > 100 ? 100 : level) / 100.0f;
	if (fw > 0) {
		fill_rrect(c, x0 + in, y0 + in, fw, h - 2 * in, h * 0.12f, solid(level <= 15 ? C_DANGER : color));
	}
	if (charging) {
		static struct path p;
		path_begin(&p);
		path_move(&p, x + s * 0.04f, y - h * 0.42f);
		path_line(&p, x - s * 0.12f, y + h * 0.06f);
		path_line(&p, x - s * 0.01f, y + h * 0.06f);
		path_line(&p, x - s * 0.06f, y + h * 0.42f);
		path_line(&p, x + s * 0.12f, y - h * 0.08f);
		path_line(&p, x + s * 0.01f, y - h * 0.08f);
		path_close(&p);
		fill_path(c, &p, solid(C_BG));
	}
}

void spinner(struct canvas *c, float x, float y, float r, float width, float t, uint32_t color)
{
	stroke_arc(c, x, y, r, width, 0, 2 * PI, solid(with_alpha(color, 0.18f)));
	float a = t * 2 * PI * 0.9f, len = D2R(70) + D2R(60) * (1 + (float)((int)(t * 1000) % 1000) / 1000.0f) * 0.5f;
	stroke_arc(c, x, y, r, width, a, a + len, solid(color));
}

void icon(struct canvas *c, enum icon i, float x, float y, float s, uint32_t col)
{
	static struct path p;
	float w = s * 0.085f;           /* the line weight of every icon */
	float h = s / 2;

	switch (i) {
	case IC_WIFI:
		icon_wifi_level(c, x, y, s, 3, col, col);
		break;
	case IC_USB: {
		float top = y - h * 0.86f, bot = y + h * 0.62f;
		L(c, x, top + w * 2, x, bot, w, col);
		path_begin(&p);                 /* the arrowhead */
		path_move(&p, x, top - w * 0.4f);
		path_line(&p, x - s * 0.12f, top + s * 0.17f);
		path_line(&p, x + s * 0.12f, top + s * 0.17f);
		path_close(&p);
		fill_path(c, &p, solid(col));
		fill_circle(c, x, bot + s * 0.06f, s * 0.11f, solid(col));
		/* the left branch to a circle, the right to a square */
		L(c, x, y + s * 0.18f, x - s * 0.24f, y - s * 0.02f, w, col);
		L(c, x - s * 0.24f, y - s * 0.02f, x - s * 0.24f, y - s * 0.16f, w, col);
		fill_circle(c, x - s * 0.24f, y - s * 0.22f, s * 0.075f, solid(col));
		L(c, x, y + s * 0.06f, x + s * 0.24f, y - s * 0.12f, w, col);
		L(c, x + s * 0.24f, y - s * 0.12f, x + s * 0.24f, y - s * 0.24f, w, col);
		fill_rrect(c, x + s * 0.17f, y - s * 0.4f, s * 0.14f, s * 0.14f, s * 0.02f, solid(col));
		break;
	}
	case IC_ARCHIVE:
		stroke_rrect(c, x - h * 0.82f, y - h * 0.72f, s * 0.82f, s * 0.26f, s * 0.06f, w, col);
		stroke_rrect(c, x - h * 0.7f, y - h * 0.2f, s * 0.7f, s * 0.6f, s * 0.07f, w, col);
		L(c, x - s * 0.11f, y + s * 0.06f, x + s * 0.11f, y + s * 0.06f, w, col);
		break;
	case IC_LOGS:
		stroke_rrect(c, x - s * 0.32f, y - s * 0.42f, s * 0.64f, s * 0.84f, s * 0.1f, w, col);
		for (int k = 0; k < 3; k++) {
			float ly = y - s * 0.17f + s * 0.17f * (float)k;
			L(c, x - s * 0.15f, ly, x + (k == 2 ? s * 0.04f : s * 0.15f), ly, w, col);
		}
		break;
	case IC_POWER:
		stroke_arc(c, x, y + s * 0.04f, s * 0.32f, w, D2R(38), D2R(322), solid(col));
		L(c, x, y - s * 0.42f, x, y - s * 0.04f, w, col);
		break;
	case IC_CHEVRON_R:
		L(c, x - s * 0.1f, y - s * 0.22f, x + s * 0.12f, y, w, col);
		L(c, x + s * 0.12f, y, x - s * 0.1f, y + s * 0.22f, w, col);
		break;
	case IC_CHEVRON_L:
		L(c, x + s * 0.1f, y - s * 0.22f, x - s * 0.12f, y, w, col);
		L(c, x - s * 0.12f, y, x + s * 0.1f, y + s * 0.22f, w, col);
		break;
	case IC_CHEVRON_U:
		L(c, x - s * 0.22f, y + s * 0.1f, x, y - s * 0.12f, w, col);
		L(c, x, y - s * 0.12f, x + s * 0.22f, y + s * 0.1f, w, col);
		break;
	case IC_CHEVRON_D:
		L(c, x - s * 0.22f, y - s * 0.1f, x, y + s * 0.12f, w, col);
		L(c, x, y + s * 0.12f, x + s * 0.22f, y - s * 0.1f, w, col);
		break;
	case IC_CHECK:
		L(c, x - s * 0.26f, y + s * 0.02f, x - s * 0.08f, y + s * 0.2f, w * 1.2f, col);
		L(c, x - s * 0.08f, y + s * 0.2f, x + s * 0.28f, y - s * 0.18f, w * 1.2f, col);
		break;
	case IC_CROSS:
		L(c, x - s * 0.2f, y - s * 0.2f, x + s * 0.2f, y + s * 0.2f, w * 1.2f, col);
		L(c, x + s * 0.2f, y - s * 0.2f, x - s * 0.2f, y + s * 0.2f, w * 1.2f, col);
		break;
	case IC_LOCK:
		fill_rrect(c, x - s * 0.3f, y - s * 0.06f, s * 0.6f, s * 0.46f, s * 0.09f, solid(col));
		stroke_arc(c, x, y - s * 0.12f, s * 0.18f, w, D2R(-90), D2R(90), solid(col));
		L(c, x - s * 0.18f, y - s * 0.12f, x - s * 0.18f, y - s * 0.04f, w, col);
		L(c, x + s * 0.18f, y - s * 0.12f, x + s * 0.18f, y - s * 0.04f, w, col);
		break;
	case IC_DOWNLOAD:
	case IC_UPLOAD: {
		int up = i == IC_UPLOAD;
		float a = up ? y + s * 0.12f : y - s * 0.4f, b = up ? y - s * 0.4f : y + s * 0.12f, d = up ? 1 : -1;
		L(c, x, a, x, b, w, col);
		L(c, x - s * 0.18f, b + d * s * 0.18f, x, b, w, col);
		L(c, x + s * 0.18f, b + d * s * 0.18f, x, b, w, col);
		L(c, x - s * 0.34f, y + s * 0.18f, x - s * 0.34f, y + s * 0.36f, w, col);
		L(c, x - s * 0.34f, y + s * 0.36f, x + s * 0.34f, y + s * 0.36f, w, col);
		L(c, x + s * 0.34f, y + s * 0.36f, x + s * 0.34f, y + s * 0.18f, w, col);
		break;
	}
	case IC_REFRESH:
		stroke_arc(c, x, y, s * 0.3f, w, D2R(60), D2R(330), solid(col));
		path_begin(&p);
		{
			float ax = x + s * 0.3f * 0.866f, ay = y - s * 0.3f * 0.5f;
			path_move(&p, ax + s * 0.13f, ay - s * 0.02f);
			path_line(&p, ax - s * 0.07f, ay - s * 0.12f);
			path_line(&p, ax - s * 0.02f, ay + s * 0.12f);
			path_close(&p);
		}
		fill_path(c, &p, solid(col));
		break;
	case IC_PHONE:
		stroke_rrect(c, x - s * 0.24f, y - s * 0.42f, s * 0.48f, s * 0.84f, s * 0.1f, w, col);
		L(c, x - s * 0.06f, y + s * 0.3f, x + s * 0.06f, y + s * 0.3f, w, col);
		break;
	case IC_LAPTOP:
		stroke_rrect(c, x - s * 0.32f, y - s * 0.32f, s * 0.64f, s * 0.44f, s * 0.06f, w, col);
		L(c, x - s * 0.44f, y + s * 0.26f, x + s * 0.44f, y + s * 0.26f, w, col);
		break;
	case IC_SERVER:
		for (int k = 0; k < 2; k++) {
			float ry = y - s * 0.36f + s * 0.4f * (float)k;
			stroke_rrect(c, x - s * 0.38f, ry, s * 0.76f, s * 0.32f, s * 0.08f, w, col);
			fill_circle(c, x - s * 0.2f, ry + s * 0.16f, s * 0.05f, solid(col));
			L(c, x + s * 0.02f, ry + s * 0.16f, x + s * 0.2f, ry + s * 0.16f, w, col);
		}
		break;
	case IC_WARNING:
		path_begin(&p);
		path_move(&p, x, y - s * 0.42f);
		path_line(&p, x + s * 0.44f, y + s * 0.36f);
		path_line(&p, x - s * 0.44f, y + s * 0.36f);
		path_close(&p);
		/* the inner triangle the other way round: an outline */
		path_move(&p, x, y - s * 0.26f);
		path_line(&p, x - s * 0.31f, y + s * 0.285f);
		path_line(&p, x + s * 0.31f, y + s * 0.285f);
		path_close(&p);
		fill_path(c, &p, solid(col));
		L(c, x, y - s * 0.1f, x, y + s * 0.08f, w, col);
		fill_circle(c, x, y + s * 0.19f, w * 0.65f, solid(col));
		break;
	case IC_SHIELD:
		path_begin(&p);
		path_move(&p, x, y - s * 0.42f);
		path_line(&p, x + s * 0.34f, y - s * 0.28f);
		path_cubic(&p, x + s * 0.34f, y + s * 0.08f, x + s * 0.2f, y + s * 0.3f, x, y + s * 0.42f);
		path_cubic(&p, x - s * 0.2f, y + s * 0.3f, x - s * 0.34f, y + s * 0.08f, x - s * 0.34f, y - s * 0.28f);
		path_close(&p);
		fill_path(c, &p, solid(col));
		L(c, x - s * 0.13f, y, x - s * 0.03f, y + s * 0.1f, w, C_BG);
		L(c, x - s * 0.03f, y + s * 0.1f, x + s * 0.15f, y - s * 0.1f, w, C_BG);
		break;
	case IC_BACKSPACE:
		path_begin(&p);
		path_move(&p, x - s * 0.44f, y);
		path_line(&p, x - s * 0.2f, y - s * 0.28f);
		path_line(&p, x + s * 0.42f, y - s * 0.28f);
		path_line(&p, x + s * 0.42f, y + s * 0.28f);
		path_line(&p, x - s * 0.2f, y + s * 0.28f);
		path_close(&p);
		path_move(&p, x - s * 0.33f, y);
		path_line(&p, x - s * 0.165f, y + s * 0.2f);
		path_line(&p, x + s * 0.34f, y + s * 0.2f);
		path_line(&p, x + s * 0.34f, y - s * 0.2f);
		path_line(&p, x - s * 0.165f, y - s * 0.2f);
		path_close(&p);
		fill_path(c, &p, solid(col));
		L(c, x - s * 0.02f, y - s * 0.1f, x + s * 0.18f, y + s * 0.1f, w, col);
		L(c, x + s * 0.18f, y - s * 0.1f, x - s * 0.02f, y + s * 0.1f, w, col);
		break;
	case IC_SHIFT:
		path_begin(&p);
		path_move(&p, x, y - s * 0.38f);
		path_line(&p, x + s * 0.36f, y + s * 0.02f);
		path_line(&p, x + s * 0.15f, y + s * 0.02f);
		path_line(&p, x + s * 0.15f, y + s * 0.34f);
		path_line(&p, x - s * 0.15f, y + s * 0.34f);
		path_line(&p, x - s * 0.15f, y + s * 0.02f);
		path_line(&p, x - s * 0.36f, y + s * 0.02f);
		path_close(&p);
		fill_path(c, &p, solid(col));
		break;
	case IC_INFO:
		stroke_arc(c, x, y, s * 0.38f, w, 0, 2 * PI, solid(col));
		L(c, x, y - s * 0.02f, x, y + s * 0.18f, w, col);
		fill_circle(c, x, y - s * 0.17f, w * 0.65f, solid(col));
		break;
	}
}

/* scion-sprout.svg, viewBox 116 52 280 408: the chip, its pins, the graft, the stem and two leaves */
void scion_mark(struct canvas *c, float x, float y, float hgt)
{
	static struct path p;
	float k = hgt / 408.0f;
#define X(v) (x + ((v) - 116.0f) * k)
#define Y(v) (y + ((v) - 52.0f) * k)
	struct paint leaf = { C_ACCENT_LO, C_ACCENT_HI, X(150), Y(200), X(352), Y(60), 1 };

	/* pins */
	for (int i = 0; i < 4; i++) {
		float px = 196.0f + 40.0f * (float)i;
		stroke_line(c, X(px), Y(420), X(px), Y(452), 12 * k, solid(C_CHIP_STROKE));
	}
	for (int i = 0; i < 2; i++) {
		float py = 340.0f + 40.0f * (float)i;
		stroke_line(c, X(124), Y(py), X(156), Y(py), 12 * k, solid(C_CHIP_STROKE));
		stroke_line(c, X(356), Y(py), X(388), Y(py), 12 * k, solid(C_CHIP_STROKE));
	}
	/* the chip: a 14-wide stroke centred on the 200x120 rect */
	stroke_rrect(c, X(149), Y(293), 214 * k, 134 * k, 29 * k, 14 * k, C_CHIP_STROKE);
	/* the stem: M256 280 C256 230 252 190 256 150, 18 wide (as a polyline of capsules) */
	{
		float px = 256, py = 280;
		for (int i = 1; i <= 12; i++) {
			float t = (float)i / 12, u = 1 - t;
			float qx = u * u * u * 256 + 3 * u * u * t * 256 + 3 * u * t * t * 252 + t * t * t * 256;
			float qy = u * u * u * 280 + 3 * u * u * t * 230 + 3 * u * t * t * 190 + t * t * t * 150;
			stroke_line(c, X(px), Y(py), X(qx), Y(qy), 18 * k, leaf);
			px = qx;
			py = qy;
		}
	}
	/* the graft */
	fill_rrect(c, X(236), Y(268), 40 * k, 40 * k, 8 * k, solid(C_ACCENT_HI));
	/* the leaves */
	path_begin(&p);
	path_move(&p, X(256), Y(196));
	path_cubic(&p, X(206), Y(196), X(160), Y(166), X(150), Y(106));
	path_cubic(&p, X(206), Y(104), X(248), Y(134), X(256), Y(196));
	path_close(&p);
	path_move(&p, X(258), Y(160));
	path_cubic(&p, X(300), Y(150), X(340), Y(112), X(352), Y(60));
	path_cubic(&p, X(300), Y(62), X(262), Y(100), X(258), Y(160));
	path_close(&p);
	fill_path(c, &p, leaf);
#undef X
#undef Y
}
