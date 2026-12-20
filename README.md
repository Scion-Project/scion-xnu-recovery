<!-- SPDX-License-Identifier: MIT-0 -->
# Scion XNU recovery

Scion's own recovery for the Galaxy S9 (starlte, Exynos 9810) and the other Exynos phones Scion supports. It replaces TWRP.

It runs on Scion's XNU kernel ([Scion-Project/xnu](https://github.com/Scion-Project/xnu) with the drivers from [scion-kernel](https://github.com/Scion-Project/scion-kernel)), built once and frozen in the RECOVERY partition, so a broken nightly kernel can't break the recovery. On top of it is a small ramdisk with Scion's own init and UI. There's no Linux, no TWRP, and no Apple userspace or binaries.

## What it does

- Install over Wi-Fi: fetch a channel image and its MANIFEST, check the sha256 values, write BOOT and USERDATA
- Install over USB, for the gate's install.sh
- Back up and restore the iOS root (HFS+)
- Capture logs
- Reboot to iOS, download mode or recovery

You open it from the scion-boot menu (hold Bixby at boot).

## What it writes, and what it never writes

It writes only BOOT and USERDATA. It never writes EFS, SEC_EFS, CPEFS, RADIO, PARAM, UP_PARAM, SBOOT, KEYSTORAGE, TIMA, RPMB, PERSISTENT or STEADY. Every image is hashed before it is written and read back after. There is no USERDATA wipe.

## Status

Not started on a phone. See the issues for the plan.

## Licence

MIT-0 (see LICENSE). Kernel code stays under its own licences in its own repositories.
