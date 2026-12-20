/* SPDX-License-Identifier: MIT-0 */
#include "canvas.h"
#include <string.h>

#define SUB 5                   /* sub-scanlines a pixel */
#define PI 3.14159265358979f

static float fmin_(float a, float b) { return a < b ? a : b; }
static float fmax_(float a, float b) { return a > b ? a : b; }
static int ifloor(float v) { int i = (int)v; return (float)i > v ? i - 1 : i; }
/* sin and cos to a few parts in a million: enough for arcs a few thousand pixels across, and no libm */
static float sin_(float x)
{
	while (x > PI) x -= 2 * PI;
	while (x < -PI) x += 2 * PI;
	float s = 1, y;
	if (x < 0) { x = -x; s = -1; }
	if (x > PI / 2) x = PI - x;
	y = x * x;
	return s * x * (1 - y / 6 * (1 - y / 20 * (1 - y / 42 * (1 - y / 72 * (1 - y / 110)))));
}
static float cos_(float x) { return sin_(x + PI / 2); }
static float tan_(float x) { return sin_(x) / cos_(x); }

struct rect rect_intersect(struct rect a, struct rect b)
{
	int x0 = a.x > b.x ? a.x : b.x, y0 = a.y > b.y ? a.y : b.y;
	int x1 = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w, y1 = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;
	struct rect r = { x0, y0, x1 - x0, y1 - y0 };
	if (r.w < 0) r.w = 0;
	if (r.h < 0) r.h = 0;
	return r;
}
int rect_empty(struct rect r) { return r.w <= 0 || r.h <= 0; }
int rect_contains(struct rect r, int x, int y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }

void canvas_init(struct canvas *c, uint32_t *px, int w, int h, int stride)
{
	memset(c, 0, sizeof(*c));
	c->px = px;
	c->w = w;
	c->h = h;
	c->stride = stride;
	c->dp = (float)w / 360.0f;
	canvas_noclip(c);
}

void canvas_noclip(struct canvas *c)
{
	c->clip = (struct rect){ 0, 0, c->w, c->h };
}

void canvas_clip(struct canvas *c, struct rect r)
{
	c->clip = rect_intersect(r, (struct rect){ 0, 0, c->w, c->h });
}

void canvas_mark(struct canvas *c, struct rect r)
{
	r = rect_intersect(r, (struct rect){ 0, 0, c->w, c->h });
	if (rect_empty(r)) {
		return;
	}
	if (c->ndirty == CANVAS_DIRTY_MAX) {
		/* full: everything becomes one rectangle */
		struct rect u = r;
		for (int i = 0; i < c->ndirty; i++) {
			struct rect d = c->dirty[i];
			int x1 = u.x + u.w > d.x + d.w ? u.x + u.w : d.x + d.w, y1 = u.y + u.h > d.y + d.h ? u.y + u.h : d.y + d.h;
			u.x = u.x < d.x ? u.x : d.x;
			u.y = u.y < d.y ? u.y : d.y;
			u.w = x1 - u.x;
			u.h = y1 - u.y;
		}
		c->dirty[0] = u;
		c->ndirty = 1;
		return;
	}
	c->dirty[c->ndirty++] = r;
}

static uint32_t lerp8(uint32_t a, uint32_t b, uint32_t t /* 0..256 */)
{
	return (a * (256 - t) + b * t) >> 8;
}

uint32_t mix(uint32_t a, uint32_t b, float t)
{
	uint32_t k = (uint32_t)(fmax_(0, fmin_(1, t)) * 256);
	return lerp8(a >> 24, b >> 24, k) << 24 | lerp8(a >> 16 & 255, b >> 16 & 255, k) << 16 |
	    lerp8(a >> 8 & 255, b >> 8 & 255, k) << 8 | lerp8(a & 255, b & 255, k);
}

uint32_t with_alpha(uint32_t c, float a)
{
	uint32_t al = (uint32_t)(fmax_(0, fmin_(1, a)) * ((c >> 24) & 255));
	return (c & 0xffffff) | al << 24;
}

/* src over dst with coverage cov (0..256) */
static inline void blend(uint32_t *d, uint32_t s, uint32_t cov)
{
	uint32_t a = ((s >> 24) * cov) >> 8;
	if (a >= 255) {
		*d = s | 0xff000000u;
		return;
	}
	if (a == 0) {
		return;
	}
	uint32_t t = a + (a >> 7);      /* 0..256 */
	uint32_t o = *d;
	uint32_t rb = ((o & 0xff00ff) * (256 - t) + (s & 0xff00ff) * t) >> 8 & 0xff00ff;
	uint32_t g = ((o & 0x00ff00) * (256 - t) + (s & 0x00ff00) * t) >> 8 & 0x00ff00;
	*d = 0xff000000u | rb | g;
}

void fill_rect(struct canvas *c, int x, int y, int w, int h, uint32_t color)
{
	struct rect r = rect_intersect((struct rect){ x, y, w, h }, c->clip);
	for (int j = r.y; j < r.y + r.h; j++) {
		uint32_t *row = c->px + (size_t)j * (size_t)c->stride;
		if ((color >> 24) == 255) {
			for (int i = r.x; i < r.x + r.w; i++) row[i] = color;
		} else {
			for (int i = r.x; i < r.x + r.w; i++) blend(&row[i], color, 256);
		}
	}
}

/* ---- paths ---- */
void path_begin(struct path *p)
{
	p->n = 0;
	p->start = 0;
}

static void add(struct path *p, float x, float y, int brk)
{
	if (p->n >= PATH_EDGES) {
		return;
	}
	p->x[p->n][0] = x;
	p->x[p->n][1] = y;
	p->brk[p->n] = (short)brk;
	p->n++;
	p->cx = x;
	p->cy = y;
}

void path_move(struct path *p, float x, float y)
{
	path_close(p);
	p->start = p->n;
	add(p, x, y, 1);
}

void path_line(struct path *p, float x, float y)
{
	add(p, x, y, 0);
}

void path_cubic(struct path *p, float x1, float y1, float x2, float y2, float x3, float y3)
{
	float x0 = p->cx, y0 = p->cy;
	float dx = x3 - x0, dy = y3 - y0, l = fmax_(fmax_(dx < 0 ? -dx : dx, dy < 0 ? -dy : dy), 1);
	int steps = (int)(l / 6) + 4;
	if (steps > 64) steps = 64;
	for (int i = 1; i <= steps; i++) {
		float t = (float)i / (float)steps, u = 1 - t;
		float a = u * u * u, b = 3 * u * u * t, cc = 3 * u * t * t, d = t * t * t;
		add(p, a * x0 + b * x1 + cc * x2 + d * x3, a * y0 + b * y1 + cc * y2 + d * y3, 0);
	}
}

/* a0, a1: radians from 12 o'clock, clockwise; the current point is joined to the arc's start by a line */
void path_arc(struct path *p, float cx, float cy, float r, float a0, float a1)
{
	float sweep = a1 - a0;
	int segs = (int)((sweep < 0 ? -sweep : sweep) / (PI / 2) + 0.999f);
	if (segs < 1) segs = 1;
	float step = sweep / (float)segs, k = 4.0f / 3.0f * tan_(step / 4) * r;
	float x = cx + r * sin_(a0), y = cy - r * cos_(a0);
	if (p->n == p->start) {
		add(p, x, y, 1);
	} else {
		path_line(p, x, y);
	}
	for (int i = 0; i < segs; i++) {
		float b0 = a0 + step * (float)i, b1 = b0 + step;
		float x0 = cx + r * sin_(b0), y0 = cy - r * cos_(b0), x3 = cx + r * sin_(b1), y3 = cy - r * cos_(b1);
		path_cubic(p, x0 + k * cos_(b0), y0 + k * sin_(b0), x3 - k * cos_(b1), y3 - k * sin_(b1), x3, y3);
	}
}

void path_close(struct path *p)
{
	if (p->n > p->start) {
		add(p, p->x[p->start][0], p->x[p->start][1], 0);
		p->start = p->n;
	}
}

void path_rrect(struct path *p, float x, float y, float w, float h, float r)
{
	r = fmin_(r, fmin_(w, h) / 2);
	float k = r * 0.5523f;
	path_move(p, x + r, y);
	path_line(p, x + w - r, y);
	path_cubic(p, x + w - r + k, y, x + w, y + r - k, x + w, y + r);
	path_line(p, x + w, y + h - r);
	path_cubic(p, x + w, y + h - r + k, x + w - r + k, y + h, x + w - r, y + h);
	path_line(p, x + r, y + h);
	path_cubic(p, x + r - k, y + h, x, y + h - r + k, x, y + h - r);
	path_line(p, x, y + r);
	path_cubic(p, x, y + r - k, x + r - k, y, x + r, y);
	path_close(p);
}

void path_circle(struct path *p, float cx, float cy, float r)
{
	path_move(p, cx, cy - r);
	p->n--;                         /* path_arc puts the first point */
	p->start = p->n;
	path_arc(p, cx, cy, r, 0, 2 * PI);
	path_close(p);
}

static uint32_t paint_at(const struct paint *p, float x, float y)
{
	if (!p->gradient) {
		return p->c0;
	}
	float dx = p->x1 - p->x0, dy = p->y1 - p->y0, l2 = dx * dx + dy * dy;
	float t = l2 > 0 ? ((x - p->x0) * dx + (y - p->y0) * dy) / l2 : 0;
	return mix(p->c0, p->c1, t);
}

void fill_path(struct canvas *c, const struct path *p, struct paint paint)
{
	static float acc[8192 + 2];
	static float xs[PATH_EDGES];
	static signed char ws[PATH_EDGES];
	float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
	struct path q;

	if (p->n < 2) {
		return;
	}
	const struct path *pp = p;
	if (p->n > p->start) {          /* an open contour: closed for filling */
		q = *p;
		path_close(&q);
		pp = &q;
	}
	for (int i = 0; i < pp->n; i++) {
		minx = fmin_(minx, pp->x[i][0]);
		maxx = fmax_(maxx, pp->x[i][0]);
		miny = fmin_(miny, pp->x[i][1]);
		maxy = fmax_(maxy, pp->x[i][1]);
	}
	struct rect bb = { ifloor(minx), ifloor(miny), ifloor(maxx) - ifloor(minx) + 2, ifloor(maxy) - ifloor(miny) + 2 };
	bb = rect_intersect(bb, c->clip);
	if (rect_empty(bb) || bb.w > 8192) {
		return;
	}
	for (int y = bb.y; y < bb.y + bb.h; y++) {
		int any = 0;
		memset(acc, 0, sizeof(float) * (size_t)(bb.w + 2));
		for (int s = 0; s < SUB; s++) {
			float sy = (float)y + ((float)s + 0.5f) / SUB;
			int nx = 0;
			for (int i = 1; i < pp->n; i++) {
				if (pp->brk[i]) {
					continue;
				}
				float x0 = pp->x[i - 1][0], y0 = pp->x[i - 1][1], x1 = pp->x[i][0], y1 = pp->x[i][1];
				if ((y0 <= sy && y1 > sy) || (y1 <= sy && y0 > sy)) {
					float t = (sy - y0) / (y1 - y0);
					float x = x0 + t * (x1 - x0);
					/* insertion sort: few crossings a line */
					int k = nx++;
					while (k > 0 && xs[k - 1] > x) {
						xs[k] = xs[k - 1];
						ws[k] = ws[k - 1];
						k--;
					}
					xs[k] = x;
					ws[k] = y1 > y0 ? 1 : -1;
				}
			}
			int wind = 0;
			for (int k = 0; k + 1 < nx; k++) {
				wind += ws[k];
				if (wind == 0) {
					continue;
				}
				/* inside between this crossing and the next (nonzero rule) */
				float xa = fmax_(xs[k], (float)bb.x), xb = fmin_(xs[k + 1], (float)(bb.x + bb.w));
				if (xb <= xa) {
					continue;
				}
				int ia = ifloor(xa), ib = ifloor(xb);
				any = 1;
				if (ia == ib) {
					acc[ia - bb.x] += (xb - xa) / SUB;
				} else {
					acc[ia - bb.x] += ((float)(ia + 1) - xa) / SUB;
					for (int ix = ia + 1; ix < ib; ix++) acc[ix - bb.x] += 1.0f / SUB;
					if (ib < bb.x + bb.w) acc[ib - bb.x] += (xb - (float)ib) / SUB;
				}
			}
		}
		if (!any) {
			continue;
		}
		uint32_t *row = c->px + (size_t)y * (size_t)c->stride;
		for (int i = 0; i < bb.w; i++) {
			float a = acc[i];
			if (a <= 0.002f) continue;
			uint32_t cov = a >= 0.998f ? 256 : (uint32_t)(a * 256);
			blend(&row[bb.x + i], paint_at(&paint, (float)(bb.x + i) + 0.5f, (float)y + 0.5f), cov);
		}
	}
}

void fill_rrect(struct canvas *c, float x, float y, float w, float h, float r, struct paint p)
{
	static struct path path;
	path_begin(&path);
	path_rrect(&path, x, y, w, h, r);
	fill_path(c, &path, p);
}

void stroke_rrect(struct canvas *c, float x, float y, float w, float h, float r, float width, uint32_t color)
{
	static struct path path;
	path_begin(&path);
	path_rrect(&path, x, y, w, h, r);
	/* the inner contour, the other way round: the nonzero rule leaves the band */
	float i = width, ir = r - width > 0 ? r - width : 0, k = ir * 0.5523f;
	float X = x + i, Y = y + i, W = w - 2 * i, H = h - 2 * i;
	path_move(&path, X + ir, Y);
	path_cubic(&path, X + ir - k, Y, X, Y + ir - k, X, Y + ir);
	path_line(&path, X, Y + H - ir);
	path_cubic(&path, X, Y + H - ir + k, X + ir - k, Y + H, X + ir, Y + H);
	path_line(&path, X + W - ir, Y + H);
	path_cubic(&path, X + W - ir + k, Y + H, X + W, Y + H - ir + k, X + W, Y + H - ir);
	path_line(&path, X + W, Y + ir);
	path_cubic(&path, X + W, Y + ir - k, X + W - ir + k, Y, X + W - ir, Y);
	path_close(&path);
	fill_path(c, &path, solid(color));
}

void fill_circle(struct canvas *c, float cx, float cy, float r, struct paint p)
{
	static struct path path;
	path_begin(&path);
	path_circle(&path, cx, cy, r);
	fill_path(c, &path, p);
}

void stroke_arc(struct canvas *c, float cx, float cy, float r, float width, float a0, float a1, struct paint p)
{
	static struct path path;
	float h = width / 2;
	path_begin(&path);
	path_arc(&path, cx, cy, r + h, a0, a1);
	/* the round cap at a1, the inner arc back, the round cap at a0 */
	float ex = cx + r * sin_(a1), ey = cy - r * cos_(a1);
	path_arc(&path, ex, ey, h, a1, a1 + PI);
	path_arc(&path, cx, cy, r - h, a1, a0);
	float sx = cx + r * sin_(a0), sy = cy - r * cos_(a0);
	path_arc(&path, sx, sy, h, a0 + PI, a0 + 2 * PI);
	path_close(&path);
	fill_path(c, &path, p);
}

void stroke_line(struct canvas *c, float x0, float y0, float x1, float y1, float width, struct paint p)
{
	static struct path path;
	float dx = x1 - x0, dy = y1 - y0;
	float l = dx * dx + dy * dy;
	if (l <= 0) {
		fill_circle(c, x0, y0, width / 2, p);
		return;
	}
	/* a capsule: two half circles joined; the caps as cubic arcs around each end */
	float inv = 1.0f / __builtin_sqrtf(l);     /* one fsqrt instruction on arm64: no libm */
	float ux = dx * inv, uy = dy * inv, h = width / 2, nx = -uy * h, ny = ux * h, k = 0.5523f * h;
	path_begin(&path);
	path_move(&path, x0 + nx, y0 + ny);
	path_line(&path, x1 + nx, y1 + ny);
	path_cubic(&path, x1 + nx + ux * k, y1 + ny + uy * k, x1 + ux * h + nx * 0.5523f, y1 + uy * h + ny * 0.5523f,
	    x1 + ux * h, y1 + uy * h);
	path_cubic(&path, x1 + ux * h - nx * 0.5523f, y1 + uy * h - ny * 0.5523f, x1 - nx + ux * k, y1 - ny + uy * k,
	    x1 - nx, y1 - ny);
	path_line(&path, x0 - nx, y0 - ny);
	path_cubic(&path, x0 - nx - ux * k, y0 - ny - uy * k, x0 - ux * h - nx * 0.5523f, y0 - uy * h - ny * 0.5523f,
	    x0 - ux * h, y0 - uy * h);
	path_cubic(&path, x0 - ux * h + nx * 0.5523f, y0 - uy * h + ny * 0.5523f, x0 + nx - ux * k, y0 + ny - uy * k,
	    x0 + nx, y0 + ny);
	path_close(&path);
	fill_path(c, &path, p);
}

void shadow_rrect(struct canvas *c, float x, float y, float w, float h, float r, float spread, uint32_t color)
{
	/* stacked translucent rounded rectangles: a cheap, smooth falloff */
	int steps = 6;
	for (int i = steps; i >= 1; i--) {
		float s = spread * (float)i / (float)steps;
		fill_rrect(c, x - s, y - s + spread * 0.4f, w + 2 * s, h + 2 * s, r + s,
		    solid(with_alpha(color, 1.0f / (float)(steps + 2))));
	}
}

void blit_alpha(struct canvas *c, int x, int y, const uint8_t *a, int w, int h, int stride, uint32_t color)
{
	struct rect r = rect_intersect((struct rect){ x, y, w, h }, c->clip);
	for (int j = r.y; j < r.y + r.h; j++) {
		const uint8_t *src = a + (size_t)(j - y) * (size_t)stride - x;
		uint32_t *row = c->px + (size_t)j * (size_t)c->stride;
		for (int i = r.x; i < r.x + r.w; i++) {
			if (src[i]) {
				blend(&row[i], color, src[i] + (src[i] >> 7));
			}
		}
	}
}
