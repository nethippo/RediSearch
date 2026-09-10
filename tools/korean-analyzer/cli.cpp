// SPDX-License-Identifier: BSD-3-Clause
// Korean native prototype; license and source provenance are in COPYING and README.md.
#include "analyzer.h"
#include <iostream>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>

// JSON-lines test harness. The production C ABI returns tokens, not JSON.
int main(int argc, char** argv) {
  if (argc < 3 || argc > 6) {
    std::cerr << "usage: ko_native_cli MODEL_DIR LOCK [POLICY [DICTIONARY_JSON [MAX_CHARS]]]\n";
    return 2;
  }
  KoAnalyzer* raw = nullptr;
  char error[512];
  size_t maxChars = 100000;
  try {
    if (argc > 5) maxChars = std::stoul(argv[5]);
  } catch (...) {
    return 2;
  }
  if (KoAnalyzer_Create(argv[1], argv[2], argc > 3 ? argv[3] : "case_only_v1",
                        argc > 4 ? argv[4] : nullptr, maxChars, 100000, &raw, error,
                        sizeof(error)) != KO_OK) {
    std::cerr << error << '\n';
    return 2;
  }
  std::unique_ptr<KoAnalyzer, decltype(&KoAnalyzer_Free)> analyzer(raw, KoAnalyzer_Free);
  std::string line;
  while (std::getline(std::cin, line)) {
    try {
      auto text = nlohmann::json::parse(line).get<std::string>();
      KoResult* rawResult = nullptr;
      auto status =
          KoAnalyzer_Analyze(raw, text.data(), text.size(), &rawResult, error, sizeof(error));
      if (status != KO_OK) {
        std::cout << nlohmann::json({{"error", error}, {"status", status}}).dump() << '\n';
        continue;
      }
      std::unique_ptr<KoResult, decltype(&KoResult_Free)> result(rawResult, KoResult_Free);
      auto tokens = nlohmann::json::array();
      for (size_t i = 0; i < KoResult_Count(rawResult); ++i) {
        KoToken t;
        if (KoResult_Token(rawResult, i, &t) != KO_OK) return 3;
        tokens.push_back({{"canonical", t.canonical},
                          {"surface", t.surface},
                          {"normalized", t.normalized},
                          {"pos", t.pos},
                          {"rule", t.rule},
                          {"start_byte", t.start_byte},
                          {"end_byte", t.end_byte},
                          {"normalized_start", t.normalized_start},
                          {"normalized_end", t.normalized_end}});
      }
      std::cout << nlohmann::json({{"profile", KoAnalyzer_Profile(raw)}, {"tokens", tokens}}).dump()
                << '\n';
    } catch (const std::exception& e) {
      std::cout << nlohmann::json({{"error", e.what()}, {"status", KO_INVALID}}).dump() << '\n';
    }
  }
}
