#!/usr/bin/env python3

import json
import shutil
import subprocess
from pathlib import Path


ROOT = Path(__file__).resolve().parent.parent
SOURCES_PATH = ROOT / "scripts" / "real_world_sources.json"
CORPUS_ROOT = ROOT / "corpus" / "real_world"
REPOS_ROOT = CORPUS_ROOT / "repos"
CASES_ROOT = CORPUS_ROOT / "cases"
MANIFEST_PATH = CORPUS_ROOT / "manifest.json"

MAX_COMMITS_PER_REPO = 120


def run(args: list[str], cwd: Path | None = None, capture: bool = False) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        args,
        cwd=str(cwd) if cwd is not None else None,
        check=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        capture_output=capture,
    )


def reset_cases_root() -> None:
    if CASES_ROOT.exists():
        shutil.rmtree(CASES_ROOT)
    CASES_ROOT.mkdir(parents=True, exist_ok=True)
    REPOS_ROOT.mkdir(parents=True, exist_ok=True)


def load_sources() -> list[dict]:
    return json.loads(SOURCES_PATH.read_text(encoding="utf-8"))


def ensure_repo(source: dict) -> Path:
    repo_dir = REPOS_ROOT / source["name"]
    if repo_dir.exists():
        run(
            [
                "git",
                "-C",
                str(repo_dir),
                "fetch",
                "--depth",
                str(source["depth"]),
                "--filter=blob:none",
                "origin",
            ]
        )
    else:
        run(
            [
                "git",
                "clone",
                "--filter=blob:none",
                "--single-branch",
                "--no-checkout",
                "--depth",
                str(source["depth"]),
                source["url"],
                str(repo_dir),
            ]
        )
    return repo_dir


def list_commits(repo_dir: Path, scan_commits: int) -> list[str]:
    result = run(
        [
            "git",
            "-C",
            str(repo_dir),
            "log",
            "--format=%H",
            "--no-merges",
            "-n",
            str(min(scan_commits, MAX_COMMITS_PER_REPO)),
        ],
        capture=True,
    )
    return [line for line in result.stdout.splitlines() if line]


def parent_of(repo_dir: Path, commit: str) -> str | None:
    result = run(["git", "-C", str(repo_dir), "rev-list", "--parents", "-n", "1", commit], capture=True)
    parts = result.stdout.strip().split()
    if len(parts) < 2:
        return None
    return parts[1]


def list_modified_paths(repo_dir: Path, parent: str, commit: str) -> list[str]:
    result = run(
        [
            "git",
            "-C",
            str(repo_dir),
            "diff-tree",
            "--no-commit-id",
            "--name-status",
            "-r",
            parent,
            commit,
        ],
        capture=True,
    )
    paths: list[str] = []
    for line in result.stdout.splitlines():
        if not line:
            continue
        status, *rest = line.split("\t")
        if status != "M" or not rest:
            continue
        paths.append(rest[-1])
    return paths


def blob_size(repo_dir: Path, rev_path: str) -> int | None:
    result = subprocess.run(
        ["git", "-C", str(repo_dir), "cat-file", "-s", rev_path],
        text=True,
        encoding="utf-8",
        errors="replace",
        capture_output=True,
    )
    if result.returncode != 0:
        return None
    return int(result.stdout.strip())


def blob_bytes(repo_dir: Path, rev_path: str) -> bytes | None:
    result = subprocess.run(
        ["git", "-C", str(repo_dir), "show", rev_path],
        capture_output=True,
    )
    if result.returncode != 0:
        return None
    return result.stdout


def add_case(
    manifest: list[dict],
    *,
    case_id: str,
    source: dict,
    path: str,
    parent: str,
    commit: str,
    before_bytes: bytes,
    after_bytes: bytes,
) -> None:
    case_dir = CASES_ROOT / case_id
    case_dir.mkdir(parents=True, exist_ok=True)
    before_path = case_dir / "before.dat"
    after_path = case_dir / "after.dat"
    before_path.write_bytes(before_bytes)
    after_path.write_bytes(after_bytes)
    manifest.append(
        {
            "id": case_id,
            "repo": source["name"],
            "repo_url": source["url"],
            "path": path,
            "parent": parent,
            "commit": commit,
            "before": str(before_path.relative_to(CORPUS_ROOT)),
            "after": str(after_path.relative_to(CORPUS_ROOT)),
            "before_size": len(before_bytes),
            "after_size": len(after_bytes),
            "rationale": source["rationale"],
        }
    )


def collect_repo_cases(source: dict, manifest: list[dict]) -> int:
    repo_dir = ensure_repo(source)
    commits = list_commits(repo_dir, source["scan_commits"])
    selected_paths: set[str] = set()
    collected = 0

    for commit in commits:
        if collected >= source["target_pairs"]:
            break
        parent = parent_of(repo_dir, commit)
        if parent is None:
            continue

        for path in list_modified_paths(repo_dir, parent, commit):
            before_rev = f"{parent}:{path}"
            after_rev = f"{commit}:{path}"
            before_size = blob_size(repo_dir, before_rev)
            after_size = blob_size(repo_dir, after_rev)
            case_id = f"{source['name']}_{collected:03d}"

            if before_size is None or after_size is None:
                continue
            if max(before_size, after_size) > int(source["max_file_bytes"]):
                continue
            if path in selected_paths:
                continue

            before_bytes = blob_bytes(repo_dir, before_rev)
            after_bytes = blob_bytes(repo_dir, after_rev)
            if before_bytes is None or after_bytes is None:
                continue
            if before_bytes == after_bytes:
                continue

            add_case(
                manifest,
                case_id=case_id,
                source=source,
                path=path,
                parent=parent,
                commit=commit,
                before_bytes=before_bytes,
                after_bytes=after_bytes,
            )
            selected_paths.add(path)
            collected += 1

            if collected >= source["target_pairs"]:
                break

    return collected


def main():
    reset_cases_root()
    sources = load_sources()
    manifest_cases: list[dict] = []
    source_summaries: list[dict] = []

    for source in sources:
        collected = collect_repo_cases(source, manifest_cases)
        source_summaries.append(
            {
                "name": source["name"],
                "url": source["url"],
                "target_pairs": source["target_pairs"],
                "collected_pairs": collected,
                "depth": source["depth"],
                "scan_commits": source["scan_commits"],
                "max_file_bytes": source["max_file_bytes"],
                "rationale": source["rationale"],
            }
        )

    MANIFEST_PATH.parent.mkdir(parents=True, exist_ok=True)
    MANIFEST_PATH.write_text(
        json.dumps(
            {
                "sources": source_summaries,
                "case_count": len(manifest_cases),
                "cases": manifest_cases,
            },
            indent=2,
        )
        + "\n",
        encoding="utf-8",
    )

    print(f"Generated {len(manifest_cases)} real-world cases at {CORPUS_ROOT}")


if __name__ == "__main__":
    main()
