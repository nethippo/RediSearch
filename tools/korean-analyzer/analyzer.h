// SPDX-License-Identifier: BSD-3-Clause
// Korean native prototype; license and source provenance are in COPYING and README.md.
#ifndef SNOWBALL_KOREAN_NATIVE_H
#define SNOWBALL_KOREAN_NATIVE_H

#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct KoAnalyzer KoAnalyzer;
typedef struct KoResult KoResult;
typedef enum {
  KO_OK = 0,
  KO_INVALID = 1,
  KO_LIMIT = 2,
  KO_ENGINE = 3,
  KO_BUSY = 4,
  KO_MEMORY = 5
} KoStatus;
typedef struct {
  /* Borrowed until KoResult_Free. Offsets are into the ORIGINAL UTF-8 input. */
  const char* surface;
  const char* normalized;
  const char* canonical;
  const char* pos;
  const char* rule;
  size_t start_byte;
  size_t end_byte;
  size_t normalized_start; /* Unicode scalar index, not UTF-16 units. */
  size_t normalized_end;
} KoToken;

/* Immutable after creation. policy is "case_only_v1" or "search_particles_v2".
 * dictionary_json is NULL or an array of {word,tag} NFC Hangul nouns (NNG/NNP).
 * The lock file must be the deployed, trusted dependencies.lock.json.
 * max_chars: 1..100000; max_tokens: 1..100000. Bounds are not timeouts.
 * Each handle allows one active Analyze; a concurrent call returns KO_BUSY.
 * Callers must finish all calls before Free. C++ exceptions never cross this ABI.
 * Initialization/model hashing is expensive: run once, outside the Redis GIL.
 */
KoStatus KoAnalyzer_Create(const char* model_dir, const char* lock_file, const char* policy,
                           const char* dictionary_json, size_t max_chars, size_t max_tokens,
                           KoAnalyzer** out, char* error, size_t error_size);
const char* KoAnalyzer_Profile(const KoAnalyzer* analyzer);
void KoAnalyzer_Free(KoAnalyzer* analyzer);
/* Owns a copy: input may be freed on return, result survives later calls/handle destruction.
 * Output is NULL on failure. Errors use a caller-owned buffer; NULL/0 is allowed.
 * Embedded NUL is rejected explicitly (the upstream C API is NUL terminated).
 */
KoStatus KoAnalyzer_Analyze(KoAnalyzer* analyzer, const char* text, size_t length, KoResult** out,
                            char* error, size_t error_size);
size_t KoResult_Count(const KoResult* result);
KoStatus KoResult_Token(const KoResult* result, size_t index, KoToken* out);
void KoResult_Free(KoResult* result);

#ifdef __cplusplus
}
#endif
#endif
