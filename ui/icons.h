/* SPDX-License-Identifier: MIT-0 */
/* The recovery's icons, drawn as vector paths (no image assets): each fits a box of `s` pixels centred on (x, y). */
#ifndef SXR_ICONS_H
#define SXR_ICONS_H
#include "canvas.h"
enum icon {
	IC_WIFI, IC_USB, IC_ARCHIVE, IC_LOGS, IC_POWER, IC_CHEVRON_R, IC_CHEVRON_L, IC_CHECK, IC_CROSS, IC_LOCK,
	IC_DOWNLOAD, IC_REFRESH, IC_PHONE, IC_SERVER, IC_WARNING, IC_SHIELD, IC_BACKSPACE, IC_SHIFT, IC_LAPTOP, IC_UPLOAD,
	IC_INFO, IC_CHEVRON_U, IC_CHEVRON_D,
};
void icon(struct canvas *c, enum icon i, float x, float y, float s, uint32_t color);
/* the Wi-Fi fan with `bars` of 3 lit */
void icon_wifi_level(struct canvas *c, float x, float y, float s, int bars, uint32_t on, uint32_t off);
/* a battery with a level 0..100 (charging: a bolt) */
void icon_battery(struct canvas *c, float x, float y, float s, int level, int charging, uint32_t color);
/* the Scion mark (the sprout on a chip, scion-kernel's tools/scion-splash/scion-sprout.svg, MIT-0), height h */
void scion_mark(struct canvas *c, float x, float y, float h);
/* a spinner: an arc that turns with t (seconds) */
void spinner(struct canvas *c, float x, float y, float r, float width, float t, uint32_t color);
#endif
