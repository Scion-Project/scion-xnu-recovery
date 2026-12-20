#!/bin/sh
# SPDX-License-Identifier: MIT-0
# Each numbered safety check (SXR_CHECK(n), common/mutate.h) removed on its own, its module's tests built and run:
# every one of them must FAIL. A check whose removal the tests do not notice prints SURVIVED and fails this script.
# Usage: tests/mutants.sh [CC]
set -u
CC=${1:-cc}
cd "$(dirname "$0")/.."
OUT=${TMPDIR:-/tmp}/sxr-mutants.$$; mkdir -p "$OUT"; trap 'rm -rf "$OUT"' EXIT
CFLAGS="-std=c11 -O2 -w"
bad=0; total=0

# module | the sources whose checks are mutated | what builds its tests
run_module() {
	name=$1; srcs=$2; build=$3
	checks=$(grep -ho 'SXR_CHECK([0-9]*)' $srcs | grep -o '[0-9]*' | sort -n | uniq)
	[ -n "$checks" ] || { echo "mutants: $name: no SXR_CHECK(n) found"; bad=1; return; }
	for n in $checks; do
		total=$((total + 1))
		$CC $CFLAGS -DSXR_BREAK=$n $build -o "$OUT/t$n" || { echo "$name mutant $n: did not build"; bad=1; continue; }
		if "$OUT/t$n" > "$OUT/log$n" 2>&1; then
			echo "$name mutant $n: SURVIVED (the tests passed with check $n removed)"; bad=1
		else
			echo "$name mutant $n: caught ($(grep -c '^FAIL' "$OUT/log$n") failed, first: $(grep -m1 '^FAIL' "$OUT/log$n" | cut -c1-80))"
		fi
	done
}

run_module flash "flash/flash.c flash/policy.c" \
	"tests/test_flash.c tests/fakedev.c flash/flash.c flash/policy.c common/crypto.c"
run_module wpa "net/wpa.c" "tests/test_wpa.c net/wpa.c common/crypto.c"
[ -f net/channel.c ] && run_module channel "common/manifest.c net/channel.c" \
	"tests/test_channel.c net/channel.c net/channel_flash.c net/http.c common/manifest.c common/crypto.c flash/flash.c flash/policy.c tests/fakedev.c"
[ -f usb/server.c ] && run_module usb "usb/server.c usb/proto.c" \
	"tests/test_usb.c usb/server.c usb/proto.c tests/fakedev.c flash/flash.c flash/policy.c common/crypto.c common/manifest.c"

[ $bad = 0 ] && echo "mutants: all $total checks are needed by a test" || echo "mutants: FAILED"
exit $bad
