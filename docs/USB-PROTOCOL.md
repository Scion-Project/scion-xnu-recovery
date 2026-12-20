<!-- SPDX-License-Identifier: MIT-0 -->
# USB protocol (sxr-usb 1)

This protocol replaces adb and TWRP for the gate's install step. The device side is `usb/server.c`, run by the app, and `usb/proto.c` holds the frames. The host side is `host/sxr_usb.py`, which needs only Python 3's standard library. Both are tested against each other through `tests/usb_sim`, a recovery whose storage is a file.

## Transport

The phone's USB serial gadget is CDC-ACM. On the host it appears as `/dev/cu.usbmodem*` (macOS) or `/dev/ttyACM*` (Linux), raw, with no line discipline. The recovery reads and writes `/dev/hakios-usbser` ([sk#910](https://github.com/Scion-Project/scion-kernel/issues/910)).

The kernel's console may share the line, so every frame carries a magic and a CRC. The decoder drops whatever is not a whole, good frame and counts it.

## Frames

```
"SXRU" | type u8 | flags u8 | seq u16 | len u32 | payload[len] | crc32 u32
```

- Little endian throughout. The CRC is IEEE 802.3's (zlib's `crc32`), computed over `type` through the end of `payload`.
- `len` is at most 256 KiB.
- **Requests** come from the host with `flags = 0`.
- **Replies** carry `flags & 1` (REPLY), the same `type` and the same `seq`. `flags & 2` (ERROR) marks a refusal, and its payload is the reason as one English sentence, shown to the user as it is.
- There is one request in flight at a time. The host times out and may resend; requests that have effects are made safe to repeat by their own checks.

## Requests

| type | name | payload → reply |
|---|---|---|
| 1 | HELLO | – → `key=value` lines: `protocol=sxr-usb 1`, `recovery=`, `device=`, `userdata_bytes=`, `boot_bytes=`, `chunk_bytes=` (64 MiB), `max_payload=`, `piece_bytes=` |
| 2 | PROT | – → one `NAME <sha256 hex>` line per never-written partition present (EFS, SEC_EFS, CPEFS, RADIO, PARAM, …), each read whole |
| 3 | CHUNK_HASHES | `{first u32, count u32}` → `count × 32` bytes: the sha256 of each 64 MiB chunk of USERDATA |
| 4 | BEGIN | `{target u8, index u32, len u64, sha256[32]}` → empty: a piece is coming. target 0 = BOOT (len ≤ the buffer; index 0), 1 = USERDATA (len = exactly one chunk; index = the chunk) |
| 5 | DATA | `{offset u64, bytes…}` → empty. The piece's next bytes, in order: a gap or an overlap drops the piece |
| 6 | END | – → empty once the piece has been checked, written and read back |
| 7 | BOOT_HASH | `{len u64}` → 32 bytes: the sha256 of BOOT's first `len` bytes |
| 8 | VERIFY | `{count u32, identity sha256[32]}` → empty when the sha256 of `json.dumps` of the first `count` chunk hashes (re-read from USERDATA now) equals `identity`, else an error |
| 9 | REBOOT | `{target u8}`: 0 system, 1 recovery, 2 download → empty, then the reset |
| 10 | LOG | – → the recovery's log, as text |
| 11 | READ | `{offset u64, len u32}` → USERDATA's bytes (read only: a backup of the root) |

### What the device refuses

Every write passes through `flash/` (docs/DESIGN.md "The flash policy"). The protocol cannot name a partition: a target is 0 or 1. On top of `flash/`:

- **BEGIN is refused unless writes were allowed on the phone.** The USB page's "Allow writes over USB" confirm dialog creates `/var/run/sxr-usb-armed`, and leaving the page removes it. Reading requests (HELLO, PROT, CHUNK_HASHES, BOOT_HASH, VERIFY, LOG, READ) work without it.
- A USERDATA piece that would reach USERDATA's last 64 MiB (the kernel's console log) is refused.
- END before all the bytes have arrived, or with bytes whose sha256 is not BEGIN's, writes nothing.
- A read-back that differs is an error reply naming the chunk. The piece counts as not written.

## The install, as `sxr_usb.py install CHANNELDIR` runs it

1. HELLO, then PROT, kept as the "before" hashes.
2. If `root.img` is present: its 64 MiB chunks are hashed on the host (`size // 64 MiB` of them, as the gate's `hashroot.py`), then CHUNK_HASHES gives the phone's. Each chunk that differs is sent with BEGIN, DATA… and END.
3. VERIFY with the identity: the MANIFEST's `root_chunks_sha256` when there is one, else the host's own. Prints `VERIFY-OK`.
4. BOOT_HASH of `len(boot.img)`. If it equals the sha256 of `boot.img`, prints `BOOT-SAME`. Otherwise BOOT is sent as one piece and it prints `BOOT-FLASHED`. The MANIFEST's `boot_sha256`, when there is one, must be `boot.img`'s before anything is sent.
5. PROT again. Every hash must be unchanged, except PARAM, which S-Boot itself writes. Prints `PROT-SAME-AFTER`.
6. REBOOT system, unless `--no-reboot`. Prints `INSTALL-OK`.

The other host commands:
- `sxr_usb.py hello | prot | log`;
- `backup OUT.img CHUNKS`: READ, with each chunk checked against the phone's own hash and the identity printed;
- `reboot system|recovery|download`.

The simulator form `--exec "tests/usb_sim BYTES"` runs a recovery whose storage is a file, which is how CI tests the install end to end, including the refusals.
