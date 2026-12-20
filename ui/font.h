/* SPDX-License-Identifier: MIT-0 */
/*
 * Text: Inter (SIL OFL 1.1, fonts/OFL.txt) rasterized by stb_truetype (public domain / MIT, third_party/stb) into
 * 8-bit coverage, cached per size, drawn with the canvas's alpha blit. UTF-8 in; glyphs the font lacks show as '?'.
 */
#ifndef SXR_FONT_H
#define SXR_FONT_H
#include "canvas.h"

struct font;
/* data stays owned by the caller and must outlive the font */
struct font *font_open(const uint8_t *data, size_t len);
void font_close(struct font *f);       /* the font and every glyph it has cached (the data stays the caller's) */
int text_width(struct font *f, float px, const char *s);
/* the baseline at y; returns the x after the text */
int draw_text(struct canvas *c, struct font *f, float px, int x, int y, uint32_t color, const char *s);
/* as draw_text, cut with an ellipsis to fit max_w */
int draw_text_fit(struct canvas *c, struct font *f, float px, int x, int y, int max_w, uint32_t color, const char *s);
/* centred on cx */
void draw_text_center(struct canvas *c, struct font *f, float px, int cx, int y, uint32_t color, const char *s);
/* the ascent of capital letters at px (for centring a line of text in a box) */
int font_cap_height(struct font *f, float px);
#endif
