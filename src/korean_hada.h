/*
 * Copyright (c) 2006-Present, Redis Ltd.
 * All rights reserved.
 *
 * Licensed under your choice of the Redis Source Available License 2.0
 * (RSALv2); or (b) the Server Side Public License v1 (SSPLv1); or (c) the
 * GNU Affero General Public License v3 (AGPLv3).
 */
#pragma once

#include <stddef.h>
#include <string.h>

// A raw token can contain an escaped '+'. The tokenizer removes control
// characters, so this namespace stays distinct even with NOFIELDS.
#define KOREAN_FORM_PREFIX "+\x1f"
#define KOREAN_STEM_PREFIX "+\x1e"
#define KOREAN_VERB_LEN (sizeof("공부하다") - 1)
#define KOREAN_NOUN_LEN (KOREAN_VERB_LEN - (sizeof("하다") - 1))

// Return the full verb for either exact member of a supported pair.
static inline const char *Korean_HadaVerb(const char *term, size_t len) {
  static const char verbs[][KOREAN_VERB_LEN + 1] = {"공부하다", "검색하다", "개발하다", "연구하다",
                                                    "사용하다", "운동하다", "사랑하다"};
  if (len == KOREAN_NOUN_LEN || len == KOREAN_VERB_LEN) {
    for (size_t i = 0; i < sizeof(verbs) / sizeof(verbs[0]); ++i) {
      if (memcmp(term, verbs[i], len) == 0) {
        return verbs[i];
      }
    }
  }
  return NULL;
}
