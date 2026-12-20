/* SPDX-License-Identifier: MIT-0 */
/* The recovery's look: one dark theme, one accent (the Scion sprout's green). Sizes are in dp: 360 across the panel. */
#ifndef SXR_THEME_H
#define SXR_THEME_H
#define C_BG 0xff0b0f14u
#define C_SURFACE 0xff141920u
#define C_SURFACE2 0xff1b2129u
#define C_STROKE 0xff262d38u
#define C_TEXT 0xffe9eef3u
#define C_TEXT2 0xff97a2b2u
#define C_TEXT3 0xff5f6a7cu
#define C_ACCENT 0xff4fd18bu            /* the one accent: the sprout's green */
#define C_ACCENT_HI 0xff9be15du         /* its lighter end, for the mark and the progress ring's gradient */
#define C_ACCENT_LO 0xff2fbf71u
#define C_ON_ACCENT 0xff06210fu         /* text on an accent button */
#define C_DANGER 0xffff6b6bu            /* errors only */
#define C_WARN 0xffffc861u
#define C_CHIP_STROKE 0xff5b6b82u       /* the mark's chip */
#define C_SCRIM 0xb3000000u

#define DP_MARGIN 16
#define DP_CARD_R 20
#define DP_ROW_H 70                     /* a list card: 70 dp = 280 px on the S9, well over 120 */
#define DP_BUTTON_H 60
#endif
