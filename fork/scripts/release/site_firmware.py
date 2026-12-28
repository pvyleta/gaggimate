#!/usr/bin/env python3
"""Fetches the firmware the site's flash page offers (fork/site/flash.md): the last few releases and test builds.

    python3 fork/scripts/release/site_firmware.py

Writes fork/site/firmware/versions.json, which the page's pickers read, and next to it a folder for each tag with its
files and an ESP Web Tools manifest for the module. .github/workflows/fork-pages.yml runs it with GH_TOKEN and GITHUB_REPOSITORY set.
"""

import json
import os
import re
import subprocess
import sys

FOLDER = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "site", "firmware")

# About 4 MB each, all of it part of the published site.
KEEP_RELEASES = 5
KEEP_TEST_BUILDS = 3

MODULE = "display-headless-n16r8-factory.bin"
BLACKPILL = ("controller-stm32-blackpill-bootloader.bin", "controller-stm32-blackpill-slot-a.bin")
FILES = (MODULE, *BLACKPILL)

# The tags the module installs too (gm_ota::isInstallableTag()): one safe segment of a path and a URL.
SAFE_TAG = re.compile(r"[A-Za-z0-9][A-Za-z0-9._-]{0,31}")


def choose(releases):
    """The versions to offer, newest first, from GitHub's list of releases: those with the files for both boards."""
    complete = [
        r
        for r in releases
        if not r["draft"] and SAFE_TAG.fullmatch(r["tag_name"]) and {a["name"] for a in r["assets"]}.issuperset(FILES)
    ]
    complete.sort(key=lambda r: r["published_at"], reverse=True)
    kept = [r for r in complete if not r["prerelease"]][:KEEP_RELEASES]
    kept += [r for r in complete if r["prerelease"]][:KEEP_TEST_BUILDS]
    return [{"tag": r["tag_name"], "date": r["published_at"][:10], "test": r["prerelease"]} for r in kept]


def manifest(tag):
    """ESP Web Tools' description of the module's image."""
    return {
        "name": "GaggiMate for Gaggiuino hardware (ESP32-S3 N16R8 module)",
        "version": tag,
        "new_install_prompt_erase": True,
        # Seconds the dialog waits for the new firmware before it offers to set the Wi-Fi: the first start formats the
        # filesystem.
        "new_install_improv_wait_time": 20,
        "builds": [{"chipFamily": "ESP32-S3", "parts": [{"path": MODULE, "offset": 0}]}],
    }


def write_json(path, value):
    with open(path, "w", encoding="utf-8") as f:
        json.dump(value, f)


def main():
    repo = os.environ["GITHUB_REPOSITORY"]
    listing = subprocess.run(
        ["gh", "api", "--paginate", "--slurp", f"repos/{repo}/releases?per_page=100"],
        check=True,
        stdout=subprocess.PIPE,
        encoding="utf-8",
    )
    versions = choose([release for page in json.loads(listing.stdout) for release in page])
    if not any(not v["test"] for v in versions):
        # The page then says so; the guide is published all the same.
        print("::warning::no release has the files for both boards", file=sys.stderr)
    os.makedirs(FOLDER, exist_ok=True)
    for version in versions:
        tag = version["tag"]
        target = os.path.join(FOLDER, tag)
        patterns = [arg for name in FILES for arg in ("-p", name)]
        subprocess.run(["gh", "release", "download", tag, "-R", repo, "-D", target, *patterns], check=True)
        write_json(os.path.join(target, "manifest.json"), manifest(tag))
        print(f"- {tag}{' (test build)' if version['test'] else ''}")
    write_json(os.path.join(FOLDER, "versions.json"), {"versions": versions})


if __name__ == "__main__":
    main()
