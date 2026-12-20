#!/usr/bin/env python3
# SPDX-License-Identifier: MIT-0
# An independent derivation (Python's hmac/hashlib, nothing shared with net/wpa.c) of the PMK, PTK and MIC values
# that tests/test_wpa.c expects. CI runs both: if either side changes, one of them fails.
import hashlib, hmac, sys

def prf(k, label, data, n):
    out, i = b"", 0
    while len(out) < n:
        out += hmac.new(k, label.encode() + b"\0" + data + bytes([i]), hashlib.sha1).digest()
        i += 1
    return out[:n]

want = {
    "prf1": "bcd4c650b30b9684951829e0d75f9d54b862175ed9f00606e17d8da35402ffee75df78c3d31e0f889f012120c0862beb67753e7439ae242edb8373698356cf5a",
    "prf2": "47c4908e30c947521ad20be9053450ecbea23d3aa604b77326d8b3825ff7475c06f51fb9c5313d1e9f90d897d134b72e090fc23150bc8414382043418678e700",
    "pmk": "ffba0f8b74920fca014f29ba5868c0618cd601f7691982f256fa00e0d91a4337",
    "ptk": "6270b68499e01198825c72bb8f35a1398e9ffb64e1512c4962d7007555cde9cb6f3c79dd9affa60c3a464795a8149c64",
    "mic": "c67de0fddef677af1d5fea0fc87f614a",
}
got = {}
got["prf1"] = prf(b"\x0b" * 20, "prefix", b"Hi There", 64).hex()
got["prf2"] = prf(b"Jefe", "prefix-2", b"what do ya want for nothing?", 64).hex()
pmk = hashlib.pbkdf2_hmac("sha1", b"radiustest", b"linksys", 4096, 32)
got["pmk"] = pmk.hex()
aa, spa = bytes.fromhex("a0a1a1a3a4a5"), bytes.fromhex("b0b1b2b3b4b5")
an, sn = bytes(range(0x10, 0x30)), bytes(range(0x40, 0x60))
ptk = prf(pmk, "Pairwise key expansion", min(aa, spa) + max(aa, spa) + min(an, sn) + max(an, sn), 48)
got["ptk"] = ptk.hex()
frame = bytes.fromhex("0103005f02010a0010000000000000000101") + bytes(99 - 18)
got["mic"] = hmac.new(ptk[:16], frame, hashlib.sha1).digest()[:16].hex()
bad = [k for k in want if want[k] != got[k]]
for k in bad:
    print(f"wpa_crossref: {k}: got {got[k]} want {want[k]}")
print("wpa_crossref: ok" if not bad else "wpa_crossref: FAILED")
sys.exit(1 if bad else 0)
