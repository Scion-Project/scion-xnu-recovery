/* SPDX-License-Identifier: MIT-0 */
#ifndef SXR_SYS_REBOOT_H
#define SXR_SYS_REBOOT_H
#define RB_AUTOBOOT 0
#define RB_HALT 0x08
int reboot(int howto);
#endif
