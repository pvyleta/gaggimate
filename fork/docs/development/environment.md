# Environment setup

How to set up everything the fork builds, tests and reviews with: the Windows PC, WSL2 for the simulators, GitHub with
its reviewers, and Claude Code. For each tool it says which version is known to work, how to install it and why it is
needed, so that a new PC can be set up from it and a broken one understood.

**Keep this file current.** Whoever adds, removes or upgrades a tool, a package, an environment variable, a CI job, a
GitHub setting, a secret or a reviewer updates this file in the same pull request (AGENTS.md, Documentation
conventions). Write what was done and checked, with the date, and mark anything not done as such.

Sources: the sessions that set things up (2026-12-05 to 2026-12-08), and a read of the PC and of the repository's
GitHub settings on 2026-12-08. More detail: troubleshooting.md section 8 (gotchas), id-map.md L-155, L-157, L-160 and L-175 to
L-178, `sim/README.md`, `fork/sim-stm32/README.md`.

## 1. What runs where

| Work | Where | Section |
|---|---|---|
| Firmware builds (`python -m platformio run`) | Windows, Git Bash | 2.2 |
| Host tests (`-e native`) | Windows with WinLibs GCC; every suite on CI's Linux | 2.3 |
| C/C++ formatting (clang-format 20.1.8) | Windows, Git Bash; CI's `format` job | 2.4 |
| Web UI bundle (`scripts/build_webui.sh`) | Windows Node | 2.5 |
| Flashing, serial logs, SWD reads | Windows: ST-Link and USB serial | 2.6 |
| Compiler cache (ccache) | Windows, through user environment variables | 2.7 |
| Display simulator and BlackPill simulator | WSL2 Ubuntu (the images are still built on Windows) | 3 |
| CI, reviewers, merge gate | GitHub Actions, the Claude review, SonarQube Cloud, CodeQL | 4 |
| Agent sessions | Claude Code desktop app | 5 |

## 2. Windows PC

The fork is developed on Windows 11. Agents work in Git Bash (Claude Code's Bash tool) and PowerShell. In PowerShell,
`bash` is WSL's launcher, not Git Bash: run the repo's scripts from Git Bash, except `fork/scripts/sim.sh`, which works from
both.

### 2.1 Base tools

| Tool | Known-good version (2026-12-08) | Install | Notes |
|---|---|---|---|
| Git for Windows (Git Bash) | 2.55.0 | its installer | `core.autocrlf=true` (system config); see 2.8 |
| GitHub CLI `gh` | 2.103.3 | its installer | `gh auth login` (HTTPS, keyring). Its token scopes `repo`, `read:org`, `gist` were enough for every `gh` call so far, repository settings and rulesets included. `git push` does not use that token: it goes through Git Credential Manager (Git for Windows' default helper), whose sign-in also pushes workflow files. If git uses `gh`'s token instead (`gh auth setup-git`), add the `workflow` scope (`gh auth refresh -s workflow`), or pushes that change `.github/workflows/` are refused. Always pass `-R pvyleta/gaggimate`: `gh` can pick upstream. |
| Python | 3.13.14, Microsoft Store | Microsoft Store | see 2.2 |
| Node.js, npm | 26.13.1, 11.20.0 | its installer | CI uses `.nvmrc` (`lts/krypton`, Node 24). Node 26 also works. |
| WinLibs GCC (MinGW-w64, UCRT) | GCC 16.2.0, ccache 4.14.2 | `winget install BrechtSanders.WinLibs.POSIX.UCRT` | 2.3 |
| clang-format, git-clang-format | 20.1.8 | pip, then copied to `~/bin` | 2.4 |
| WSL2 with Ubuntu | Ubuntu 26.04 | `wsl --install` | 3 |
| Claude Code CLI | n/a | comes with Claude Code, at `%USERPROFILE%\.local\bin\claude.exe`, not on PATH | needed for `claude setup-token` (4.3) |

Not needed: Visual Studio or MSVC, `jq` in Git Bash (use `gh ... --jq`), `pipx`, `uv`, Chocolatey, Scoop. winget should
also install Git, `gh` and Node (`Git.Git`, `GitHub.cli`, `OpenJS.NodeJS.LTS`); that route is untested.

### 2.2 Python and PlatformIO

- **Install:** `python -m pip install --user platformio==6.2.0`. CI pins the same version.
- **Run it as `python -m platformio`.** The Store Python keeps `--user` packages under
  `%LOCALAPPDATA%\Packages\PythonSoftwareFoundation.Python.3.13_<id>\LocalCache\local-packages\Python313\`, and that
  folder's `Scripts` is not on PATH, so `pio` is not found.
- **No `~/.platformio/penv`.** PlatformIO, and the esptool it ships, run in that same Python, which is why the packages
  below are installed there.
- **`export PYTHONUTF8=1`** in every shell (`$env:PYTHONUTF8 = "1"` in PowerShell). The console is cp1252 otherwise, and
  PlatformIO and the scripts crash on some characters. The repo's build scripts set it themselves. It is not a user
  environment variable.
- **First builds download** into `%USERPROFILE%\.platformio`, so run them in the background:
  - `espressif32@6.12.0`: the first stock build took about 30 minutes, mostly downloading.
  - `ststm32@20.1.0` with `toolchain-gccarmnoneeabi@~1.120301.0` (GCC 12.3.1, pinned in `fork/platformio.ini`: the platform's
    GCC 7.2 is too old for C++17): about 15 minutes.
  - `tool-openocd` and `tool-esptoolpy` 4.9.0 come with them.
  - The first controller build pip-installs `grpcio` and `grpcio-tools` for nanopb into the user Python.
- **One PlatformIO run per working tree at a time.** Two sessions building in one tree made builds fail. Unset
  `PLATFORMIO_BUILD_FLAGS` after a fault-injection build.

Python packages in the user site, all installed with the owner's yes:

| Package | Version | Needed by | Install |
|---|---|---|---|
| `intelhex`, `cryptography`, `ecdsa`, `PyYAML`, `bitstring`, `reedsolo` | 2.3.0, 51.0.1, 0.19.2, 6.0.4, 5.0.0, 1.7.0 | esptool 4.9.0 (module flashing). `tool-esptoolpy` ships without the packages its `pyproject.toml` lists, and esptool does not start without `intelhex`. `espsecure` needs `cryptography` and `ecdsa`, `espefuse` needs `PyYAML`, `bitstring` and `reedsolo`. (2026-12-07, L-160) | `python -m pip install --user intelhex cryptography "ecdsa>=0.16.0" "PyYAML>=5.1" "bitstring>=3.1.6,!=4.2.0" "reedsolo>=1.5.3,<1.8"` |
| `pyserial` | 3.5 | the bench log readers in `fork/scripts/bench/` | was already there |
| `websocket-client` | 1.9.2 | `fork/scripts/bench/gm.py` | `python -m pip install --user websocket-client` |
| `clang-format` | 20.1.8 | 2.4 | 2.4 |

Check with `python -m pip check` and `python ~/.platformio/packages/tool-esptoolpy/esptool.py version`.

### 2.3 Host compiler for the native tests

- `python -m platformio test -e native` needs `gcc` and `g++`. They come from WinLibs:
  `winget install BrechtSanders.WinLibs.POSIX.UCRT`. winget puts its `mingw64\bin` on the user PATH.
- A shell or app started before the install does not see it. In Git Bash:
  `export PATH="$LOCALAPPDATA/Microsoft/WinGet/Packages/BrechtSanders.WinLibs.POSIX.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe/mingw64/bin:$PATH"`.
- On Windows run `python -m platformio test -e native -i test_ota_loadtest`: that suite needs POSIX sockets. CI runs
  every suite on Linux.
- The same folder holds `ccache` (2.7).

### 2.4 Formatting

- `python -m pip install --user --only-binary=:all: clang-format==20.1.8`, then copy `clang-format.exe` and
  `git-clang-format.exe` from the user `Scripts` folder (2.2) into `%USERPROFILE%\bin`. Git and Git Bash search `~/bin`,
  so Git Bash has both. PowerShell has `git clang-format` but no bare `clang-format`.
- **Why 20.1.8:** versions 14 to 23 were compared on upstream's 376 C/C++ files. 20.1.8 leaves 369 unchanged. From 21
  on, `.c` files miss the `Language: Cpp` section of `.clang-format` and are reflowed to 80 columns. CI's `format` job
  pins the same version. VS Code's C/C++ extension bundles a 23.x: do not format with it.
- How to use it: AGENTS.md, Commands. Never `scripts/format.sh`.
- The web app formats with Prettier: `npm run format` in `web/`.

### 2.5 Web UI bundle

- `bash scripts/build_webui.sh` (Git Bash) runs `npm ci` and `npm run build` in `web/`, gzips the output and embeds it in
  `src/display/webassets/` (git-ignored). Every display build and the display simulator need it. Run it again whenever
  `web/src` changed: `pio run` never rebuilds it.
- `npm ci` first deletes `web/node_modules`. A running `npm run dev` locks a `.node` file there and the delete stops
  halfway. Stop the dev server first. To repair a broken tree, run `npm install` in `web/`.

### 2.6 Flashing and serial

- **ST-Link** (a V2 clone, USB ID `0483:3748`, wired to the BlackPill's SWD pins): Windows needs the WinUSB driver on it.
  Install it with Zadig (zadig.akeo.ie, admin): Options > List All Devices, pick "STM32 STLink", choose WinUSB, Install
  Driver. Without it Windows shows code 28 and OpenOCD fails with "open failed".
  OpenOCD itself comes with PlatformIO (`tool-openocd`); the STM32 envs use `upload_protocol = stlink`. No DFU driver is
  needed.
- **Module:** its USB-C port (a CH343 USB-serial chip) shows up as a COM port with no extra driver. Always pass
  `--upload-port`.
- **BlackPill USB-C:** a USB CDC port, for its log. Plug it straight into the PC: behind a hub, Windows once failed to
  see it again after a reset.
- Check what is connected:
  `Get-PnpDevice -PresentOnly | Where-Object InstanceId -match 'VID_0483|VID_1A86|VID_303A'`.
- The live machine: Windows resolves `gaggimate.local` (mDNS) with no extra setup, while the module is on Wi-Fi.

### 2.7 Compiler cache (ccache)

Set up by hand on 2026-12-08. A full rebuild of `display-headless-n16r8` went from 171-256 s to about
48 s with a warm cache, and the STM32 controller from 19-43 s to 17-26 s. The images are byte for byte the same with and
without it. A fresh worktree gets 100 % hits.

Since 2026-12-09 (T-59) the hook and a set-up script are in the repository, so that a new PC can be set up from it:
`fork/scripts/dev/pio_ccache.py` and `fork/scripts/dev/setup_ccache.ps1`:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File fork\scripts\dev\setup_ccache.ps1 -DryRun   # what it would change
powershell -NoProfile -ExecutionPolicy Bypass -File fork\scripts\dev\setup_ccache.ps1           # do it
```

It does nothing, and says so, when `ccache` is not on PATH, and a second run changes nothing. It leaves other lines of
an existing `ccache.conf` and other entries of `PLATFORMIO_EXTRA_SCRIPTS` alone. `-NoEnv` skips the environment
variables, for a test with `-CcacheDir <throw-away folder>`. Its tests:
`python -m unittest discover -s fork/scripts/dev -p "test_*.py"` (they use a fake user environment and throw-away folders).

1. `ccache` 4.14.2 is already in WinLibs' `mingw64\bin` (2.3).
2. The hook is a PlatformIO `pre:` extra script. It wraps SCons' `SPAWN`, so that every compiler call runs as
   `ccache <command>`, and does nothing when `ccache` is not on PATH; its docstring explains it. The script copies it to
   `<cache folder>\pio_ccache.py` and the variable points there, not at a checkout: the variable applies to every
   PlatformIO run on the PC, and a path into a checkout would break all of them as soon as that checkout is on a branch
   without the file or is moved. After the hook changes, run the script again to refresh the copy. Why it wraps
   `SPAWN`:
   - Prefixing `CC` and `CXX` with ccache breaks on Windows. SCons moves a long command into an `@file` and keeps only
     the first word, so ccache gets `@file` as the compiler.
   - Calling ccache by its full path pushes long commands past cmd.exe's length limit.
   - The command lines stay as they are, so SCons does not rebuild everything when ccache is switched on or off, and
     `compile_commands.json` does not change.
3. Two user environment variables (the script sets them with
   `[Environment]::SetEnvironmentVariable(<name>, <value>, 'User')`):
   - `PLATFORMIO_EXTRA_SCRIPTS=pre:<the copied hook, with forward slashes>`. If the variable already holds other
     scripts, they stay, one entry per line: PlatformIO adds the variable to a project's own `extra_scripts` after a new
     line and then splits at new lines only, so a comma would glue two names into one.
   - `CCACHE_DIR=%USERPROFILE%\.ccache`, outside AppData on purpose (2.8).
4. `%CCACHE_DIR%\ccache.conf` holds `base_dir = <the folder of the main checkout, forward slashes>` and
   `hash_dir = false`. Every worktree lives inside the main checkout's folder (`.claude\worktrees\`), so they all share
   one cache. The script finds that folder through `git rev-parse --git-common-dir`, so it gives the same answer from
   any worktree. This is the narrowest folder that holds them all: ccache rewrites every path under `base_dir`
   relative to the build's folder, and a wider folder (for example the user profile, which holds `~\.platformio`) would
   rewrite more than the project's own files. For worktrees outside the checkout, pass `-BaseDir <folder>`.
5. Restart the Claude app, VS Code and open terminals: they read environment variables only when they start.

Use: `ccache -s` shows the statistics. `CCACHE_DISABLE=1` skips it for one build. Deleting `PLATFORMIO_EXTRA_SCRIPTS`
turns it off. ccache refuses files with `.incbin` (the embedded web UI and controller images), so those are always
compiled and never go stale. CI does not use ccache.

**Owner's PC, 2026-12-09: not switched yet.** The variable still points at `%USERPROFILE%\bin\pio_ccache.py`, an older
copy of the same hook, which keeps working. T-59 asks the owner before it changes the PC. The switch is: run the script
with `-DryRun` and read it (it would copy the hook into `~\.ccache`, update the hook's path in the comment of
`ccache.conf` and point `PLATFORMIO_EXTRA_SCRIPTS` there; `CCACHE_DIR` and `base_dir` stay as they are, so the warm cache
stays valid), run it for real, restart the Claude app, VS Code and the terminals, then delete `~\bin\pio_ccache.py`.

Checked with the repository's hook on 2026-12-09 (T-59), with process-local `PLATFORMIO_EXTRA_SCRIPTS` and `CCACHE_DIR`
and a throw-away cache folder that the script set up with `-NoEnv`, the version stamp and build time pinned as in
`fork/scripts/ci/compare_images.sh`. Each env was built three times: without the hook, with it on an empty cache, and with it
again after deleting the env's build folder. Other agents were building at the same time, so the seconds are rough.

| Env | Without hook | Hook, cold cache | Hook, warm cache | ccache hits on the warm build |
|---|---|---|---|---|
| `controller-stm32-blackpill` | 30 s | 35 s | 18 s | 314 of 314 (all direct) |
| `controller` (stock) | 91 s | 379 s | 36 s | 294 of 294 |

All three builds of each env gave the same `firmware.bin` and `firmware.elf` (also the stock `controller`'s
`bootloader.bin` and `partitions.bin`), byte for byte. The same commit copied to another folder under the checkout and
built there with that cache got 314 of 314 hits for the STM32 controller, and the same image again. The set-up script's
tests passed. Not run: the display envs through the repository's hook (the 2026-12-08 figures above are from the first
copy of the hook), and the script itself against the real user environment (the owner's switch above).

Looked at on 2026-12-08 but not done:

- PlatformIO already runs one job per core. More jobs do not help.
- Defender's real-time scan (`MsMpEng`) takes a large share of the CPU during builds. Exclusions need admin and were not
  tried.
- A Dev Drive (ReFS) was advised as a VHDX file in the profile, shown as a drive letter. Time a build before moving
  anything. Moving the repo also moves Claude Code's memory folder, which is keyed by the path.
- A ccache in CI.

### 2.8 Windows gotchas

- **The Claude desktop app is a packaged (MSIX) app.** Windows redirects what its shells write under `%LOCALAPPDATA%` to
  a private copy (`%LOCALAPPDATA%\Packages\Claude_<id>\LocalCache\Local\...`), which other programs do not see. Keep
  configuration and caches that other programs share outside AppData; that is why the ccache is in `~/.ccache`.
  `HKCU\Environment` is not redirected. To see the real state, start a process through WMI:
  `Invoke-CimMethod Win32_Process -MethodName Create`.
- **Power settings.** Build with the power mode on "Best performance": "Best power efficiency" holds the CPU well below
  its base clock under load. Keep the sleep timeout longer than a long build or simulator run.
- **Keep the clone out of OneDrive:** it would sync `.pio/` and `web/node_modules/`.
- **Line endings.** With `core.autocrlf=true` many working-tree files are CRLF, and git warns "LF will be replaced by
  CRLF". `.gitattributes` keeps `*.sh` LF, and `fork/sim-stm32/.gitattributes` keeps the simulator's files LF, because bash
  and Renode reject CRLF. A script that edits a file must keep its line endings (Python: `newline=""`). `sed -i` turns a
  CRLF file into LF without a word.
- **Git Bash rewrites arguments that look like paths** (`/api/status` becomes `C:/Program Files/Git/api/status`). Set
  `MSYS_NO_PATHCONV=1` for that one command, or drop the leading slash. Do not export it: scripts that pass `/c/...`
  paths to Python, such as `scripts/build_webui.sh`, then fail with `C:\c\...`.
- **Windows does not keep the executable bit.** A new script needs `git update-index --chmod=+x <file>`.

## 3. WSL2 for the simulators

The display simulator needs POSIX sockets and SDL2, and Renode runs best on Linux, so both simulators run in WSL2. The
firmware images and the web UI bundle are still built on Windows, through WSL interop, so they carry the real version.
`fork/scripts/sim.sh` does all of this; AGENTS.md, Testing, says how to use it.

1. **WSL2 and Ubuntu:** `wsl --install` in an admin PowerShell, then a user name at the first start. Ubuntu 26.04 with
   WSLg is known to work. No `.wslconfig` or `wsl.conf` changes are needed.
2. **Display simulator:** `bash fork/scripts/sim.sh setup` installs the apt packages `build-essential libsdl2-dev python3-venv
   python3-pil rsync` and PlatformIO in a venv, `~/.venvs/pio` (unpinned; 6.2.0 is known to work). `rsync` was added
   on 2026-12-08 (T-62); Ubuntu 26.04 already ships it (3.4.1), so setups from before need nothing. It runs apt as root
   through Windows interop (`wsl.exe -u root`), so it asks for no password and an agent can run it. A plain `sudo apt`
   in WSL does ask. Since 2026-12-09 (T-85) it also puts `websocket-client==1.8.0` into that venv, for the tests that
   `bash fork/scripts/sim.sh test` runs; `test` installs it itself when it is missing.
3. **BlackPill simulator:** `bash fork/scripts/sim.sh stm32 setup` unpacks Renode 1.17.1's Linux portable build
   (checksum-pinned) to `~/.local/opt/renode_1.17.1-portable` and makes a venv for its Robot Framework tests,
   `~/.venvs/renode`. It needs no other apt packages: .NET comes bundled. The first run also downloads the STM32F40x
   register descriptions (SHA-256 pinned) to `~/.cache/gm-sim/`, so it needs internet once. Since 2026-12-09 (T-87) the
   `stm32` commands also run on plain Linux, as in the CI job `stm32-sim` (section 4.2): there, and for a checkout on
   WSL's own disk, the images are built with that machine's PlatformIO instead of Windows'.

Build output goes to `~/.cache/gm-sim/<checkout>-<hash>/` inside WSL, so Windows and WSL never share a `.pio` folder.
The display simulator is compiled from a copy of the checkout in that folder's `tree/` (about 25 MB), which every
build first brings up to date with `rsync`, because WSL reads the Windows disk slowly (T-62). The simulator still runs
in the checkout, so `sim_data/` stays there. Edit the checkout, never the copy. The folders of deleted worktrees stay
until removed by hand. If WSL2 is not available, Renode's Windows portable build works too (`fork/sim-stm32/README.md`, Fallback).

Gotchas that `sim.sh` already handles: `wsl.exe` without `-e` hands its command line to a login shell that expands it
again; Git Bash needs `MSYS_NO_PATHCONV=1` for `wsl.exe`, and WSL hands that variable on to the Windows programs it
starts, so `sim.sh` unsets it before it builds anything in Git Bash; Linux git cannot read a worktree made by Windows
git; the web UI bundle must be built on Windows. `wsl -l -v` prints UTF-16 (pipe it through `tr -d '\0'`). The first
start after a long apt run can take over 30 s.

## 4. GitHub

### 4.1 The repository

- A public fork of `jniebuhr/gaggimate`, made with `gh repo fork`. Clone it shallow, out of OneDrive:
  `git clone --depth 1 https://github.com/pvyleta/gaggimate.git`, then
  `git remote add upstream https://github.com/jniebuhr/gaggimate.git`. Never unshallow it: the full history is about
  955 MB. The clone fetches only `master`. Fetch another branch with an explicit refspec, or no `origin/<name>` is made:
  `git fetch origin +refs/heads/<name>:refs/remotes/origin/<name>`.
- `fork/scripts/ci/check_format.sh` (through `fork_files.sh`) needs the commit where the fork last took upstream's code
  (`459b16f`, 2026-11-23, branch `upstream-base`) in both histories. Deepen both to just before it:
  `git fetch --shallow-since=2026-11-20 origin master`, then `git fetch --shallow-since=2026-11-20 upstream master`.
  On a fresh clone that is under 100 commits; `git merge-base HEAD upstream/master` then prints `459b16f...` (checked
  2026-12-08). Any date before that commit works, also after a later upstream merge.
- Commits use a repo-local `user.name` and `user.email`, the email being the account's GitHub noreply address.
- `.git/info/exclude` in the main checkout lists `.worktrees/`, `.claude/worktrees/` and `.claude/settings.local.json`.
- Settings, read on 2026-12-08: squash merges and, for upstream merges, merge commits (D-20), auto-merge allowed, branches deleted on merge, the squash commit
  titled after the pull request (or its only commit). Secret scanning and push protection are on; Dependabot security
  updates are off.
- Actions: on, all actions allowed, the workflow token read-only by default. Since 2026-12-09 Actions may approve pull
  requests, so that the Claude review's approval can come from `github-actions[bot]` (D-21). Only the owner can push a
  workflow that uses this: a pull request from a fork gets a read-only token, and the upstream workflows that ask for
  `pull-requests: write` are disabled (below).
  Upstream's `build.yml`, `build-nightly.yml` and `pr-flash.yml` are disabled in the settings, not in the files: they
  publish releases and need upstream's signing secret. Keep them off. A new upstream workflow arrives enabled with an
  upstream merge, so check after one. Active: `check.yml` and `ota-testbench.yml` (upstream's), `fork-ci.yml`,
  `claude-review.yml`, `claude.yml`, and CodeQL.
- The label `stock-binary-changed` (hard rule 3).
- The labels `priority: P1`, `priority: P2` and `priority: P3`, one on every open issue (2026-12-09, #221; AGENTS.md,
  Documentation conventions).
- Dependabot (`.github/dependabot.yml`): npm in `web/` weekly, the Actions monthly.
- The branch `upstream-base` marks the last upstream commit the fork took; each upstream merge moves it (upstream-merge.md
  section 5).

The commands that set this up on 2026-12-08 (T-38, T-39). For a new fork, put its `<owner>/<repo>` in place:

```bash
gh api -X PUT repos/<owner>/<repo>/actions/permissions -F enabled=true
gh workflow disable build.yml -R <owner>/<repo>          # and build-nightly.yml, pr-flash.yml
gh api -X PATCH repos/<owner>/<repo> -F allow_squash_merge=true -F allow_merge_commit=true \
    -F allow_rebase_merge=false -F allow_auto_merge=true -F delete_branch_on_merge=true
gh api -X PATCH repos/<owner>/<repo>/code-scanning/default-setup -f state=configured \
    -f 'languages[]=c-cpp' -f 'languages[]=python' -f 'languages[]=javascript-typescript' -f 'languages[]=actions' \
    -f 'languages[]=csharp'
gh label create stock-binary-changed --color B60205 -R <owner>/<repo> \
    --description "This PR changes the stock controller binary; the description says why"
# 2026-12-09 (D-21): let the Claude review approve
gh api -X PUT repos/<owner>/<repo>/actions/permissions/workflow -f default_workflow_permissions=read \
    -F can_approve_pull_request_reviews=true
# 2026-12-09 (#221): one priority per open issue
gh label create "priority: P1" --color B60205 -R <owner>/<repo> \
    --description "Do next: safety, the machine's daily use, or blocks other work"
gh label create "priority: P2" --color FBCA04 -R <owner>/<repo> \
    --description "Worth doing once P1 is clear: reliability, safety evidence, clear value"
gh label create "priority: P3" --color C5DEF5 -R <owner>/<repo> \
    --description "Backlog: kept, not worked on until the owner raises it"
```

### 4.2 The fork's CI

`.github/workflows/fork-ci.yml` runs on pull requests and on pushes to `master`, on `ubuntu-latest`. `ci-gate` sums it
up and is the check the ruleset requires. Jobs a change does not need report as skipped.

| Job | What it installs and runs |
|---|---|
| `changes` | Finds the base commit and decides which jobs are needed (`fork/scripts/ci/changes.sh`). |
| `format` | Python 3.11, `pip install clang-format==20.1.8`, fetches upstream's `master` to find the fork's own files, `fork/scripts/ci/check_format.sh`: fails on a changed line that clang-format would rewrite and on a file the fork added that is not formatted. Blocking since 2026-12-09 (T-42). |
| `doc-refs` | `fork/scripts/ci/check_doc_refs.py`, which blocks an ID the docs do not define (D-18) and a relative link in the fork's Markdown files that points at no tracked file (the docs moved to `fork/docs/` on 2026-12-09, T-40); its host tests, those of `fork/scripts/dev/install_needs_owner.py` (the install gate of AGENTS.md hard rule 5, added 2026-12-10, #208) and those of `fork/scripts/ci/claude_review.py`. The link check was added on 2026-12-09 (T-40); the ledger's filing checks and `index.py` went with the ledger on 2026-12-10 (#207). |
| `stm32` | The controller, its two slot builds and the bootloader (`fork/scripts/ci/build_report.sh`). |
| `stm32-sim` | The BlackPill sim's Robot tests, only when something the bootloader, slot A or the sim are made from changed (`fork/scripts/ci/changes.sh`, output `stm32sim`: `platformio.ini`, `src/controller/`, `fork/stm32/bootloader/`, `lib/`, `fork/stm32/lib/`, the STM32 build scripts and `fork/scripts/build/gm_slot_header.py`, `fork/sim-stm32/`, `fork/scripts/sim.sh`, the fork's CI). `bash fork/scripts/sim.sh stm32 setup` (Renode 1.17.1 Linux portable, checksum-pinned, and the venv for its Robot Framework from Renode's `tests/requirements.txt`), then `bash fork/scripts/sim.sh stm32 test --jobs $(nproc) --shard <n>/2` (without the tests tagged `slow`, which `fork-sim-nightly.yml` runs, below): builds the two images and the test-fault slot A image with the runner's PlatformIO, then runs this shard's files of `fork/sim-stm32/tests/`, one per CPU at once (two shards, a matrix on two runners that each build the images themselves: `fork/scripts/ci/shard_robot.py` gives every file to exactly one shard, split by the seconds in `fork/sim-stm32/tests/weights.txt`, longest first, T-98), printing a heartbeat line every 60 s (the Robot files running, their CPU time, the newest output) and stopping the tests after `GM_STM32_TEST_LIMIT` seconds (1500 in CI), naming the files still running (T-97, 2026-12-09; the job limit is 30 minutes). `~/.platformio` comes from the `stm32` job's cache; the Renode download and the STM32F40x register descriptions are cached under a key made of their pinned checksums. Uploads the build logs and Robot results (`stm32-sim-results-1` and `-2`, 14 days) when it fails or is cancelled. On 2026-12-10 (#223, pull request 228, with the long files split and the slow test left out but the weights still estimated) the shards' tests took 313 and 446 s and the jobs 6.6 and 9.4 minutes; the weights now come from that run and give each shard about 1,260 s of files. Before #223, the shards took 6.3 and 8.7 minutes in one run on 2026-12-09 and 10.4 and 6.7 in the next, set-up and images included (T-98; `fault_traps.robot` alone is the floor). The single job before them took 11 to 14 minutes on 2026-12-09 and up to 19 when the runners were busy (L-T87-1): Renode's set-up 12 s, the three images about 1 minute from the cached toolchain, the tests 9 to 12 minutes (11 files, 38 tests, before T-77 added `heater_rise.robot`; 4 at once; `fault_traps.robot` and `plant.robot` alone take 7 to 10 minutes each). Added 2026-12-09 (T-87, D-T87-1), in two shards since T-98. |
| `stock` | `fork/scripts/ci/compare_images.sh <base> controller`: fails if the stock controller differs, unless the label is set. |
| `module` | Node from `.nvmrc`, then `build_webui.sh`, `build_controller_images.sh` and `display-headless-n16r8`. |
| `native` | Every host test suite, with the OTA load test against `test/ota_common/chaos_server.py`. |
| `sim` | Since 2026-12-09 (T-85): apt `libsdl2-dev` (from universe, which the job enables because the `ubuntu-26.04` runner image does not, #215), `pip install websocket-client==1.8.0`, Node from `.nvmrc`, `build_webui.sh`, `display-sim`, then `fork/scripts/sim_tests/run_suite.py` (the simulator headless, the black-box tests against it). |
| `web` | `npm ci`, `npm run lint:check`, `node --test`, `npm run build`. |
| `cppcheck` | `pio check` over the fork's controller-side files (`fork/scripts/ci/cppcheck_fork.sh`): fails on a medium or high finding (`--fail-on-defect`), not on a low one. Blocking since 2026-12-09 (T-42). |
| `sonar` | A compile database, a build, then `SonarSource/sonarqube-scan-action` (v8.5.1, pinned by SHA). Skipped without the `SONAR_TOKEN` secret and for pull requests into other branches (the free plan analyses only `master`). |
| `ci-gate` | `jq` over the other jobs' results: fails if any failed or was cancelled. |

Since 2026-12-10 (#223) the `stm32-sim` job's steps are the composite action `.github/actions/fork-stm32-sim-shard`, which
`.github/workflows/fork-sim-nightly.yml` shares: every night at 02:17 UTC, and by hand (`gh workflow run
fork-sim-nightly.yml -R pvyleta/gaggimate`), it runs the whole suite with the slow tests (`--slow`) on `master` in the
same two shards (job `stm32-sim-full`, limit 40 minutes, results `stm32-sim-full-results-1` and `-2` when it fails). A
scheduled run first asks `gh run list` for the last run that passed (permission `actions: read`) and runs the tests only
when `fork/scripts/ci/changes.sh` against that commit says `stm32sim=true`; a run by hand always runs them. It is not a
required check: GitHub mails a failed scheduled run to whoever last changed the schedule.

Every PlatformIO job uses the composite action `.github/actions/fork-setup-pio`: `actions/cache` for `~/.platformio`
and `~/.cache/pip` (keyed by `platformio.ini` and `fork/platformio.ini`), Python 3.11, `pip install platformio==6.2.0`. GitHub's own actions are
pinned by major version, others by SHA; Dependabot moves them.

To run the checks on the PC: `bash fork/scripts/ci/changes.sh origin/master`, `python fork/scripts/ci/check_doc_refs.py`,
`bash fork/scripts/ci/check_format.sh <base>`, `bash fork/scripts/ci/compare_images.sh <base> controller` (takes several minutes), `bash fork/scripts/sim.sh stm32 test --jobs 8` (about 9 minutes).

### 4.3 Reviewers and services

| Service | How it was set up | Config in the repo | Secret |
|---|---|---|---|
| Claude review | A workflow, `claude-review.yml`, on every pull request that is not a draft (2026-12-09, D-21). Claude Code reads the change with read-only tools on the owner's subscription token, the same one as the Claude GitHub Action; `fork/scripts/ci/claude_review.py` posts its findings as one review from `github-actions[bot]`, approving when none is blocking. It reports the check `claude-review` and gives the one approving review the gate needs. Model: `opus` when a STRICT path changed, else `sonnet`. | `.github/claude-review/rules.md` (what to report, STRICT paths, settled points); the answer's shape is in the script | `CLAUDE_CODE_OAUTH_TOKEN` |
| CodeRabbit (2026-12-08 to 2026-12-09) | Its GitHub App gave the required check and approval until its free trial ran out ("You've exhausted your trial carrots for reviews"). Switched off in `.coderabbit.yaml`; the owner uninstalls the app. Its path rules and what it learned from replies moved to `.github/claude-review/rules.md`. | `.coderabbit.yaml` (off) | none |
| SonarQube Cloud | The owner imported the fork at sonarcloud.io (organization `pvyleta`, project `pvyleta_gaggimate`, public) and made a token. Analysis runs in CI. It reports the check `SonarCloud Code Analysis`. | `sonar-project.properties` | `SONAR_TOKEN` |
| CodeQL | Default setup (Settings > Code security), not a workflow file. It now covers actions, c-cpp, csharp, javascript-typescript and python. Only the aggregate check `CodeQL` is required, not the `Analyze (...)` jobs. | none | none |
| Claude GitHub Action | The Claude GitHub App on the repository, and a subscription token: in the owner's own PowerShell, not the app's, `& "$env:USERPROFILE\.local\bin\claude.exe" setup-token`, then `gh secret set CLAUDE_CODE_OAUTH_TOKEN -R pvyleta/gaggimate`. It runs only on the owner's `@claude`. | `.github/workflows/claude.yml` | `CLAUDE_CODE_OAUTH_TOKEN` |

Gotchas:

- After the `SONAR_TOKEN` secret was added, the first `master` analysis came from re-running the last push's Fork CI run
  (`gh run rerun <run-id>`).
- A pull request that cannot read the secrets (from Dependabot or another fork) gets no SonarQube Cloud result and stays
  blocked on purpose.
- The Claude review fails, rather than skips, a draft, a pull request from a fork and one by anyone but the owner: a
  skipped required check would count as passed. The owner decides about those.
- Each review run uses the owner's Claude usage (the subscription's limits, not API credits: the monthly API credits do
  not cover the Claude Code GitHub Action). A push cancels the run still going for the same pull request.
- The review's text ends with the `gh run rerun` command that reviews the same commit again, for after a blocking
  finding was answered in its thread instead of fixed. A rerun of an older run, after a newer push, fails on purpose.
- The script and `rules.md` run from the pull request's base commit, so a change to them takes effect once merged. A
  pull request that changes the review's own files gets a comment, not an approval, and the owner merges it. Only the
  owner's replies in review threads reach Claude.
- A CodeRabbit "changes requested" left on an open pull request keeps it blocked, as CodeRabbit can no longer review
  again. On 2026-12-09 the agent dismissed those on PRs 28, 41 and 42 at the owner's request
  (`gh api -X PUT repos/pvyleta/gaggimate/pulls/<n>/reviews/<id>/dismissals -f message=... -f event=DISMISS`); any
  other that turns up is the owner's call.
- `fork/scripts/dev/local_review.sh` runs the same rules through the local `claude` CLI and strips `ANTHROPIC_API_KEY`, so it
  never bills an API key.
- CodeRabbit could not review a whole fork at once (about 194 files). The Claude review has no such limit, but a very
  large pull request costs a lot of usage: split it.

### 4.4 The merge gate

The ruleset "master merge gate" (Settings > Rules) protects the default branch:

- no deletion and no force push;
- a pull request with one approving review, stale approvals dismissed on a push, every conversation resolved, squash
  merges or merge commits, no rebase merges;
- the checks `ci-gate`, `CodeQL`, `claude-review` and `SonarCloud Code Analysis` (`claude-review` replaced `CodeRabbit` on
  2026-12-09, D-21; like `ci-gate` it must come from GitHub Actions, app id 15368);
- bypass: the repository's admin role, for pull requests only. That is the owner's, never an agent's.

It was made with `gh api -X POST repos/pvyleta/gaggimate/rulesets --input <ruleset.json>`, after reading the exact check
names from a pull request's check runs. To copy it, read it with `gh api repos/pvyleta/gaggimate/rulesets/<id>` and
post that to `repos/<owner>/<repo>/rulesets`. An upstream merge lands as a merge commit, which is why both allow one (D-20, upstream-merge.md section 5). Nothing
enforces which pull request uses which: agents use `--squash` for everything else.

## 5. Claude Code

- **`.claude/settings.json`** (in the repo): the SessionStart hook runs `fork/scripts/dev/sync_master.sh`, which fast-forwards
  the main checkout and the new session worktree to `origin/master`. The desktop app takes the hook from the main
  checkout and passes the worktree's path in the hook's input. Since T-66 (2026-12-09) the script then runs
  `fork/scripts/dev/prepare_checkout.py` in the session worktree (the `python` on the hook's PATH, 60 s limit, a failure only
  prints a line): it creates the generated source files that a first build would, so that PlatformIO does not wipe
  `.pio/build` at the second build. Nothing to install.
- **`.claude/settings.local.json`** in the main checkout (excluded from git) turns off the connectors, plugins and skills
  this project does not need. A tool missing in a session is probably off there. A worktree session cannot edit the
  file.
- **Worktrees:** desktop sessions start in `.claude/worktrees/<name>`, cut from the local `master`. A hook blocks Edit
  and Write on the main checkout from a worktree session.
- **Pull requests:** the desktop app binds a session's pull request and has an Auto-fix switch, which wakes the session
  on failed checks, review comments and conflicts.
- **Measuring a session's start-up context** costs nothing: `claude.exe -p "/context" --no-session-persistence`, with
  `MSYS_NO_PATHCONV=1` in Git Bash.

## 6. A new PC, in order

1. Git for Windows, `gh` (then `gh auth login`), Python 3.13 and Node (2.1). Clone the fork shallow, out of OneDrive
   (4.1).
2. Python packages:
   `python -m pip install --user platformio==6.2.0 websocket-client clang-format==20.1.8 intelhex cryptography "ecdsa>=0.16.0" "PyYAML>=5.1" "bitstring>=3.1.6,!=4.2.0" "reedsolo>=1.5.3,<1.8"`,
   then copy the two clang-format programs into `~/bin` (2.4).
3. `winget install BrechtSanders.WinLibs.POSIX.UCRT`, then open a new shell (2.3).
4. Optional: the compiler cache, with `fork\scripts\dev\setup_ccache.ps1` (2.7).
5. The ST-Link's WinUSB driver with Zadig (2.6).
6. From Git Bash with `PYTHONUTF8=1`, one after another in this order (one background job is fine, parallel runs are
   not: the module needs the first two, and one PlatformIO run per tree at a time): `bash scripts/build_webui.sh`,
   `bash fork/scripts/build/build_controller_images.sh`, the three envs in AGENTS.md, Commands, and
   `python -m platformio test -e native -i test_ota_loadtest`.
7. WSL2: `wsl --install`, then `bash fork/scripts/sim.sh setup` and `bash fork/scripts/sim.sh stm32 setup` (3).
8. Power mode "Best performance" while building (2.8).

## Facts to fold in (from the architecture docs' cleanup, #209)

Moved here on 2026-12-10 as they were recorded; this doc's own cleanup folds them into its text.

### L-160

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (pip, the three tools run)

**esptool's Python packages installed for module work (2026-12-07, owner's yes).** PlatformIO Core 6.2.0 runs from the Microsoft Store Python 3.13 (user site-packages); there is no `~/.platformio/penv`, and `tool-esptoolpy` 4.9.0 ships without the packages its `pyproject.toml` lists. Installed there with `python -m pip install --user`: `intelhex` 2.3.0, `cryptography` 51.0.1 (with `cffi` 2.1.1, `pycparser` 3.12), `ecdsa` 0.19.2, `PyYAML` 6.0.4, `bitstring` 5.0.0 (with `tibs` 2.0.2), `reedsolo` 1.7.0, each within that file's bounds (`pyserial` was already there). Checked: `esptool.py version` prints 4.9.0 without the stand-in module L-157 used; `espsecure.py --help` loads; `espefuse.py --chip esp32s3 --virt summary` and `check_error` run to the end on a virtual chip (exit 0); `pip check` finds no broken requirements. Not yet used on the module.

**Source:** `tool-esptoolpy/pyproject.toml`; `python -m pip list --user`

### L-175

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (CI and local runs)

**The fork's CI, and how images are compared (T-38, 2026-12-08).** `.github/workflows/fork-ci.yml` (only the fork has it) runs on pull requests and on pushes to `master`; `ci-gate` fails when any job failed or was cancelled, and a job a change does not need reports as skipped. Actions are on; upstream's `build.yml`, `build-nightly.yml` and `pr-flash.yml` are disabled in the repo's settings; CodeQL default setup covers c-cpp, python, javascript-typescript and actions. `fork/scripts/ci/compare_images.sh <base> [env...]` builds the base and the head in one folder with `GM_BUILD_VERSION=v0.0.0-gcompare` and `SOURCE_DATE_EPOCH` set to the base commit's time. ESP32 images that differ only in the ELF file's SHA-256, and the checksum and digest after it, count as identical. With a comment-only change that moved line numbers in shared headers, 9 of 9 images were identical: the stock `controller` firmware apart from that hash, every STM32 image byte for byte. **Found:** in a fresh clone `fork/scripts/build/build_controller_images.sh` lost slot A's image, because the first `pio run` creates `src/version.h` and so the second wiped `.pio/build`; it now builds both slots in one run. **At the start** (report only): clang-format would rewrite 12 of the 82 C/C++ files the fork added; 170 lines in 84 files name a private ID; cppcheck over the 54 controller-side files finds 4 high, 5 medium and 21 low; CodeQL's 6 open alerts are all in upstream's files. **CI results** (Linux): 24 of 24 native suites, 316 cases, 0 failed, `test_ota_loadtest` included; web 33 tests, 0 failed; `controller-stm32-blackpill` 158,188 B / 28,852 B, `-a` and `-b` 160,748 B / 29,052 B, `stm32-bootloader` 8,100 B of 16,368 B; the stock `controller` identical to `b13bf6c`'s.

**Source:** `.github/workflows/fork-ci.yml`; `fork/scripts/ci/`; https://github.com/pvyleta/gaggimate/pull/1

### L-183

- **Section:** 6. The STM32 port (controller on the BlackPill)
- **Status:** VERIFIED (GitHub and SonarQube Cloud APIs, the pull requests)

**The fork's merge gate (T-39, 2026-12-08; since 2026-12-09 the check `claude-review` replaces `CodeRabbit`, D-21).** Ruleset `master merge gate` (id 29035421) on `master`: a pull request is required (squash only), with one approving review (stale approvals dismissed on push), every conversation resolved and the checks `ci-gate` (app 15368), `CodeRabbit` (347564), `SonarCloud Code Analysis` (12526) and `CodeQL` (57789) (since 2026-12-09 `claude-review` (app 15368) in place of `CodeRabbit`, D-21); no deletion or force push. Repository admins may bypass it on a pull request only (the API reports `current_user_can_bypass: pull_requests_only`), so nobody can push `master`, also not with the owner's token. The repository allows squash merges only, allows auto-merge and deletes merged branches. SonarQube Cloud: organization `pvyleta`, project `pvyleta_gaggimate`, analysis in CI, free plan (only `master` and pull requests into it), coverage left out. **Gate tests:** the docs-only PR 4 merged by itself 9 s after CodeRabbit approved it; PR 5 (a compile error) stayed blocked with auto-merge on although CodeRabbit approved it; PR 6 (one open review thread, all four checks green) stayed blocked with auto-merge on, and a plain merge was refused. A CodeRabbit approval counts (SQ-06 Q2). **Limits:** the `CodeRabbit` check is green whether or not CodeRabbit objects, so the approval and the threads are what hold a pull request; CodeRabbit does not approve a pull request that changes `reviews.auto_approvals`, and its change request blocks even with no approval required, so PR 3, which introduced the settings, was merged with the owner's admin bypass; PR 3 took 8 review rounds of about 10 minutes; CodeRabbit may approve while points outside the changed lines stand (PR 4); a pull request that cannot read `SONAR_TOKEN` stays blocked; a pull request can change `fork-ci.yml` and `.coderabbit.yaml` that judge it, which only the review instructions watch. The CodeRabbit limits held until D-21; since then the Claude review runs its script and rules from the base commit and never approves a change to them, while a pull request can still change `fork-ci.yml` and `claude-review.yml`.

**Source:** https://github.com/pvyleta/gaggimate/pull/3; `.coderabbit.yaml`; AGENTS.md (Git workflow); SQ-06 section 7
