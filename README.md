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

## Screens

Rendered by CI from the same code that draws the phone's panel (`make previews`; half size here):

| | | | |
|---|---|---|---|
| ![Home](docs/previews/01-home.png) | ![Install over Wi-Fi](docs/previews/02-install-wifi.png) | ![Networks](docs/previews/03-wifi-networks.png) | ![Passphrase](docs/previews/04-wifi-passphrase.png) |
| ![Install over USB](docs/previews/05-install-usb.png) | ![Backup and restore](docs/previews/06-backup-restore.png) | ![Logs](docs/previews/07-logs.png) | ![Reboot](docs/previews/08-reboot.png) |
| ![Confirm install](docs/previews/09-confirm-install.png) | ![Progress](docs/previews/10-progress.png) | ![Done](docs/previews/11-done.png) | ![Stopped](docs/previews/12-stopped.png) |

## Layout

```
init/     PID 1: devfs, the RAM disk, the phone's root mounted read only on request, the app supervised
ui/       the app (app.c) and the UI: canvas, Inter via stb_truetype, vector icons, every page
flash/    the only writer: BOOT and USERDATA, by name and device identity, hashed before, read back after
net/      Wi-Fi join (WPA2 supplicant, Apple80211 link), DHCP, DNS, HTTP, the channel install
usb/      the USB protocol's device side (docs/USB-PROTOCOL.md); host/ has the host tool
common/   SHA-256, SHA-1, HMAC, PBKDF2, AES-128 and key wrap, the MANIFEST parser, the log
libc/     a minimal libc for XNU arm64 (syscalls, strings, stdio, malloc): no Apple SDK files
plat/     the phone's panel, input, battery, reboot; plat/abi.h is every kernel interface used
build/    the RAM disk and the RECOVERY image (macOS; docs/BUILD.md)
tests/    host tests, fakes, the USB simulator, the mutants
```

## Status

- **Done and tested in CI:** the host tests (flash safety, MANIFEST, WPA2 vectors, the channel install, USB, DHCP, DNS, UI) under ASan/UBSan with gcc and clang. A broken version of each safety check is caught by the tests (`make mutants`). The arm64 build and link check passes, and the previews above are rendered by CI.
- **Built on a Mac:** the phone binaries, the RAM disk and a RECOVERY image.
- **Not yet run on a phone.**

Writing needs kernel work, listed in [docs/KERNEL-GAPS.md](docs/KERNEL-GAPS.md). Until it lands the recovery refuses every write.

More: [docs/DESIGN.md](docs/DESIGN.md) (the boot path, the processes, the UI, the flash policy, the install protocol, Wi-Fi) and [docs/BUILD.md](docs/BUILD.md).

## Licence

MIT-0 (see LICENSE). Inter is under the SIL Open Font License 1.1 (`fonts/OFL.txt`). stb_truetype is public domain or MIT, at your choice (its notice is at the end of `third_party/stb/stb_truetype.h`). Kernel code stays under its own licences in its own repositories.
