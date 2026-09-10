// SPDX-License-Identifier: BSD-3-Clause
// Korean native prototype; license and source provenance are in COPYING and README.md.
#include "analyzer.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <iostream>
#include <memory>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using Clock = std::chrono::steady_clock;
int main(int argc, char** argv) {
  if (argc != 3) return 2;
  try {
    char error[512];
    KoAnalyzer* raw = nullptr;
    auto start = Clock::now();
    if (KoAnalyzer_Create(argv[1], argv[2], "search_particles_v2", nullptr, 100000, 100000, &raw,
                          error, sizeof(error)) != KO_OK)
      throw std::runtime_error(error);
    std::unique_ptr<KoAnalyzer, decltype(&KoAnalyzer_Free)> analyzer(raw, KoAnalyzer_Free);
    double initMs = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    auto measurements = nlohmann::json::array();
    for (int repeat : {1, 10, 100}) {
      std::string text;
      for (int i = 0; i < repeat; ++i) text += "학생이 학교에서 한국어를 공부했다. ";
      int rounds = repeat == 1 ? 1000 : repeat == 10 ? 100 : 20;
      std::vector<double> times;
      for (int i = 0; i < rounds + 10; ++i) {
        KoResult* result = nullptr;
        start = Clock::now();
        auto status =
            KoAnalyzer_Analyze(raw, text.data(), text.size(), &result, error, sizeof(error));
        double us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
        if (status != KO_OK) throw std::runtime_error(error);
        KoResult_Free(result);
        if (i >= 10) times.push_back(us);
      }
      std::sort(times.begin(), times.end());
      double sum = 0;
      for (double time : times) sum += time;
      measurements.push_back({{"sentences", repeat},
                              {"bytes", text.size()},
                              {"rounds", rounds},
                              {"mean_us", sum / times.size()},
                              {"p50_us", times[times.size() / 2]},
                              {"p95_us", times[(times.size() * 95 + 99) / 100 - 1]},
                              {"max_us", times.back()}});
    }
    std::atomic<int> ready{0}, busy{0}, successes{0}, errors{0};
    std::atomic<bool> go{false};
    std::vector<std::thread> workers;
    for (int i = 0; i < 8; ++i) {
      workers.emplace_back([&] {
        ++ready;
        while (!go) std::this_thread::yield();
        for (int n = 0; n < 50; ++n) {
          KoResult* result = nullptr;
          const std::string text = "길을 걸었다. 전화를 걸었다.";
          auto status = KoAnalyzer_Analyze(raw, text.data(), text.size(), &result, nullptr, 0);
          if (status == KO_BUSY)
            ++busy;
          else if (status == KO_OK) {
            KoToken token;
            if (KoResult_Count(result) != 4 || KoResult_Token(result, 1, &token) != KO_OK ||
                std::string(token.canonical) != "걷다")
              ++errors;
            else
              ++successes;
          } else
            ++errors;
          KoResult_Free(result);
        }
      });
    }
    while (ready != 8) std::this_thread::yield();
    go = true;
    for (auto& worker : workers) worker.join();
    bool pass = successes > 0 && busy > 0 && errors == 0 && successes + busy == 400;
    std::cout << nlohmann::json({{"profile", KoAnalyzer_Profile(raw)},
                                 {"init_including_hash_ms", initMs},
                                 {"timing_scope",
                                  "warm native Analyze, includes owned result "
                                  "allocation, excludes result free and Redis"},
                                 {"latency", measurements},
                                 {"concurrency",
                                  {{"calls", 400},
                                   {"success", successes.load()},
                                   {"busy", busy.load()},
                                   {"errors", errors.load()},
                                   {"pass", pass}}}})
                     .dump(2)
              << '\n';
    return pass ? 0 : 1;
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
