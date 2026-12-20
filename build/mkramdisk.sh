#!/bin/sh
# SPDX-License-Identifier: MIT-0
# build/mkramdisk.sh OUT.img [WIFI_FW_DIR]   (macOS: hdiutil, newfs_hfs)
#
# The recovery's RAM disk: an HFS+ image the kernel mounts as its root (rd=md0, the payload's RAMDisk segment).
#   /sbin/launchd                 init (out/phone/launchd): the kernel starts this path; there is no launchd
#   /sbin/sxr-app                 the app (out/phone/sxr-app)
#   /usr/share/sxr/fonts/         Inter (OFL), and its licence
#   /dev /var/run /var/log /mnt/root /private/var/hakios/wifi    empty: devfs, the RAM disk's own state, the phone's
#                                 root mounted read only on request, the Wi-Fi firmware (WIFI_FW_DIR copied in, if given:
#                                 then Wi-Fi does not need the phone's root; the files are Broadcom's, so such an image is
#                                 private, as every boot image with the owner's device tree is anyway)
# Run `make phone` first. Nothing here touches a phone.
set -eu
OUT=${1:?usage: mkramdisk.sh OUT.img [WIFI_FW_DIR]}
FW=${2:-}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BIN=${BIN:-$ROOT/out/phone}
SIZE_MB=${SIZE_MB:-16}
die() { echo "mkramdisk: $*" >&2; exit 1; }
[ "$(uname -s)" = Darwin ] || die "macOS only (hdiutil, newfs_hfs)"
[ -x "$BIN/launchd" ] && [ -x "$BIN/sxr-app" ] || die "no $BIN/launchd or $BIN/sxr-app: run make phone"
[ -z "$FW" ] || [ -d "$FW" ] || die "WIFI_FW_DIR $FW is not a directory"
W=$(mktemp -d "${TMPDIR:-/tmp}/sxr-rd.XXXXXX")
DEV=
cleanup() { [ -z "$DEV" ] || hdiutil detach -quiet "$DEV" 2>/dev/null || true; rm -rf "$W"; }
trap cleanup EXIT

dd if=/dev/zero of="$OUT" bs=1048576 count="$SIZE_MB" 2>/dev/null
DEV=$(hdiutil attach -imagekey diskimage-class=CRawDiskImage -nomount "$OUT" 2>/dev/null | awk 'NR == 1 { print $1 }')
newfs_hfs -v SXR "$DEV" >/dev/null
hdiutil detach -quiet "$DEV"
mkdir "$W/m"
DEV=$(hdiutil attach -imagekey diskimage-class=CRawDiskImage -owners on -nobrowse -mountpoint "$W/m" "$OUT" 2>/dev/null |
	awk 'NR == 1 { print $1 }')
M=$W/m
mkdir -p "$M/sbin" "$M/usr/share/sxr/fonts" "$M/dev" "$M/var/run" "$M/var/log" "$M/mnt/root" \
	"$M/private/var/hakios/wifi" "$M/etc"
install -m 0755 "$BIN/launchd" "$M/sbin/launchd"
install -m 0755 "$BIN/sxr-app" "$M/sbin/sxr-app"
install -m 0644 "$ROOT/fonts/Inter-Regular.ttf" "$ROOT/fonts/Inter-SemiBold.ttf" "$ROOT/fonts/OFL.txt" "$M/usr/share/sxr/fonts/"
[ -z "$FW" ] || cp -p "$FW"/* "$M/private/var/hakios/wifi/"
( cd "$ROOT" && git describe --always --dirty 2>/dev/null || echo unknown ) > "$M/etc/sxr-version"
sync
hdiutil detach -quiet "$DEV"
DEV=
DEV=$(hdiutil attach -imagekey diskimage-class=CRawDiskImage -nomount "$OUT" 2>/dev/null | awk 'NR == 1 { print $1 }')
fsck_hfs -n "$DEV" >/dev/null 2>&1 || die "fsck_hfs -n: the image's file system is not clean"
hdiutil detach -quiet "$DEV"
DEV=
shasum -a 256 "$OUT"
