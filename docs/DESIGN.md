<!-- SPDX-License-Identifier: MIT-0 -->
# Design

Scion's recovery is a small program set that runs on Scion's own XNU kernel from the RECOVERY partition. It does five jobs:

- install a channel image (over Wi-Fi or USB);
- back up and restore the iOS root;
- show the logs;
- reboot to the system, to recovery or to download mode;
- refuse, by construction, to write anything but BOOT and USERDATA.

There is no Linux, no TWRP, no Apple user space and no Apple SDK. Everything here is C against our own minimal libc (`libc/`), built with clang into static arm64 Mach-O executables.

## Boot path

```
S-Boot ──(Bixby held at power-on / scion-boot menu "Recovery" / INFORM3 = recovery)──► RECOVERY partition
   RECOVERY = an Android boot image: its header and DTBH from a template, the sboot loader as its "kernel",
              the SWEETXNU payload appended (kernel + device tree + command line + RAM disk)
   sboot loader ──► XNU (the recovery's kernel, built once and frozen: a broken nightly kernel in BOOT can't break it)
   XNU: rd=md0 ──► the payload's RAM disk (HFS+, /chosen/memory-map "RAMDisk") is the root
   no launchd: the kernel starts /sbin/launchd, which is the recovery's init (init/init.c)
   init (PID 1) ──► /sbin/sxr-app (ui/app.c), restarted if it dies
```

- **The RAM disk** (`build/mkramdisk.sh`, 16 MiB HFS+):
  - `/sbin/launchd` (init) and `/sbin/sxr-app`;
  - the fonts and their licence under `/usr/share/sxr/fonts/`;
  - empty `/dev`, `/var/run`, `/var/log` and `/mnt/root`;
  - optionally the Wi-Fi firmware.

  init makes it writable with `MNT_UPDATE`, so `/var` lives in RAM and is gone at the next reset.
- **The command line** is `build/recovery-cmdline.txt`. It starts with `sweetdef=0`, so the kernel adds none of its BOOT defaults: no `rd=ufsroot0`, no `ufsrw=1`, no `rootrw=1`, no injected libraries.
  - It asks for the console on serial and USB (`usb_gadget=5`), the thermal and charger drivers, the touch panel and keys (`s6sy761=1 exynos_keys=1`), storage through the loader (`ufs=2`, read only today), and the Wi-Fi driver with its firmware on the phone's root (`wifi_dir=`).
  - Nothing in it mounts the phone's root, and nothing makes it writable.
- **The phone's root** is mounted only when the app asks, and only read only (`init`: `mount-root` → `/dev/ufs_USERDATA` on `/mnt/root`, `MNT_RDONLY`). It is needed for the Wi-Fi firmware and for showing what is installed.
- **Static executables.** XNU's loader accepts static arm64 executables (`LC_UNIXTHREAD`, no dyld) only in DEVELOPMENT and DEBUG configs. Scion's kernels are built DEVELOPMENT. `cs_enforcement_disable=1` lets the ad-hoc signatures through.

## Kernel features used, and where they live

| What | Where | State |
|---|---|---|
| md0 root from the payload's RAMDisk segment | xnu IOFindBSDRoot; sk `tools/ios27/herolte/mkpayload.py --ramdisk` | the payload side exists; `make-boot-image.sh --ramdisk` is [sk#905](https://github.com/Scion-Project/scion-kernel/pull/905); boot confirmation is [sk#908](https://github.com/Scion-Project/scion-kernel/issues/908) |
| Partition nodes `/dev/ufs_NAME`, `/dev/rufs_NAME` | sk `drivers/storage/ufs` (with `ufs=2`, through the sboot loader) | read only today; BOOT and USERDATA writes plus the table sysctl are [sk#907](https://github.com/Scion-Project/scion-kernel/issues/907) |
| Touch and keys `/dev/hakios-touch` | sk `drivers/input` (`s6sy761=1`, `exynos_keys=1`) | exists |
| Panel `/dev/hakios-fb` | sk display | gap: [sk#909](https://github.com/Scion-Project/scion-kernel/issues/909) |
| USB byte pipe `/dev/hakios-usbser` | sk USB gadget (`usb_gadget=5`) | gap: [sk#910](https://github.com/Scion-Project/scion-kernel/issues/910) |
| Reboot target | xnu `starlte_reboot.c`, PMU INFORM2/3 | gap: [sk#911](https://github.com/Scion-Project/scion-kernel/issues/911) |
| Wi-Fi: Apple80211 requests on a socket, BPF, `SIOCAIFADDR`, a routing socket | sk `drivers/wifi/hakios.apple80211.c`, xnu networking | mode A exists; firmware timing and EAPOL passthrough are [sk#912](https://github.com/Scion-Project/scion-kernel/issues/912) |
| Battery `hakios.battery.*` sysctls | sk `drivers/power/max77705` | gap: [sk#913](https://github.com/Scion-Project/scion-kernel/issues/913) |

`plat/abi.h` holds every interface in one place: the ones that exist as the kernel has them, and the ones proposed as the issues describe them. [KERNEL-GAPS.md](KERNEL-GAPS.md) is the list. When an interface is missing, the recovery says so on screen. It never guesses: without the partition table it refuses every write, and without the panel it runs headless with the USB server on.

## Processes

- **init** (`init/init.c`), PID 1:
  - console on fds 0–2; devfs; the RAM disk made writable; `/var/run` and `/var/log`;
  - starts the app with a control pipe on fd 3 and accepts `mount-root` and `umount-root` on it;
  - reaps orphans; restarts the app, backing off to one start every 10 s in a crash loop.
- **The app** (`ui/app.c`): the UI loop, which draws, reads touch and keys, and runs one job at a time in a forked child. Jobs are scan, join, fetch MANIFEST, install, root identity, and USB. A child reports over a pipe in lines:
  - `L` log
  - `S` status
  - `N` network
  - `P` progress (bytes, total, phase)
  - `E` error
  - `D` done

  A crash in a job is a stopped job, not a stopped recovery.
- **The USB server** is a long-lived child while the USB page is open, or headless when there is no panel. Writes over USB need `/var/run/sxr-usb-armed`. That file is created only by the "Allow writes over USB" confirm dialog on the phone, and removed when the page is left.

## UI model

![Home](previews/01-home.png)

- **Panel and canvas.** 1440×2960 portrait (the S9's panel, not the 828×1702 iOS canvas). One back buffer, and dirty rectangles presented to the panel.
- **Fonts and drawing.** Inter (SIL OFL 1.1, `fonts/OFL.txt`) rasterised to alpha with stb_truetype (public domain), plus one antialiased path rasteriser for the rounded cards, vector icons and the Scion mark. There are no image assets.
- **Theme.** Dark, with one accent colour; touch targets are at least 120 px.
- **Header.** The Scion mark, the device, the battery and the Wi-Fi state.
- **Pages.**
  - Home
  - Install (Wi-Fi: networks, passphrase keyboard, channel URL; USB)
  - Backup / Restore root
  - Logs
  - Reboot (system, recovery, download)
  - Progress: a ring with the bytes and the hash state, then done or stopped.
- **Input.** Touch, or keys: Volume up/down move the focus and Power selects. Every write goes through a confirm dialog that names what will be written. A spinner shows while a job runs.
- **Previews.** `make previews` renders every page to PNG on Linux (`tools/render_pages.c`). CI uploads them as the `ui-previews` artefact, and the half-size copies in `docs/previews/` are what the README shows.

## The flash policy (`flash/`)

`flash/` is the only code that writes to the phone's storage. Everything else hands it bytes and a sha256.

- **Hard write list:** `BOOT`, `USERDATA`. Any other name is refused before a node is looked at.
- **Never list:** EFS, SEC_EFS, CPEFS, RADIO, CP_DEBUG, NAD_REFER, BOTA0, BOTA1, SBOOT, CM, PARAM, UP_PARAM, KEYSTORAGE, TIMA, RPMB, STEADY, PERSISTENT, DQMDBG. These are refused by name. A target whose node resolves to the same device as any of them is also refused, which covers a bent by-name link.
- **Resolution by name and identity:**
  - the kernel's table gives each partition's device, extent and unit;
  - the node must be a character device whose `st_rdev` is the table's;
  - its extent must not overlap any never-list partition;
  - the node is checked again with `fstat()` after `open()`.
- **Before writing:** the bytes are hashed and must equal the sha256 the caller gave, taken from the MANIFEST or the USB BEGIN.
- **After writing:** the written range is read back and hashed. A mismatch is reported as a failed write and is never retried silently.
- **Concurrency:** one writer at a time (a lock file), and one open target per writer.
- **No USERDATA wipe or format.** There is no such code path. A root image goes in by chunks that are each verified, never through `newfs`, `TRIM` or zeroing. USERDATA's last 64 MiB (the kernel's console log) is never written.

Each check has a numbered mutant (`SXR_CHECK(n)`, `common/mutate.h`). `make mutants` builds the tests with one check broken at a time and requires the tests to fail for each one. CI runs this.

## Install protocol

A channel, as scion-kernel's `gate/channel/stage.sh` makes it, holds `MANIFEST`, `boot.img`, `root.img` and, with [sk#906](https://github.com/Scion-Project/scion-kernel/pull/906), `root.chunks`.

```
name=...
boot_sha256=<64 hex>          sha256 of boot.img, the whole file
root_chunks_sha256=<64 hex>   sha256 of json.dumps([chunk sha256 hex, ...]) over root.img's 64 MiB chunks
  or root_chunks_sha256=none (...)   BOOT only, USERDATA left as it is
sk_commit= sk_tree= xnu_commit= boot_cmdline= note=   shown, not checked
```

`common/manifest.c` parses this strictly. A malformed hash, a repeated key, an overlong line or a missing `boot_sha256` refuses the whole MANIFEST. The chunk count is `size // 64 MiB`, floor division, as `hashroot.py` does it.

**Over Wi-Fi** (`net/channel.c`, `net/channel_flash.c`):
1. Fetch the MANIFEST over HTTP and parse it.
2. Fetch `boot.img` into memory. Its sha256 must equal `boot_sha256`. Nothing has been written yet.
3. Fetch `root.chunks`. Its identity, the sha256 of the canonical `json.dumps` text, must equal `root_chunks_sha256`. It must fit USERDATA less the 64 MiB tail.
4. For each chunk whose hash on the phone differs: fetch that byte range of `root.img`, hash it, and only if it equals the listed hash give it to `flash/`. `flash/` hashes it again, writes it and reads it back.
5. Re-hash every chunk from the phone. The identity must equal `root_chunks_sha256`. This is the gate's VERIFY.
6. Write BOOT unless it already holds `boot.img` (by hash), then read it back.

Any refusal stops the install, and the progress page says which check failed.

**Over USB** (`docs/USB-PROTOCOL.md`): the host tool `host/sxr_usb.py install CHANNELDIR` runs the same sequence:
1. hashes the protected partitions;
2. writes the USERDATA chunks that differ;
3. runs VERIFY against `root_chunks_sha256`;
4. writes BOOT, or reports BOOT-SAME;
5. hashes the protected partitions again;
6. reboots.

It prints the gate's markers: `VERIFY-OK`, `BOOT-FLASHED`/`BOOT-SAME`, `PROT-SAME-AFTER` and `INSTALL-OK`. It needs no `root.chunks`, because it hashes `root.img` itself.

## Wi-Fi

There is no wifid and no configd. `net/link_xnu.c` drives the kernel's Apple80211 requests on a socket (`SIOCSA80211`/`SIOCGA80211`):
1. POWER on;
2. SCAN_REQ, then SCAN_RESULT until EIO;
3. ASSOCIATE;
4. ASSOCIATE_RESULT.

Then IP:
- DHCP sent as Ethernet frames through BPF;
- the reply read from a UDP socket on port 68;
- `SIOCAIFADDR` for the address and a routing socket for the default route;
- DNS (`net/dns.c`) and HTTP/1.1 with ranges (`net/http.c`).

The supplicant is our own (`net/wpa.c`, MIT-0). No GPL code is used, and no wpa_supplicant.
- **Mode A** (today's kernel): the recovery derives the PMK (PBKDF2-HMAC-SHA1, 4096 rounds, over the passphrase and SSID) and passes it with ASSOCIATE as cipher 6. The kernel's station runs the 4-way handshake. The passphrase never leaves the app process.
- **Mode B** (when the kernel passes EAPOL up, [sk#912](https://github.com/Scion-Project/scion-kernel/issues/912)): `net/wpa.c` runs the handshake itself:
  - checks the ANonce/SNonce and replay counter;
  - derives the PTK (PRF-512);
  - checks the MIC (HMAC-SHA1-128);
  - unwraps the GTK (AES key wrap);
  - answers messages 2 and 4.

  It is tested against the IEEE 802.11 PRF, PTK and MIC vectors and a full simulated handshake, with a mutant for each check.

The radio firmware is read from the phone's root, mounted read only at `/mnt/root`, or from the RAM disk if `build/mkramdisk.sh` was given the firmware directory. Those files are Broadcom's: an image that contains them is private, like every image built from the owner's IPSW device tree.
