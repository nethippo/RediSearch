# SPDX-License-Identifier: BSD-3-Clause
# See COPYING for the imported Korean prototype license.
"""Negative deployment/limit tests. Run in the same filesystem as the native CLI."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    cli, model, lock = map(Path, sys.argv[1:4])
    checks = {}

    def rejection(name, model_path=model, lock_path=lock, dictionary="[]", env=None, message=None):
        result = subprocess.run([str(cli), str(model_path), str(lock_path), "case_only_v1", dictionary],
                                input="", text=True, capture_output=True, timeout=60, env=env)
        checks[name] = result.returncode == 2 and (message is None or message in result.stderr)

    with tempfile.TemporaryDirectory(prefix="ko-integrity-") as directory:
        root = Path(directory)
        changed_lock = root / "lock.json"
        changed_lock.write_text(lock.read_text() + "\n")
        rejection("lock_mismatch", lock_path=changed_lock, message="does not match")
        changed_model = root / "model"
        changed_model.mkdir()
        for name in json.loads(lock.read_text())["model_files"]:
            if name == "combiningRule.txt":
                (changed_model / name).write_bytes((model / name).read_bytes() + b"\n")
            else:
                (changed_model / name).symlink_to((model / name).resolve())
        rejection("model_mismatch", model_path=changed_model, message="SHA256 mismatch")
        rejection("missing_model", model_path=root / "missing", message="Cannot open")
    rejection("invalid_dictionary", dictionary='[{"word":"English","tag":"NNP"}]')
    rejection("duplicate_dictionary", dictionary=json.dumps(
        [{"word": "학교", "tag": "NNP"}, {"word": "학교", "tag": "NNP"}], ensure_ascii=False))
    rejection("arch_override", env=dict(os.environ, KIWI_ARCH_TYPE="none"), message="override")
    inputs = ["가" * 4097, " " * 100001, "𠀀" * 100001]
    result = subprocess.run([str(cli), str(model), str(lock)], text=True, capture_output=True,
                            input="".join(json.dumps(t) + "\n" for t in inputs), timeout=60, check=True)
    values = [json.loads(line) for line in result.stdout.splitlines()]
    checks["eojeol_character_byte_limits"] = len(values) == len(inputs) and all(
        value.get("status") == 2 for value in values)
    print(json.dumps({"checks": checks, "passed": all(checks.values())}, indent=2))
    return 0 if all(checks.values()) else 1


if __name__ == "__main__":
    raise SystemExit(main())
