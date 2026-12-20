#!/usr/bin/env python3
# SPDX-License-Identifier: MIT-0
"""
sxr_usb.py: the host side of scion-xnu-recovery's USB protocol (docs/USB-PROTOCOL.md). It does what the gate's
install step did with adb and TWRP, against the recovery instead:

  sxr_usb.py --port /dev/cu.usbmodemXXXX hello | prot | log
  sxr_usb.py --port ... install CHANNELDIR [--no-reboot]
  sxr_usb.py --port ... backup OUT.img CHUNKS        (USERDATA's first CHUNKS chunks: the root, read only)
  sxr_usb.py --port ... reboot system|recovery|download
  sxr_usb.py --exec "tests/usb_sim 1048576" ...         (the simulator, for tests)

install CHANNELDIR (boot.img, optional root.img, optional MANIFEST): the protected partitions hashed before; USERDATA's
chunks hashed on the phone and only those that differ sent (each checked by the phone, written, read back); the whole
root verified against its identity (the MANIFEST's root_chunks_sha256 when there is one); BOOT written unless it
already holds boot.img; the protected partitions hashed after (must be the same, PARAM aside); reboot to the system.
It prints the gate's markers: VERIFY-OK, BOOT-FLASHED or BOOT-SAME, PROT-SAME-AFTER, INSTALL-OK.

Python 3 standard library only. No partition is ever named by the host: the targets are BOOT (0) and USERDATA (1).
"""
import argparse, hashlib, json, os, shlex, struct, subprocess, sys, termios, time, zlib

MAGIC = b"SXRU"
HELLO, PROT, CHUNK_HASHES, BEGIN, DATA, END, BOOT_HASH, VERIFY, REBOOT, LOG, READ = range(1, 12)
F_REPLY, F_ERROR = 1, 2
T_BOOT, T_USERDATA = 0, 1
MAX_PAYLOAD = 256 << 10
DATA_BYTES = 192 << 10          # per DATA frame
CONSOLE_TAIL = 64 << 20


class DeviceError(Exception):
    pass


def frame(ftype, flags, seq, payload=b""):
    head = struct.pack("<BBHI", ftype, flags, seq & 0xFFFF, len(payload))
    return MAGIC + head + payload + struct.pack("<I", zlib.crc32(head + payload) & 0xFFFFFFFF)


class Decoder:
    """bytes in, frames out; console text and damaged frames dropped (kept in .console for the log)"""
    def __init__(self):
        self.buf = bytearray()
        self.console = bytearray()

    def feed(self, data):
        self.buf += data
        out = []
        while True:
            i = self.buf.find(MAGIC)
            if i < 0:
                keep = next((k for k in (3, 2, 1) if self.buf.endswith(MAGIC[:k])), 0)
                cut = len(self.buf) - keep
                self.console += self.buf[:cut]
                del self.buf[:cut]
                return out
            self.console += self.buf[:i]
            del self.buf[:i]
            if len(self.buf) < 12:
                return out
            ftype, flags, seq, n = struct.unpack("<BBHI", self.buf[4:12])
            if n > MAX_PAYLOAD:
                self.console += self.buf[:1]
                del self.buf[:1]
                continue
            if len(self.buf) < 16 + n:
                return out
            body = bytes(self.buf[4:12 + n])
            crc, = struct.unpack("<I", self.buf[12 + n:16 + n])
            if zlib.crc32(body) & 0xFFFFFFFF != crc:
                self.console += self.buf[:1]
                del self.buf[:1]
                continue
            out.append((ftype, flags, seq, bytes(self.buf[12:12 + n])))
            del self.buf[:16 + n]


class Link:
    def __init__(self, port=None, exec_cmd=None, timeout=600):
        self.timeout = timeout
        self.dec = Decoder()
        self.pending = []
        self.seq = 0
        if exec_cmd:
            self.proc = subprocess.Popen(shlex.split(exec_cmd), stdin=subprocess.PIPE, stdout=subprocess.PIPE)
            self.rfd, self.wfd = self.proc.stdout.fileno(), self.proc.stdin.fileno()
        else:
            self.proc = None
            fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
            a = termios.tcgetattr(fd)
            a[0] = a[1] = 0                                   # raw: no translation of any byte
            a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
            a[3] = 0
            termios.tcsetattr(fd, termios.TCSANOW, a)
            self.rfd = self.wfd = fd

    def close(self):
        if self.proc:
            self.proc.stdin.close()
            self.proc.wait(timeout=30)
        else:
            os.close(self.rfd)

    def request(self, ftype, payload=b""):
        self.seq = (self.seq + 1) & 0xFFFF
        data = frame(ftype, 0, self.seq, payload)
        while data:
            n = os.write(self.wfd, data)
            data = data[n:]
        deadline = time.time() + self.timeout
        while time.time() < deadline:
            while self.pending:
                t, flags, seq, p = self.pending.pop(0)
                if flags & F_REPLY and seq == self.seq and t == ftype:
                    if flags & F_ERROR:
                        raise DeviceError(p.decode(errors="replace"))
                    return p
            chunk = os.read(self.rfd, 65536)
            if not chunk:
                raise DeviceError("the phone's USB line closed")
            self.pending += self.dec.feed(chunk)
        raise DeviceError("no reply in %d s" % self.timeout)

    # ---- the requests ----
    def hello(self):
        return dict(l.split("=", 1) for l in self.request(HELLO).decode().splitlines() if "=" in l)

    def prot(self):
        return self.request(PROT).decode()

    def chunk_hashes(self, first, count):
        out = []
        while count:
            n = min(count, 64)
            p = self.request(CHUNK_HASHES, struct.pack("<II", first, n))
            out += [p[i:i + 32].hex() for i in range(0, len(p), 32)]
            first += n
            count -= n
        return out

    def send_piece(self, target, index, data, tries=3):
        sha = hashlib.sha256(data).digest()
        for attempt in range(tries):
            self.request(BEGIN, struct.pack("<BIQ", target, index, len(data)) + sha)
            for off in range(0, len(data), DATA_BYTES):
                self.request(DATA, struct.pack("<Q", off) + data[off:off + DATA_BYTES])
            try:
                return self.request(END)
            except DeviceError as e:
                if "BEGIN gave" not in str(e) or attempt == tries - 1:
                    raise              # only a piece damaged on the way is sent again

    def boot_hash(self, n):
        return self.request(BOOT_HASH, struct.pack("<Q", n)).hex()

    def verify(self, count, identity_hex):
        return self.request(VERIFY, struct.pack("<I", count) + bytes.fromhex(identity_hex)).hex()

    def reboot(self, target):
        return self.request(REBOOT, bytes([{"system": 0, "recovery": 1, "download": 2}[target]]))

    def read(self, off, n):
        return self.request(READ, struct.pack("<QI", off, n))

    def log(self):
        return self.request(LOG).decode(errors="replace")


def identity(hexes):
    return hashlib.sha256(json.dumps(hexes).encode()).hexdigest()


def manifest(path):
    m = {}
    if os.path.exists(path):
        for line in open(path, encoding="utf-8"):
            if "=" in line and not line.startswith("#"):
                k, v = line.rstrip("\n").split("=", 1)
                m[k] = v
    return m


def install(link, ch, reboot=True, say=print):
    info = link.hello()
    say("phone: %s, recovery %s" % (info.get("device"), info.get("recovery")))
    chunk = int(info["chunk_bytes"])
    ud_bytes = int(info["userdata_bytes"])
    m = manifest(os.path.join(ch, "MANIFEST"))
    boot = open(os.path.join(ch, "boot.img"), "rb").read()
    if "boot_sha256" in m and hashlib.sha256(boot).hexdigest() != m["boot_sha256"]:
        raise DeviceError("BOOT-REFUSED: boot.img is not the MANIFEST's boot_sha256; nothing written")
    before = link.prot()
    root = os.path.join(ch, "root.img")
    if os.path.exists(root):
        size = os.path.getsize(root)
        count = size // chunk
        if count * chunk > ud_bytes - CONSOLE_TAIL:
            raise DeviceError("TOO-BIG: the root would reach USERDATA's last 64 MiB; nothing written")
        local = []
        with open(root, "rb") as f:
            for i in range(count):
                local.append(hashlib.sha256(f.read(chunk)).hexdigest())
        want = identity(local)
        if m.get("root_chunks_sha256", "none").split()[0] not in ("none", want):
            raise DeviceError("ROOT-REFUSED: root.img is not the MANIFEST's root_chunks_sha256; nothing written")
        phone = link.chunk_hashes(0, count)
        differ = [i for i in range(count) if phone[i] != local[i]]
        say("root: %d chunks, %d differ" % (count, len(differ)))
        with open(root, "rb") as f:
            for n, i in enumerate(differ):
                f.seek(i * chunk)
                link.send_piece(T_USERDATA, i, f.read(chunk))
                say("  chunk %d written, read back (%d/%d)" % (i, n + 1, len(differ)))
        link.verify(count, want)
        say("VERIFY-OK %s" % want)
    if link.boot_hash(len(boot)) == hashlib.sha256(boot).hexdigest():
        say("BOOT-SAME: BOOT already holds boot.img: not written")
    else:
        link.send_piece(T_BOOT, 0, boot)
        say("BOOT-FLASHED (read back)")
    after = link.prot()
    strip = lambda t: [l for l in t.splitlines() if not l.startswith("PARAM ")]
    if strip(before) != strip(after):
        raise DeviceError("PROT-CHANGED:\n" + before + "---\n" + after)
    say("PROT-SAME-AFTER")
    if reboot:
        link.reboot("system")
    say("INSTALL-OK")


def backup(link, out, count, say=print):
    """USERDATA's first COUNT chunks into OUT, each checked against the phone's own hash of it; prints the identity"""
    chunk = int(link.hello()["chunk_bytes"])
    hashes = []
    with open(out, "wb") as f:
        for i in range(count):
            h = hashlib.sha256()
            for off in range(0, chunk, DATA_BYTES):
                b = link.read(i * chunk + off, min(DATA_BYTES, chunk - off))
                h.update(b)
                f.write(b)
            hashes.append(h.hexdigest())
            if link.chunk_hashes(i, 1)[0] != hashes[-1]:
                raise DeviceError("BACKUP-FAILED: chunk %d changed or was damaged while it was read" % i)
            say("  chunk %d of %d" % (i + 1, count))
    with open(out + ".chunks", "w") as f:
        f.write(json.dumps(hashes))
    say("BACKUP-OK %s root_chunks_sha256=%s" % (out, identity(hashes)))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--port")
    g.add_argument("--exec", dest="exec_cmd")
    ap.add_argument("cmd", choices=["hello", "prot", "log", "install", "backup", "reboot"])
    ap.add_argument("count", nargs="?", type=int, help="backup: how many chunks")
    ap.add_argument("arg", nargs="?")
    ap.add_argument("--no-reboot", action="store_true")
    a = ap.parse_args()
    link = Link(a.port, a.exec_cmd)
    try:
        if a.cmd == "hello":
            for k, v in link.hello().items():
                print("%s=%s" % (k, v))
        elif a.cmd == "prot":
            print(link.prot(), end="")
        elif a.cmd == "log":
            print(link.log(), end="")
        elif a.cmd == "reboot":
            link.reboot(a.arg or "system")
        elif a.cmd == "backup":
            backup(link, a.arg, a.count)
        elif a.cmd == "install":
            install(link, a.arg, reboot=not a.no_reboot)
    except DeviceError as e:
        print(str(e), file=sys.stderr)
        sys.exit(1)
    finally:
        link.close()


if __name__ == "__main__":
    main()
