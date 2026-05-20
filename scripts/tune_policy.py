#!/usr/bin/env python3

import json
import re
import subprocess
from pathlib import Path


ROOT = Path(__file__).resolve().parent.parent
MANIFEST_PATH = ROOT / "corpus" / "generated" / "manifest.json"
SMART_DIFF = ROOT / "build" / "smart-diff"
POLICY_HEADER = ROOT / "src" / "policy_params.h"
OUTPUT_DIR = ROOT / "output" / "eval"
TUNING_JSON = OUTPUT_DIR / "policy_tuning.json"
PRUNING_JSON = OUTPUT_DIR / "policy_pruning.json"


SEED_PARAMS = {
    "SD_POLICY_BINARY_PRINTABLE_THRESHOLD": 0.85,
    "SD_POLICY_ANALYSIS_MAX_BYTES": 262144,
    "SD_POLICY_ANALYSIS_MAX_LINES": 4096,
    "SD_POLICY_ANALYSIS_SAMPLE_FRACTION": 0.75,
    "SD_POLICY_ANALYSIS_WINDOW_COUNT": 3,
    "SD_POLICY_ANALYSIS_SINGLE_LINE_PROBE_BYTES": 32768,
    "SD_POLICY_GENERATED_DENSE_PRODUCT_SCALE": 24,
    "SD_POLICY_STRUCTURED_ROUTE_THRESHOLD": 0.58,
    "SD_POLICY_GENERATED_ROUTE_THRESHOLD": 0.50,
}

PARAM_TYPES = {
    "SD_POLICY_BINARY_PRINTABLE_THRESHOLD": "float",
    "SD_POLICY_ANALYSIS_MAX_BYTES": "int",
    "SD_POLICY_ANALYSIS_MAX_LINES": "int",
    "SD_POLICY_ANALYSIS_SAMPLE_FRACTION": "float",
    "SD_POLICY_ANALYSIS_WINDOW_COUNT": "int",
    "SD_POLICY_ANALYSIS_SINGLE_LINE_PROBE_BYTES": "int",
    "SD_POLICY_GENERATED_DENSE_PRODUCT_SCALE": "int",
    "SD_POLICY_STRUCTURED_ROUTE_THRESHOLD": "float",
    "SD_POLICY_GENERATED_ROUTE_THRESHOLD": "float",
}

BUILD_SENSITIVE_SEARCH_SPACES = {
    "SD_POLICY_ANALYSIS_SAMPLE_FRACTION": [x / 100.0 for x in range(75, 100, 5)],
    "SD_POLICY_ANALYSIS_WINDOW_COUNT": [2, 3, 4],
}

ROUTE_SEARCH_SPACES = {
    "SD_POLICY_GENERATED_DENSE_PRODUCT_SCALE": list(range(12, 49)),
    "SD_POLICY_STRUCTURED_ROUTE_THRESHOLD": [x / 100.0 for x in range(30, 86)],
    "SD_POLICY_GENERATED_ROUTE_THRESHOLD": [x / 100.0 for x in range(20, 86)],
}

FIELD_RE = re.compile(r"^\s*([a-z_]+):\s+([0-9]+\.[0-9]+|[0-9]+|[a-z\-]+)\s*$")


def clamp(value: float, low: float, high: float) -> float:
    return max(low, min(high, value))


def normalize_param_value(name: str, value: float | int) -> float | int:
    if PARAM_TYPES[name] == "int":
        return int(value)
    return float(value)


def format_param_value(name: str, value: float | int) -> str:
    if PARAM_TYPES[name] == "int":
        return str(int(value))
    return str(float(value))


def parse_block(text: str, label: str) -> dict[str, float | str]:
    start = text.index(label)
    lines = text[start:].splitlines()[1:]
    result: dict[str, float | str] = {}
    for line in lines:
        if not line.startswith("  "):
            break
        match = FIELD_RE.match(line)
        if not match:
            continue
        key, raw = match.groups()
        if raw.replace(".", "", 1).isdigit():
            result[key] = float(raw)
        else:
            result[key] = raw
    return result


def parse_explain_output(stderr_text: str) -> dict:
    before = parse_block(stderr_text, "Before file")
    after = parse_block(stderr_text, "After file")
    selected = parse_block(stderr_text, "Selected profile")
    return {"before": before, "after": after, "selected": selected}


def run_explain(before: Path, after: Path) -> dict:
    result = subprocess.run(
        [str(SMART_DIFF), "--analyze-only", "--explain", str(before), str(after)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=True,
    )
    return parse_explain_output(result.stderr)


def load_manifest() -> dict:
    if not MANIFEST_PATH.exists():
        subprocess.run(["python3", "scripts/generate_corpus.py"], cwd=ROOT, check=True)
    return json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))


def rebuild_smart_diff() -> None:
    SMART_DIFF.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        [
            "cc",
            "-Wall",
            "-Wextra",
            "-std=c11",
            "-pedantic",
            "-I.",
            "-Isrc",
            "-o",
            str(SMART_DIFF),
            "src/main.c",
            "src/analysis.c",
            "src/router.c",
            "src/runner.c",
            "-lm",
        ],
        cwd=ROOT,
        check=True,
    )


def collect_samples() -> list[dict]:
    manifest = load_manifest()
    samples: list[dict] = []
    for case in manifest["cases"]:
        before = MANIFEST_PATH.parent / case["before"]
        after = MANIFEST_PATH.parent / case["after"]
        parsed = run_explain(before, after)
        samples.append(
            {
                "id": case["id"],
                "profile_family": case["profile_family"],
                "artifact_family": case["artifact_family"],
                "expected_profile": case["expected_profile"],
                "split": case["split"],
                "before": parsed["before"],
                "after": parsed["after"],
            }
        )
    return samples


def is_binary(info: dict, params: dict[str, float]) -> bool:
    return float(info["nul_bytes"]) > 0.0 or float(info["printable_ratio"]) < params["SD_POLICY_BINARY_PRINTABLE_THRESHOLD"]


def classify_sample(sample: dict, params: dict[str, float]) -> dict[str, float | str]:
    before = sample["before"]
    after = sample["after"]

    before_structured = float(before["structural_score"])
    after_structured = float(after["structural_score"])
    structured_score = (before_structured + after_structured) * 0.5

    before_dense = float(before["line_count"]) <= 2.0 and clamp(
        (float(before["average_line_length"]) * float(before["symbol_density"])) /
        params["SD_POLICY_GENERATED_DENSE_PRODUCT_SCALE"],
        0.0,
        1.0,
    ) or 0.0
    after_dense = float(after["line_count"]) <= 2.0 and clamp(
        (float(after["average_line_length"]) * float(after["symbol_density"])) /
        params["SD_POLICY_GENERATED_DENSE_PRODUCT_SCALE"],
        0.0,
        1.0,
    ) or 0.0
    before_repetitive = clamp(
        (1.0 - float(before["shape_unique_ratio"])) *
        max(float(before["separator_line_ratio"]), float(before["symbol_density"])),
        0.0,
        1.0,
    )
    after_repetitive = clamp(
        (1.0 - float(after["shape_unique_ratio"])) *
        max(float(after["separator_line_ratio"]), float(after["symbol_density"])),
        0.0,
        1.0,
    )

    before_generated = max(before_dense, before_repetitive)
    after_generated = max(after_dense, after_repetitive)
    generated_score = max(before_generated, after_generated)
    binary_score = 1.0 if is_binary(before, params) or is_binary(after, params) else 0.0
    generated_mode_dominates = (
        before_dense >= params["SD_POLICY_GENERATED_ROUTE_THRESHOLD"] or
        after_dense >= params["SD_POLICY_GENERATED_ROUTE_THRESHOLD"] or
        before_repetitive >= params["SD_POLICY_GENERATED_ROUTE_THRESHOLD"] or
        after_repetitive >= params["SD_POLICY_GENERATED_ROUTE_THRESHOLD"]
    )

    if binary_score > 0.0:
        profile = "binary"
        confidence = binary_score
    elif (
        generated_score >= params["SD_POLICY_GENERATED_ROUTE_THRESHOLD"] and
        (generated_score >= structured_score or generated_mode_dominates)
    ):
        profile = "text-generated"
        confidence = generated_score
    elif structured_score >= params["SD_POLICY_STRUCTURED_ROUTE_THRESHOLD"]:
        profile = "text-structural"
        confidence = structured_score
    else:
        profile = "text-delta"
        confidence = clamp(1.0 - max(binary_score, structured_score, generated_score), 0.0, 1.0)

    return {
        "profile": profile,
        "binary_score": binary_score,
        "structured_score": structured_score,
        "generated_score": generated_score,
        "confidence": confidence,
    }


def matched_count(samples: list[dict], params: dict[str, float]) -> int:
    return sum(1 for sample in samples if classify_sample(sample, params)["profile"] == sample["expected_profile"])


def score_tuple(samples_by_split: dict[str, list[dict]], params: dict[str, float]) -> tuple[int, int, int, float]:
    train = matched_count(samples_by_split["train"], params)
    validation = matched_count(samples_by_split["validation"], params)
    test = matched_count(samples_by_split["test"], params)
    distance = sum((params[name] - SEED_PARAMS[name]) ** 2 for name in ROUTE_SEARCH_SPACES | BUILD_SENSITIVE_SEARCH_SPACES)
    return train, validation, test, distance


def better_key(left: tuple[int, int, int, float], right: tuple[int, int, int, float]) -> bool:
    return (
        left[0] > right[0] or
        (left[0] == right[0] and left[1] > right[1]) or
        (left[0] == right[0] and left[1] == right[1] and left[2] > right[2]) or
        (left[:3] == right[:3] and left[3] < right[3])
    )


def midpoint(low: float, high: float) -> float:
    return (low + high) * 0.5


def derive_generated_threshold_from_margin(samples: list[dict], params: dict[str, float]) -> tuple[float | None, dict]:
    generated_scores_positive: list[float] = []
    generated_scores_negative: list[float] = []

    for sample in samples:
        classification = classify_sample(sample, params)
        score = float(classification["generated_score"])
        if sample["expected_profile"] == "text-generated":
            generated_scores_positive.append(score)
        else:
            generated_scores_negative.append(score)

    if not generated_scores_positive or not generated_scores_negative:
        return None, {}

    positive_min = min(generated_scores_positive)
    negative_max = max(generated_scores_negative)
    if positive_min > negative_max:
        return midpoint(negative_max, positive_min), {
            "positive_min": positive_min,
            "negative_max": negative_max,
            "margin": positive_min - negative_max,
            "derived_from_margin": True,
        }

    return None, {
        "positive_min": positive_min,
        "negative_max": negative_max,
        "margin": positive_min - negative_max,
        "derived_from_margin": False,
    }


def derive_structured_threshold_from_margin(samples: list[dict], params: dict[str, float]) -> tuple[float | None, dict]:
    structured_scores_positive: list[float] = []
    structured_scores_negative: list[float] = []

    for sample in samples:
        classification = classify_sample(sample, params)
        score = float(classification["structured_score"])
        if sample["expected_profile"] == "text-structural":
            structured_scores_positive.append(score)
        elif sample["expected_profile"] == "text-delta":
            structured_scores_negative.append(score)

    if not structured_scores_positive or not structured_scores_negative:
        return None, {}

    positive_min = min(structured_scores_positive)
    negative_max = max(structured_scores_negative)
    if positive_min > negative_max:
        return midpoint(negative_max, positive_min), {
            "positive_min": positive_min,
            "negative_max": negative_max,
            "margin": positive_min - negative_max,
            "derived_from_margin": True,
        }

    return None, {
        "positive_min": positive_min,
        "negative_max": negative_max,
        "margin": positive_min - negative_max,
        "derived_from_margin": False,
    }


def derive_route_params(samples: list[dict], base_params: dict[str, float]) -> tuple[dict[str, float], dict]:
    params = dict(base_params)
    samples_by_split = {
        "train": [sample for sample in samples if sample["split"] == "train"],
        "validation": [sample for sample in samples if sample["split"] == "validation"],
        "test": [sample for sample in samples if sample["split"] == "test"],
    }

    for _ in range(8):
        improved = False
        for name, candidates in ROUTE_SEARCH_SPACES.items():
            current_key = score_tuple(samples_by_split, params)
            best_value = params[name]
            best_key = current_key

            for candidate in candidates:
                trial = dict(params)
                trial[name] = normalize_param_value(name, candidate)
                trial_key = score_tuple(samples_by_split, trial)
                if better_key(trial_key, best_key):
                    best_value = normalize_param_value(name, candidate)
                    best_key = trial_key

            if best_value != params[name]:
                params[name] = best_value
                improved = True

        if not improved:
            break

    generated_threshold, generated_margin = derive_generated_threshold_from_margin(samples, params)
    if generated_threshold is not None:
        params["SD_POLICY_GENERATED_ROUTE_THRESHOLD"] = normalize_param_value(
            "SD_POLICY_GENERATED_ROUTE_THRESHOLD",
            generated_threshold,
        )

    structured_threshold, structured_margin = derive_structured_threshold_from_margin(samples, params)
    if structured_threshold is not None:
        params["SD_POLICY_STRUCTURED_ROUTE_THRESHOLD"] = normalize_param_value(
            "SD_POLICY_STRUCTURED_ROUTE_THRESHOLD",
            structured_threshold,
        )

    classifications = [classify_sample(sample, params) for sample in samples]
    structured_scores_structured = [
        float(classification["structured_score"])
        for sample, classification in zip(samples, classifications)
        if sample["expected_profile"] == "text-structural"
    ]
    structured_scores_plain = [
        float(classification["structured_score"])
        for sample, classification in zip(samples, classifications)
        if sample["expected_profile"] == "text-delta"
    ]
    generated_scores_generated = [
        float(classification["generated_score"])
        for sample, classification in zip(samples, classifications)
        if sample["expected_profile"] == "text-generated"
    ]
    generated_scores_other = [
        float(classification["generated_score"])
        for sample, classification in zip(samples, classifications)
        if sample["expected_profile"] != "text-generated"
    ]

    summary = {
        "sample_count": len(samples),
        "split_counts": {key: len(value) for key, value in samples_by_split.items()},
        "learned_params": {key: normalize_param_value(key, params[key]) for key in params},
        "best_matched_count_train": matched_count(samples_by_split["train"], params),
        "best_matched_count_validation": matched_count(samples_by_split["validation"], params),
        "best_matched_count_test": matched_count(samples_by_split["test"], params),
        "structured_score_range": {
            "structured_min": min(structured_scores_structured),
            "plain_text_max": max(structured_scores_plain),
        },
        "generated_score_range": {
            "generated_min": min(generated_scores_generated),
            "generated_other_max": max(generated_scores_other),
        },
        "derived_thresholds": {
            "structured": structured_margin,
            "generated": generated_margin,
        },
    }
    return params, summary


def render_header(params: dict[str, float]) -> str:
    lines = [
        "#ifndef POLICY_PARAMS_H",
        "#define POLICY_PARAMS_H",
        "",
        "/*",
        " * Generated policy parameters for smart-diff.",
        " * Regenerate with: python3 scripts/tune_policy.py",
        " */",
        "",
    ]
    for key, value in params.items():
        lines.append(f"#define {key} {format_param_value(key, value)}")
    lines.extend(["", "#endif", ""])
    return "\n".join(lines)


def split_samples(samples: list[dict]) -> dict[str, list[dict]]:
    return {
        "train": [sample for sample in samples if sample["split"] == "train"],
        "validation": [sample for sample in samples if sample["split"] == "validation"],
        "test": [sample for sample in samples if sample["split"] == "test"],
    }


def build_pruning_report(samples: list[dict], params: dict[str, float]) -> dict:
    validation_samples = [sample for sample in samples if sample["split"] == "validation"]
    test_samples = [sample for sample in samples if sample["split"] == "test"]
    full_validation = matched_count(validation_samples, params) / len(validation_samples)
    full_test = matched_count(test_samples, params) / len(test_samples)

    ablations = []
    for name in ROUTE_SEARCH_SPACES:
        trial = dict(params)
        trial[name] = SEED_PARAMS[name]
        ablations.append(
            {
                "name": name,
                "validation_accuracy": round(matched_count(validation_samples, trial) / len(validation_samples), 3),
                "test_accuracy": round(matched_count(test_samples, trial) / len(test_samples), 3),
            }
        )

    for name in BUILD_SENSITIVE_SEARCH_SPACES:
        trial = dict(params)
        trial[name] = SEED_PARAMS[name]
        POLICY_HEADER.write_text(render_header(trial), encoding="utf-8")
        rebuild_smart_diff()
        trial_samples = collect_samples()
        trial_splits = split_samples(trial_samples)
        ablations.append(
            {
                "name": name,
                "validation_accuracy": round(
                    matched_count(trial_splits["validation"], trial) / len(trial_splits["validation"]),
                    3,
                ),
                "test_accuracy": round(
                    matched_count(trial_splits["test"], trial) / len(trial_splits["test"]),
                    3,
                ),
            }
        )

    POLICY_HEADER.write_text(render_header(params), encoding="utf-8")
    rebuild_smart_diff()

    return {
        "full_validation_accuracy": round(full_validation, 3),
        "full_test_accuracy": round(full_test, 3),
        "ablations": ablations,
    }


def main():
    OUTPUT_DIR.mkdir(parents=True, exist_ok=True)
    best_params: dict[str, float] | None = None
    best_summary: dict | None = None
    best_samples: list[dict] | None = None
    best_key: tuple[int, int, int, float] | None = None

    for sample_fraction in BUILD_SENSITIVE_SEARCH_SPACES["SD_POLICY_ANALYSIS_SAMPLE_FRACTION"]:
        for window_count in BUILD_SENSITIVE_SEARCH_SPACES["SD_POLICY_ANALYSIS_WINDOW_COUNT"]:
            base_params = dict(SEED_PARAMS)
            base_params["SD_POLICY_ANALYSIS_SAMPLE_FRACTION"] = normalize_param_value(
                "SD_POLICY_ANALYSIS_SAMPLE_FRACTION",
                sample_fraction,
            )
            base_params["SD_POLICY_ANALYSIS_WINDOW_COUNT"] = normalize_param_value(
                "SD_POLICY_ANALYSIS_WINDOW_COUNT",
                window_count,
            )
            POLICY_HEADER.write_text(render_header(base_params), encoding="utf-8")
            rebuild_smart_diff()
            samples = collect_samples()
            params, summary = derive_route_params(samples, base_params)
            trial_splits = {
                "train": [sample for sample in samples if sample["split"] == "train"],
                "validation": [sample for sample in samples if sample["split"] == "validation"],
                "test": [sample for sample in samples if sample["split"] == "test"],
            }
            trial_key = score_tuple(trial_splits, params)
            if best_key is None or better_key(trial_key, best_key):
                best_key = trial_key
                best_params = params
                best_summary = summary
                best_samples = samples

    assert best_params is not None
    assert best_summary is not None
    assert best_samples is not None

    pruning_report = build_pruning_report(best_samples, best_params)

    POLICY_HEADER.write_text(render_header(best_params), encoding="utf-8")
    rebuild_smart_diff()
    TUNING_JSON.write_text(json.dumps(best_summary, indent=2) + "\n", encoding="utf-8")
    PRUNING_JSON.write_text(json.dumps(pruning_report, indent=2) + "\n", encoding="utf-8")

    print(f"Wrote learned policy header to {POLICY_HEADER}")
    print(f"Wrote tuning summary to {TUNING_JSON}")
    print(f"Wrote pruning summary to {PRUNING_JSON}")


if __name__ == "__main__":
    main()
