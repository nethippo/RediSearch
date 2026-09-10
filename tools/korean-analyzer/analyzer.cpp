// SPDX-License-Identifier: BSD-3-Clause
// Korean native prototype; license and source provenance are in COPYING and README.md.
#include "analyzer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <kiwi/capi.h>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <openssl/evp.h>
#include <set>
#include <stdexcept>
#include <string>
#include <unicode/normalizer2.h>
#include <unicode/uchar.h>
#include <unicode/ustring.h>
#include <unicode/utf8.h>
#include <vector>

using json = nlohmann::json;
namespace {
constexpr const char* kCommit = "d4e3e63b08252e526b94a38b47041051a70be809";
struct Failure : std::runtime_error {
  KoStatus status;
  Failure(KoStatus s, const std::string& message) : std::runtime_error(message), status(s) {
  }
};
void require(bool value, const char* message, KoStatus status = KO_INVALID) {
  if (!value) throw Failure(status, message);
}
void errorText(char* out, size_t size, const char* message) noexcept {
  if (out && size) std::snprintf(out, size, "%s", message);
}
std::string digest(const std::string& value) {
  unsigned char bytes[EVP_MAX_MD_SIZE];
  unsigned size = 0;
  require(EVP_Digest(value.data(), value.size(), bytes, &size, EVP_sha256(), nullptr) == 1,
          "SHA256 failed", KO_ENGINE);
  const char* hex = "0123456789abcdef";
  std::string result;
  for (unsigned i = 0; i < size; ++i) {
    result += hex[bytes[i] >> 4];
    result += hex[bytes[i] & 15];
  }
  return result;
}
std::string readFile(const std::string& path, size_t limit) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  require(bool(in), "Cannot open dependency file");
  auto size = in.tellg();
  require(size >= 0 && static_cast<size_t>(size) <= limit, "Dependency file too large");
  std::string text(static_cast<size_t>(size), '\0');
  in.seekg(0);
  require(bool(in.read(text.data(), text.size())), "Cannot read dependency file");
  return text;
}
std::string utf8(const icu::UnicodeString& text) {
  std::string result;
  return text.toUTF8String(result);
}
icu::UnicodeString nfc(const icu::UnicodeString& text) {
  UErrorCode status = U_ZERO_ERROR;
  auto normalizer = icu::Normalizer2::getNFCInstance(status);
  require(U_SUCCESS(status), "Cannot initialize NFC", KO_ENGINE);
  icu::UnicodeString result;
  normalizer->normalize(text, result, status);
  require(U_SUCCESS(status), "NFC failed", KO_ENGINE);
  return result;
}
bool hangul(const std::string& text) {
  if (text.empty()) return false;
  int32_t i = 0;
  while (i < static_cast<int32_t>(text.size())) {
    UChar32 c;
    U8_NEXT(text.data(), i, static_cast<int32_t>(text.size()), c);
    if (c < 0xac00 || c > 0xd7a3) return false;
  }
  return true;
}
bool boundary(UChar32 c) {
  // Python str.isspace includes the information separators U+001C..001F.
  return u_isUWhiteSpace(c) || (c >= 0x1c && c <= 0x1f) || u_ispunct(c) ||
         u_charType(c) == U_CONTROL_CHAR || c == '|' || c == '+' || c == '=' || c == '<' ||
         c == '>' || c == '~';
}
struct Segment {
  std::string surface, word;
  size_t byteStart, byteEnd;
  int32_t start, end, scalarStart, scalarEnd;
};
struct Split {
  icu::UnicodeString text;
  std::vector<Segment> segments;
};
Split split(const std::string& input, size_t maxChars, size_t maxTokens) {
  Split out;
  int32_t start = 0, i = 0, scalarPos = 0;
  size_t chars = 0;
  auto append = [&](int32_t end) {
    if (start == end) return;
    require(out.segments.size() < maxTokens, "Token limit exceeded", KO_LIMIT);
    auto surface = input.substr(start, end - start);
    auto normal = nfc(icu::UnicodeString::fromUTF8(surface));
    require(normal.length() <= 4096, "Eojeol UTF-16 limit exceeded", KO_LIMIT);
    out.segments.push_back({surface, utf8(normal), static_cast<size_t>(start),
                            static_cast<size_t>(end), out.text.length(),
                            out.text.length() + normal.length(), scalarPos,
                            scalarPos + normal.countChar32()});
    scalarPos += normal.countChar32();
    out.text += normal;
  };
  while (i < static_cast<int32_t>(input.size())) {
    int32_t before = i;
    UChar32 c;
    U8_NEXT(input.data(), i, static_cast<int32_t>(input.size()), c);
    require(c >= 0, "Invalid UTF-8");
    require(c != 0, "Embedded NUL is unsupported by Kiwi C API");
    require(++chars <= maxChars, "Character limit exceeded", KO_LIMIT);
    if (boundary(c)) {
      append(before);
      out.text.append(c);
      ++scalarPos;
      start = i;
    }
  }
  append(i);
  return out;
}
struct Morph {
  std::string form, tag;
  int32_t start, end;
  bool oov;
  float typo;
};
struct Decision {
  std::string canonical, pos, rule;
};
Decision preserve(const std::string& word, const char* reason) {
  return {word, "UNKNOWN", reason};
}
bool noun(const std::string& tag) {
  return tag == "NNG" || tag == "NNP" || tag == "NNB" || tag == "NP";
}
bool endings(const std::vector<Morph>& morphs, size_t from) {
  if (from == morphs.size()) return false;
  const auto& last = morphs.back().tag;
  if (last != "EF" && last != "EC" && last != "ETM" && last != "ETN") return false;
  for (size_t i = from; i + 1 < morphs.size(); ++i) {
    if (morphs[i].tag != "EP") return false;
  }
  return true;
}
Decision canonicalize(const std::string& word, const std::vector<Morph>& morphs, bool v2) {
  if (!hangul(word)) return preserve(word, "non_hangul");
  if (morphs.empty()) return preserve(word, "missing_analysis");
  for (const auto& m : morphs)
    if (m.oov) return preserve(word, "out_of_vocabulary");
  for (const auto& m : morphs)
    if (m.typo != 0) return preserve(word, "spelling_correction");
  size_t nouns = 0;
  while (nouns < morphs.size() && noun(morphs[nouns].tag)) ++nouns;
  const char* nounPos = nouns == 1 && morphs[0].tag == "NP" ? "PRONOUN" : "NOUN";
  if (nouns == morphs.size()) return {word, nounPos, "noun_unchanged"};
  bool particles = nouns > 0;
  for (size_t i = nouns; i < morphs.size(); ++i) {
    const auto& tag = morphs[i].tag;
    particles &=
        tag == "JKS" || tag == "JKO" || (v2 && (tag == "JKB" || tag == "JKG" || tag == "JX"));
  }
  if (particles && (v2 || morphs.size() - nouns == 1)) {
    std::string base;
    for (size_t i = 0; i < nouns; ++i) base += morphs[i].form;
    return {base, nounPos, v2 ? "search_particle_chain" : "case_particle"};
  }
  if ((morphs.size() == 1 && (morphs[0].tag == "MAG" || morphs[0].tag == "MAJ")) ||
      (morphs.size() == 2 && morphs[0].tag == "XR" && morphs[1].tag == "XSM")) {
    return {word, "ADVERB", "adverb_unchanged"};
  }
  const auto& first = morphs[0];
  if ((first.tag == "VV" || first.tag == "VA") && endings(morphs, 1)) {
    static const std::set<std::string> ambiguous = {"나", "사", "파", "거", "노", "우", "무", "여"};
    if (ambiguous.count(first.form)) {
      for (const char* prefix : {"는", "니", "냐", "ᆸ"}) {
        if (morphs[1].form.rfind(prefix, 0) == 0) return preserve(word, "ambiguous_l_deletion");
      }
    }
    return {first.form + "다", first.tag == "VV" ? "VERB" : "ADJECTIVE", "predicate_ending"};
  }
  std::string base;
  for (size_t i = 0; i < morphs.size(); ++i) {
    const auto& m = morphs[i];
    if (i > 0 && (m.tag == "XSV" || m.tag == "XSA") && endings(morphs, i + 1)) {
      return {base + m.form + "다", m.tag == "XSV" ? "VERB" : "ADJECTIVE", "derived_predicate"};
    }
    if (m.tag != "NNG" && m.tag != "NNP" && m.tag != "NNB" && m.tag != "XR" && m.tag != "XPN")
      break;
    base += m.form;
  }
  for (const auto& m : morphs) {
    if (m.tag[0] == 'J') return preserve(word, "unsupported_particle");
  }
  return preserve(word, "unsupported_pos_path");
}
struct Candidate {
  float score;
  std::vector<Decision> decisions;
};
using Builder = std::unique_ptr<kiwi_builder, decltype(&kiwi_builder_close)>;
using EngineResult = std::unique_ptr<kiwi_res, decltype(&kiwi_res_close)>;
Candidate decide(kiwi_res_h res, int candidate, const Split& split, bool v2) {
  Candidate out{kiwi_res_prob(res, candidate), {}};
  require(std::isfinite(out.score), "Invalid candidate score", KO_ENGINE);
  std::vector<std::vector<Morph>> groups(split.segments.size());
  std::vector<bool> unsafe(split.segments.size());
  int count = kiwi_res_word_num(res, candidate);
  require(count >= 0, "Missing morphology result", KO_ENGINE);
  for (int i = 0; i < count; ++i) {
    auto token = kiwi_res_token_info(res, candidate, i);
    auto form = kiwi_res_form(res, candidate, i);
    auto rawTag = kiwi_res_tag(res, candidate, i);
    require(token && form && rawTag, "Invalid morphology result", KO_ENGINE);
    std::string tag(rawTag);
    tag = tag.substr(0, tag.find('-'));
    require(!tag.empty(), "Empty POS tag", KO_ENGINE);
    bool script = tag == "SL" || tag == "SH" || tag == "SW" || tag == "W_EMOJI";
    Morph m{form,
            tag,
            static_cast<int32_t>(token->chr_position),
            static_cast<int32_t>(token->chr_position + token->length),
            !script && token->sense_id == 255,
            token->typo_cost};
    auto it = std::upper_bound(split.segments.begin(), split.segments.end(), m.start,
                               [](int32_t pos, const Segment& s) { return pos < s.start; });
    size_t s = it == split.segments.begin() ? 0 : it - split.segments.begin() - 1;
    for (; s < split.segments.size() && split.segments[s].start < m.end; ++s) {
      const auto& segment = split.segments[s];
      if (m.start >= segment.end || m.end <= segment.start) continue;
      if (m.start < segment.start || m.end > segment.end || m.end <= m.start)
        unsafe[s] = true;
      else
        groups[s].push_back(m);
    }
  }
  for (size_t i = 0; i < groups.size(); ++i) {
    auto sorted = groups[i];
    std::sort(sorted.begin(), sorted.end(), [](const Morph& a, const Morph& b) {
      return std::make_pair(a.start, a.end) < std::make_pair(b.start, b.end);
    });
    int32_t cursor = split.segments[i].start;
    for (const auto& m : sorted) {
      if (m.start > cursor) unsafe[i] = true;
      cursor = std::max(cursor, m.end);
    }
    if (cursor != split.segments[i].end) unsafe[i] = true;
    out.decisions.push_back(unsafe[i] ? preserve(split.segments[i].word, "unaligned_analysis")
                                      : canonicalize(split.segments[i].word, groups[i], v2));
  }
  return out;
}
}  // namespace

struct KoAnalyzer {
  kiwi_h engine = nullptr;
  std::mutex mutex;
  std::string profile;
  size_t maxChars = 0, maxTokens = 0;
  bool v2 = false;
  ~KoAnalyzer() {
    if (engine) kiwi_close(engine);
  }
};
struct KoResult {
  std::vector<Segment> segments;
  std::vector<Decision> decisions;
};

KoStatus KoAnalyzer_Create(const char* modelDir, const char* lockFile, const char* policy,
                           const char* dictionary, size_t maxChars, size_t maxTokens,
                           KoAnalyzer** out, char* error, size_t errorSize) {
  if (out) *out = nullptr;
  errorText(error, errorSize, "");
  try {
    require(out && modelDir && lockFile && policy, "Missing creation argument");
    require(maxChars && maxChars <= 100000 && maxTokens && maxTokens <= 100000, "Invalid limits");
    require(std::string(policy) == "case_only_v1" || std::string(policy) == "search_particles_v2",
            "Unknown normalization policy");
    require(std::getenv("KIWI_ARCH_TYPE") == nullptr, "KIWI_ARCH_TYPE override is unsupported");
    auto lockText = readFile(lockFile, 65536);
    require(digest(lockText) == KO_LOCK_SHA256, "Dependency lock does not match this build");
    auto lock = json::parse(lockText);
    require(lock.at("kiwi_commit") == kCommit && lock.at("model_type") == "cong" &&
                lock.at("model_package_version") == "0.23.0",
            "Unsupported dependency lock");
    require(std::string(kiwi_version()) == "0.23.1", "Unsupported Kiwi library");
    require(lock.at("model_files").is_object() && lock.at("model_files").size() == 9,
            "Incomplete model manifest");
    static const std::set<std::string> files = {"combiningRule.txt", "cong.mdl",    "default.dict",
                                                "dialect.dict",      "extract.mdl", "multi.dict",
                                                "nounchr.mdl",       "sj.morph",    "typo.dict"};
    for (auto entry = lock["model_files"].begin(); entry != lock["model_files"].end(); ++entry) {
      require(files.count(entry.key()), "Unexpected model path");
      require(digest(readFile(std::string(modelDir) + "/" + entry.key(), 128 * 1024 * 1024)) ==
                  entry.value().get<std::string>(),
              "Model SHA256 mismatch");
    }
    auto entries = dictionary ? json::parse(dictionary) : json::array();
    require(entries.is_array() && entries.size() <= 10000, "Invalid user dictionary");
    Builder builder(kiwi_builder_init(modelDir, 1,
                                      KIWI_BUILD_INTEGRATE_ALLOMORPH |
                                          KIWI_BUILD_LOAD_DEFAULT_DICT | KIWI_BUILD_MODEL_TYPE_CONG,
                                      KIWI_DIALECT_STANDARD),
                    kiwi_builder_close);
    require(bool(builder), "Kiwi builder initialization failed", KO_ENGINE);
    std::set<std::string> seen;
    for (const auto& entry : entries) {
      require(
          entry.is_object() && entry.size() == 2 && entry.contains("word") && entry.contains("tag"),
          "Dictionary requires word and tag");
      auto word = entry.at("word").get<std::string>();
      auto tag = entry.at("tag").get<std::string>();
      require(word.size() <= 300 && hangul(word) && (tag == "NNG" || tag == "NNP") &&
                  seen.insert(word).second,
              "Dictionary requires unique NFC Hangul nouns");
      require(kiwi_builder_add_word(builder.get(), word.c_str(), tag.c_str(), 0) >= 0,
              "Cannot register dictionary entry", KO_ENGINE);
    }
    auto instance = std::make_unique<KoAnalyzer>();
    instance->engine = kiwi_builder_build(builder.get(), nullptr, 2.5f);
    require(instance->engine, "Kiwi build failed", KO_ENGINE);
    instance->v2 = std::string(policy) == "search_particles_v2";
    instance->maxChars = maxChars;
    instance->maxTokens = maxTokens;
    UVersionInfo unicode;
    u_getUnicodeVersion(unicode);
    char unicodeVersion[U_MAX_VERSION_STRING_LENGTH];
    u_versionToString(unicode, unicodeVersion);
    json metadata = {{"native_abi", 1},
                     {"kiwi_commit", kCommit},
                     {"model_files", lock["model_files"]},
                     {"dictionary", entries},
                     {"policy", policy},
                     {"icu", U_ICU_VERSION},
                     {"unicode", unicodeVersion},
                     {"max_chars", maxChars},
                     {"max_tokens", maxTokens},
                     {"top_n", 3},
                     {"ambiguity_margin", 2.0},
                     {"match_options", 0},
                     {"workers", 1},
                     {"default_dict", true},
                     {"cpuinfo", true},
                     {"mimalloc", false},
                     {"architecture", KO_BUILD_ARCH},
                     {"dependency_lock_sha256", KO_LOCK_SHA256},
                     {"typo_dict", false},
                     {"multi_dict", false},
                     {"integrate_allomorph", true},
                     {"embedded_nul", "reject"},
                     {"separators", "|+=<>~"},
                     {"normalization", "NFC"}};
    metadata["max_eojeol_utf16"] = 4096;
    instance->profile =
        std::string(instance->v2 ? "ko-native-v2:" : "ko-native-v1:") + digest(metadata.dump());
    *out = instance.release();
    return KO_OK;
  } catch (const Failure& e) {
    errorText(error, errorSize, e.what());
    return e.status;
  } catch (const std::bad_alloc&) {
    errorText(error, errorSize, "Allocation failed");
    return KO_MEMORY;
  } catch (const std::exception& e) {
    errorText(error, errorSize, e.what());
    return KO_INVALID;
  } catch (...) {
    errorText(error, errorSize, "Native initialization failed");
    return KO_ENGINE;
  }
}
const char* KoAnalyzer_Profile(const KoAnalyzer* analyzer) {
  return analyzer ? analyzer->profile.c_str() : nullptr;
}
void KoAnalyzer_Free(KoAnalyzer* analyzer) {
  delete analyzer;
}
KoStatus KoAnalyzer_Analyze(KoAnalyzer* analyzer, const char* text, size_t length, KoResult** out,
                            char* error, size_t errorSize) {
  if (out) *out = nullptr;
  errorText(error, errorSize, "");
  try {
    require(analyzer && out && (text || !length), "Missing analysis argument");
    std::unique_lock<std::mutex> guard(analyzer->mutex, std::try_to_lock);
    require(guard.owns_lock(), "Analyzer is busy", KO_BUSY);
    require(length <= analyzer->maxChars * 4, "Byte limit exceeded", KO_LIMIT);
    auto splitText =
        split(std::string(text ? text : "", length), analyzer->maxChars, analyzer->maxTokens);
    auto result = std::make_unique<KoResult>();
    if (!splitText.segments.empty()) {
      kiwi_analyze_option_t options{};
      options.dialect_cost = 3;
      options.typo_threshold = 2.5f;
      EngineResult engine(
          kiwi_analyze_w(analyzer->engine,
                         reinterpret_cast<const kchar16_t*>(splitText.text.getTerminatedBuffer()),
                         3, options, nullptr),
          kiwi_res_close);
      require(bool(engine), "Kiwi analysis failed", KO_ENGINE);
      int count = kiwi_res_size(engine.get());
      require(count > 0, "No Kiwi candidates", KO_ENGINE);
      std::vector<Candidate> candidates;
      // Python truncates at top_n even if the engine returns additional candidates.
      for (int i = 0; i < std::min(count, 3); ++i) {
        candidates.push_back(decide(engine.get(), i, splitText, analyzer->v2));
      }
      std::stable_sort(candidates.begin(), candidates.end(),
                       [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
      result->decisions = candidates[0].decisions;
      for (size_t i = 0; i < result->decisions.size(); ++i) {
        const auto best = result->decisions[i];
        for (size_t j = 1; j < candidates.size(); ++j) {
          const auto& other = candidates[j].decisions[i];
          if (candidates[0].score - candidates[j].score <= 2 &&
              (best.canonical != other.canonical || best.pos != other.pos)) {
            result->decisions[i] = preserve(splitText.segments[i].word, "ambiguous_analysis");
            break;
          }
        }
      }
    }
    result->segments = std::move(splitText.segments);
    *out = result.release();
    return KO_OK;
  } catch (const Failure& e) {
    errorText(error, errorSize, e.what());
    return e.status;
  } catch (const std::bad_alloc&) {
    errorText(error, errorSize, "Allocation failed");
    return KO_MEMORY;
  } catch (...) {
    errorText(error, errorSize, "Native analysis failed");
    return KO_ENGINE;
  }
}
size_t KoResult_Count(const KoResult* result) {
  return result ? result->segments.size() : 0;
}
KoStatus KoResult_Token(const KoResult* result, size_t index, KoToken* out) {
  if (!result || !out || index >= result->segments.size()) return KO_INVALID;
  const auto& s = result->segments[index];
  const auto& d = result->decisions[index];
  *out = {s.surface.c_str(),
          s.word.c_str(),
          d.canonical.c_str(),
          d.pos.c_str(),
          d.rule.c_str(),
          s.byteStart,
          s.byteEnd,
          static_cast<size_t>(s.scalarStart),
          static_cast<size_t>(s.scalarEnd)};
  return KO_OK;
}
void KoResult_Free(KoResult* result) {
  delete result;
}
