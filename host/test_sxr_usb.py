#!/usr/bin/env python3
# SPDX-License-Identifier: MIT-0
# The host client end to end against the device server on the pretend S9 (tests/usb_sim): a channel installed, again
# with nothing to do, then the refusals. Usage: test_sxr_usb.py PATH/TO/usb_sim
import hashlib, json, os, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sxr_usb

SIM = sys.argv[1]
CHUNK = 1 << 20
fails = 0


def check(cond, what):
    global fails
    print(("ok   " if cond else "FAIL ") + what)
    fails += not cond


def channel(d, root_chunks=5, seed=1):
    boot = bytes((i * 7 + seed) & 255 for i in range(3 << 20))
    root = b"".join(bytes([(c * 31 + seed) & 255]) * CHUNK for c in range(root_chunks))
    open(os.path.join(d, "boot.img"), "wb").write(boot)
    open(os.path.join(d, "root.img"), "wb").write(root)
    hs = [hashlib.sha256(root[i * CHUNK:(i + 1) * CHUNK]).hexdigest() for i in range(root_chunks)]
    with open(os.path.join(d, "MANIFEST"), "w") as f:
        f.write("name=T1-sim\nboot_sha256=%s\nroot_chunks_sha256=%s\n" % (hashlib.sha256(boot).hexdigest(),
                hashlib.sha256(json.dumps(hs).encode()).hexdigest()))
    with open(os.path.join(d, "root.chunks"), "w") as f:
        f.write(json.dumps(hs))


with tempfile.TemporaryDirectory() as d:
    channel(d)
    out = []
    link = sxr_usb.Link(exec_cmd="%s %d" % (SIM, CHUNK), timeout=60)
    info = link.hello()
    check(info.get("protocol") == "sxr-usb 1" and int(info["chunk_bytes"]) == CHUNK, "HELLO")
    sxr_usb.install(link, d, reboot=False, say=out.append)
    text = "\n".join(out)
    check("root: 5 chunks, 5 differ" in text and "VERIFY-OK" in text and "BOOT-FLASHED" in text and
          "PROT-SAME-AFTER" in text and text.endswith("INSTALL-OK"), "a first install writes the root and BOOT")
    out.clear()
    sxr_usb.install(link, d, reboot=False, say=out.append)
    text = "\n".join(out)
    check("5 chunks, 0 differ" in text and "BOOT-SAME" in text and "INSTALL-OK" in text,
          "the same install again writes nothing")
    # one chunk changed in the channel: only it is sent
    channel(d, seed=1)
    root = bytearray(open(os.path.join(d, "root.img"), "rb").read())
    root[2 * CHUNK + 17] ^= 1
    open(os.path.join(d, "root.img"), "wb").write(root)
    os.remove(os.path.join(d, "MANIFEST"))
    out.clear()
    sxr_usb.install(link, d, reboot=False, say=out.append)
    check("5 chunks, 1 differ" in "\n".join(out) and "chunk 2 written" in "\n".join(out), "only the changed chunk")
    # a MANIFEST that does not match boot.img: refused before anything
    channel(d, seed=1)
    open(os.path.join(d, "boot.img"), "ab").write(b"x")
    try:
        sxr_usb.install(link, d, reboot=False, say=out.append)
        check(False, "a boot.img that is not the MANIFEST's is refused")
    except sxr_usb.DeviceError as e:
        check("BOOT-REFUSED" in str(e), "a boot.img that is not the MANIFEST's is refused")
    # the device refuses a target that is not BOOT or USERDATA, whatever the host sends
    try:
        link.request(sxr_usb.BEGIN, bytes([7]) + bytes(4 + 8 + 32))
        check(False, "a BEGIN for target 7 is refused by the phone")
    except sxr_usb.DeviceError as e:
        check("BOOT (0) or USERDATA (1)" in str(e), "a BEGIN for target 7 is refused by the phone")
    check(b"a console line between frames" in link.dec.console, "console text between frames is kept aside")
    # a backup of the root reads back what was installed
    channel(d, seed=1)
    sxr_usb.install(link, d, reboot=False, say=lambda s: None)
    out.clear()
    bk = os.path.join(d, "backup.img")
    sxr_usb.backup(link, bk, 5, say=out.append)
    check(open(bk, "rb").read() == open(os.path.join(d, "root.img"), "rb").read() and
          json.loads(open(bk + ".chunks").read()) == json.loads(open(os.path.join(d, "root.chunks")).read()),
          "a backup reads the root back, chunk hashes and all")
    link.reboot("system")
    link.close()

    # a phone whose writes land wrong: the read-back stops the install, BOOT is not written
    channel(d, seed=3)
    link = sxr_usb.Link(exec_cmd="%s %d corrupt" % (SIM, CHUNK), timeout=60)
    try:
        sxr_usb.install(link, d, reboot=False, say=lambda s: None)
        check(False, "a bad write is caught by the read-back")
    except sxr_usb.DeviceError as e:
        check("READ BACK DIFFERENT" in str(e), "a bad write is caught by the read-back")
    link.close()

print("sxr_usb: %s" % ("FAILED" if fails else "ok"))
sys.exit(1 if fails else 0)
