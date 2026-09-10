# Native Korean analyzer prototype

This directory contains the standalone native Korean analysis layer developed in
`nethippo/snowball`. It is **not linked into redisearch.so** and does not add a
`KOREAN_ANALYZER` command option. The usable Redis language support currently comes
from the conservative Snowball implementation described in [KOREAN_SUPPORT.md](../../KOREAN_SUPPORT.md).

The native runtime uses Kiwi's C API, ICU and OpenSSL, with no Python interpreter
or subprocess per analysis. `case_only_v1` mirrors the original Python policy;
`search_particles_v2` additionally removes POS-confirmed JKB/JKG/JX particle
chains. Unknown or ambiguous analyses retain their normalized surface form.
Examples include `학교에서는 책을 읽었다 → 학교 책 읽다` and contextual
`길을 걸었다 → 길 걷다`, `전화를 걸었다 → 전화 걸다`.

## Contracts

See [analyzer.h](analyzer.h). Each result owns its strings and survives subsequent
calls and analyzer destruction. Source spans refer to original UTF-8 bytes;
normalized spans use Unicode scalar indices. Concurrent calls on one analyzer
return `KO_BUSY`; callers must finish all calls before destroying it.

Input limits are configurable up to 100,000 Unicode scalars / 400,000 bytes /
100,000 eojeols. Each normalized eojeol is capped at 4,096 UTF-16 units.
Invalid UTF-8, embedded NUL and excessive input fail explicitly without truncation.
These bounds do not constitute a hard timeout or a model-internal memory budget.

Source/model hashes, policy, dictionary, ICU/Unicode versions, limits and build
settings participate in the native profile. Python Unicode 14 and native Unicode
15.1 are distinct profiles even when test outputs match. Dictionary entries must
be unique NFC Hangul nouns tagged NNG or NNP. The library checks the exact deployed
lock and model files at startup; deploy model inputs read-only.

## Reproduce

Verified toolchain: Linux ARM64, Ubuntu 24.04, GCC 13.3, CMake 3.28, ICU 74.2,
OpenSSL 3. CPUINFO must remain enabled: disabling it on ARM64 selected a different
Kiwi execution path and changed context-sensitive results. `KIWI_ARCH_TYPE`
environment overrides are rejected.

`dependencies.lock.json` pins Kiwi source `d4e3e63b08252e526b94a38b47041051a70be809`
from kiwipiepy 0.23.1 and the nine model files from kiwipiepy-model 0.23.0.
No engine binaries or model files are included in this repository.

Run from the RediSearch repository root, using new temporary paths:

```sh
GIT_LFS_SKIP_SMUDGE=1 git clone --branch v0.23.1 --depth 1 \
  https://github.com/bab2min/kiwipiepy.git /tmp/ko-source
GIT_LFS_SKIP_SMUDGE=1 git -C /tmp/ko-source submodule update --init --recursive --depth 1
python3 -m venv /tmp/ko-reference-venv
/tmp/ko-reference-venv/bin/pip install kiwipiepy==0.23.1 kiwipiepy-model==0.23.0
# Obtain the model directory; use its output as MODEL_DIR below.
/tmp/ko-reference-venv/bin/python -c 'import kiwipiepy_model; print(kiwipiepy_model.get_model_path())'

python3 tools/korean-analyzer/prepare.py /tmp/ko-source/Kiwi MODEL_DIR /tmp/ko-native-work
cmake -S /tmp/ko-native-work/adapter -B /tmp/ko-native-work/build \
  -DCMAKE_BUILD_TYPE=Release -DKIWI_SOURCE_DIR=/tmp/ko-native-work/Kiwi \
  -DKO_MODEL_DIR=/tmp/ko-native-work/model
cmake --build /tmp/ko-native-work/build \
  --target ko_native_cli ko_native_contract_test ko_native_probe -j4
ctest --test-dir /tmp/ko-native-work/build --output-on-failure
python3 tools/korean-analyzer/test_integrity.py /tmp/ko-native-work/build/ko_native_cli \
  /tmp/ko-native-work/model /tmp/ko-native-work/adapter/dependencies.lock.json
```

Python is required only by build verification and test tools, not the native
analysis library. CLI input/output is JSON-lines for tests, not Redis RESP.

The differential test explicitly accepts an external checkout of the original
Python reference. It does not assume the old Snowball directory layout inside
RediSearch:

```sh
git clone https://github.com/nethippo/snowball.git /tmp/ko-snowball-reference
git -C /tmp/ko-snowball-reference checkout --detach e1108be29f2a156f155ac2312cfd60a4e142ca27
/tmp/ko-reference-venv/bin/python tools/korean-analyzer/test_differential.py \
  --snowball-source /tmp/ko-snowball-reference --output /tmp/ko-differential.json -- \
  /tmp/ko-native-work/build/ko_native_cli /tmp/ko-native-work/model \
  /tmp/ko-native-work/adapter/dependencies.lock.json
```

The reference test covers 236 v1 inputs, 9 v2 expected-output cases, dictionary
registration, distinct profiles and explicit NUL rejection. This corpus is a
regression check, not a general Korean accuracy benchmark.

## Remaining Search integration

The current HSET notification path invokes full-text preprocessing under the
spec write lock. Native analysis must be placed behind a bounded worker/snapshot
boundary with document generation checks and defined update/delete/failure
semantics. Query AST nodes must preserve source spans so natural-language groups
can be analyzed without crossing DSL operators, quotes, escaped tokens or fields.
Surface and canonical terms need shared positions and original-byte highlighting.
NOSTEM/VERBATIM, scoring, RDB/AOF profiles, replication and reindexing still need
integration tests. Model allocation is not yet accounted through Redis allocators.

## Provenance and licenses

The imported adapter code is covered by the Snowball BSD-3-Clause license in
[COPYING](COPYING). It was initially developed alongside Snowball commit
`e1108be29f2a156f155ac2312cfd60a4e142ca27`; the native prototype itself was not in that
commit. The Python reference was. The fixed Kiwi source LICENSE says LGPL
2.1-or-later; the wrapper/model package metadata says LGPLv3. Engine and model
notices, source availability and replacement requirements must be addressed when
packaging them. The module build has no new Kiwi dependency.
