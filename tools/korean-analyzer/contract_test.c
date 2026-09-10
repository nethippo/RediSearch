// SPDX-License-Identifier: BSD-3-Clause
// Korean native prototype; license and source provenance are in COPYING and README.md.
#include "analyzer.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x)                                      \
  do {                                                \
    if (!(x)) {                                       \
      fprintf(stderr, "line %d: %s\n", __LINE__, #x); \
      return 1;                                       \
    }                                                 \
  } while (0)

int main(int argc, char** argv) {
  CHECK(argc == 3);
  char error[128];
  KoAnalyzer* analyzer = NULL;
  CHECK(KoAnalyzer_Create(argv[1], argv[2], "bad", NULL, 100, 10, &analyzer, error,
                          sizeof(error)) == KO_INVALID);
  CHECK(analyzer == NULL);
  CHECK(KoAnalyzer_Create("/nonexistent-ko-model", argv[2], "case_only_v1", NULL, 100, 10,
                          &analyzer, error, sizeof(error)) == KO_INVALID);
  CHECK(analyzer == NULL);
  CHECK(KoAnalyzer_Create(argv[1], "/nonexistent-ko-lock", "case_only_v1", NULL, 100, 10, &analyzer,
                          error, sizeof(error)) == KO_INVALID);
  CHECK(KoAnalyzer_Create(argv[1], argv[2], "case_only_v1", NULL, 0, 10, &analyzer, error,
                          sizeof(error)) == KO_INVALID);
  CHECK(KoAnalyzer_Create(argv[1], argv[2], "case_only_v1", NULL, 100, 10, &analyzer, error,
                          sizeof(error)) == KO_OK);
  KoResult *first = NULL, *second = NULL;
  char input[] = "학생이 책을 읽었다.";
  CHECK(KoAnalyzer_Analyze(analyzer, input, strlen(input), &first, error, sizeof(error)) == KO_OK);
  memset(input, 'x', sizeof(input));
  CHECK(KoResult_Count(first) == 3);
  KoToken token;
  CHECK(KoResult_Token(first, 0, &token) == KO_OK);
  CHECK(strcmp(token.canonical, "학생") == 0);
  CHECK(KoAnalyzer_Analyze(analyzer, "\xff", 1, &second, error, sizeof(error)) == KO_INVALID);
  CHECK(second == NULL);
  CHECK(KoAnalyzer_Analyze(analyzer, "\xc0\xaf", 2, &second, error, sizeof(error)) == KO_INVALID);
  CHECK(KoAnalyzer_Analyze(analyzer, "\xed\xa0\x80", 3, &second, error, sizeof(error)) ==
        KO_INVALID);
  CHECK(KoAnalyzer_Analyze(analyzer, "\xf0\x9f", 2, &second, error, sizeof(error)) == KO_INVALID);
  char long_input[401];
  memset(long_input, 'x', sizeof(long_input));
  CHECK(KoAnalyzer_Analyze(analyzer, long_input, 101, &second, error, sizeof(error)) == KO_LIMIT);
  CHECK(KoAnalyzer_Analyze(analyzer, long_input, 401, &second, error, sizeof(error)) == KO_LIMIT);
  CHECK(KoAnalyzer_Analyze(analyzer, NULL, 1, &second, error, sizeof(error)) == KO_INVALID);
  CHECK(KoAnalyzer_Analyze(analyzer, "", 0, NULL, error, sizeof(error)) == KO_INVALID);
  CHECK(KoAnalyzer_Analyze(analyzer, "a\0b", 3, &second, error, sizeof(error)) == KO_INVALID);
  CHECK(second == NULL);
  CHECK(KoAnalyzer_Analyze(analyzer, NULL, 0, &second, error, sizeof(error)) == KO_OK);
  CHECK(KoResult_Count(second) == 0);
  KoResult_Free(second);
  CHECK(KoAnalyzer_Analyze(analyzer, "a b c d e f g h i j k", 21, &second, error, sizeof(error)) ==
        KO_LIMIT);
  CHECK(second == NULL);
  KoAnalyzer_Free(analyzer);
  CHECK(strcmp(token.surface, "학생이") == 0);
  CHECK(KoResult_Token(first, 2, &token) == KO_OK);
  CHECK(strcmp(token.canonical, "읽다") == 0);
  CHECK(KoResult_Token(first, 3, &token) == KO_INVALID);
  KoResult_Free(first);
  KoResult_Free(NULL);
  KoAnalyzer_Free(NULL);
  puts("C ABI: ownership, reuse, bounds, UTF-8, NUL, empty input passed");
  return 0;
}
