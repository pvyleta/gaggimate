"""Holds a pull request's check open while a CodeRabbit review of its head is running (ADR 52).

The ruleset waits for every conversation to be resolved, but CodeRabbit's findings only hold a merge if they exist when
the other checks pass. This check, required by the ruleset, passes at once when CodeRabbit is not reviewing: it never
started within START_GRACE_S, or its review limit refused the review. While CodeRabbit shows its review in progress, the
check waits until the review lands or the summary stops saying it is running, at most RUN_LIMIT_S.

Run in CI with GH_TOKEN, REPO, PR and HEAD_SHA set. It reads the pull request only.
"""

import json
import os
import sys
import time
import urllib.error
import urllib.request

BOT = "coderabbitai[bot]"
SUMMARY = "<!-- This is an auto-generated comment: summarize by coderabbit.ai -->"
RATE_LIMITED = "<!-- This is an auto-generated comment: rate limited by coderabbit.ai -->"
# Text of the summary while a review runs; seen on PRs 388 and 401 (2026-12-23).
RUNNING = ("Currently processing new changes", "review-in-progress")
START_GRACE_S = 150
RUN_LIMIT_S = 40 * 60
POLL_S = 20


def state(summary, reviewed_head, head):
    """One of "done", "running", "not_started" or "unknown" (nothing that decides it yet).

    summary is the body of CodeRabbit's summary comment, or None. reviewed_head says whether CodeRabbit has posted a
    review of the head commit. Every state of the summary names the commit it is about, so a summary that does not name
    the head is about an earlier push; no clock is compared, since CodeRabbit may start before this check does.
    """
    if reviewed_head:
        return "done"
    if summary is None:
        return "unknown"
    body = summary
    # The summary names the commit its review covers (seen on PR 388, 2026-12-23).
    if f'"coveredCommitId":"{head}"' in body or f'change_assessment_commit:"{head}"' in body:
        return "done"
    if head not in body:
        return "unknown"
    if any(marker in body for marker in RUNNING):
        return "running"
    if RATE_LIMITED in body:
        return "not_started"
    # The skip notice ("fewer than 10 stars") stays in the summary and comes before the trigger takes effect, so it
    # decides nothing.
    return "unknown"


def decide(current, elapsed, running_since):
    """True while the check should keep waiting.

    running_since is the elapsed time at which the review was first seen running, or None if it has not been. A review
    first seen after START_GRACE_S does not hold the merge (ADR 52).
    """
    if current in ("done", "not_started"):
        return False
    if current == "running":
        return running_since is not None and running_since < START_GRACE_S and elapsed < RUN_LIMIT_S
    # A review that was running and no longer is has ended, with or without findings.
    return running_since is None and elapsed < START_GRACE_S


def _get(path):
    request = urllib.request.Request(
        "https://api.github.com/" + path,
        headers={"Authorization": "Bearer " + os.environ["GH_TOKEN"], "Accept": "application/vnd.github+json"},
    )
    with urllib.request.urlopen(request, timeout=30) as response:
        return json.load(response)


def read(repo, pr, head):
    summary = None
    for page in range(1, 101):
        comments = _get(f"repos/{repo}/issues/{pr}/comments?per_page=100&page={page}")
        for c in comments:
            if c["user"]["login"] == BOT and SUMMARY in c["body"]:
                summary = c["body"]
        if len(comments) < 100:
            break
    reviewed = False
    for page in range(1, 101):
        reviews = _get(f"repos/{repo}/pulls/{pr}/reviews?per_page=100&page={page}")
        # A reply in a review thread is a review with an empty body on the current head (PR 402, 2026-12-23): only a
        # review with a body is CodeRabbit's review of the commit.
        reviewed = reviewed or any(
            r["user"]["login"] == BOT and r["commit_id"] == head and r["body"].strip() for r in reviews
        )
        if len(reviews) < 100:
            break
    return summary, reviewed


def main():
    repo, pr, head = os.environ["REPO"], os.environ["PR"], os.environ["HEAD_SHA"]
    start = time.time()
    # The clock decide() sees starts at the first successful read, so that failed calls early on cannot push a review
    # that was already running past the start grace. The job's own limit still counts from start.
    first_read = None
    running_since = None
    current = "unknown"
    while True:
        try:
            summary, reviewed = read(repo, pr, head)
        except (urllib.error.URLError, TimeoutError) as error:
            # A failed call decides nothing; the time limits still bound the wait.
            print(f"::warning::GitHub API: {error}")
            if time.time() - start >= RUN_LIMIT_S:
                break
            time.sleep(POLL_S)
            continue
        now = time.time()
        if first_read is None:
            first_read = now
        current = state(summary, reviewed, head)
        elapsed = now - first_read
        if current == "running" and running_since is None:
            running_since = elapsed
        if not decide(current, elapsed, running_since) or now - start >= RUN_LIMIT_S:
            break
        time.sleep(POLL_S)
    messages = {
        "done": "CodeRabbit's review of this commit is in.",
        "not_started": "CodeRabbit is not reviewing this commit (review limit).",
        "unknown": (
            "CodeRabbit's review has ended."
            if running_since is not None
            else "CodeRabbit did not start a review; not waiting."
        ),
        "running": (
            "CodeRabbit is still reviewing after the time limit; not waiting longer."
            if running_since is not None and running_since < START_GRACE_S
            else "CodeRabbit's review started after the start grace; not waiting."
        ),
    }
    print(messages[current])
    if current == "running" and running_since is not None and running_since < START_GRACE_S:
        print("::warning::" + messages[current])
    return 0


if __name__ == "__main__":
    sys.exit(main())
