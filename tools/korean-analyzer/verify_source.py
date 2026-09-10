# SPDX-License-Identifier: BSD-3-Clause
# See COPYING for the imported Korean prototype license.
"""Verify exported dependency sources too, where .git metadata may be absent."""
import hashlib
import json
import os
from pathlib import Path
import sys


def fingerprint(root):
    digest = hashlib.sha256()
    for path in sorted(root.rglob("*")):
        relative = path.relative_to(root)
        if ".git" in relative.parts or relative.parts[0] == "models":
            continue
        if path.is_symlink():
            if not path.resolve().is_relative_to(root.resolve()):
                raise ValueError(f"Dependency symlink escapes source: {relative}")
            digest.update(b"L" + relative.as_posix().encode() + b"\0")
            digest.update(os.readlink(path).encode() + b"\0")
        elif path.is_file():
            digest.update(b"F" + relative.as_posix().encode() + b"\0")
            digest.update(hashlib.sha256(path.read_bytes()).digest())
    return digest.hexdigest()


if __name__ == "__main__":
    actual = fingerprint(Path(sys.argv[1]))
    expected = json.loads(Path(sys.argv[2]).read_text())["source_tree_sha256"]
    if actual != expected:
        raise SystemExit(f"Kiwi source tree mismatch: {actual} != {expected}")
    print(actual)
