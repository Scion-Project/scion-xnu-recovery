#!/usr/bin/env python3
# SPDX-License-Identifier: MIT-0
# The other side of tests/test_manifest.c: the identity of the two-chunk list as the gate computes it
# (gate/channel/hashroot.py: sha256 of json.dumps of the list of chunk hex digests), printed for the C test to agree with.
import hashlib, json, sys
lst = ['0' * 64, 'f' * 64]
text = json.dumps(lst)
want = '["' + '0' * 64 + '", "' + 'f' * 64 + '"]'
assert text == want, (text, want)    # the canonical text tests/test_manifest.c hashes
print(hashlib.sha256(text.encode()).hexdigest())
sys.exit(0)
