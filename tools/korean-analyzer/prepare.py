# SPDX-License-Identifier: BSD-3-Clause
# See COPYING for the imported Korean prototype license.
"""Export verified native inputs into a NEW build workspace; never download models implicitly."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
from verify_source import fingerprint


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kiwi", type=Path)
    parser.add_argument("model", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    source = Path(__file__).resolve().parent
    lock = json.loads((source / "dependencies.lock.json").read_text())
    if args.output.exists():
        parser.error("Output must not exist; use a new directory")
    if fingerprint(args.kiwi) != lock["source_tree_sha256"]:
        parser.error("Kiwi sources do not match the pinned tree")
    for name, expected in lock["model_files"].items():
        if hashlib.sha256((args.model / name).read_bytes()).hexdigest() != expected:
            parser.error(f"Model hash mismatch: {name}")
    args.output.mkdir(parents=True)
    shutil.copytree(args.kiwi, args.output / "Kiwi", symlinks=True,
                    ignore=shutil.ignore_patterns(".git", "models"))
    shutil.copytree(source, args.output / "adapter",
                    ignore=shutil.ignore_patterns("__pycache__", "build", "results"))
    (args.output / "model").mkdir()
    for name in lock["model_files"]:
        shutil.copyfile(args.model / name, args.output / "model" / name)
    if fingerprint(args.output / "Kiwi") != lock["source_tree_sha256"]:
        raise RuntimeError("Exported source fingerprint differs")
    print(args.output.resolve())


if __name__ == "__main__":
    main()
