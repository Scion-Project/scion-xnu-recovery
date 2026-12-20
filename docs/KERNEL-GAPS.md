<!-- SPDX-License-Identifier: MIT-0 -->
# Kernel gaps

These are what the recovery needs from Scion's kernel that the kernel doesn't do yet. Each one has an issue on scion-kernel (Scion-Project/xnu has issues disabled). The interfaces are proposed in `plat/abi.h`. Every one of them is opt-in by boot-arg or by a node the BOOT image never opens, so the S9's normal boot doesn't change.

| Gap | Issue / PR | Without it |
|---|---|---|
| **rufs**: writes to `rufs_BOOT` and `rufs_USERDATA` only (`ufs_write=2`), refused for every other node in the kernel too; the partition table as the sysctl `hakios.recovery.parts` | [sk#907](https://github.com/Scion-Project/scion-kernel/issues/907) | Reads work today (`ufs=2`: `/dev/ufs_NAME`, `/dev/rufs_NAME`). Every write is refused: `flash/` needs the table to check identity and extents |
| **ramdisk root**: `rd=md0` from the payload's RAMDisk segment; devfs; `mount -u` of the md0 HFS+; static arm64 executables (DEVELOPMENT config) | [sk#905](https://github.com/Scion-Project/scion-kernel/pull/905) (make-boot-image `--ramdisk`), [sk#908](https://github.com/Scion-Project/scion-kernel/issues/908) (first-boot confirmation) | No recovery image can be made with the stock script |
| **fb**: `/dev/hakios-fb`, the panel for one program with no backboardd (info, mmap, present) | [sk#909](https://github.com/Scion-Project/scion-kernel/issues/909) | The app runs headless with the USB server on |
| **usb**: `/dev/hakios-usbser`, a byte pipe on the ACM gadget | [sk#910](https://github.com/Scion-Project/scion-kernel/issues/910) | No USB install. Wi-Fi install still works |
| **reboot**: `hakios.recovery.reboot_to` (system / recovery / download), INFORM3 set at reset | [sk#911](https://github.com/Scion-Project/scion-kernel/issues/911) | Reboot is a plain reset, to the system |
| **Wi-Fi without wifid**: firmware loaded once the root is mounted read only (or from the RAM disk); mode A confirmed; EAPOL passthrough for mode B | [sk#912](https://github.com/Scion-Project/scion-kernel/issues/912) | Mode A only, firmware from the RAM disk |
| **battery**: `hakios.battery.percent`, `hakios.battery.charging` | [sk#913](https://github.com/Scion-Project/scion-kernel/issues/913) | The header shows "—" |
| **root.chunks** in the gate's channel | [sk#906](https://github.com/Scion-Project/scion-kernel/pull/906) | Wi-Fi install refuses a channel that has a root.img but no root.chunks. USB install is unaffected |

Not gaps:
- Touch and keys: `/dev/hakios-touch` with `s6sy761=1 exynos_keys=1`.
- The Apple80211 request layouts: `hakios.apple80211.c`, iOS 27's sizes.
- BPF, routing sockets and `SIOCAIFADDR`: XNU's own.

These still need confirming on the first boot.
