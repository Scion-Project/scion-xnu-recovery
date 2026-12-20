/* SPDX-License-Identifier: MIT-0 */
/*
 * What the recovery asks of Scion's kernel, in one place. Where an interface exists today it is described as the
 * kernel has it; where it does not, this is the proposal (docs/KERNEL-GAPS.md has the issue for each). Nothing here is
 * from an Apple SDK: the layouts are the kernel's own (scion-kernel, Scion-Project/xnu), restated.
 */
#ifndef SXR_ABI_H
#define SXR_ABI_H
#include <stdint.h>

/* --- exists: /dev/hakios-touch (Scion-Project/xnu bsd/sys/hakios.input.h); with touch and key drivers on the cmdline */
#define ABI_TOUCH_DEVICE "/dev/hakios-touch"
struct abi_touch {
	uint64_t time;
	uint32_t type;                  /* 1 down, 2 move, 3 up, 4 button down, 5 button up */
	uint32_t finger;                /* the finger, or the button: 1 side (power), 2 volume up, 3 volume down, 4 home */
	uint32_t x, y;                  /* 0..65535 across the panel */
};
enum { ABI_TOUCH_DOWN = 1, ABI_TOUCH_MOVE, ABI_TOUCH_UP, ABI_BUTTON_DOWN, ABI_BUTTON_UP };
enum { ABI_BUTTON_LOCK = 1, ABI_BUTTON_VOLUME_UP, ABI_BUTTON_VOLUME_DOWN, ABI_BUTTON_HOME };

/* --- proposed: /dev/hakios-fb, the panel's memory for one user program when no window server runs (gap "fb") */
#define ABI_FB_DEVICE "/dev/hakios-fb"
struct abi_fb_info {
	uint32_t width, height;         /* pixels: 1440 x 2960 on the S9 */
	uint32_t stride;                /* bytes per row of the mapping */
	uint32_t format;                /* 1: 32-bit 0xAARRGGBB little-endian (B, G, R, A in memory) */
	uint64_t size;                  /* bytes to mmap() at offset 0 */
};
struct abi_fb_rect { int32_t x, y, w, h; };
#define ABI_FB_INFO _IOR('h', 1, struct abi_fb_info)
#define ABI_FB_PRESENT _IOW('h', 2, struct abi_fb_rect)  /* the rectangle has changed: show it */

/* --- proposed: /dev/hakios-usbser, the USB serial gadget's second data interface as a byte pipe (gap "usb") */
#define ABI_USBSER_DEVICE "/dev/hakios-usbser"

/* --- storage. EXISTS: with ufs=2 on the line the sboot loader serves the phone's storage and scion-kernel's UFS driver
 * (drivers/storage/ufs) makes a block node /dev/ufs_<NAME> and a raw node /dev/rufs_<NAME> for every GPT entry, read
 * only; ufs_write=1 lets ONE partition, the loader's offer, take writes. PROPOSED (gap "rufs"): ufs_write=2, writes to
 * rufs_BOOT and rufs_USERDATA and to nothing else, refused in the kernel too; and the table the driver copied out of the
 * loader's page, as a sysctl, so flash/ can check every partition's extent: */
#define ABI_PARTS_SYSCTL "hakios.recovery.parts"
#define ABI_RUFS_PREFIX "/dev/rufs_"
#define ABI_BLOCK_PREFIX "/dev/ufs_"
struct abi_part {
	char name[40];                  /* the GPT name, NUL-terminated */
	uint64_t dev;                   /* the raw node's dev_t (st_rdev) */
	uint64_t first_block, blocks;
	uint32_t block_size, unit;
};
_Static_assert(sizeof(struct abi_part) == 72, "abi_part");

/* --- proposed: where the next reset goes (gap "reboot"): written, then reboot(RB_AUTOBOOT) */
#define ABI_REBOOT_SYSCTL "hakios.recovery.reboot_to"
enum { ABI_REBOOT_SYSTEM = 0, ABI_REBOOT_RECOVERY = 1, ABI_REBOOT_DOWNLOAD = 2 };

/* --- exists on the S9's line: the battery, read by sysctl (proposed names until the charger driver exports them) */
#define ABI_BATTERY_SYSCTL "hakios.battery.percent"
#define ABI_CHARGING_SYSCTL "hakios.battery.charging"
#endif
