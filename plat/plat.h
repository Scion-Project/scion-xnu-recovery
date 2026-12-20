/* SPDX-License-Identifier: MIT-0 */
/*
 * What ui/app.c needs from the phone, behind one small interface: the panel, the touch screen and keys, the USB pipe,
 * resets, the battery, the time, and TCP connections. plat/xnu.c is the phone's (plat/abi.h has the kernel side).
 */
#ifndef SXR_PLAT_H
#define SXR_PLAT_H
#include <stddef.h>
#include <stdint.h>
#include "../net/http.h"

struct plat_fb { uint32_t *px; int w, h, stride; };     /* stride in pixels */
int plat_fb_open(struct plat_fb *fb, const char **why);
void plat_fb_present(int x, int y, int w, int h);

enum plat_ev { PE_NONE, PE_KEY_UP, PE_KEY_DOWN, PE_KEY_SELECT, PE_TOUCH_DOWN, PE_TOUCH_MOVE, PE_TOUCH_UP };
struct plat_event { enum plat_ev type; int x, y; };
int plat_input_fd(void);                                /* for poll(); -1 when there is no input device */
int plat_input_read(struct plat_event *ev, int max);    /* what is waiting, in panel pixels */

int plat_usb_fd(void);                                  /* the USB protocol's pipe; -1 when there is none */
int plat_reboot(int target);                            /* 0 system, 1 recovery, 2 download: only returns on failure */
void plat_battery(int *percent, int *charging);         /* -1 unknown */
long plat_ms(void);                                     /* since the recovery started */
void plat_console(const char *s, size_t n);
const char *plat_device(void);
/* TCP over whatever the link configured; the DNS server is the one DHCP gave (network order), 0: none */
void plat_dialer(struct net_dialer *d, uint32_t dns);
#endif
