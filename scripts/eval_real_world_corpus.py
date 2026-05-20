#!/usr/bin/env python3

import json
import re
import statistics
import subprocess
import time
from collections import defaultdict
from pathlib import Path


ROOT = Path(__file__).resolve().parent.parent
MANIFEST_PATH = ROOT / "corpus" / "real_world" / "manifest.json"
OUTPUT_DIR = ROOT / "output" / "eval"
SUMMARY_JSON = OUTPUT_DIR / "real_world_summary.json"
SMART_DIFF = ROOT / "build" / "smart-diff"


PROFILE_RE = re.compile(r"^\s*profile:\s*(?P<profile>\S+)\s*$", re.MULTILINE)
FLOAT_RE_TEMPLATE = r"^\s*{label}:\s*(?P<value>[0-9]+\.[0-9]+)\s*$"
BOOL_RE_TEMPLATE = r"^\s*{label}:\s*(?P<value>true|false)\s*$"


def parse_float(label: str, text: str) -> float:
    pattern = re.compile(FLOAT_RE_TEMPLATE.format(label=re.escape(label)), re.MULTILINE)
    match = pattern.search(text)
    if not match:
        raise ValueError(f"missing field {label!r}")
    return float(match.group("value"))


def parse_bool_any(label: str, text: str) -> bool:
    pattern = re.compile(BOOL_RE_TEMPLATE.format(label=re.escape(label)), re.MULTILINE)
    matches = pattern.findall(text)
    if not matches:
        raise ValueError(f"missing field {label!r}")
    return any(value == "true" for value in matches)


def parse_profile(stderr_text: str) -> dict:
    profile_match = PROFILE_RE.search(stderr_text)
    if profile_match is None:
        raise ValueError("failed to parse profile")
    return {
        "profile": profile_match.group("profile"),
        "binary_score": parse_float("binary_score", stderr_text),
        "structured_score": parse_float("structured_score", stderr_text),
        "generated_score": parse_float("generated_score", stderr_text),
        "confidence": parse_float("confidence", stderr_text),
        "used_second_order": parse_bool_any("second_order_active", stderr_text),
    }


def run_command_once(args: list[str], allow_diff_exit: bool = False) -> tuple[subprocess.CompletedProcess[str], float]:
    start = time.perf_counter()
    result = subprocess.run(args, capture_output=True, text=True, encoding="utf-8", errors="replace")
    elapsed_ms = (time.perf_counter() - start) * 1000.0
    if allow_diff_exit:
        if result.returncode not in (0, 1):
            raise RuntimeError(f"command failed: {' '.join(args)}\n{result.stderr}")
    elif result.returncode != 0:
        raise RuntimeError(f"command failed: {' '.join(args)}\n{result.stderr}")
    return result, elapsed_ms


def run_command(args: list[str], allow_diff_exit: bool = False, repeats: int = 3) -> tuple[subprocess.CompletedProcess[str], float]:
    last_result: subprocess.CompletedProcess[str] | None = None
    timings: list[float] = []
    for _ in range(repeats):
        last_result, elapsed_ms = run_command_once(args, allow_diff_exit=allow_diff_exit)
        timings.append(elapsed_ms)
    assert last_result is not None
    return last_result, round(statistics.median(timings), 3)


def count_hunks(diff_text: str) -> int:
    return sum(1 for line in diff_text.splitlines() if line.startswith("@@"))


def count_changed_lines(diff_text: str) -> int:
    total = 0
    for line in diff_text.splitlines():
        if line.startswith("+++") or line.startswith("---"):
            continue
        if line.startswith("+") or line.startswith("-"):
            total += 1
    return total


def average(values: list[float]) -> float:
    return round(sum(values) / len(values), 3) if values else 0.0


def load_manifest() -> dict:
    if not MANIFEST_PATH.exists():
        subprocess.run(["python3", "scripts/generate_real_world_corpus.py"], cwd=ROOT, check=True)
    return json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))


def evaluate_case(case: dict) -> dict:
    before = MANIFEST_PATH.parent / case["before"]
    after = MANIFEST_PATH.parent / case["after"]

    analyze_result, analyze_ms = run_command(
        [str(SMART_DIFF), "--analyze-only", "--explain", str(before), str(after)]
    )
    parsed = parse_profile(analyze_result.stderr)

    smart_diff_result, smart_diff_ms = run_command(
        [str(SMART_DIFF), str(before), str(after)],
        allow_diff_exit=True,
    )
    baseline_result, baseline_ms = run_command(
        ["git", "diff", "--no-index", "--diff-algorithm=myers", "--", str(before), str(after)],
        allow_diff_exit=True,
    )

    return {
        "id": case["id"],
        "repo": case["repo"],
        "path": case["path"],
        "profile": parsed["profile"],
        "confidence": parsed["confidence"],
        "binary_score": parsed["binary_score"],
        "structured_score": parsed["structured_score"],
        "generated_score": parsed["generated_score"],
        "used_second_order": parsed["used_second_order"],
        "analyze_only_ms": round(analyze_ms, 3),
        "smart_diff_ms": round(smart_diff_ms, 3),
        "baseline_myers_ms": round(baseline_ms, 3),
        "smart_hunks": count_hunks(smart_diff_result.stdout),
        "baseline_hunks": count_hunks(baseline_result.stdout),
        "smart_changed_lines": count_changed_lines(smart_diff_result.stdout),
        "baseline_changed_lines": count_changed_lines(baseline_result.stdout),
        "before_size": case["before_size"],
        "after_size": case["after_size"],
        "commit": case["commit"],
        "parent": case["parent"],
        "repo_url": case["repo_url"],
    }


def build_summary(manifest: dict, case_results: list[dict]) -> dict:
    by_repo: dict[str, list[dict]] = defaultdict(list)
    by_profile: dict[str, list[dict]] = defaultdict(list)
    for result in case_results:
        by_repo[result["repo"]].append(result)
        by_profile[result["profile"]].append(result)

    repo_summary = {}
    for repo, results in sorted(by_repo.items()):
        repo_summary[repo] = {
            "count": len(results),
            "avg_analyze_only_ms": average([r["analyze_only_ms"] for r in results]),
            "avg_smart_diff_ms": average([r["smart_diff_ms"] for r in results]),
            "avg_baseline_myers_ms": average([r["baseline_myers_ms"] for r in results]),
            "first_order_count": sum(1 for r in results if not r["used_second_order"]),
            "second_order_count": sum(1 for r in results if r["used_second_order"]),
            "profile_distribution": {
                profile: sum(1 for r in results if r["profile"] == profile)
                for profile in sorted({r["profile"] for r in results})
            },
        }

    profile_summary = {}
    for profile, results in sorted(by_profile.items()):
        profile_summary[profile] = {
            "count": len(results),
            "avg_analyze_only_ms": average([r["analyze_only_ms"] for r in results]),
            "avg_smart_diff_ms": average([r["smart_diff_ms"] for r in results]),
            "avg_baseline_myers_ms": average([r["baseline_myers_ms"] for r in results]),
            "avg_confidence": average([r["confidence"] for r in results]),
        }

    return {
        "source_count": len(manifest["sources"]),
        "case_count": len(case_results),
        "avg_analyze_only_ms": average([r["analyze_only_ms"] for r in case_results]),
        "avg_smart_diff_ms": average([r["smart_diff_ms"] for r in case_results]),
        "avg_baseline_myers_ms": average([r["baseline_myers_ms"] for r in case_results]),
        "avg_confidence": average([r["confidence"] for r in case_results]),
        "first_order_count": sum(1 for r in case_results if not r["used_second_order"]),
        "second_order_count": sum(1 for r in case_results if r["used_second_order"]),
        "profile_distribution": {
            profile: sum(1 for r in case_results if r["profile"] == profile)
            for profile in sorted({r["profile"] for r in case_results})
        },
        "repos": repo_summary,
        "profiles": profile_summary,
        "sources": manifest["sources"],
        "cases": case_results,
    }


def main():
    manifest = load_manifest()
    OUTPUT_DIR.mkdir(parents=True, exist_ok=True)
    results = [evaluate_case(case) for case in manifest["cases"]]
    summary = build_summary(manifest, results)
    SUMMARY_JSON.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(f"Wrote {SUMMARY_JSON}")
    print(f"Evaluated {summary['case_count']} real-world pairs")


if __name__ == "__main__":
    main()
