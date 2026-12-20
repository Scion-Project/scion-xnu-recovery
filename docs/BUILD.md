<!-- SPDX-License-Identifier: MIT-0 -->
# Building

## Host tests (Linux or macOS)

```
make test        # unit tests (ASan/UBSan), mutants, cross-checks, the USB simulator
make previews    # every UI page as PNG in out/previews/
make target-check   # every source compiled for arm64 XNU against libc/ (clang), and a link check (ld64.lld)
```

CI (`.github/workflows/ci.yml`) runs all three. It also checks that the tree has no Apple SDK includes, no GPL text, and an SPDX line on every source file.

## The recovery image (macOS)

You need Xcode's command line tools (`xcrun clang`, `codesign`, `hdiutil`, `newfs_hfs`) and four inputs of your own:

- **Kernel**: the iOS 27 STARLTE kernel, from `OS_PROFILE=ios-27 make kernel` in scion-kernel. This must be a DEVELOPMENT build, because the recovery's programs are static executables.
- **Device tree**: the one from your own IPSW (scion-kernel `tools/ios27/s9/fetch-apple-inputs.sh`).
- **Template**: an Android boot image that boots on your phone. A copy of its RECOVERY partition will do (`tools/ios27/s9/flash.sh SERIAL pull-template`).
- **sboot loader**: `tools/ios27/s9/build-loader.sh`.

You also need a scion-kernel checkout whose `make-boot-image.sh` takes `--ramdisk` ([sk#905](https://github.com/Scion-Project/scion-kernel/pull/905)).

```
build/mkrecovery.sh --sk ~/src/scion-kernel \
    --kernel ~/src/scion-kernel/hakios-kernel \
    --donor-adt ~/inputs/n104ap.adt \
    --template ~/inputs/recovery-template.img \
    --loader ~/src/scion-kernel/xnuloader/sboot/out/xnu_boot.Image \
    [--wifi-fw ~/inputs/wifi] \
    --out out/recovery.img
```

The script does three things:
1. `make phone`: `out/phone/launchd` and `out/phone/sxr-app`, static arm64 Mach-O, ad-hoc signed.
2. `build/mkramdisk.sh out/ramdisk.img`: a 16 MiB HFS+ image, checked with `fsck_hfs`.
3. `make-boot-image.sh --cmdline-file build/recovery-cmdline.txt --ramdisk out/ramdisk.img --inject-record none --camera-node no --firmware none --canvas iphone11`.

It prints the image's sha256 and the command line it packed.

A test build of this tree came to about 36.8 MB, under the 42 MB of the RECOVERY partition's copy that served as its template. The payload placed the RAM disk at 0x882888000 (16 MiB), and the packed line was 310 of 607 bytes.

**The image is private.** It carries your IPSW's device tree, and the Broadcom firmware too if you passed `--wifi-fw`. Don't publish it or commit it.

## Flashing (owner present)

Nothing in this repository flashes anything. The recovery goes into RECOVERY, never BOOT. The first flash is a manual, owner-present step from download mode with the usual Samsung tooling, with a known-good TWRP image to hand for going back. What the first boot has to confirm is listed in [sk#908](https://github.com/Scion-Project/scion-kernel/issues/908).
