#!/usr/bin/env python3

import json
from pathlib import Path
import shutil


ROOT = Path(__file__).resolve().parent.parent
CORPUS_ROOT = ROOT / "corpus" / "generated"
CASES_ROOT = CORPUS_ROOT / "cases"
MANIFEST_PATH = CORPUS_ROOT / "manifest.json"


def reset_directory(path: Path) -> None:
    if path.exists():
        shutil.rmtree(path)
    path.mkdir(parents=True, exist_ok=True)


def write_text(path: Path, text: str) -> None:
    path.write_text(text, encoding="utf-8")


def write_binary(path: Path, data: bytes) -> None:
    path.write_bytes(data)


def split_for_index(index: int) -> str:
    bucket = index % 10
    if bucket < 6:
        return "train"
    if bucket < 8:
        return "validation"
    return "test"


def add_case(
    manifest: list[dict],
    *,
    case_id: str,
    profile_family: str,
    artifact_family: str,
    expected_profile: str,
    note: str,
    split: str,
    inspiration: list[str],
    traits: list[str],
) -> Path:
    case_dir = CASES_ROOT / case_id
    case_dir.mkdir(parents=True, exist_ok=True)
    manifest.append(
        {
            "id": case_id,
            "profile_family": profile_family,
            "artifact_family": artifact_family,
            "expected_profile": expected_profile,
            "split": split,
            "before": str((case_dir / "before.dat").relative_to(CORPUS_ROOT)),
            "after": str((case_dir / "after.dat").relative_to(CORPUS_ROOT)),
            "note": note,
            "inspiration": inspiration,
            "traits": traits,
        }
    )
    return case_dir


def cycle(items: list[str], index: int) -> str:
    return items[index % len(items)]


NARRATIVE_SUBJECTS = [
    "The report",
    "This chapter",
    "The discussion",
    "That section",
    "The reviewer",
    "A later note",
    "One paragraph",
    "The argument",
    "The method",
    "The draft",
    "The explanation",
    "The account",
]

NARRATIVE_VERBS = [
    "describes",
    "reframes",
    "clarifies",
    "summarises",
    "extends",
    "revisits",
    "compares",
    "qualifies",
    "recasts",
    "balances",
]

NARRATIVE_OBJECTS = [
    "the routing discipline",
    "the verification logic",
    "the design trade-off",
    "the practical constraint",
    "the evaluation method",
    "the review workflow",
    "the analysis budget",
    "the integration path",
    "the deployment concern",
    "the observed limitation",
]

NARRATIVE_DETAILS = [
    "with a direct explanation for a human reader",
    "without relying on named file formats",
    "while keeping the runtime budget visible",
    "so the result stays easy to audit later",
    "in language suitable for a formal report",
    "with enough detail to justify the choice",
    "while preserving a conservative baseline",
    "without turning the prose into machine records",
    "while acknowledging the edge case explicitly",
    "without overstating the evidence",
]

NARRATIVE_FOLLOW_UPS = [
    "the claim remains easy to review",
    "the limitation is stated before the conclusion",
    "the surrounding discussion still reads naturally",
    "the emphasis stays on the practical consequence",
    "the next sentence can narrow the point safely",
    "the argument remains compact and traceable",
]

NARRATIVE_ASIDES = [
    "a reviewer can follow the change directly",
    "the paragraph remains intentionally compact",
    "the prose is meant for direct inspection",
    "the wording stays close to report style",
    "the conclusion is deferred to the next sentence",
    "the caveat is visible without extra tooling",
]

NARRATIVE_CONDITIONS = [
    "the evidence is weak",
    "the change remains local",
    "the baseline still holds",
    "the wording becomes more precise",
    "the route must remain conservative",
    "the revision adds one more qualification",
]

NARRATIVE_QUOTES = [
    "\"A small change should stay legible\"",
    "\"The route must be earned by evidence\"",
    "\"A report is not a record stream\"",
    "\"Clarity matters more than novelty here\"",
]

TECHNICAL_SUBJECTS = [
    "The operator",
    "The maintainer",
    "The integrator",
    "The validation note",
    "The deployment memo",
    "The benchmark comment",
]

TECHNICAL_OBJECTS = [
    "the runtime envelope",
    "the safety margin",
    "the fallback behavior",
    "the evidence trace",
    "the cache boundary",
    "the interface contract",
]

TECHNICAL_DETAILS = [
    "after the bounded sample is observed",
    "before the expensive comparison begins",
    "once the routing confidence stabilises",
    "without introducing user configuration",
    "so the production path stays reproducible",
    "before the report claims any strong result",
]

REVIEW_PREFIXES = [
    "- Reviewer note",
    "- Change note",
    "- Validation note",
    "- Design note",
    "- Integration note",
    "- Follow-up note",
]

REVIEW_ACTIONS = [
    "keep the baseline conservative",
    "avoid mistaking structure for semantics",
    "separate routing from backend choice",
    "record the limit before optimising further",
    "treat the claim as provisional until measured",
    "surface the failure mode explicitly",
]

OUTLINE_HEADINGS = [
    "Context",
    "Observation",
    "Constraint",
    "Trade-off",
    "Decision",
    "Consequence",
]


def build_narrative_line(sample_index: int, paragraph: int, *, revised: bool) -> str:
    subject = cycle(NARRATIVE_SUBJECTS, paragraph + sample_index)
    verb = cycle(NARRATIVE_VERBS, paragraph * 3 + sample_index)
    obj = cycle(NARRATIVE_OBJECTS, paragraph * 5 + sample_index)
    detail = cycle(NARRATIVE_DETAILS, paragraph * 7 + sample_index)
    follow_up = cycle(NARRATIVE_FOLLOW_UPS, paragraph * 11 + sample_index)
    aside = cycle(NARRATIVE_ASIDES, paragraph * 13 + sample_index)
    condition = cycle(NARRATIVE_CONDITIONS, paragraph * 17 + sample_index)
    quote = cycle(NARRATIVE_QUOTES, paragraph * 19 + sample_index)
    obj_prefix = "the revised " if revised and paragraph % 3 == 0 else "the "
    target = obj.replace("the ", obj_prefix, 1) if obj.startswith("the ") else obj

    pattern_index = (paragraph * 23 + sample_index) % 8
    if pattern_index == 0:
        return f"{subject} {verb} {target} {detail}.\n"
    if pattern_index == 1:
        return f"{subject} {verb} {target}: {follow_up}.\n"
    if pattern_index == 2:
        return f"{subject} {verb} {target}; {follow_up}.\n"
    if pattern_index == 3:
        return f"When {condition}, {subject} {verb} {target}.\n"
    if pattern_index == 4:
        return f"{subject} {verb} {target} ({aside}).\n"
    if pattern_index == 5:
        return f"{quote}; {subject} {verb} {target}.\n"
    if pattern_index == 6:
        return f"{subject} {verb} {target}, and {follow_up}.\n"
    return f"{subject} {verb} {target} - {follow_up}.\n"


def build_technical_line(sample_index: int, paragraph: int, *, revised: bool) -> str:
    subject = cycle(TECHNICAL_SUBJECTS, paragraph + sample_index)
    verb = cycle(NARRATIVE_VERBS, paragraph * 3 + sample_index)
    obj = cycle(TECHNICAL_OBJECTS, paragraph * 5 + sample_index)
    detail = cycle(TECHNICAL_DETAILS, paragraph * 7 + sample_index)
    qualifier = "revised " if revised and paragraph % 2 == 0 else ""
    pattern_index = (paragraph * 29 + sample_index) % 6
    if pattern_index == 0:
        return f"{subject} {verb} the {qualifier}{obj} {detail}.\n"
    if pattern_index == 1:
        return f"{subject} {verb} the {qualifier}{obj}; the implication stays operational.\n"
    if pattern_index == 2:
        return f"If the sample grows, {subject} {verb} the {qualifier}{obj} {detail}.\n"
    if pattern_index == 3:
        return f"{subject} {verb} the {qualifier}{obj}: the report keeps the claim narrow.\n"
    if pattern_index == 4:
        return f"{subject} {verb} the {qualifier}{obj} (and the caveat remains visible).\n"
    return f"{subject} {verb} the {qualifier}{obj}, while the runtime budget stays explicit.\n"


def build_review_line(sample_index: int, paragraph: int, *, revised: bool) -> str:
    prefix = cycle(REVIEW_PREFIXES, paragraph + sample_index)
    action = cycle(REVIEW_ACTIONS, paragraph * 3 + sample_index)
    suffix = "before sign-off" if revised and paragraph % 2 == 0 else "during review"
    pattern_index = (paragraph * 31 + sample_index) % 4
    if pattern_index == 0:
        return f"{prefix}: {action} {suffix}.\n"
    if pattern_index == 1:
        return f"{prefix} - {action} {suffix}.\n"
    if pattern_index == 2:
        return f"{prefix}; {action} {suffix}.\n"
    return f"{prefix}, {action} {suffix}.\n"


def build_outline_line(sample_index: int, paragraph: int, *, revised: bool) -> str:
    heading = cycle(OUTLINE_HEADINGS, paragraph + sample_index)
    action = cycle(REVIEW_ACTIONS, paragraph * 5 + sample_index)
    qualifier = "revised " if revised and paragraph % 3 == 1 else ""
    pattern_index = (paragraph * 37 + sample_index) % 3
    if pattern_index == 0:
        return f"{heading}: {qualifier}{action} for the current chapter.\n"
    if pattern_index == 1:
        return f"* {heading} - {qualifier}{action} for the current chapter.\n"
    return f"{paragraph + 1}. {heading}: {qualifier}{action} for the current chapter.\n"


def build_c_source(index: int, revised: bool) -> str:
    offset = index + (1 if revised else 0)
    lines = [
        f"int compute_{index}(int value)",
        "{",
        f"    int limit = {offset + 3};",
    ]
    if revised:
        lines.extend(
            [
                "    if (value < limit) {",
                "        return value + limit;",
                "    }",
                "    return value - 1;",
            ]
        )
    else:
        lines.extend(
            [
                "    if (value < limit) {",
                "        return value + limit - 1;",
                "    }",
                "    return value;",
            ]
        )
    lines.append("}")
    return "\n".join(lines) + "\n"


def build_js_source(index: int, revised: bool) -> str:
    mode = "new" if revised else "old"
    items = "[1, 2, 3, 4]" if revised else "[1, 2, 3]"
    body = [
        "function render() {",
        f"  const state = {{ mode: '{mode}-{index}', items: {items} }};",
        "  const total = state.items.reduce((sum, item) => sum + item, 0);",
    ]
    if revised:
        body.append("  return `${state.mode}:${total}`;")
    else:
        body.append("  return state.mode + ':' + total;")
    body.append("}")
    return "\n".join(body) + "\n"


def build_python_source(index: int, revised: bool) -> str:
    lines = [
        f"def compute_{index}(value):",
        f"    limit = {index + 2}",
    ]
    if revised:
        lines.extend(
            [
                "    if value < limit:",
                "        return value + limit",
                "    return value - 1",
            ]
        )
    else:
        lines.extend(
            [
                "    if value < limit:",
                "        return value + limit - 1",
                "    return value",
            ]
        )
    return "\n".join(lines) + "\n"


def build_shell_source(index: int, revised: bool) -> str:
    target = "staging" if revised else "baseline"
    lines = [
        "#!/bin/sh",
        f"mode=\"{target}-{index}\"",
        "count=0",
        "while [ \"$count\" -lt 3 ]; do",
        "    count=$((count + 1))",
        "done",
    ]
    if revised:
        lines.append("printf '%s:%s\\n' \"$mode\" \"$count\"")
    else:
        lines.append("echo \"$mode:$count\"")
    return "\n".join(lines) + "\n"


def build_mapping_doc(index: int, revised: bool) -> str:
    mode = "hybrid" if revised else "baseline"
    threshold = 0.35 + index * 0.01 if revised else 0.40 + index * 0.01
    return (
        "{\n"
        f"  key: {mode}-{index},\n"
        f"  threshold: {threshold:.2f},\n"
        "  status: active,\n"
        "  retries: 2\n"
        "}\n"
    )


def build_assignment_doc(index: int, revised: bool) -> str:
    mode = "hybrid" if revised else "baseline"
    threshold = 0.35 + index * 0.01 if revised else 0.40 + index * 0.01
    timeout = 25 + index if revised else 20 + index
    return (
        f"mode={mode}-{index}\n"
        f"threshold={threshold:.2f}\n"
        f"timeout={timeout}\n"
        "status=active\n"
    )


def build_markup_doc(index: int, revised: bool) -> str:
    mode = "hybrid" if revised else "baseline"
    threshold = 0.35 + index * 0.01 if revised else 0.40 + index * 0.01
    return (
        "<config>\n"
        f"  <mode>{mode}-{index}</mode>\n"
        f"  <threshold>{threshold:.2f}</threshold>\n"
        "  <status>active</status>\n"
        "</config>\n"
    )


def build_tabular_doc(index: int, revised: bool) -> str:
    mode = "hybrid" if revised else "baseline"
    first = 0.35 + index * 0.01 if revised else 0.40 + index * 0.01
    second = 0.36 + index * 0.01 if revised else 0.41 + index * 0.01
    return (
        "id|mode|threshold|status\n"
        f"{index}|{mode}|{first:.2f}|active\n"
        f"{index + 1}|{mode}|{second:.2f}|active\n"
    )


def build_nested_doc(index: int, revised: bool) -> str:
    mode = "hybrid" if revised else "baseline"
    return (
        "[\n"
        "  {\n"
        f"    group: {mode}-{index},\n"
        "    items: [\n"
        "      { key: alpha, weight: 1 },\n"
        f"      {{ key: beta, weight: {3 if revised else 2} }}\n"
        "    ]\n"
        "  }\n"
        "]\n"
    )


def build_minified_js(index: int, revised: bool) -> str:
    mode = "new" if revised else "old"
    items = f"{index},{index + 1},{index + 2},{index + 3}" if revised else f"{index},{index + 1},{index + 2}"
    return (
        "function render(){var state={mode:\""
        f"{mode}\",items:[{items}]"
        "};return state.items.map(function(x){return x*x;}).join(\",\");}\n"
    )


def build_minified_markup(index: int, revised: bool) -> str:
    mode = "hybrid" if revised else "baseline"
    edge = 12 if revised else 10
    return (
        f"<svg><g id=\"{mode}-{index}\"><path d=\"M0 0L{edge} {edge}\"/></g>"
        f"<text>{index + (1 if revised else 0)}</text></svg>\n"
    )


def build_repetitive_record(index: int, line: int, *, revised: bool) -> str:
    status = "new" if revised else "old"
    value = "111111" if revised else "000000"
    return f"tick={line};stream={index};status={status};value={value}\n"


def build_snapshot_line(index: int, line: int, *, revised: bool) -> str:
    mode = "revised" if revised else "baseline"
    state = "PASS" if line % 4 else "WARN"
    budget = 20 + (line % 5)
    median = 14 + (line % 7) + (1 if revised else 0)
    return (
        f"suite=api;case={index:02d}-{line:04d};mode={mode};status={state};"
        f"median_ms={median:03d};budget_ms={budget:03d}\n"
    )


def generate_text_family(
    manifest: list[dict],
    *,
    family_prefix: str,
    profile_family: str,
    artifact_family: str,
    expected_profile: str,
    note: str,
    inspiration: list[str],
    traits: list[str],
    start_index: int,
    count: int,
    builder,
) -> None:
    for index in range(count):
        case_dir = add_case(
            manifest,
            case_id=f"{family_prefix}_{index:02d}",
            profile_family=profile_family,
            artifact_family=artifact_family,
            expected_profile=expected_profile,
            note=note,
            split=split_for_index(start_index + index),
            inspiration=inspiration,
            traits=traits,
        )
        write_text(case_dir / "before.dat", builder(index, revised=False))
        write_text(case_dir / "after.dat", builder(index, revised=True))


def generate_line_family(
    manifest: list[dict],
    *,
    family_prefix: str,
    profile_family: str,
    artifact_family: str,
    expected_profile: str,
    note: str,
    inspiration: list[str],
    traits: list[str],
    start_index: int,
    count: int,
    line_count: int,
    builder,
) -> None:
    for index in range(count):
        case_dir = add_case(
            manifest,
            case_id=f"{family_prefix}_{index:02d}",
            profile_family=profile_family,
            artifact_family=artifact_family,
            expected_profile=expected_profile,
            note=note,
            split=split_for_index(start_index + index),
            inspiration=inspiration,
            traits=traits,
        )
        before = "".join(builder(index, line, revised=False) for line in range(line_count))
        after = "".join(builder(index, line, revised=True) for line in range(line_count))
        write_text(case_dir / "before.dat", before)
        write_text(case_dir / "after.dat", after)


def generate_binary_family(
    manifest: list[dict],
    *,
    family_prefix: str,
    artifact_family: str,
    expected_profile: str,
    note: str,
    inspiration: list[str],
    traits: list[str],
    start_index: int,
    count: int,
    size_mode: str,
) -> None:
    for index in range(count):
        case_dir = add_case(
            manifest,
            case_id=f"{family_prefix}_{index:02d}",
            profile_family="binary_blob",
            artifact_family=artifact_family,
            expected_profile=expected_profile,
            note=note,
            split=split_for_index(start_index + index),
            inspiration=inspiration,
            traits=traits,
        )

        if size_mode == "large":
            before = bytearray(262144)
            after = bytearray(262144)
            before[0] = 0
            after[0] = 0
            before[1] = index
            after[1] = index
            before[-2] = 11
            before[-1] = 12
            after[-2] = 19
            after[-1] = 20
            write_binary(case_dir / "before.dat", bytes(before))
            write_binary(case_dir / "after.dat", bytes(after))
        elif size_mode == "medium":
            before = bytearray(8192)
            after = bytearray(8192)
            before[0] = 0
            after[0] = 0
            for position in range(16, len(before), 32):
                before[position] = (position + index) & 0xff
                after[position] = (position + index) & 0xff
                before[position + 1] = 0x10
                after[position + 1] = 0x20
                before[position + 2] = 0x30
                after[position + 2] = 0x31
            write_binary(case_dir / "before.dat", bytes(before))
            write_binary(case_dir / "after.dat", bytes(after))
        else:
            before = bytes([0, index, 2, 3, 4, 5, 6, 7])
            after = bytes([0, index, 9, 3, 4, 5, 6, 8])
            write_binary(case_dir / "before.dat", before)
            write_binary(case_dir / "after.dat", after)


def build_prose_case(index: int, revised: bool) -> str:
    return "".join(build_narrative_line(index, paragraph, revised=revised) for paragraph in range(4))


def build_technical_case(index: int, revised: bool) -> str:
    return "".join(build_technical_line(index, paragraph, revised=revised) for paragraph in range(4))


def build_review_case(index: int, revised: bool) -> str:
    return "".join(build_review_line(index, paragraph, revised=revised) for paragraph in range(6))


def build_outline_case(index: int, revised: bool) -> str:
    return "".join(build_outline_line(index, paragraph, revised=revised) for paragraph in range(5))


def build_separator_noise_case(index: int, revised: bool) -> str:
    topic = "revised routing discipline" if revised else "routing discipline"
    return (
        f"This note, for sample {index}, mentions commas, pauses, clauses, and context, but it is still prose about the {topic}.\n"
        "Another sentence follows here, with a pause, a qualifier, and a conclusion, but not a regular data layout.\n"
        "The review should still read the change as narrative text rather than as rows or records.\n"
    )


def build_symbol_noise_case(index: int, revised: bool) -> str:
    target = "z" if revised else "y"
    return (
        f"When x < {target} in note {index}, the sentence still explains a human argument rather than a machine record.\n"
        "The writer may add (clarifications), [side notes], or <examples>, yet the text remains explanatory prose.\n"
        "A conservative route is still appropriate for this kind of symbolic discussion.\n"
    )


def build_large_prose(index: int, revised: bool) -> str:
    return "".join(build_narrative_line(index, paragraph, revised=revised) for paragraph in range(1200))


def build_huge_prose(index: int, revised: bool) -> str:
    lines: list[str] = []
    for paragraph in range(9000):
        if paragraph % 5 == 0:
            lines.append(build_narrative_line(index, paragraph, revised=revised))
        elif paragraph % 5 == 1:
            lines.append(build_technical_line(index, paragraph, revised=revised))
        elif paragraph % 5 == 2:
            lines.append(build_review_line(index, paragraph, revised=revised))
        elif paragraph % 5 == 3:
            lines.append(build_outline_line(index, paragraph, revised=revised))
        else:
            lines.append(build_narrative_line(index + 3, paragraph, revised=revised))
    return "".join(lines)


def generate_manifest() -> list[dict]:
    manifest: list[dict] = []

    generate_text_family(
        manifest,
        family_prefix="prose",
        profile_family="plain_text",
        artifact_family="natural_language",
        expected_profile="text-delta",
        note="Ordinary narrative prose should remain on the plain text-delta profile.",
        inspiration=["plain text", "documentation", "essay"],
        traits=["human_authored", "multi_line", "varied_punctuation"],
        start_index=0,
        count=16,
        builder=build_prose_case,
    )
    generate_text_family(
        manifest,
        family_prefix="technical_prose",
        profile_family="plain_text",
        artifact_family="technical_narrative",
        expected_profile="text-delta",
        note="Technical narrative text should stay on the plain text-delta profile.",
        inspiration=["design notes", "methodology", "operations prose"],
        traits=["human_authored", "multi_line", "technical_language"],
        start_index=100,
        count=10,
        builder=build_technical_case,
    )
    generate_text_family(
        manifest,
        family_prefix="review_notes",
        profile_family="plain_text",
        artifact_family="review_notes",
        expected_profile="text-delta",
        note="Human review notes should remain on the plain text-delta profile.",
        inspiration=["code review", "change notes", "editorial comments"],
        traits=["human_authored", "list_like", "inconsistent_separators"],
        start_index=120,
        count=10,
        builder=build_review_case,
    )
    generate_text_family(
        manifest,
        family_prefix="source_c",
        profile_family="plain_text",
        artifact_family="source_code",
        expected_profile="text-delta",
        note="Readable block-structured source code should remain on the plain text-delta profile.",
        inspiration=["c", "c++", "systems code"],
        traits=["human_authored", "source_like", "balanced_brackets"],
        start_index=140,
        count=10,
        builder=build_c_source,
    )
    generate_text_family(
        manifest,
        family_prefix="source_js",
        profile_family="plain_text",
        artifact_family="source_code",
        expected_profile="text-delta",
        note="Readable scripting code should remain on the plain text-delta profile.",
        inspiration=["javascript", "typescript"],
        traits=["human_authored", "source_like", "balanced_brackets"],
        start_index=180,
        count=10,
        builder=build_js_source,
    )
    generate_text_family(
        manifest,
        family_prefix="source_py",
        profile_family="plain_text",
        artifact_family="source_code",
        expected_profile="text-delta",
        note="Readable indentation-based source code should remain on the plain text-delta profile.",
        inspiration=["python"],
        traits=["human_authored", "source_like", "indentation"],
        start_index=220,
        count=10,
        builder=build_python_source,
    )
    generate_text_family(
        manifest,
        family_prefix="source_sh",
        profile_family="plain_text",
        artifact_family="source_code",
        expected_profile="text-delta",
        note="Readable shell scripts should remain on the plain text-delta profile.",
        inspiration=["shell", "automation scripts"],
        traits=["human_authored", "source_like", "command_oriented"],
        start_index=260,
        count=10,
        builder=build_shell_source,
    )
    generate_text_family(
        manifest,
        family_prefix="mapping",
        profile_family="structured_text",
        artifact_family="mapping_text",
        expected_profile="text-structural",
        note="Balanced key-value mappings should route to the text-structural profile.",
        inspiration=["json", "yaml", "toml"],
        traits=["regular_separators", "balanced_brackets", "mapping_like"],
        start_index=300,
        count=12,
        builder=build_mapping_doc,
    )
    generate_text_family(
        manifest,
        family_prefix="assignment",
        profile_family="structured_text",
        artifact_family="assignment_text",
        expected_profile="text-structural",
        note="Regular assignment records should route to the text-structural profile.",
        inspiration=["ini", "properties", "env"],
        traits=["regular_separators", "record_like", "multi_line"],
        start_index=340,
        count=12,
        builder=build_assignment_doc,
    )
    generate_text_family(
        manifest,
        family_prefix="markup",
        profile_family="structured_text",
        artifact_family="markup_like",
        expected_profile="text-structural",
        note="Nested markup-like text should route to the text-structural profile.",
        inspiration=["xml", "html", "svg"],
        traits=["balanced_brackets", "nested_containers", "regular_tags"],
        start_index=380,
        count=12,
        builder=build_markup_doc,
    )
    generate_text_family(
        manifest,
        family_prefix="tabular",
        profile_family="structured_text",
        artifact_family="tabular_text",
        expected_profile="text-structural",
        note="Regular row-and-separator text should route to the text-structural profile.",
        inspiration=["csv", "tsv", "pipe-delimited"],
        traits=["regular_separators", "row_oriented", "repeated_columns"],
        start_index=420,
        count=12,
        builder=build_tabular_doc,
    )
    generate_text_family(
        manifest,
        family_prefix="nested",
        profile_family="structured_text",
        artifact_family="nested_text",
        expected_profile="text-structural",
        note="Nested container text should route to the text-structural profile.",
        inspiration=["nested config", "policy documents", "manifest blocks"],
        traits=["balanced_brackets", "nested_containers", "list_like"],
        start_index=460,
        count=12,
        builder=build_nested_doc,
    )
    generate_text_family(
        manifest,
        family_prefix="separator_noise",
        profile_family="plain_text",
        artifact_family="separator_noise",
        expected_profile="text-delta",
        note="Separator-heavy prose must not be mistaken for true structure.",
        inspiration=["comma prose", "inline notes"],
        traits=["human_authored", "separator_heavy", "irregular"],
        start_index=520,
        count=10,
        builder=build_separator_noise_case,
    )
    generate_text_family(
        manifest,
        family_prefix="symbol_noise",
        profile_family="plain_text",
        artifact_family="paired_symbol_noise",
        expected_profile="text-delta",
        note="Readable text with symbolic notation should still remain on the plain text-delta profile.",
        inspiration=["technical notes", "mathematical prose"],
        traits=["human_authored", "symbolic", "irregular"],
        start_index=560,
        count=10,
        builder=build_symbol_noise_case,
    )
    generate_text_family(
        manifest,
        family_prefix="outline_noise",
        profile_family="plain_text",
        artifact_family="outline_like_text",
        expected_profile="text-delta",
        note="Human outline text should remain on the plain text-delta profile when its structure is inconsistent.",
        inspiration=["meeting notes", "draft outlines", "checklists"],
        traits=["human_authored", "outline_like", "inconsistent_structure"],
        start_index=600,
        count=10,
        builder=build_outline_case,
    )
    generate_text_family(
        manifest,
        family_prefix="minified_js",
        profile_family="generated_text",
        artifact_family="dense_single_line_text",
        expected_profile="text-generated",
        note="Dense single-line assets should route to the text-generated profile.",
        inspiration=["minified javascript", "bundled code"],
        traits=["machine_shaped", "single_line", "dense_symbols"],
        start_index=640,
        count=14,
        builder=build_minified_js,
    )
    generate_text_family(
        manifest,
        family_prefix="minified_markup",
        profile_family="generated_text",
        artifact_family="dense_single_line_text",
        expected_profile="text-generated",
        note="Single-line minified markup should route to the text-generated profile despite nested delimiters.",
        inspiration=["minified html", "minified svg"],
        traits=["machine_shaped", "single_line", "dense_symbols"],
        start_index=680,
        count=10,
        builder=build_minified_markup,
    )
    generate_line_family(
        manifest,
        family_prefix="repetitive",
        profile_family="generated_text",
        artifact_family="repetitive_machine_text",
        expected_profile="text-generated",
        note="Highly repetitive machine-generated records should route to the text-generated profile.",
        inspiration=["logs", "telemetry", "trace output"],
        traits=["machine_shaped", "repetitive_templates", "separator_regular"],
        start_index=720,
        count=14,
        line_count=80,
        builder=build_repetitive_record,
    )
    generate_line_family(
        manifest,
        family_prefix="snapshot",
        profile_family="generated_text",
        artifact_family="snapshot_records",
        expected_profile="text-generated",
        note="Template-dominated snapshot records should route to the text-generated profile even when they remain readable.",
        inspiration=["golden files", "benchmark snapshots", "test reports"],
        traits=["machine_shaped", "repetitive_templates", "human_readable"],
        start_index=760,
        count=12,
        line_count=120,
        builder=build_snapshot_line,
    )
    generate_binary_family(
        manifest,
        family_prefix="binary",
        artifact_family="binary_blob",
        expected_profile="binary",
        note="Small binary content should use the binary-safe profile.",
        inspiration=["images", "archives", "compiled objects"],
        traits=["binary", "small", "unsafe_for_text_diff"],
        start_index=800,
        count=12,
        size_mode="small",
    )
    generate_binary_family(
        manifest,
        family_prefix="binary_medium",
        artifact_family="binary_data_records",
        expected_profile="binary",
        note="Medium-size binary data should still use the binary-safe profile.",
        inspiration=["encoded records", "packed snapshots", "binary data blocks"],
        traits=["binary", "medium", "inspectable_binary_data"],
        start_index=820,
        count=8,
        size_mode="medium",
    )
    generate_text_family(
        manifest,
        family_prefix="large_prose",
        profile_family="plain_text",
        artifact_family="large_natural_language",
        expected_profile="text-delta",
        note="Large ordinary text should still remain on the plain text-delta profile.",
        inspiration=["large documentation", "reports"],
        traits=["human_authored", "large", "varied_punctuation"],
        start_index=840,
        count=4,
        builder=build_large_prose,
    )
    generate_line_family(
        manifest,
        family_prefix="large_machine",
        profile_family="generated_text",
        artifact_family="large_repetitive_machine_text",
        expected_profile="text-generated",
        note="Large repetitive machine text should route to the text-generated profile.",
        inspiration=["large logs", "telemetry dumps"],
        traits=["machine_shaped", "large", "repetitive_templates"],
        start_index=860,
        count=4,
        line_count=3000,
        builder=build_repetitive_record,
    )
    generate_binary_family(
        manifest,
        family_prefix="large_binary",
        artifact_family="large_binary_blob",
        expected_profile="binary",
        note="Large binary blobs should still be routed to the binary-safe profile.",
        inspiration=["disk images", "archives", "compiled artefacts"],
        traits=["binary", "large", "unsafe_for_text_diff"],
        start_index=880,
        count=4,
        size_mode="large",
    )
    generate_text_family(
        manifest,
        family_prefix="huge_prose",
        profile_family="plain_text",
        artifact_family="huge_natural_language",
        expected_profile="text-delta",
        note="Huge ordinary text should remain on the text-delta profile even when routing uses a bounded analysis budget.",
        inspiration=["very large reports", "human-written logs", "long narrative drafts"],
        traits=["human_authored", "huge", "varied_punctuation", "mixed_prose_shapes"],
        start_index=900,
        count=2,
        builder=build_huge_prose,
    )
    generate_line_family(
        manifest,
        family_prefix="huge_machine",
        profile_family="generated_text",
        artifact_family="huge_repetitive_machine_text",
        expected_profile="text-generated",
        note="Huge repetitive machine text should route correctly under the bounded routing budget.",
        inspiration=["massive telemetry", "streamed log feeds"],
        traits=["machine_shaped", "huge", "repetitive_templates"],
        start_index=920,
        count=2,
        line_count=12000,
        builder=build_repetitive_record,
    )

    return manifest


def main():
    reset_directory(CORPUS_ROOT)
    CASES_ROOT.mkdir(parents=True, exist_ok=True)

    manifest = generate_manifest()
    payload = {
        "format_version": 4,
        "description": (
            "Deterministic synthetic corpus for smart-diff. The synthetic layer is "
            "format-inspired but profile-family-generic: it models human-authored text, "
            "structure-shaped text, machine-shaped text, and binary artifacts without "
            "teaching the router named file formats."
        ),
        "case_count": len(manifest),
        "cases": manifest,
    }
    MANIFEST_PATH.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")
    print(f"Generated {len(manifest)} corpus cases at {CORPUS_ROOT}")


if __name__ == "__main__":
    main()
