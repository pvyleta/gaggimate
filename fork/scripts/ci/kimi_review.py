#!/usr/bin/env python3
"""The independent Kimi pull-request review (ADR 45).

    kimi_review.py prepare --pr N --head SHA --dir DIR  CI: gather the change and earlier threads
    kimi_review.py run --dir DIR --agent FILE           CI: run the read-only Kimi CLI reviewer
    kimi_review.py publish --pr N --dir DIR             CI: post the validated result as one review

The common review rules and rendering live in claude_review.py. Kimi has separate review markers, earlier-round
tracking and a required check, so neither AI reviewer can settle the other's findings.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import claude_review as cr

ROOT = Path(__file__).resolve().parents[3]
FOCUS = ROOT / ".github" / "kimi-review" / "rules.md"
REVIEW_MARK = "<!-- kimi-review head={head} -->"
REVIEW_MARK_RE = re.compile(r"<!-- kimi-review head=([0-9a-f]{40}) -->")
FINDING_MARK = "<!-- kimi-review-finding severity={severity} -->"
FINDING_MARK_RE = re.compile(r"<!-- kimi-review-finding severity=(\w+) -->")


def model() -> str:
    return os.environ.get("KIMI_MODEL_NAME", "k3.1-pro")


def validate_schema(value: object, schema: dict, where: str = "result") -> None:
    kind = schema.get("type")
    if kind == "object":
        if not isinstance(value, dict):
            raise ValueError(f"{where} is not an object")
        for name in schema.get("required", []):
            if name not in value:
                raise ValueError(f"{where} has no {name}")
        properties = schema.get("properties", {})
        if schema.get("additionalProperties") is False:
            unknown = set(value) - set(properties)
            if unknown:
                raise ValueError(f"{where} has unknown fields: {sorted(unknown)}")
        for name, item in value.items():
            if name in properties:
                validate_schema(item, properties[name], f"{where}.{name}")
    elif kind == "array":
        if not isinstance(value, list):
            raise ValueError(f"{where} is not an array")
        if len(value) > schema.get("maxItems", sys.maxsize):
            raise ValueError(f"{where} has too many entries")
        for i, item in enumerate(value):
            validate_schema(item, schema["items"], f"{where}[{i}]")
    elif kind == "string":
        if not isinstance(value, str):
            raise ValueError(f"{where} is not a string")
    elif kind == "integer":
        if not isinstance(value, int) or isinstance(value, bool):
            raise ValueError(f"{where} is not an integer")
    if "minimum" in schema and value < schema["minimum"]:
        raise ValueError(f"{where} is below its minimum")
    if "enum" in schema and value not in schema["enum"]:
        raise ValueError(f"{where} has an unknown value")


def check_result(value: object) -> dict:
    validate_schema(value, cr.ANSWER_SCHEMA)
    return value


def parse_answer(text: str) -> dict:
    raw = text.strip()
    fenced = re.fullmatch(r"```(?:json)?\s*\n(.*?)\n```", raw, flags=re.S)
    if fenced:
        raw = fenced.group(1)
    try:
        return check_result(json.loads(raw))
    except (json.JSONDecodeError, ValueError) as e:
        raise ValueError(f"Kimi's final answer is not a valid review: {e}") from e


def parse_stream(text: str) -> dict:
    final = None
    for line in text.splitlines():
        if not line.strip():
            continue
        try:
            event = json.loads(line)
        except json.JSONDecodeError as e:
            raise ValueError(f"Kimi emitted invalid stream-json: {e}") from e
        if event.get("role") == "assistant" and event.get("content") is not None and not event.get("tool_calls"):
            final = event["content"]
    if not isinstance(final, str):
        raise ValueError("Kimi emitted no final assistant answer")
    return parse_answer(final)


def cmd_prepare(args) -> int:
    repo = os.environ["GITHUB_REPOSITORY"]
    review_dir = Path(args.dir).resolve()
    review_dir.mkdir(parents=True, exist_ok=True)
    rules = cr.write_rules(review_dir, focus_path=FOCUS)

    pr = cr.gh_api(f"repos/{repo}/pulls/{args.pr}")
    head = pr["head"]["sha"]
    if head != args.head:
        print(f"::error::The pull request is now at {head[:7]}, not {args.head[:7]}: re-run its latest run instead.")
        return 1
    files = cr.gh_api(f"repos/{repo}/pulls/{args.pr}/files?per_page=100", paginate=True)
    kept = [f for f in files if not rules.is_excluded(f["filename"])]
    names = [f["filename"] for f in kept] + [f["previous_filename"] for f in kept if f.get("previous_filename")]
    strict = rules.strict_areas(names)
    (review_dir / "diff.patch").write_text("".join(cr.file_diff(f) for f in kept), encoding="utf-8")
    commentable = {f["filename"]: sorted(cr.commentable_lines(f.get("patch") or "")) for f in kept}

    threads = cr.fetch_threads(repo, args.pr)
    (review_dir / "threads.md").write_text(cr.render_threads(threads, FINDING_MARK_RE), encoding="utf-8")
    reviews = cr.gh_api(f"repos/{repo}/pulls/{args.pr}/reviews?per_page=100", paginate=True)
    last = cr.last_reviewed_head(reviews, REVIEW_MARK_RE)
    has_since = False
    if last and last != head:
        try:
            cmp = cr.gh_api(f"repos/{repo}/compare/{last}...{head}")
            since = [f for f in cmp.get("files", []) if not rules.is_excluded(f["filename"])]
            (review_dir / "since-last-review.patch").write_text(
                "".join(cr.file_diff(f) for f in since), encoding="utf-8"
            )
            has_since = True
        except RuntimeError as e:
            print(f"::warning::no diff since the last Kimi review: {e}")
    note = cr.round_note(last, head, has_since)

    (review_dir / "pr.md").write_text(
        f"# Pull request #{args.pr}: {pr['title']}\n\nBase: {pr['base']['ref']} at {pr['base']['sha'][:7]}. "
        f"Head: {pr['head']['ref']} at {head[:7]}. Files: {len(files)} ({len(files) - len(kept)} generated, "
        f"left out).\n\n## Description\n\n{pr.get('body') or '(none)'}\n",
        encoding="utf-8",
    )
    (review_dir / "answer-schema.json").write_text(json.dumps(cr.ANSWER_SCHEMA, indent=2), encoding="utf-8")
    d = review_dir.as_posix()
    task = cr.task_text(
        what=f"pull request #{args.pr} in {repo}, \"{pr['title']}\"",
        review_dir=review_dir,
        strict=strict,
        round_info=note,
        has_since=has_since,
        has_threads=bool(threads),
        result_instruction=(
            f"Read `{d}/focus.md` for your independent review emphasis and `{d}/answer-schema.json` for the exact "
            "answer shape. Return only one JSON object satisfying that schema, with no Markdown fence or other text."
        ),
    )
    (review_dir / "task.md").write_text(task, encoding="utf-8")
    meta = {
        "head": head,
        "model": model(),
        "checkout": str(Path.cwd().resolve()),
        "own": cr.own_findings(threads, FINDING_MARK_RE),
    }
    (review_dir / "meta.json").write_text(json.dumps(meta), encoding="utf-8")
    (review_dir / "commentable.json").write_text(json.dumps(commentable), encoding="utf-8")
    print(f"prepared: {len(kept)} files, STRICT: {', '.join(strict) or 'none'}, model {model()}, last review {last}")
    return 0


def cmd_run(args) -> int:
    review_dir = Path(args.dir).resolve()
    kimi = os.environ.get("KIMI") or shutil.which("kimi")
    if not kimi:
        print("::error::The kimi CLI is not installed.")
        return 1
    task = (review_dir / "task.md").resolve()
    meta = json.loads((review_dir / "meta.json").read_text(encoding="utf-8"))
    cmd = [
        kimi,
        "--agent-file",
        str(Path(args.agent).resolve()),
        "--add-dir",
        meta["checkout"],
        "--output-format",
        "stream-json",
        "-p",
        f"Read {task.as_posix()} and do what it says.",
    ]
    r = subprocess.run(cmd, cwd=review_dir, capture_output=True, text=True, encoding="utf-8")
    (review_dir / "stream.jsonl").write_text(r.stdout, encoding="utf-8")
    (review_dir / "stderr.log").write_text(r.stderr, encoding="utf-8")
    if r.returncode:
        print(r.stderr[-4000:], file=sys.stderr)
        return r.returncode
    try:
        result = parse_stream(r.stdout)
    except ValueError as e:
        print(f"::error::{e}")
        return 1
    (review_dir / "result.json").write_text(json.dumps(result), encoding="utf-8")
    print(f"Kimi returned {len(result['findings'])} findings and {len(result['still_open'])} still-open entries.")
    return 0


def cmd_publish(args) -> int:
    repo = os.environ["GITHUB_REPOSITORY"]
    review_dir = Path(args.dir)
    result = check_result(json.loads((review_dir / "result.json").read_text(encoding="utf-8")))
    meta = json.loads((review_dir / "meta.json").read_text(encoding="utf-8"))
    commentable = json.loads((review_dir / "commentable.json").read_text(encoding="utf-8"))

    pr = cr.gh_api(f"repos/{repo}/pulls/{args.pr}")
    if pr["state"] != "open" or pr["head"]["sha"] != meta["head"]:
        print("::error::The pull request moved on (new push or closed) during the review; the newer run reviews it.")
        return 1

    run_id = os.environ.get("GITHUB_RUN_ID", "<run id>")
    server = os.environ.get("GITHUB_SERVER_URL", "https://github.com")
    run_url = f"{server}/{repo}/actions/runs/{run_id}"
    footer = (
        f"<sub>`{meta['model']}` · {meta['head'][:7]} · [run]({run_url}) · review again without a push: "
        f"`gh run rerun {run_id} -R {repo}`</sub>"
    )
    common = {
        "head": meta["head"],
        "own": {int(k): v for k, v in meta["own"].items()},
        "repo": repo,
        "pr": args.pr,
        "footer": footer,
        "reviewer": "Kimi",
        "review_mark": REVIEW_MARK,
        "finding_mark": FINDING_MARK,
    }
    review = cr.build_review(result, commentable=commentable, **common)
    verdict = review["event"]
    # Claude alone changes the shared bot's approval state. Kimi blocks only through its own required check.
    review["event"] = "COMMENT"
    try:
        cr.gh_api(f"repos/{repo}/pulls/{args.pr}/reviews", method="POST", data=review)
    except RuntimeError as e:
        if not review["comments"]:
            raise
        print(f"::warning::posting with inline comments failed, retrying without them: {e}")
        review = cr.build_review(result, commentable={}, **common)
        review["event"] = "COMMENT"
        cr.gh_api(f"repos/{repo}/pulls/{args.pr}/reviews", method="POST", data=review)

    line = f"Kimi review: {verdict}, {len(result['findings'])} findings, {len(result['still_open'])} still open.\n"
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as f:
            f.write(line)
    print(line, end="")
    return 1 if verdict == "REQUEST_CHANGES" else 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("prepare", "publish"):
        p = sub.add_parser(name)
        p.add_argument("--pr", type=int, required=True)
        p.add_argument("--dir", required=True)
        if name == "prepare":
            p.add_argument("--head", required=True)
    p = sub.add_parser("run")
    p.add_argument("--dir", required=True)
    p.add_argument("--agent", required=True)
    args = ap.parse_args(argv)
    return {"prepare": cmd_prepare, "run": cmd_run, "publish": cmd_publish}[args.cmd](args)


if __name__ == "__main__":
    sys.exit(main())
