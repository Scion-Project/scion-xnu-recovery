/* SPDX-License-Identifier: MIT-0 */
/* The UI's input model on the S9's panel: every touch target at least 120 px both ways, the keys move the focus and
 * wrap, power selects what is focused, touch finds the target under the finger, and a write's confirm dialog opens
 * with Cancel focused and nothing else reachable. */
#include "../ui/ui.h"
#include "check.h"

#include <stdio.h>
#include <stdlib.h>

static uint8_t *slurp(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	*len = (size_t)ftell(f);
	fseek(f, 0, SEEK_SET);
	uint8_t *b = malloc(*len);
	if (fread(b, 1, *len, f) != *len) return NULL;
	fclose(f);
	return b;
}

int main(void)
{
	size_t l1, l2;
	uint8_t *r = slurp("fonts/Inter-Regular.ttf", &l1), *sb = slurp("fonts/Inter-SemiBold.ttf", &l2);
	CHECK(r && sb);
	struct ui_fonts f = { font_open(r, l1), font_open(sb, l2) };
	CHECK(f.regular && f.semibold);
	static uint32_t px[1440 * 2960];
	struct canvas c;
	static struct ui_state s;
	int arg;
	canvas_init(&c, px, 1440, 2960, 1440);

	/* every page: the targets are big enough and inside the panel */
	for (int p = PG_HOME; p <= PG_PROGRESS; p++) {
		ui_init(&s);
		s.page = (enum page)p;
		s.have_manifest = 1;
		s.nnets = 3;
		s.p_done = p == PG_PROGRESS;
		snprintf(s.nets[0].ssid, 33, "a");
		s.nets[0].supported = s.nets[1].supported = s.nets[2].supported = 1;
		ui_draw(&c, &f, &s);
		CHECK(s.ntargets > 0);
		for (int i = 0; i < s.ntargets; i++) {
			struct rect t = s.targets[i].r;
			if (t.w < 120 || t.h < 120 || t.x < -40 || t.y < 0 || t.x + t.w > 1440 + 40 || t.y + t.h > 2960) {
				printf("page %d target %d: %d,%d %dx%d\n", p, i, t.x, t.y, t.w, t.h);
				CHECK(0);
			}
		}
	}

	/* home: down moves, wraps; power selects */
	ui_init(&s);
	ui_draw(&c, &f, &s);
	CHECK(s.ntargets == 5 && s.focus == 0);
	CHECK(ui_key(&s, K_SELECT, &arg) == A_GO_WIFI);
	ui_key(&s, K_DOWN, &arg);
	CHECK(ui_key(&s, K_SELECT, &arg) == A_GO_USB);
	for (int i = 0; i < 4; i++) ui_key(&s, K_DOWN, &arg);
	CHECK(s.focus == 0);
	ui_key(&s, K_UP, &arg);
	CHECK(s.focus == 4 && ui_key(&s, K_SELECT, &arg) == A_GO_REBOOT);
	/* touch: the target under the finger, and it takes the focus */
	struct rect t = s.targets[2].r;
	CHECK(ui_touch(&s, t.x + t.w / 2, t.y + t.h / 2, &arg) == A_GO_BACKUP && s.focus == 2);
	CHECK(ui_touch(&s, 5, 5, &arg) == A_NONE);

	/* a confirm dialog: two targets, Cancel first and focused, the page behind it unreachable */
	ui_init(&s);
	s.page = PG_WIFI;
	s.have_manifest = 1;
	s.dialog = 1;
	s.focus = 0;
	ui_draw(&c, &f, &s);
	CHECK(s.ntargets == 2 && s.targets[0].a == A_CONFIRM_NO && s.targets[1].a == A_CONFIRM_YES);
	CHECK(ui_key(&s, K_SELECT, &arg) == A_CONFIRM_NO);
	CHECK(ui_touch(&s, 100, 100, &arg) == A_NONE);

	/* the keyboard: a key's argument is its character */
	ui_init(&s);
	s.page = PG_KEYBOARD;
	ui_draw(&c, &f, &s);
	CHECK(s.targets[0].a == A_BACK && s.targets[1].a == A_KEY && s.targets[1].arg == 'q');
	font_close(f.regular);
	font_close(f.semibold);
	free(r);
	free(sb);
	return CHECK_DONE("ui");
}
