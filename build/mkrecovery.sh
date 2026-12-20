#!/bin/sh
# SPDX-License-Identifier: MIT-0
# build/mkrecovery.sh: the recovery's boot image, for the RECOVERY partition (macOS). Builds nothing of the kernel's:
# it packs this repository's RAM disk with a kernel you built, through scion-kernel's own tooling.
#
#   build/mkrecovery.sh --sk SK --kernel K --donor-adt A --template T [--loader L] [--wifi-fw DIR] [--out OUT]
#
#   --sk SK          a scion-kernel checkout whose tools/ios27/s9/make-boot-image.sh takes --ramdisk
#   --kernel K       an iOS 27 STARLTE kernel (OS_PROFILE=ios-27 make kernel), (docs/KERNEL-GAPS.md: what it needs for writes)
#   --donor-adt A    the device tree from YOUR OWN IPSW, as for every Scion boot image
#   --template T     an Android boot image that boots on your phone (its header and DTBH are kept)
#   --loader L       default SK/xnuloader/sboot/out/xnu_boot.Image
#   --wifi-fw DIR    the radio's files, copied into the RAM disk (else Wi-Fi reads them from the phone's root)
#   --out OUT        default out/recovery.img (and out/ramdisk.img). Private: it carries the IPSW's device tree.
#
# Steps: make phone (static arm64 binaries, ad-hoc signed); build/mkramdisk.sh; make-boot-image.sh with
# --cmdline-file build/recovery-cmdline.txt --ramdisk out/ramdisk.img and no root-build extras (no inject record,
# no camera node, no sensor-hub firmware; --canvas iphone11, the tree's own canvas: iOS never draws here, so the
# line needs no sweetfb_ arguments). Nothing here touches a phone: flashing RECOVERY is the owner's step
# (docs/BUILD.md).
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SK= KERNEL= DONOR= TEMPLATE= LOADER= FW= OUT=$ROOT/out/recovery.img
while [ $# -gt 0 ]; do
	case "$1" in
	--sk) SK=$2; shift ;; --kernel) KERNEL=$2; shift ;; --donor-adt) DONOR=$2; shift ;;
	--template) TEMPLATE=$2; shift ;; --loader) LOADER=$2; shift ;; --wifi-fw) FW=$2; shift ;; --out) OUT=$2; shift ;;
	-h | --help) sed -n '3,22p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
	*) echo "mkrecovery: unknown argument $1" >&2; exit 2 ;;
	esac
	shift
done
die() { echo "mkrecovery: $*" >&2; exit 1; }
MBI=$SK/tools/ios27/s9/make-boot-image.sh
[ -f "$MBI" ] || die "--sk: no $MBI"
grep -q -- '--ramdisk' "$MBI" || die "$MBI has no --ramdisk: it needs scion-kernel's make-boot-image --ramdisk change (docs/KERNEL-GAPS.md)"
[ -f "$KERNEL" ] && [ -f "$DONOR" ] && [ -f "$TEMPLATE" ] || die "--kernel, --donor-adt and --template are needed (--help)"
LOADER=${LOADER:-$SK/xnuloader/sboot/out/xnu_boot.Image}
mkdir -p "$(dirname "$OUT")"
RD=$(dirname "$OUT")/ramdisk.img

make -C "$ROOT" phone
sh "$ROOT/build/mkramdisk.sh" "$RD" $FW
bash "$MBI" --kernel "$KERNEL" --donor-adt "$DONOR" --template "$TEMPLATE" --loader "$LOADER" \
	--cmdline-file "$ROOT/build/recovery-cmdline.txt" --ramdisk "$RD" \
	--inject-record none --camera-node no --firmware none --canvas iphone11 --out "$OUT"
echo "mkrecovery: $OUT (for RECOVERY; private: it carries your IPSW's device tree). Not flashed."
