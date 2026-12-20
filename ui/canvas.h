/* SPDX-License-Identifier: MIT-0 */
/*
 * The recovery's drawing: a 32-bit software canvas (0xAARRGGBB, which is BGRA in memory on arm64, the panel's
 * format) and one antialiased scanline rasterizer for every shape: paths of lines and cubic curves filled with the
 * nonzero rule, five sub-scanlines a pixel and exact horizontal coverage. Rounded rectangles, rings, arcs and strokes
 * are paths. A clip rectangle bounds every operation, so a dirty region can be redrawn alone; the dirty list says
 * what the presenter has to copy to the panel. No floating point beyond float, no allocation after init.
 */
#ifndef SXR_CANVAS_H
#define SXR_CANVAS_H
#include <stdint.h>
#include <stddef.h>

struct rect { int x, y, w, h; };
#define CANVAS_DIRTY_MAX 16

struct canvas {
	uint32_t *px;
	int w, h, stride;               /* stride in pixels */
	struct rect clip;
	struct rect dirty[CANVAS_DIRTY_MAX];
	int ndirty;
	float dp;                       /* pixels per design unit: width / 360 */
};

/* a paint: one colour, or a linear gradient between two points */
struct paint {
	uint32_t c0, c1;
	float x0, y0, x1, y1;
	int gradient;
};
static inline struct paint solid(uint32_t c) { struct paint p = { c, c, 0, 0, 0, 0, 0 }; return p; }

void canvas_init(struct canvas *c, uint32_t *px, int w, int h, int stride);
void canvas_clip(struct canvas *c, struct rect r);       /* intersected with the canvas */
void canvas_noclip(struct canvas *c);
void canvas_mark(struct canvas *c, struct rect r);       /* add to the dirty list (merged when it is full) */
struct rect rect_intersect(struct rect a, struct rect b);
int rect_empty(struct rect r);
int rect_contains(struct rect r, int x, int y);
uint32_t mix(uint32_t a, uint32_t b, float t);         /* a..b */
uint32_t with_alpha(uint32_t c, float a);

void fill_rect(struct canvas *c, int x, int y, int w, int h, uint32_t color);   /* blends when alpha < 255 */

/* paths */
#define PATH_EDGES 2048
struct path {
	float x[PATH_EDGES + 1][2];     /* the flattened points of the current and closed contours */
	int n;                          /* points */
	int start;                      /* the first point of the current contour */
	short brk[PATH_EDGES + 1];      /* 1 where a contour starts */
	float cx, cy;
};
void path_begin(struct path *p);
void path_move(struct path *p, float x, float y);
void path_line(struct path *p, float x, float y);
void path_cubic(struct path *p, float x1, float y1, float x2, float y2, float x3, float y3);
void path_arc(struct path *p, float cx, float cy, float r, float a0, float a1);  /* radians, clockwise on screen */
void path_close(struct path *p);
void path_rrect(struct path *p, float x, float y, float w, float h, float r);
void path_circle(struct path *p, float cx, float cy, float r);
void fill_path(struct canvas *c, const struct path *p, struct paint paint);

/* shapes (all through fill_path) */
void fill_rrect(struct canvas *c, float x, float y, float w, float h, float r, struct paint p);
void stroke_rrect(struct canvas *c, float x, float y, float w, float h, float r, float width, uint32_t color);
void fill_circle(struct canvas *c, float cx, float cy, float r, struct paint p);
/* a ring segment from a0 to a1 (radians, 0 = 12 o'clock, clockwise), round caps */
void stroke_arc(struct canvas *c, float cx, float cy, float r, float width, float a0, float a1, struct paint p);
void stroke_line(struct canvas *c, float x0, float y0, float x1, float y1, float width, struct paint p);
/* a soft shadow under a rounded rectangle */
void shadow_rrect(struct canvas *c, float x, float y, float w, float h, float r, float spread, uint32_t color);
/* draw an 8-bit coverage bitmap (a glyph) in a colour */
void blit_alpha(struct canvas *c, int x, int y, const uint8_t *a, int w, int h, int stride, uint32_t color);
#endif
