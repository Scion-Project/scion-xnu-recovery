/* SPDX-License-Identifier: MIT-0 */
#include "font.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_assert(x) ((void)0)
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wcast-qual"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#include "../third_party/stb/stb_truetype.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define SIZES 12
#define SLOTS 160               /* ASCII and the few other characters the pages use */

struct glyph {
	int cp;
	int w, h, xoff, yoff, adv;
	uint8_t *bits;
};
struct size_cache {
	int px;
	float scale;
	struct glyph g[SLOTS];
};
struct font {
	stbtt_fontinfo info;
	struct size_cache sizes[SIZES];
	int nsizes;
};

static struct size_cache *size_of(struct font *f, float px)
{
	int p = (int)(px + 0.5f);
	for (int i = 0; i < f->nsizes; i++) {
		if (f->sizes[i].px == p) {
			return &f->sizes[i];
		}
	}
	struct size_cache *s = &f->sizes[f->nsizes < SIZES ? f->nsizes++ : SIZES - 1];
	for (int i = 0; i < SLOTS; i++) {
		free(s->g[i].bits);
	}
	memset(s, 0, sizeof(*s));
	s->px = p;
	s->scale = stbtt_ScaleForPixelHeight(&f->info, (float)p);
	return s;
}

static int slot(int cp)
{
	if (cp >= 32 && cp < 127) {
		return cp - 32;
	}
	return 95 + (int)((unsigned)cp * 2654435761u % (SLOTS - 95));
}

static struct glyph *glyph(struct font *f, struct size_cache *s, int cp)
{
	struct glyph *g = &s->g[slot(cp)];
	if (g->cp == cp && (g->bits || g->adv)) {
		return g;
	}
	free(g->bits);
	memset(g, 0, sizeof(*g));
	int gi = stbtt_FindGlyphIndex(&f->info, cp);
	if (gi == 0 && cp != ' ') {
		gi = stbtt_FindGlyphIndex(&f->info, '?');
	}
	int adv, lsb;
	stbtt_GetGlyphHMetrics(&f->info, gi, &adv, &lsb);
	g->cp = cp;
	g->adv = (int)((float)adv * s->scale + 0.5f);
	g->bits = stbtt_GetGlyphBitmap(&f->info, s->scale, s->scale, gi, &g->w, &g->h, &g->xoff, &g->yoff);
	return g;
}

static int utf8(const char **p)
{
	const unsigned char *s = (const unsigned char *)*p;
	int c = s[0], n = c < 0x80 ? 0 : c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
	if (n) {
		c &= 0x3f >> n;
		for (int i = 1; i <= n; i++) {
			if ((s[i] & 0xc0) != 0x80) {
				*p += i;
				return '?';
			}
			c = c << 6 | (s[i] & 0x3f);
		}
	}
	*p += n + 1;
	return c;
}

struct font *font_open(const uint8_t *data, size_t len)
{
	struct font *f = calloc(1, sizeof(*f));
	(void)len;
	if (!f || !stbtt_InitFont(&f->info, data, stbtt_GetFontOffsetForIndex(data, 0))) {
		free(f);
		return NULL;
	}
	return f;
}

static int kern(struct font *f, struct size_cache *s, int a, int b)
{
	return a ? (int)((float)stbtt_GetCodepointKernAdvance(&f->info, a, b) * s->scale + (a ? 0.5f : 0)) : 0;
}

int text_width(struct font *f, float px, const char *t)
{
	struct size_cache *s = size_of(f, px);
	int w = 0, prev = 0;
	while (*t) {
		int cp = utf8(&t);
		w += kern(f, s, prev, cp) + glyph(f, s, cp)->adv;
		prev = cp;
	}
	return w;
}

int draw_text(struct canvas *c, struct font *f, float px, int x, int y, uint32_t color, const char *t)
{
	struct size_cache *s = size_of(f, px);
	int prev = 0;
	while (*t) {
		int cp = utf8(&t);
		struct glyph *g = glyph(f, s, cp);
		x += kern(f, s, prev, cp);
		if (g->bits) {
			blit_alpha(c, x + g->xoff, y + g->yoff, g->bits, g->w, g->h, g->w, color);
		}
		x += g->adv;
		prev = cp;
	}
	return x;
}

int draw_text_fit(struct canvas *c, struct font *f, float px, int x, int y, int max_w, uint32_t color, const char *t)
{
	char buf[512];
	if (text_width(f, px, t) <= max_w) {
		return draw_text(c, f, px, x, y, color, t);
	}
	size_t n = strlen(t);
	if (n >= sizeof(buf) - 4) {
		n = sizeof(buf) - 4;
	}
	memcpy(buf, t, n);
	while (n > 0) {
		n--;
		while (n > 0 && ((unsigned char)buf[n] & 0xc0) == 0x80) {
			n--;            /* not inside a UTF-8 sequence */
		}
		memcpy(buf + n, "\xe2\x80\xa6", 4);
		if (text_width(f, px, buf) <= max_w) {
			break;
		}
	}
	return draw_text(c, f, px, x, y, color, buf);
}

void draw_text_center(struct canvas *c, struct font *f, float px, int cx, int y, uint32_t color, const char *s)
{
	draw_text(c, f, px, cx - text_width(f, px, s) / 2, y, color, s);
}

int font_cap_height(struct font *f, float px)
{
	struct size_cache *s = size_of(f, px);
	int x0, y0, x1, y1;
	if (stbtt_GetCodepointBox(&f->info, 'H', &x0, &y0, &x1, &y1)) {
		return (int)((float)y1 * s->scale + 0.5f);
	}
	return (int)(px * 0.7f);
}

void font_close(struct font *f)
{
	if (!f) {
		return;
	}
	for (int i = 0; i < SIZES; i++) {
		for (int k = 0; k < SLOTS; k++) {
			free(f->sizes[i].g[k].bits);
		}
	}
	free(f);
}
