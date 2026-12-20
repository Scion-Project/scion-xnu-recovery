# SPDX-License-Identifier: MIT-0
# Host tests (Linux or macOS, any C11 compiler), the arm64 XNU objects (clang), and the phone's binaries (macOS: xcrun).
#
#   make test          every host test, the mutants, the cross-checks, the USB simulator run
#   make previews      tools/render_pages: every page at 1440x2960 into out/previews/ (needs zlib)
#   make target-check  every source compiled for arm64-apple-ios with libc/ (no SDK), and linked with lld as a check
#   make phone         (macOS) out/phone/launchd and out/phone/sxr-app, static, ad-hoc signed: what build/mkramdisk.sh packs

CC ?= cc
CLANG ?= clang
OUT ?= ./out
CFLAGS ?= -std=c11 -O2 -g -Wall -Wextra -Werror
SAN ?= -fsanitize=address,undefined -fno-omit-frame-pointer

TARGET = --target=arm64-apple-ios14.0
TFLAGS = $(TARGET) -std=c11 -O2 -ffreestanding -nostdlibinc -isystem libc/include -I third_party/stb -fno-builtin \
	-fno-stack-protector -fno-stack-check -Wall -Wextra -Werror

LIBC = libc/src/start.S libc/src/sys.c libc/src/string.c libc/src/stdio.c libc/src/stdlib.c libc/src/math.c libc/src/inet.c
CORE = common/crypto.c common/manifest.c common/log.c flash/flash.c flash/policy.c
NET = net/wpa.c net/http.c net/channel.c net/channel_flash.c net/dhcp.c net/dns.c net/link.c
UI = ui/canvas.c ui/font.c ui/icons.c ui/ui.c
APP_SRC = $(LIBC) $(CORE) $(NET) $(UI) usb/proto.c usb/server.c flash/blkdev_xnu.c net/link_xnu.c plat/xnu.c ui/app.c
INIT_SRC = $(LIBC) init/init.c
APP_OBJ = $(addprefix $(OUT)/target/,$(addsuffix .o,$(subst /,_,$(APP_SRC))))
INIT_OBJ = $(addprefix $(OUT)/target/,$(addsuffix .o,$(subst /,_,$(INIT_SRC))))

TESTS = crypto manifest flash wpa channel usb dhcp dns ui
T_crypto = tests/test_crypto.c common/crypto.c
T_manifest = tests/test_manifest.c common/manifest.c common/crypto.c
T_flash = tests/test_flash.c flash/flash.c flash/policy.c common/crypto.c tests/fakedev.c
T_wpa = tests/test_wpa.c net/wpa.c common/crypto.c
T_channel = tests/test_channel.c net/channel.c net/channel_flash.c net/http.c common/manifest.c common/crypto.c \
	flash/flash.c flash/policy.c tests/fakedev.c
T_usb = tests/test_usb.c usb/server.c usb/proto.c flash/flash.c flash/policy.c common/crypto.c common/manifest.c \
	tests/fakedev.c
T_dhcp = tests/test_dhcp.c net/dhcp.c
T_dns = tests/test_dns.c net/dns.c
T_ui = tests/test_ui.c $(UI) -lm

.PHONY: all test unit mutants crossref usb-sim previews target-check phone clean FORCE
all: test

$(OUT)/test_%: FORCE
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) $(SAN) -o $@ $(T_$*)
FORCE:

unit: $(addprefix $(OUT)/test_,$(TESTS))
	@set -e; for t in $(TESTS); do $(OUT)/test_$$t; done

$(OUT)/usb_sim: tests/usb_sim.c usb/server.c usb/proto.c flash/flash.c flash/policy.c common/crypto.c common/manifest.c tests/fakedev.c
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ $^

usb-sim: $(OUT)/usb_sim
	python3 host/test_sxr_usb.py $(OUT)/usb_sim

mutants:
	sh tests/mutants.sh $(CC)

crossref:
	python3 tests/manifest_crossref.py
	python3 tests/wpa_crossref.py

test: unit mutants crossref usb-sim

$(OUT)/render_pages: tools/render_pages.c $(UI)
	@mkdir -p $(OUT)
	$(CC) -std=c11 -O2 -Wall -Wextra -o $@ $^ -lz -lm

previews: $(OUT)/render_pages
	$(OUT)/render_pages $(OUT)/previews 1440 2960 --half

target-check:
	@mkdir -p $(OUT)/target
	@set -e; for f in $(sort $(APP_SRC) $(INIT_SRC)); do \
		o=$(OUT)/target/$$(echo $$f | tr / _).o; echo "  arm64 $$f"; $(CLANG) $(TFLAGS) -c $$f -o $$o; done
	@# a link check: every symbol the two programs need is defined (ld64.lld; the phone's link is xcrun's, below)
	$(CLANG) $(TARGET) -fuse-ld=lld -nostdlib -static -Wl,-e,_start -o $(OUT)/target/sxr-app $(APP_OBJ)
	$(CLANG) $(TARGET) -fuse-ld=lld -nostdlib -static -Wl,-e,_start -o $(OUT)/target/launchd $(INIT_OBJ)
	@echo "target-check: arm64 XNU objects and the link are fine"

# macOS only: the real link, Apple's linker, no SDK libraries (-nostdlib); ad-hoc signatures (XNU runs nothing unsigned)
phone:
	@mkdir -p $(OUT)/phone
	xcrun clang -Wno-incompatible-sysroot $(TFLAGS) -static -nostdlib -Wl,-e,_start -o $(OUT)/phone/sxr-app $(APP_SRC)
	xcrun clang -Wno-incompatible-sysroot $(TFLAGS) -static -nostdlib -Wl,-e,_start -o $(OUT)/phone/launchd $(INIT_SRC)
	codesign -f -s - $(OUT)/phone/sxr-app $(OUT)/phone/launchd

clean:
	rm -rf $(OUT)
