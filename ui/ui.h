/* SPDX-License-Identifier: MIT-0 */
/*
 * The recovery's screens. Pure drawing from a state: ui_draw() paints the page the state names into a canvas (clipped
 * to its dirty region), and records the touch targets it drew; ui_key() and ui_touch() turn input into focus moves
 * and actions for the app (ui/app.c on the phone, tools/render_pages.c for the CI previews).
 *
 * Input: touch, and the keys: volume up/down move the focus, power selects (the same as touching the focused item).
 */
#ifndef SXR_UI_H
#define SXR_UI_H
#include "canvas.h"
#include "font.h"

enum page { PG_HOME, PG_WIFI, PG_NETWORKS, PG_KEYBOARD, PG_USB, PG_BACKUP, PG_LOGS, PG_REBOOT, PG_PROGRESS };
enum action {
	A_NONE, A_BACK, A_GO_WIFI, A_GO_USB, A_GO_BACKUP, A_GO_LOGS, A_GO_REBOOT, A_GO_NETWORKS, A_EDIT_URL,
	A_FETCH, A_INSTALL, A_CONFIRM_YES, A_CONFIRM_NO, A_PICK_NETWORK, A_KEY, A_KEY_DONE, A_REBOOT_SYSTEM,
	A_REBOOT_RECOVERY, A_REBOOT_DOWNLOAD, A_ROOT_IDENTITY, A_DONE_REBOOT, A_LOG_FILTER, A_RESCAN,
};
enum key { K_UP, K_DOWN, K_SELECT };

struct ui_network { char ssid[33]; int bars; int secure; int supported; };
struct ui_log { char time[12]; char text[120]; int level; };     /* level 0 info, 1 ok, 2 warn, 3 error */
enum step_state { ST_PENDING, ST_ACTIVE, ST_DONE, ST_FAILED, ST_SKIPPED };
struct ui_step { char title[48]; char detail[96]; enum step_state st; };

struct ui_target { struct rect r; enum action a; int arg; };
#define UI_TARGETS 64

struct ui_state {
	enum page page;
	int focus;                              /* index into targets; -1: none */
	float t;                                /* seconds, for spinners */
	/* the header */
	char device[48];                        /* "Galaxy S9 · SM-G960F" */
	char version[32];
	int battery, charging;                  /* -1: unknown */
	char wifi[33];                          /* the joined network, "" none */
	int wifi_bars;
	int usb_host;                           /* a host is talking to the USB protocol */
	/* Wi-Fi install */
	char wifi_detail[64];                   /* "WPA2 · 192.168.1.47" */
	char url[160];
	int have_manifest, fetching;
	char m_name[64], m_boot[65], m_root[65], m_sk[48], m_xnu[48], m_note[96];
	int m_has_root;
	char m_size[48];                        /* "BOOT 44 MiB · root 150 chunks (9.4 GiB)" */
	/* the networks page */
	struct ui_network nets[12];
	int nnets, scanning;
	/* the keyboard */
	char kb_title[48], kb_text[96];
	int kb_shift, kb_symbols, kb_secret;
	/* USB */
	char usb_status[80], usb_last[96];
	/* backup */
	char root_identity[65], root_detail[80];
	int identity_busy;
	/* logs */
	struct ui_log logs[64];
	int nlogs, log_filter;
	/* the progress page */
	char p_title[64], p_bytes[64], p_sub[96];
	float p_frac;                           /* 0..1, < 0: indeterminate */
	int p_done, p_failed;
	char p_error[160];
	struct ui_step steps[7];
	int nsteps;
	/* a confirm dialog over the page */
	int dialog;
	char d_title[64], d_body[4][96];
	int d_lines, d_danger;
	char d_yes[24];
	enum action d_action;
	/* filled by ui_draw */
	struct ui_target targets[UI_TARGETS];
	int ntargets;
};

struct ui_fonts { struct font *regular, *semibold; };

void ui_init(struct ui_state *s);
void ui_draw(struct canvas *c, const struct ui_fonts *f, struct ui_state *s);
/* input: the action the app must take (A_NONE: the UI handled it, e.g. a focus move) and its argument */
enum action ui_key(struct ui_state *s, enum key k, int *arg);
enum action ui_touch(struct ui_state *s, int x, int y, int *arg);
/* the region of the canvas that changes with s->t (spinners, the ring): what to redraw for an animation frame */
struct rect ui_anim_rect(const struct canvas *c, const struct ui_state *s);
#endif
