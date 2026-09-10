# SPDX-License-Identifier: BSD-3-Clause
# See COPYING for the imported Korean prototype license.
"""Compare a real native CLI against pinned Python Kiwi; no mock/fallback path.

Usage: PINNED_PYTHON test_differential.py --snowball-source SNOWBALL --output report.json -- CLI MODEL LOCK
The CLI may be prefixed by `docker exec -i CONTAINER`.
"""
import argparse
import ast
import json
from pathlib import Path
import subprocess
import sys
import unicodedata



def run(command, texts, policy="case_only_v1", dictionary=None):
    args = [*command, policy]
    if dictionary is not None:
        args.append(json.dumps(dictionary, ensure_ascii=False))
    result = subprocess.run(args, input="".join(json.dumps(t, ensure_ascii=False) + "\n" for t in texts),
                            text=True, capture_output=True, timeout=180, check=True)
    values = [json.loads(line) for line in result.stdout.splitlines()]
    if len(values) != len(texts):
        raise AssertionError((len(values), len(texts), result.stderr))
    return values


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--snowball-source", type=Path, required=True,
                        help="Checkout of nethippo/snowball with the pinned Python reference")
    parser.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    root = args.snowball_source.resolve()
    if not (root / "examples/korean/korean_analyzer.py").is_file():
        parser.error("--snowball-source must contain examples/korean/korean_analyzer.py")
    sys.path.insert(0, str(root / "examples/korean"))
    from korean_analyzer import KoreanAnalyzer
    command = args.command[1:] if args.command[:1] == ["--"] else args.command
    source = ast.parse((root / "tests/korean/test_kiwi.py").read_text())
    golden = next(ast.literal_eval(n.value) for n in ast.walk(source)
                  if isinstance(n, ast.Assign) and any(isinstance(t, ast.Name) and t.id == "cases"
                                                      for t in n.targets))
    words = (root / "tests/korean/data/korean/voc.txt").read_text().splitlines()
    edges = ["", " \t\n，/!", "쀍쀍이가 좋았다. Redis 123 😀 ㅎㅏㄴ", "😀 학생이 책을 읽었다.",
             "𠀀 Redis 한국어를 공부했다.", "e\u0301 학생이", "학생이|책을+읽었다.",
             "\u2003학생이\u001c책을\t읽었다.", "먹는다 먹어요 예뻤다", "나는 책을 읽었다."]
    texts = [text for text, _ in golden] + words + edges
    texts += [unicodedata.normalize("NFD", text) for text, _ in golden]
    analyzer = KoreanAnalyzer()
    actual = run(command, texts)
    differences = []
    for text, native in zip(texts, actual):
        reference = analyzer.analyze(text)
        # Native uses ICU Unicode 15.1 and its own profile, never the Python fingerprint.
        expected = [{k: t[k] for k in ("canonical", "surface", "normalized", "pos", "rule",
                                      "start_byte", "end_byte", "normalized_start", "normalized_end")}
                    for t in reference["tokens"]]
        if native.get("tokens") != expected:
            differences.append({"text": text, "expected": expected, "actual": native})
    golden_failures = []
    for (text, expected), native in zip(golden, actual):
        returned = [t["canonical"] for t in native["tokens"]]
        if returned != expected:
            golden_failures.append({"text": text, "expected": expected, "actual": returned})
    v2_cases = [
        ("학교에서 책만 읽었다.", ["학교", "책", "읽다"]),
        ("학교에서는 책을 읽었다.", ["학교", "책", "읽다"]),
        ("학생의 책을 읽었다.", ["학생", "책", "읽다"]),
        ("학생도 사과를 먹었다.", ["학생", "사과", "먹다"]),
        ("길을 걸었다. 전화를 걸었다.", ["길", "걷다", "전화", "걸다"]),
        ("소리를 들었다. 짐을 들었다.", ["소리", "듣다", "짐", "들다"]),
        ("고양이 국가 사과 마을", ["고양이", "국가", "사과", "마을"]),
        ("쀍쀍이가 좋았다.", ["쀍쀍이가", "좋다"]),
        ("빨리 매우 조용히 함께", ["빨리", "매우", "조용히", "함께"]),
    ]
    v2 = run(command, [t for t, _ in v2_cases], "search_particles_v2")
    v2_failures = []
    for (text, expected), native in zip(v2_cases, v2):
        returned = [t["canonical"] for t in native["tokens"]]
        if returned != expected:
            v2_failures.append({"text": text, "expected": expected, "actual": returned})
    dictionary = run(command, ["쀍쀍이가 좋았다."], dictionary=[{"word": "쀍쀍이", "tag": "NNP"}])[0]
    dictionary_ok = dictionary["tokens"][0]["canonical"] == "쀍쀍이"
    profiles_ok = len({actual[0]["profile"], v2[0]["profile"], dictionary["profile"]}) == 3
    nul = run(command, ["학생이\u0000책을 읽었다."])[0]
    nul_ok = nul.get("status") == 1
    report = {"v1_cases": len(texts), "v1_differences": differences,
              "golden_cases": len(golden), "golden_failures": golden_failures,
              "v2_cases": len(v2_cases), "v2_failures": v2_failures,
              "dictionary_pass": dictionary_ok, "distinct_profiles_pass": profiles_ok,
              "embedded_nul_rejection_pass": nul_ok, "python_profile": analyzer.analysis_version,
              "native_v1_profile": actual[0]["profile"], "native_v2_profile": v2[0]["profile"],
              "v2_examples": [{"text": t, "tokens": a["tokens"]} for (t, _), a in zip(v2_cases, v2)]}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n")
    passed = not (differences or golden_failures or v2_failures) and dictionary_ok and profiles_ok and nul_ok
    print(json.dumps({"passed": passed, "v1_cases": len(texts), "v1_differences": len(differences),
                      "v2_failures": len(v2_failures), "report": str(args.output)}))
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
