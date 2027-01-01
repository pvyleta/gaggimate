"""Stamp the bench controller's version as "bench-<commit>": bench.py drives a display only when its controller says so.
The version crosses the link in 24 bytes, so the mark comes first."""
import subprocess

Import("env")  # noqa: F821 (PlatformIO's)

commit = subprocess.run(
    ["git", "rev-parse", "--short=8", "HEAD"], capture_output=True, text=True, check=True
).stdout.strip()
with open("src/version.h", "w", encoding="utf-8") as header:
    header.write(
        f'#pragma once\n#ifndef GIT_VERSION_H\n#define GIT_VERSION_H\n#define BUILD_GIT_VERSION "bench-{commit}"\n#endif\n'
    )
print(f"Build version: bench-{commit}")
