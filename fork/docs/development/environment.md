# Development environment

How the fork's tools are set up: the owner's Windows PC, WSL2 for the two simulators, the GitHub repository with its CI,
reviewers and merge gate, and Claude Code. For each tool it gives the version in use, how it was installed, why it is
needed and since when, so that a new PC or a new fork can be set up from it and a broken one understood. It is for
anyone, person or agent, who builds, tests or reviews the fork.

Versions, settings, secrets and labels were read on the owner's PC and on GitHub on 2026-12-10, unless a row gives
another date. Related: [troubleshooting.md](troubleshooting.md) (gotchas), [testing.md](testing.md) (the simulators) and
[git-workflow.md](git-workflow.md). How the set-up came about, with its measurements, is in the
[lab notebook](../lab-notebook/README.md).

**Keep this file current.** Whoever installs, removes or upgrades a tool, a package, an environment variable, a WSL
package, a CI job, a GitHub setting, a secret, a label, a ruleset, a reviewer or a Claude Code setting updates this file
in the same pull request: what, which version, how, why and the date ([AGENTS.md](../../../AGENTS.md), Documentation
conventions). Mark anything proposed but not done as not done.

## 1. What runs where

| Work | Where | Section |
|---|---|---|
| Firmware builds (`python -m platformio run`) | Windows, Git Bash | 2.2 |
| Host tests (`-e native`) | Windows with WinLibs GCC, without the OTA load test; every suite on CI's Linux | 2.3 |
| C/C++ formatting (clang-format 20.1.8) | Windows, Git Bash; CI's `format` job | 2.4 |
| Web UI bundle (`scripts/build_webui.sh`) | Windows, Node | 2.5 |
| Flashing, serial logs, SWD reads | Windows: the ST-Link and the boards' USB ports | 2.6 |
| Compiler cache (ccache) | Windows, through user environment variables | 2.7 |
| Display simulator and BlackPill simulator | WSL2 Ubuntu; the images are built on Windows | 3 |
| CI, reviewers, merge gate | GitHub Actions, the Claude review, SonarQube Cloud, CodeQL | 4 |
| Agent sessions | Claude Code desktop app | 5 |

## 2. The Windows PC

The fork is developed on Windows 11. Agents work in Git Bash (Claude Code's Bash tool) and PowerShell. In PowerShell,
`bash` is WSL's launcher (`%LOCALAPPDATA%\Microsoft\WindowsApps\bash.exe`), not Git Bash: run the repository's scripts
from Git Bash, except `fork/scripts/sim.sh`, which works from both.

### 2.1 Base tools

| Tool | Version | Since | Install | Why, and notes |
|---|---|---|---|---|
| Git for Windows (Git Bash) | 2.55.0 | 2026-12-05 | its installer | `core.autocrlf=true` in the system config (2.8). `git push` goes through Git Credential Manager (`credential.helper=manager`, Git for Windows' default), whose sign-in also pushes workflow files. |
| GitHub CLI `gh` | 2.103.3 | 2026-12-05 | its installer, then `gh auth login` (HTTPS, keyring) | Token scopes `repo`, `read:org`, `gist`, `project` and `workflow`. The first three, `gh`'s default, were enough for every call, repository settings and rulesets included; `project` was for the project board (`gh project`), closed on 2026-12-30. `git push` does not use this token. If git is set to use it (`gh auth setup-git`), it needs `workflow` (`gh auth refresh -s workflow`), or pushes that change `.github/workflows/` are refused. Always pass `-R pvyleta/gaggimate`: `gh` can pick upstream. |
| Python | 3.13.14, Microsoft Store | 2026-12-05 | Microsoft Store | Runs PlatformIO and every script (2.2). |
| Node.js, npm | 26.13.1, 11.20.0 | not recorded | its installer | The web app (2.5). CI uses `.nvmrc` (`lts/krypton`, Node 24); Node 26 also works. |
| WinLibs GCC (MinGW-w64, UCRT) | GCC 16.2.0, ccache 4.14.2 | 2026-12-06 | `winget install BrechtSanders.WinLibs.POSIX.UCRT` | The host tests (2.3) and the compiler cache (2.7). |
| clang-format, git-clang-format | 20.1.8 | 2026-12-08 | pip, then copied to `~/bin` | 2.4 |
| WSL2 with Ubuntu | Ubuntu 26.04 (read 2026-12-08) | 2026-12-08 | `wsl --install` | The simulators (3). |
| EEZ Studio | 0.29.0 | not installed yet | its installer from eez-open/studio's GitHub releases | Generates the wide display's UI code: `bash fork/scripts/dev/build_wide_ui.sh` (set `EEZ_STUDIO` if it is not found). 0.29.0 regenerates upstream's committed UI code unchanged after clang-format (checked 2026-12-15, #371), so stay on it. On Linux the AppImage, extracted (`--appimage-extract`), runs headless under `xvfb-run`. |
| lv_font_conv | 1.5.3 | run with `npx`, not installed | npm | Makes the drinks screens' fonts (`python fork/ui-wide/drinks/tools/gen_assets.py`, #384, 2026-12-18), which also needs Playwright and Pillow for the icons. Only after changing a font or an icon; the output is committed. |
| Claude Code CLI | comes with Claude Code | not recorded | at `%USERPROFILE%\.local\bin\claude.exe`, not on PATH | `claude setup-token` (4.5) and the optional local review (4.3). |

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
  PlatformIO and the scripts crash on some characters. The repository's build scripts set it themselves. It is not a
  user environment variable.
- **First builds download** into `%USERPROFILE%\.platformio`, so run them in the background:
  - `espressif32@6.12.0` (`platformio.ini`): the first stock build took about 30 minutes, mostly downloading.
  - `ststm32@20.1.0` with `toolchain-gccarmnoneeabi@~1.120301.0` (GCC 12.3.1, pinned in `fork/platformio.ini`: the
    platform's GCC 7.2 is too old for C++17): about 15 minutes.
  - `tool-openocd` and `tool-esptoolpy` 4.9.0 come with them.
  - The first controller build pip-installs `grpcio` and `grpcio-tools` for nanopb into the user Python.
- **One PlatformIO run per working tree at a time.** Two sessions building in one tree made builds fail. Unset
  `PLATFORMIO_BUILD_FLAGS` after a fault-injection build.

Python packages in the user site, all installed with the owner's yes:

| Package | Version | Since | Needed by | Install |
|---|---|---|---|---|
| `platformio` | 6.2.0 | 2026-12-05 | every build | above |
| `intelhex`, `cryptography` (with `cffi` 2.1.1, `pycparser` 3.12), `ecdsa`, `PyYAML`, `bitstring` (with `tibs` 2.0.2), `reedsolo` | 2.3.0, 51.0.1, 0.19.2, 6.0.4, 5.0.0, 1.7.0 | 2026-12-07 | esptool 4.9.0, which flashes the module over USB. `tool-esptoolpy` ships without the packages its `pyproject.toml` lists, and esptool does not start without `intelhex`. `espsecure` needs `cryptography` and `ecdsa`, `espefuse` needs `PyYAML`, `bitstring` and `reedsolo`. Each version is within that file's bounds. | `python -m pip install --user intelhex cryptography "ecdsa>=0.16.0" "PyYAML>=5.1" "bitstring>=3.1.6,!=4.2.0" "reedsolo>=1.5.3,<1.8"` |
| `pyserial` | 3.5 | before 2026-12-07 | esptool, and the bench log readers in `fork/scripts/bench/` (`esp_log.py`, `stm32_log.py`, `esp_hold_reset.py`) | was already there |
| `websocket-client` | 1.9.2 | 2026-12-08 | `fork/scripts/bench/gm.py` | `python -m pip install --user websocket-client` |
| `grpcio`, `grpcio-tools` | 1.86.0 | the first controller build | nanopb's generator | the build installs them |
| `markdown-it-py`, `mdurl` | 4.3.0, 0.1.2 | not recorded | `fork/scripts/ci/check_doc_refs.py` (4.2) | `python -m pip install --user --require-hashes -r fork/scripts/ci/doc-refs-requirements.txt` |
| `clang-format` | 20.1.8 | 2026-12-08 | 2.4 | 2.4 |

Check with `python -m pip check` and `python ~/.platformio/packages/tool-esptoolpy/esptool.py version`. When the esptool
packages went in (2026-12-07), `esptool.py version` printed 4.9.0, `espsecure.py --help` loaded,
`espefuse.py --chip esp32s3 --virt summary` and `check_error` ran to the end on a virtual chip (exit 0), and `pip check`
found no broken requirements (VERIFIED).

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
- **Why 20.1.8:** versions 14 to 23 were compared on upstream's 376 C/C++ files, and 20.1.8 leaves 369 of them
  unchanged. From 21 on, `.c` files miss the `Language: Cpp` section of `.clang-format` and are reflowed to 80 columns.
  CI's `format` job pins the same version, and `fork/scripts/ci/check_format.sh` refuses any other. VS Code's C/C++
  extension bundles a 23.x: do not format with it.
- How to use it: [AGENTS.md](../../../AGENTS.md), Commands. Never upstream's `scripts/format.sh`: it reformats files it
  means to exclude and skips `fork/` and `test/`.
- The web app formats with Prettier: `npm run format` in `web/`.

### 2.5 Web UI bundle

- `bash scripts/build_webui.sh` (Git Bash) runs `npm ci` and `npm run build` in `web/`, gzips the output and embeds it
  in `src/display/webassets/` (git-ignored) with `scripts/embed_webui.py`. Every display build and the display simulator
  need it. Run it again whenever `web/src` changed: `pio run` never rebuilds it.
- The browser tests in `fork/web-tests/` have a package of their own, so that upstream's `web/package.json` and lock file
  stay as they are: `@playwright/test` 1.66.1, pinned exactly because each version needs its own browsers
  (`npx playwright install`, kept in `%LOCALAPPDATA%\ms-playwright`). Added 2026-12-23 (#403); how to run them is in
  [testing.md](testing.md) section 2.5.
- `npm ci` first deletes `web/node_modules`. A running `npm run dev` locks a `.node` file there and the delete stops
  halfway. Stop the dev server first. To repair a broken tree, run `npm install` in `web/`.

### 2.6 Flashing and serial ports

- **ST-Link** (a V2 clone, USB ID `0483:3748`, wired to the BlackPill's SWD pins; since 2026-12-06): Windows needs the
  WinUSB driver on it. Install it with Zadig (zadig.akeo.ie, admin): Options > List All Devices, pick "STM32 STLink",
  choose WinUSB, Install Driver. Without it Windows shows code 28 and OpenOCD fails with "open failed". OpenOCD itself
  comes with PlatformIO (`tool-openocd`); the STM32 envs use `upload_protocol = stlink`. No DFU driver is needed.
- **Module:** its USB-C port (a CH343 USB-serial chip) shows up as a COM port with no extra driver (COM3 on the owner's
  PC). It carries flashing and the module's log. Always pass `--upload-port`, or PlatformIO may pick the BlackPill's
  port.
- **BlackPill USB-C:** a USB CDC port, for its log (COM4 on the owner's PC). Plug it straight into the PC: behind a hub,
  Windows once failed to see it again after a reset (L-155).
- Check what is connected:
  `Get-PnpDevice -PresentOnly | Where-Object InstanceId -match 'VID_0483|VID_1A86|VID_303A'`.
- The live machine: Windows resolves `gaggimate.local` (mDNS) with no extra setup, while the module is on Wi-Fi.

### 2.7 Compiler cache (ccache)

PlatformIO's compiles can go through ccache. With a warm cache a full rebuild of `display-headless-n16r8` takes under a
minute instead of three to four, the images hold the same code, and a fresh worktree gets nearly every file from the
cache (measurements of 2026-12-08, 2026-12-09 and 2026-12-30 in the lab notebook). An ESP32 image built from another
worktree's cache entries differs in the ELF file's SHA-256 it carries, because debug information names that worktree. The
hook and its set-up script are in the repository, `fork/scripts/dev/pio_ccache.py` and
`fork/scripts/dev/setup_ccache.ps1`:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File fork\scripts\dev\setup_ccache.ps1 -DryRun   # what it would change
powershell -NoProfile -ExecutionPolicy Bypass -File fork\scripts\dev\setup_ccache.ps1           # do it
```

The script does nothing, and says so, when `ccache` is not on PATH, and a second run changes nothing. It leaves other
lines of an existing `ccache.conf` and other entries of `PLATFORMIO_EXTRA_SCRIPTS` alone. `-NoEnv` skips the environment
variables, for a test with `-CcacheDir <throw-away folder>`. Its tests:
`python -m unittest discover -s fork/scripts/dev -p "test_setup_ccache.py"` (they use a fake user environment and
throw-away folders). What it sets up:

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
   - `-DLV_CONF_PATH` holds the checkout's full path. The hook leaves it out of the hash and hashes the file it names
     instead; otherwise ccache runs the preprocessor on every file of a display build in a new worktree.
   - The command lines stay as they are, so SCons does not rebuild everything when ccache is switched on or off, and
     `compile_commands.json` does not change.
3. Two user environment variables, set with `[Environment]::SetEnvironmentVariable(<name>, <value>, 'User')`:
   - `PLATFORMIO_EXTRA_SCRIPTS=pre:<the copied hook, with forward slashes>`. If the variable already holds other
     scripts, they stay, one entry per line: PlatformIO adds the variable to a project's own `extra_scripts` after a new
     line and then splits at new lines only, so a comma would glue two names into one.
   - `CCACHE_DIR=%USERPROFILE%\.ccache`, outside AppData on purpose (2.8).
4. `%CCACHE_DIR%\ccache.conf` holds `base_dir = <the folder that holds the main checkout, forward slashes>` and
   `hash_dir = false`. Worktrees inside the main checkout (`.claude\worktrees\`) and next to it (`..\gaggimate-<name>`)
   then share one cache. A worktree anywhere else gets nothing from it for the display envs. The script finds the main
   checkout through `git rev-parse --git-common-dir`, so it gives the same answer from any worktree. ccache rewrites
   every path under `base_dir` relative to the build's folder, and the user profile, which holds `~\.platformio`, would
   be too wide: where the checkout sits directly in it or in a drive's root, the script takes the checkout's own folder.
   `-BaseDir <folder>` sets another.
5. Restart the Claude app, VS Code and open terminals: they read environment variables only when they start.

Use: `ccache -s` shows the statistics. `CCACHE_DISABLE=1` skips it for one build. Deleting `PLATFORMIO_EXTRA_SCRIPTS`
turns it off. ccache refuses files with `.incbin` (the embedded web UI and controller images), so those are always
compiled and never go stale.

**The owner's PC (read 2026-12-10)** runs the cache as set up by hand on 2026-12-08, before the script existed:
`CCACHE_DIR=%USERPROFILE%\.ccache` with the `hash_dir` above, a `base_dir` that was the main checkout's own folder until
2026-12-30 and is the folder that holds it since then (#637, changed by hand in `ccache.conf`), and
`PLATFORMIO_EXTRA_SCRIPTS=pre:%USERPROFILE%/bin/pio_ccache.py`, a copy of the hook as of 2026-12-30 (#637). The
switch to the script's set-up waits for the owner (T-59): run the script with `-DryRun` and read it (it would copy the
hook into `~\.ccache`, update the hook's path in the comment of `ccache.conf` and point `PLATFORMIO_EXTRA_SCRIPTS`
there; `CCACHE_DIR` and `base_dir` stay as they are, so the warm cache stays valid), run it for real, restart the Claude
app, VS Code and the terminals, then delete `~\bin\pio_ccache.py`. Not checked yet: the script itself against the real
user environment.

Not set up (looked at on 2026-12-08; lab notebook): more PlatformIO jobs (it already runs one per core), Defender
exclusions for builds, a Dev Drive, and ccache in CI.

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
  CRLF". `.gitattributes` keeps `*.sh` LF, and `fork/sim-stm32/.gitattributes` keeps the BlackPill simulator's files
  LF, because bash and Renode reject CRLF. A script that edits a file must keep its line endings (Python:
  `newline=""`). `sed -i` turns a CRLF file into LF without a word.
- **Git Bash rewrites arguments that look like paths** (`/api/status` becomes `C:/Program Files/Git/api/status`). Set
  `MSYS_NO_PATHCONV=1` for that one command, or drop the leading slash. Do not export it: scripts that pass `/c/...`
  paths to Python, such as `scripts/build_webui.sh`, then fail with `C:\c\...`.
- **Windows does not keep the executable bit.** A new script needs `git update-index --chmod=+x <file>`.

## 3. WSL2 for the simulators

The display simulator needs POSIX sockets and SDL2, and Renode runs best on Linux, so both simulators run in WSL2. The
firmware images and the web UI bundle are still built on Windows, through WSL interop, so they carry the real version.
`fork/scripts/sim.sh` does all of this; [testing.md](testing.md) and AGENTS.md (Testing) say how to use it.

| Piece | Version | Where | Installed by |
|---|---|---|---|
| WSL2 with Ubuntu and WSLg | Ubuntu 26.04 (read 2026-12-08) | the distribution `Ubuntu` | `wsl --install` in an admin PowerShell, then a user name at the first start (2026-12-08). No `.wslconfig` or `wsl.conf` changes are needed. |
| apt packages `build-essential libsdl2-dev nodejs python3-venv python3-pil rsync` | Ubuntu's (`rsync` 3.4.1 ships with 26.04) | the system | `bash fork/scripts/sim.sh setup`. `nodejs` since 2026-12-23 (#400): a sim test runs the web UI's save logic, and the Windows Node is not on WSL's path |
| PlatformIO, for the display simulator | unpinned; 6.2.0 is known to work | venv `~/.venvs/pio` | `sim.sh setup` |
| `websocket-client`, for `sim.sh test` | 1.8.0 | `~/.venvs/pio` | `sim.sh setup`; `sim.sh test` installs it when it is missing |
| Renode, for the BlackPill simulator | 1.17.1 Linux portable, SHA-256 pinned in `fork/scripts/sim.sh` | `~/.local/opt/renode_1.17.1-portable` | `bash fork/scripts/sim.sh stm32 setup` (2026-12-08) |
| Robot Framework, for `renode-test` | Renode's `tests/requirements.txt` | venv `~/.venvs/renode` | `sim.sh stm32 setup` |
| STM32F40x register descriptions | SHA-256 pinned in `fork/sim-stm32/run.sh` | `~/.cache/gm-sim/` | the first BlackPill simulator run, which needs internet once |

- `sim.sh setup` runs apt as root through Windows interop (`wsl.exe -u root`), so it asks for no password and an agent
  can run it. A plain `sudo apt` in WSL does ask.
- Renode's portable build bundles .NET, so it needs no apt packages beyond the ones above.
- Build output goes to `~/.cache/gm-sim/<checkout>-<hash>/` inside WSL, so Windows and WSL never share a `.pio` folder.
  The display simulator is compiled from a copy of the checkout in that folder's `tree/` (about 25 MB), which every
  build first brings up to date with `rsync`, because WSL reads the Windows disk slowly. The simulator still runs in the
  checkout, so `sim_data/` stays there. Edit the checkout, never the copy. The folders of deleted worktrees stay until
  removed by hand.
- The `stm32` commands also run on plain Linux, as in CI's `stm32-sim` job (4.2): there, and for a checkout on WSL's own
  disk, the images are built with that machine's PlatformIO instead of Windows'.
- If WSL2 is not available, Renode's Windows portable build works too
  ([fork/sim-stm32/README.md](../../sim-stm32/README.md), Fallback). The display simulator itself:
  [sim/README.md](../../../sim/README.md).

Gotchas that `sim.sh` already handles: `wsl.exe` without `-e` hands its command line to a login shell that expands it
again; Git Bash needs `MSYS_NO_PATHCONV=1` for `wsl.exe`, and WSL hands that variable on to the Windows programs it
starts, so `sim.sh` unsets it before it builds anything in Git Bash; Linux git cannot read a worktree made by Windows
git; the web UI bundle must be built on Windows. `wsl -l -v` prints UTF-16 (pipe it through `tr -d '\0'`). The first
start after a long apt run can take over 30 s.

## 4. GitHub

### 4.1 The clone and the repository settings

**The clone.** The fork is public, made from `jniebuhr/gaggimate` with `gh repo fork`. Clone it shallow, out of
OneDrive: `git clone --depth 1 https://github.com/pvyleta/gaggimate.git`, then
`git remote add upstream https://github.com/jniebuhr/gaggimate.git`. Never unshallow it: the full history is about
955 MB. The clone fetches only `master`. Fetch another branch with an explicit refspec, or no `origin/<name>` is made:
`git fetch origin +refs/heads/<name>:refs/remotes/origin/<name>`.

`fork/scripts/ci/check_format.sh` (through `fork_files.sh`) and the upstream merge need, in both histories, the commit
where the fork last took upstream's code: `git merge-base HEAD upstream/master`. The branch `upstream-base` names it,
and each upstream merge moves it ([upstream-merge.md](../runbooks/upstream-merge.md)); it is the newest commit in
that page's section 8. Deepen both histories to just before it:
`git fetch --shallow-since=2026-11-20 origin master`, then `git fetch --shallow-since=2026-11-20 upstream master`. Any
date before that commit works.

Commits use a repository-local `user.name` and `user.email`, the email being the account's GitHub noreply address.
`.git/info/exclude` in the main checkout lists `.worktrees/`, `.claude/worktrees/` and `.claude/settings.local.json`.

**Settings:**

| Setting | Value | Since | Why |
|---|---|---|---|
| Merge methods | squash, and merge commits; no rebase | 2026-12-08 | Merge commits are for upstream merges only ([ADR 20](../adr/0020-merge-commits-allowed-for-upstream-merges.md)); every other pull request is squashed. |
| Auto-merge | allowed | 2026-12-08 | Agents turn it on for every pull request ([git-workflow.md](git-workflow.md)). |
| Merged branches | deleted | 2026-12-08 | |
| Discussions | on, GitHub's default categories | 2026-12-23 | Questions go to Q&A; the New issue page links there (`.github/ISSUE_TEMPLATE/config.yml`). |
| Squash commit | titled after the pull request (or its only commit); the body lists the commits | | |
| Secret scanning, push protection | on | | |
| Dependabot security updates | off | | |
| Actions | on, all actions allowed, SHA pinning not required | 2026-12-08 | CI (4.2). |
| Workflow token | read-only by default; may approve pull requests | approval: 2026-12-09 | The Claude review's approval comes from `github-actions[bot]` ([ADR 21](../adr/0021-a-claude-review-replaces-coderabbit-in.md)). |
| Code scanning | CodeQL default setup, weekly; actions, c-cpp, csharp, javascript-typescript, python | 2026-12-08 | 4.3 |

Only the owner can push a workflow that uses the token's right to approve: a pull request from a fork gets a read-only
token, and the upstream workflows that ask for `pull-requests: write` are disabled. The exception is `fork-cla.yml`, which
anybody can start (`pull_request_target`): its token can only set a commit status, and it never checks out the code.

**Workflows** (state read 2026-12-24):

| Workflow | File | State | What |
|---|---|---|---|
| Fork CI | `fork-ci.yml` | active | The fork's checks (4.2). |
| Fork sim nightly | `fork-sim-nightly.yml` | active | The whole BlackPill simulator suite on `master` (4.2). |
| Claude review | `claude-review.yml` | active | The required review and approval (4.3). |
| Fork upstream reviews | `fork-upstream-reviews.yml` | active | Hourly: copies new review comments, reviews (one without text only when it approves or requests changes), comments, closes and merges of the owner's upstream pull requests, open or closed in the last 7 days, into the issue "Review comments on upstream pull requests", each in a code block so it pings no one and links nothing back. The Claude scheduled task "Upstream PR review comments" (set up 2026-12-23 in the owner's claude.ai project, daily 19:13 UTC, a new thread each run) handles them and marks each with a :+1:. Closing the issue does not stop the copies; disabling the workflow does. |
| Upstream merge check | none (Claude scheduled task) | active | "Merge upstream changes" (set up 2026-12-26 in the owner's claude.ai project, Mondays 10:39 Prague time, a new thread each run): merges new upstream commits by [upstream-merge.md](../runbooks/upstream-merge.md) and opens the pull request. It does nothing while an issue with "Merge upstream" in its title is open. |
| CodeRabbit trigger | `fork-coderabbit.yml` | active | Posts `@coderabbitai review` on every push to a pull request into `master` or a `feature/*` branch (4.3, ADR 51); its required job `coderabbit` waits while CodeRabbit's review runs (ADR 52). Also when the base branch changes (4.3), and an edited title or description runs `coderabbit` again without asking CodeRabbit. |
| Claude | `claude.yml` | disabled manually | The Claude GitHub Action, on the owner's `@claude` only (4.3). Disabled 2026-12-12: in over 1,200 runs it never completed one, and every comment and review started a skipped run. |
| CodeQL | none (default setup) | active | 4.3 |
| `check.yml` | `check.yml` | active | Upstream's: `platformio check` on the stock `display` (not blocking) and `controller` envs. |
| OTA test bench | `ota-testbench.yml` | disabled manually | Upstream's OTA download tests and load test. Disabled 2026-12-12: Fork CI's `native` job runs the same suites, the load test included. |
| Build, Build Nightly | `build.yml`, `build-nightly.yml` | disabled manually | Upstream's: they publish releases and need upstream's signing and update-server secrets. |
| Deploy PR Preview | `pr-flash.yml` | disabled manually | Upstream's: it deploys previews with `contents: write` and `pull-requests: write`. |
| Fork APK | `fork-apk.yml` | active (2026-12-11) | The fork's phone app (#325, releasing.md section 10): builds the `fork` Android build type when a release is published and attaches the APK; `contents: write` only in its publish job. JDK 21 (Temurin), the runner's Android SDK, Node from `.nvmrc`. |
| Fork Pages | `fork-pages.yml` | active (2026-12-11) | The install guide in `fork/site/`, published to GitHub Pages on a push to `master` that changes it, on a published release or test build and by hand (see the install guide below). |
| Fork PR conflicts | `fork-pr-conflicts.yml` | active (2026-12-19) | After every push, for the pull requests into and from the pushed branch: Claude Sonnet merges the base into a conflicted pull request of the owner's, or the pull request gets the `conflict` label and a comment ([ADR 49](../adr/0049-a-workflow-resolves-merge-conflicts.md)). Pushes through the Claude GitHub App. The resolve job runs in a `workflow_dispatch` run that the check job starts on `master` (claude-code-action refuses push events), with `allowed_bots: github-actions`; check and resolve have `pull-requests: write` for the label and comment (#398). Leaves a conflict in a safety or merge-gate file to a person, Claude may push only to the pull request's own branch and only changes to the conflicted files (a pre-push hook checks), and a run started by hand with a number tries a labelled pull request again (#437). |
| Fork CLA | `fork-cla.yml` | active (2026-12-28) | The status `CLA` on pull requests of others than the owner: red until the author agrees to [the CLA](../../CLA.md) in a comment ([ADR 54](../adr/0054-contributors-agree-to-a-cla.md)). Not a required check. |

Upstream's workflows are disabled in the settings, not in the files. Keep them off: a new upstream workflow arrives
enabled with an upstream merge, so check after one. `fork/scripts/release/release_fork.sh` refuses to run while any
workflow that publishes releases is active on the fork.

**Secrets** (no environments and no variables):

| Secret | Set | Used by | Made with |
|---|---|---|---|
| `CLAUDE_CODE_OAUTH_TOKEN` | 2026-12-08 | the Claude review, the Claude GitHub Action and `fork-pr-conflicts.yml` | `claude setup-token` (4.5) |
| `SONAR_TOKEN` | 2026-12-08 | the `sonar` job | SonarQube Cloud (4.5) |
| `CODERABBIT_TRIGGER_TOKEN` | 2026-12-23, working since then | `fork-coderabbit.yml` | the owner's fine-grained token: this repository only, one year (4.3). Which permissions it needs is not verified |
| `MATEUINO_KEYSTORE_BASE64`, `MATEUINO_KEYSTORE_PASSWORD`, `MATEUINO_KEY_ALIAS`, `MATEUINO_KEY_PASSWORD` | 2026-12-12 | `fork-apk.yml`: the APK's signing key | `keytool` on the owner's PC, key and passwords in a folder outside the repo (back it up), releasing.md section 10.2 |

**Labels.** Work is tracked in GitHub Issues with labels
([ADR 27](../adr/0027-work-is-tracked-in-github-issues.md)). An issue's status is GitHub's own
status, not a label ([git-workflow.md](git-workflow.md#issue-status)). Besides GitHub's default labels:

| Label | Since | Meaning |
|---|---|---|
| `stock-binary-changed` | 2026-12-08 | The pull request changes the stock controller binary and says why; the `stock` job then passes (AGENTS.md hard rule 3). |
| `priority: P1`, `priority: P2`, `priority: P3` | 2026-12-09 (#221) | One on every open issue; P3 is the backlog. |
| `area: controller`, `area: bootloader`, `area: module`, `area: ci`, `area: sim`, `area: tooling` | ADR 27 (2026-12-09) | Where an issue's work lies. |
| `safety`, `needs: owner`, `needs: machine`, `on hold`, `shelved` | ADR 27 (2026-12-09) | Touches a safety path; waits for the owner's decision; waits for the owner's hands at the machine; parked; set aside by the owner. |
| `side-quest` | not recorded | A larger piece of work whose cards are sub-issues. |
| `conflict` | 2026-12-19 | The pull request does not merge into its base, and `fork-pr-conflicts.yml` could not resolve it or left it to a person: merge the base in by hand. The workflow adds and removes it ([ADR 49](../adr/0049-a-workflow-resolves-merge-conflicts.md)). |

**Dependabot** (`.github/dependabot.yml`): npm in `web/` weekly with grouped updates, npm in
`fork/web-tests/` monthly, and the Actions monthly: those of
the workflows, those of the composite actions in `.github/actions/*`, which use
`actions/cache`, `actions/setup-python` and `actions/upload-artifact` too.

### 4.2 The fork's CI

`.github/workflows/fork-ci.yml` runs on pull requests and on pushes to `master`, every job on `ubuntu-latest`. A new
push to a pull request cancels its run still going. `ci-gate` sums it up and is the check the ruleset requires. Jobs a
change does not need report as skipped.

The job `changes` decides what is needed (`fork/scripts/ci/changes.sh`), against the pull request's base or the push's
previous commit: **code** when anything but Markdown changed, **web** when something under `web/` or
`fork/web-tests/` changed, and
**stm32sim** when something the BlackPill simulator's two images or the simulator are made from changed, Markdown aside
(`platformio.ini`, `fork/platformio.ini`, `src/controller/`, `lib/`, `fork/lib/`, `fork/stm32/`, `scripts/auto_firmware_version.py`,
`fork/scripts/build/stm32_*.py` and `gm_slot_header.py`, `fork/sim-stm32/`, `fork/scripts/sim.sh`). A change to the
fork's CI (`.github/workflows/fork-*`, `.github/actions/fork-*`, `fork/scripts/ci/`), or a base that cannot be found,
runs everything.

| Job | Runs when | What it installs and runs |
|---|---|---|
| `changes` | always | Finds the base commit and decides which jobs are needed (above). |
| `format` | always | Python 3.11, `pip install clang-format==20.1.8`, fetches upstream's `master` to find the fork's own files, then `fork/scripts/ci/check_format.sh`: fails on a changed line that clang-format would rewrite and on a file the fork added that is not formatted, except the generated `fork/ui-wide/eez/`, of which only the changed lines are checked, and the drinks' generated fonts and icons (`fork/ui-wide/drinks/assets/`). A failure of `git clang-format` itself (an exit above 1, or 1 with no diff) fails it too. |
| `doc-refs` | always | Python 3.12 (for unittest's exit 5 when it ran no tests: a test file below that was renamed, moved or emptied fails the job), `markdown-it-py` from `fork/scripts/ci/doc-refs-requirements.txt` (hash-pinned), then `fork/scripts/ci/check_doc_refs.py`: fails on an ID in a source file that the docs do not define ([ADR 18](../adr/0018-helpful-ids-stay-in-code-comments.md)) and on a relative link in the fork's Markdown (`fork/`, `AGENTS.md`, `CLAUDE.md`) that points at no tracked file. Also the host tests of `check_doc_refs.py`, `claude_review.py`, `shard_robot.py`, the shards of `fork/scripts/sim_tests/run_suite.py` (`test_shard_sim.py`), `fork/scripts/dev/install_needs_owner.py` (the install gate of AGENTS.md hard rule 5), `fork/scripts/build/test_slot_layout.py` (the Python copies of the slot header layout against `gm_slots_logic.h`) and `fork/scripts/build/test_merge_module_image.py` (the module's first-install image). Also the tests of `fork/scripts/bench/gm.py` and `drill.py` (`pip install websocket-client==1.8.0`), `check_upstream_stock.py` and `fork/scripts/dev/prepare_checkout.py`. Also `check_wide_ui.py` and its tests: the wide display's generated UI declares the same screens, variables and actions as upstream's ([ADR 47](../adr/0047-a-wide-touch-display-replaces-the-module.md)). Also the tests of `coderabbit_wait.py` ([ADR 52](../adr/0052-the-gate-waits-for-a-running-coderabbit-review.md)) and `upstream_reviews.py` (#420). Also Node from `.nvmrc` and `node --test "fork/site/stlink/test/*.test.js"`: the install guide's browser ST-Link flasher against a simulated ST-Link and STM32F411, and `node --test "fork/site/module/test/*.test.js" "fork/site/flash/test/*.test.js"`: the flash page's Wi-Fi password button against a simulated serial port, and its version list (2026-12-28, #356). Also the tests of `fork/scripts/release/site_firmware.py`, which picks the versions that page offers. |
| `stm32` | code | `fork/scripts/ci/build_report.sh` builds `controller-stm32-blackpill`, its slot builds `-a` and `-b`, `stm32-bootloader`, and the test-fault builds `controller-stm32-blackpill-faulttest` and `-faulttest-a`, and reports their flash, RAM and image sizes in the job summary. It fails if `nm` finds `gm_test_fault_poll` in a daily image or not in a test-fault one (the two test-fault builds and the check added 2026-12-11, #235). |
| `stock` | code, pull requests only | `fork/scripts/ci/compare_images.sh <base> controller`: fails if the stock controller differs from the base's, unless the pull request has the label `stock-binary-changed`. |
| `module` | code | Node from `.nvmrc`, then `scripts/build_webui.sh`, `fork/scripts/build/build_controller_images.sh` and `display-headless-n16r8`, then merges the module's first-install image (`fork/scripts/build/merge_module_image.py`) and uploads it as the artifact `display-headless-n16r8-factory`, kept 7 days. The same for the wide display, `display-wide-191`, and `build_report.sh` fails if a display image other than the demo's holds the simulator's controller. Also builds the desk demo, `display-wide-demo`, and keeps nothing of it. The artifacts are for the bench only: they hold the merge with the base branch and are stamped `v0.0.0-g<merge commit>` ([wide-display.md](../hardware/wide-display.md) section 5 says what to install). |
| `native` | code | Every host test suite (`python3 -m platformio test -e native`), with the OTA load test against `test/ota_common/chaos_server.py` (port 8765, 60 iterations). |
| `sim` | code | apt `libsdl2-dev` (from universe, which the job enables because the `ubuntu-26.04` runner image does not, #215), `pip install websocket-client==1.8.0`, Node from `.nvmrc`, `build_webui.sh`, `display-sim`, then `fork/scripts/sim_tests/run_suite.py`: the simulator headless, the black-box tests against it. The same tests against `display-sim-wide`, the wide display's simulator (`GM_SIM_ENV`). Each simulator's tests are split over several runners, two for the plain one and three for the wide one (`run_suite.py --shard`, balanced by `fork/scripts/sim_tests/weights.txt`, since 2026-12-30, #588). A sixth runner builds `display-sim-wide-panel`, the wide display's own driver on a stand-in panel, and runs only `PanelDriverTests` (`run_suite.py -k`, since 2026-12-30, #629). Limit 30 minutes per runner. |
| `stm32-sim` | stm32sim | The BlackPill simulator's Robot tests without the ones tagged `slow`, in two shards on two runners ([ADR 25](../adr/0025-ci-runs-the-blackpill-sim-robot.md)); below. Limit 30 minutes per shard. |
| `web` | web | `npm ci`, `npm run lint:check`, `node --test`, `npm run build`. Among the tests, `web/test/catalogs.test.js` fails on a message in `web/src` that is in no `web/src/locales/*/messages.po`, which the built UI would show as its ID; `npm run i18n:extract` adds it. Empty translations pass. |
| `web-browser` | web | `npm ci` in `web/` and `fork/web-tests/`, `npx playwright install --with-deps chromium firefox webkit` (universe enabled first, as in `sim`), then `npm test`: the built web UI in the three browsers against a mocked machine. A failed test runs once more with a trace; when the job fails, the report with screenshots and traces is the artifact `web-browser-report`, kept 14 days. |
| `cppcheck` | code | `pio check` (cppcheck) on the STM32 env over the controller-side files the fork added (`fork/scripts/ci/cppcheck_fork.sh`): fails on a medium or high finding, not on a low one. Upstream's `check.yml` covers `src/controller` and `src/display` on the ESP32 envs. |
| `sonar` | `SONAR_TOKEN` is set; pushes to `master` and pull requests into it | A compile database and a build of `controller-stm32-blackpill`, the fork's display files from the compile database of `display-wide-191` (no build), then `SonarSource/sonarqube-scan-action` (v8.5.1, pinned by SHA) with `sonar-project.properties`. It restores the `module` job's PlatformIO cache, which holds both toolchains, and does not save it. Not limited to code changes: its quality gate is a required check, so a documentation-only pull request needs it too. SonarQube Cloud's free plan analyses only `master` and pull requests into it. |
| `ci-gate` | always | `jq` over the other jobs' results: fails if any failed or was cancelled. It runs whatever happened before it, because a required check that is skipped counts as passed. |

**How images are compared.** `compare_images.sh <base> [env...]` builds the base and the head one after the other in
the same temporary folder, with `GM_BUILD_VERSION=v0.0.0-gcompare` and `SOURCE_DATE_EPOCH` set to the base commit's
time, because a build's paths, version stamp and time end up in its image. Without envs it compares the stock
controller, the STM32 controller, its two slot builds and the bootloader. ESP32 images that differ only in the ELF
file's SHA-256, and in the checksum and digest after it, count as identical (`fork/scripts/ci/image_diff.py`): the ELF
file's debug information changes when source lines move although the code does not. Every other byte has to match. It
builds committed changes only.

**The BlackPill simulator in CI.** The steps of `stm32-sim` are the composite action
`.github/actions/fork-stm32-sim-shard`: the `stm32` job's PlatformIO cache; the Renode download and the STM32F40x
register descriptions cached under a key made of their pinned checksums; `bash fork/scripts/sim.sh stm32 setup`; then
`bash fork/scripts/sim.sh stm32 test --jobs $(nproc) --shard <n>/2`, which builds the two images and the test-fault
slot A image (`controller-stm32-blackpill-faulttest-a`) with the runner's PlatformIO and runs this shard's files of
`fork/sim-stm32/tests/`, one per CPU at once.
`fork/scripts/ci/shard_robot.py` gives every file to exactly one shard, split by the seconds in
`fork/sim-stm32/tests/weights.txt`, longest first; a file the weights do not list still runs, with a default weight.
The weights (measured on CI runners on 2026-12-10) give each shard about 1,260 s of Robot files, and the two shards'
jobs took 6.6 and 9.4 minutes that day (lab notebook). The test run prints a heartbeat line every 60 s (the Robot files
running, their CPU time, the newest output) and stops after `GM_STM32_TEST_LIMIT` seconds (1500 in CI), naming the
files still running. When a shard fails or is cancelled, its build logs and Robot results are uploaded
(`stm32-sim-results-1` and `-2`, kept 14 days). The tests wait in virtual time, so a slow runner makes them slower, not
wrong.

**The nightly run.** `.github/workflows/fork-sim-nightly.yml` shares that action. Every night at 02:17 UTC, and by hand
(`gh workflow run fork-sim-nightly.yml -R pvyleta/gaggimate`), it runs the whole suite with the slow tests (`--slow`) on
`master`, in the same two shards (job `stm32-sim-full`, limit 40 minutes, results `stm32-sim-full-results-1` and `-2`
when it fails). A scheduled run first asks `gh run list` for the last run that passed (permission `actions: read`) and
runs the tests only when `fork/scripts/ci/changes.sh` against that commit says `stm32sim=true`; a run by hand always
runs them. That step runs in bash with pipefail and fails unless `changes.sh` answers `true` or `false`, so a failed
`changes.sh` fails the run instead of passing it with no test job. It is not a required check: GitHub mails a failed scheduled run to whoever last changed the schedule. It is
the run to check before a release ([releasing.md](../runbooks/releasing.md)).

**The install guide on GitHub Pages.** `.github/workflows/fork-pages.yml` builds `fork/site/` with
`actions/jekyll-build-pages` and deploys it with `actions/deploy-pages` to `https://pvyleta.github.io/gaggimate/`, adding
the files of the last 5 releases and 3 test builds for its flash page (`fork/scripts/release/site_firmware.py`,
`fork/site/README.md`; since 2026-12-28, before that only the latest release's). It runs on a push to `master` that
changes `fork/site/`, the script or the workflow, and by hand; a published release or test build starts it again on
`master`, because the `github-pages` environment deploys only
from the default branch. It needs the repository's Pages source set to "GitHub Actions" (Settings > Pages) and the
`github-pages` environment GitHub creates with it. The `gh-pages` branch, upstream's web flasher and PR previews written
by upstream's `build-nightly.yml` and `pr-flash.yml`, is then no longer served.

**Shared set-up.** Every PlatformIO job uses the composite action `.github/actions/fork-setup-pio`: `actions/cache` for
`~/.platformio` and `~/.cache/pip` (keyed by the job's cache name, `platformio.ini` and `fork/platformio.ini`), Python
3.11, `pip install platformio==6.2.0`. With `restore-only` a job uses another job's cache without saving it, so that
each cache has one writer (`sonar`). GitHub's own actions are pinned by major version, others by SHA; Dependabot moves
them.

**Not in CI:** the tests of `fork/scripts/dev/setup_ccache.ps1`, which skip themselves off Windows. Run them on the PC
with `python -m unittest discover -s fork/scripts/dev -p "test_setup_ccache.py"`.

**The checks on the PC:** `bash fork/scripts/ci/changes.sh origin/master`, `python fork/scripts/ci/check_doc_refs.py`,
`bash fork/scripts/ci/check_format.sh <base>` (needs the deepened histories of 4.1),
`bash fork/scripts/ci/compare_images.sh <base> controller` (takes several minutes),
`bash fork/scripts/sim.sh stm32 test --jobs 8` (about 7 minutes on the owner's PC).

### 4.3 Reviewers and services

| Service | How it works | Config in the repository | Secret |
|---|---|---|---|
| Claude review | The workflow `claude-review.yml`, on every pull request ([ADR 21](../adr/0021-a-claude-review-replaces-coderabbit-in.md)). `fork/scripts/ci/claude_review.py` gathers the change and the earlier review threads; Claude Code (`anthropics/claude-code-action` v1, pinned by SHA) reads them on the owner's subscription token, the same as the Claude GitHub Action's, with read-only tools (`Read`, `Grep`, `Glob`, at most 80 turns); the script posts its findings as one review from `github-actions[bot]`. The review approves when no finding is blocking and none from an earlier round is still open, and requests changes otherwise. It reports the check `claude-review` and gives the one approving review the merge gate needs; the repository lets Actions approve pull requests for this (4.1). Model: `opus` for every pull request. Findings are short, the suggested fix folded; nits are folded into the review's text and open no thread ([ADR 34](../adr/0034-the-claude-review-runs-on-opus-and-is-terse.md), 2026-12-10). | `.github/claude-review/rules.md` (what to report, the STRICT paths, the settled points); the answer's shape is in the script | `CLAUDE_CODE_OAUTH_TOKEN` |
| Local Claude review | `bash fork/scripts/dev/local_review.sh [base-ref]` on the PC, optional and only when the owner asks for it ([ADR 38](../adr/0038-the-pc-runs-only-what-covers-the-change.md), 2026-12-11): the same rules through the local `claude` CLI (`claude` on PATH, else `~/.local/bin/claude`). It removes `ANTHROPIC_API_KEY` and `ANTHROPIC_AUTH_TOKEN` from the CLI's environment, so it never bills an API key. Committed changes only. | the same rules | none |
| SonarQube Cloud | Organization `pvyleta`, project `pvyleta_gaggimate`, public, free plan; the analysis runs in CI (job `sonar`). It reports the check `SonarCloud Code Analysis`. No coverage is measured, so coverage is left out of the quality gate. Findings that do not fit the fork's code are excluded in the properties file, each with its reason (below). | `sonar-project.properties` | `SONAR_TOKEN` |
| CodeQL | Default setup (Settings > Code security), not a workflow file: actions, c-cpp, csharp, javascript-typescript and python. Only the aggregate check `CodeQL` is required, not the `Analyze (...)` jobs. | none | none |
| Claude GitHub Action | `claude.yml`, with the Claude GitHub App on the repository. Disabled in the settings since 2026-12-12 (unused); enabled, it runs only when the owner writes `@claude` in a comment or review, never by itself, and not on a pull request from another repository: it reads the pull request first and ends without running the action ([ADR 41](../adr/0041-the-review-reads-its-rules-from-the-base.md), 2026-12-12). | `.github/workflows/claude.yml` | `CLAUDE_CODE_OAUTH_TOKEN` |
| CodeRabbit | GitHub App on the free open-source plan; reviews every pull request into `master` and the `feature/*` branches; its approval is not needed but its threads must be resolved, and it never requests changes ([ADR 51](../adr/0051-coderabbit-reviews-every-pull-request.md), 2026-12-23). Below 10 stars it reviews only when asked, and not when a bot asks: `fork-coderabbit.yml` posts `@coderabbitai review` with the owner's token on every push (not for Dependabot or other repositories). The free plan has a review limit; past it CodeRabbit posts a notice instead. The required check `coderabbit` (`fork/scripts/ci/coderabbit_wait.py`, from the base branch) holds the merge while a review of the pushed commit runs, at most 40 minutes, and passes when none starts within 150 s ([ADR 52](../adr/0052-the-gate-waits-for-a-running-coderabbit-review.md)). Also waits when the request for the review timed out, a change of the base branch asks again, and a newer push ends the wait for the older commit. `.claude/settings.json` still denies `coderabbit` and `cr` with `--use-credits` (5). | `.coderabbit.yaml`, `.github/workflows/fork-coderabbit.yml` | `CODERABBIT_TRIGGER_TOKEN` |

How the Claude review behaves:

- It fails, rather than skips, a draft, a pull request from another repository and one by anyone but the owner: a
  skipped required check would count as passed. The owner decides about those.
- A pull request that cannot read the secrets (from Dependabot or another fork) gets no SonarQube Cloud result either,
  and stays blocked on purpose.
- Each run uses the owner's Claude usage (the subscription's limits, not API credits: the monthly API credits do not
  cover the Claude Code GitHub Action). A push cancels the run still going for the same pull request. A very large pull
  request costs a lot of usage: split it.
- The review's text ends with the `gh run rerun` command that reviews the same commit again, for after a blocking
  finding was answered in its thread instead of fixed. A rerun of an older run, after a newer push, fails on purpose.
- The script and `rules.md` run from the pull request's base commit, so a change to them takes effect once merged. A
  base commit without the script fails the review. A
  pull request that changes the review's own files (`claude-review.yml`, `.github/claude-review/`, `claude_review.py`)
  is approved like any other
  ([ADR 37](../adr/0037-the-claude-review-approves-changes-to-itself.md)). The workflow file itself still comes from the pull request,
  a gap ADR 21 accepts: it can
  point the review at the pull request's own script and rules (ADR 37).
- `AGENTS.md` and `CLAUDE.md` come from the base commit too: the script copies them next to
  `task.md`, which names that copy as the repository's rules, so a pull request that changes them is judged by the
  ones already merged. The review runs with `--setting-sources user`, so Claude Code loads no settings, hooks or
  `CLAUDE.md` from the checkout. The pinned action also swaps the root's Claude Code files (`CLAUDE.md`, `AGENTS.md`,
  `.claude/`, `.mcp.json` and a few more) for the base branch's before Claude starts and keeps the change's copies
  under `.claude-pr/`; the flag is there because the base's settings have a hook that runs a script from the checkout
  ([ADR 41](../adr/0041-the-review-reads-its-rules-from-the-base.md)).
- Only the owner's replies in review threads reach Claude, besides the review's own earlier findings.
- A CodeRabbit "changes requested" left from before 2026-12-10 still blocks its pull request; since ADR 48 CodeRabbit
  never requests changes. Dismissing one is the owner's call:
  `gh api -X PUT repos/pvyleta/gaggimate/pulls/<n>/reviews/<id>/dismissals -f message=... -f event=DISMISS`.

Which of the fork's code SonarQube Cloud analyses (read 2026-12-24):

- **Sources:** `fork/stm32`, `fork/lib`, `fork/display` and `fork/scripts`, and `fork/wide`, `fork/ui-wide`
  and `fork/site/stlink`, `fork/site/module` (2026-12-26) and `fork/site/flash` (2026-12-28), without the generated `fork/ui-wide/eez/` and `fork/ui-wide/drinks/assets/`, and the vendored
  `fork/site/stlink/webstlink/` and `fork/site/module/qrcode/`.
  **Tests:** `test/` (with `test/fork/`), and `fork/web-tests`, `fork/site/stlink/test`, `fork/site/module/test` and `fork/site/flash/test`. An earlier
  "0 findings in the fork's files" (#91, #319) covers only the folders listed then.
- **Not listed:** `sim/` (upstream's, with a few files of the fork's), `fork/sim-stm32/`, and the install guide's pages
  and styles in `fork/site/`.
- **C++ gets rules only when the compile database compiles it.** Any other file is counted but gets no C++ rules, so its
  0 findings mean nothing; a header needs a compiled file that includes it. In the API such a file has `ncloc` but no
  `complexity`. The scan step's log names every file it analysed.
- **C++ with rules:** what `controller-stm32-blackpill` compiles (VERIFIED, the scan's log and the API, 2026-12-24), and
  the `.cpp` files of `fork/display`, `fork/wide` and `fork/ui-wide` with the headers they include (VERIFIED,
  2026-12-24: the scan of pull request 463 detected `xtensa-esp32s3-elf-g++` and analysed the 7 files; before #440 none
  of `fork/display` had rules).
- **Taint analysis for C and C++ no longer runs** (8 rules, such as path and command injection). SonarQube Cloud skips
  it when the compile database mixes two target platforms (VERIFIED, the same scan's log). Until #440 it ran on the
  BlackPill's code only and had raised no finding.
- **C++ without rules:** the BlackPill's bootloader (`fork/stm32/bootloader/` and the parts of `fork/stm32/lib/boot/` only
  it uses), all code behind `GM_STM32_SLOTS` (`gm_slots.cpp`, parts of `gm_controller_hooks.cpp`), `fork/stm32/test_fault/`,
  the headers that only upstream's display code includes (`ProfileBoilerStep.h`, `ScaledTempOffset.h`,
  `DrinksRequests.h`, `OtaTag.h`, `UpdateCheckSchedule.h`), and upstream's `src/display/` with the fork's hooks in it.

How SonarQube Cloud's findings are handled:

- A finding in the fork's files is fixed, or excluded in `sonar-project.properties` with an entry of
  `sonar.issue.ignore.multicriteria` (one rule and one path pattern each, as narrow as the reason) under a comment that
  says why the rule does not fit that code. Upstream's findings and whole files are not excluded there.
- The exclusions live in the file, not in SonarQube Cloud's UI ("accept", "false positive"), so that each is reviewed in
  a pull request, versioned with the code and kept if the project is imported again. They take effect in the next
  analysis of `master`.
- The file excludes: `cpp:S8417` (an atomic order other than `seq_cst`) in `fork/stm32/`;
  `pythonsecurity:S8707` and `S8703` (a path or an address from a command-line argument) in the bench, build and CI
  scripts; `python:S5332` (HTTP and WS) in the bench tools and the sim tests; `shell:S4790` (MD5 for a cache folder's name) in
  `fork/scripts/sim.sh`; `cpp:S5813` and `cpp:S5816` (`strlen`, `strncpy`) in the STM32 `Preferences.h`; and, since
  2026-12-24 (#440), `javascript:S7767` (`1 << 0` read as a truncation) in the browser flasher's `blackpill-flash.js`.

### 4.4 The merge gate

The ruleset "master merge gate" (id 29035421, Settings > Rules) protects the default branch. A second
ruleset, "feature merge gate" (id 30323118), protects the long-lived `feature/*` branches with the same rules and checks
except `SonarCloud Code Analysis`, which the free plan runs only for pull requests into `master`. Every workflow behind
the checks runs for pull requests into any branch, `fork-coderabbit.yml` for `master` and `feature/**`. The rules:

- no deletion and no force push;
- a pull request with one approving review, stale approvals dismissed on a push, every conversation resolved, squash
  merges or merge commits, no rebase merges;
- the checks `ci-gate`, `claude-review` and `coderabbit` (all from GitHub Actions, app id 15368; `coderabbit` since
  2026-12-23, ADR 52), `CodeQL` (57789) and
  `SonarCloud Code Analysis` (12526, `master` only). The branch need not be up to date with `master` (strict checks are off);
- bypass: the repository's admin role, for pull requests only (the API reports
  `current_user_can_bypass: pull_requests_only`). That is the owner's, never an agent's. Nobody can push `master`, not
  even with the owner's token.

The approving review is the Claude review's ([ADR 21](../adr/0021-a-claude-review-replaces-coderabbit-in.md)): agents
open pull requests from the owner's account, and nobody can approve their own. An upstream merge lands as a merge
commit, which is why the gate allows one ([ADR 20](../adr/0020-merge-commits-allowed-for-upstream-merges.md),
[upstream-merge.md](../runbooks/upstream-merge.md)). Nothing enforces which pull request uses which: agents use
`--squash` for everything else. A pull request can still change `fork-ci.yml` and `claude-review.yml`, the
workflows that judge it.

### 4.5 Setting up a new fork

The commands that set up this repository's settings and labels. For a new fork, put its `<owner>/<repo>` in place:

```bash
gh api -X PUT repos/<owner>/<repo>/actions/permissions -F enabled=true
gh workflow disable build.yml -R <owner>/<repo>          # and build-nightly.yml, pr-flash.yml
gh api -X PATCH repos/<owner>/<repo> -F allow_squash_merge=true -F allow_merge_commit=true \
    -F allow_rebase_merge=false -F allow_auto_merge=true -F delete_branch_on_merge=true \
    -F has_discussions=true
gh api -X PATCH repos/<owner>/<repo>/code-scanning/default-setup -f state=configured \
    -f 'languages[]=c-cpp' -f 'languages[]=python' -f 'languages[]=javascript-typescript' -f 'languages[]=actions' \
    -f 'languages[]=csharp'
gh label create stock-binary-changed --color B60205 -R <owner>/<repo> \
    --description "This PR changes the stock controller binary; the description says why"
# let the Claude review approve
gh api -X PUT repos/<owner>/<repo>/actions/permissions/workflow -f default_workflow_permissions=read \
    -F can_approve_pull_request_reviews=true
# one priority per open issue
gh label create "priority: P1" --color B60205 -R <owner>/<repo> \
    --description "Do next: safety, the machine's daily use, or blocks other work"
gh label create "priority: P2" --color FBCA04 -R <owner>/<repo> \
    --description "Worth doing once P1 is clear: reliability, safety evidence, clear value"
gh label create "priority: P3" --color C5DEF5 -R <owner>/<repo> \
    --description "Backlog: kept, not worked on until the owner raises it"
```

- **The rulesets** were made with `gh api -X POST repos/pvyleta/gaggimate/rulesets --input <ruleset.json>`, after
  reading the exact check names from a pull request's check runs. To copy them, read each with
  `gh api repos/pvyleta/gaggimate/rulesets/29035421` (master) and `.../rulesets/30323118` (`feature/*`), and post each
  to `repos/<owner>/<repo>/rulesets`.
- **SonarQube Cloud:** the owner imports the fork at sonarcloud.io and makes a token, then
  `gh secret set SONAR_TOKEN -R <owner>/<repo>`. The first `master` analysis comes from re-running the last push's
  Fork CI run (`gh run rerun <run-id>`).
- **The Claude token:** install the Claude GitHub App on the repository. Then, in the owner's own PowerShell, not the
  Claude app's, `& "$env:USERPROFILE\.local\bin\claude.exe" setup-token`, then
  `gh secret set CLAUDE_CODE_OAUTH_TOKEN -R <owner>/<repo>`.

## 5. Claude Code

| What | Where | What it does |
|---|---|---|
| SessionStart hook | `.claude/settings.json` (in the repository) | On a session's start (`matcher: startup`, bash, 60 s limit) it runs `fork/scripts/dev/sync_master.sh`, which fast-forwards the main checkout and the new session worktree to `origin/master` and warns about commits that exist only on the local `master`. In a session worktree it then runs `fork/scripts/dev/prepare_checkout.py` (the `python` on the hook's PATH, 60 s limit; a failure only prints a line): it creates the generated source files that a first build would, so that PlatformIO does not wipe `.pio/build` at the second build. The script always exits 0 and does nothing in CI. Nothing to install. |
| Denied commands | `.claude/settings.json` | `coderabbit` and `cr` with `--use-credits`, in Bash and PowerShell, so that no session spends CodeRabbit's paid credits (4.3). |
| Attribution | `.claude/settings.json` | `attribution.sessionUrl: false` (2026-12-25): leaves the claude.ai session link out of commits and pull requests (AGENTS.md, Git workflow). |
| Local settings | `.claude/settings.local.json` in the main checkout, excluded from git | Turns off the connectors, plugins and skills this project does not need. A tool missing in a session is probably off there. A worktree session cannot edit the file. |
| Worktrees | `.claude/worktrees/<name>` | Desktop sessions start there, cut from the local `master`. The desktop app takes the hook, and the script, from the main checkout and passes the worktree's path in the hook's input. Edit and Write on the main checkout are blocked from a worktree session (not by a hook in this repository's settings). |
| Pull requests | the desktop app | It binds a session's pull request and has an Auto-fix switch, which wakes the session on failed checks, review comments and conflicts. |
| Start-up context | `claude.exe -p "/context" --no-session-persistence` | Measures a session's start-up context at no cost; in Git Bash with `MSYS_NO_PATHCONV=1`. |

## 6. A new PC, in order

1. Git for Windows, `gh` (then `gh auth login`), Python 3.13 and Node (2.1). Clone the fork shallow, out of OneDrive,
   and deepen both histories (4.1).
2. Python packages:
   `python -m pip install --user platformio==6.2.0 websocket-client clang-format==20.1.8 intelhex cryptography "ecdsa>=0.16.0" "PyYAML>=5.1" "bitstring>=3.1.6,!=4.2.0" "reedsolo>=1.5.3,<1.8"`,
   and `python -m pip install --user --require-hashes -r fork/scripts/ci/doc-refs-requirements.txt`; then copy the two
   clang-format programs into `~/bin` (2.4).
3. `winget install BrechtSanders.WinLibs.POSIX.UCRT`, then open a new shell (2.3).
4. Optional: the compiler cache, with `fork\scripts\dev\setup_ccache.ps1` (2.7).
5. The ST-Link's WinUSB driver with Zadig (2.6).
6. From Git Bash with `PYTHONUTF8=1`, one after another in this order (one background job is fine, parallel runs are
   not: the module needs the first three, and one PlatformIO run per tree at a time):
   `python fork/scripts/dev/prepare_checkout.py`, `bash scripts/build_webui.sh`,
   `bash fork/scripts/build/build_controller_images.sh`, the three envs in AGENTS.md (Commands), and
   `python -m platformio test -e native -i test_ota_loadtest`.
7. WSL2: `wsl --install`, then `bash fork/scripts/sim.sh setup` and `bash fork/scripts/sim.sh stm32 setup` (3).
8. Power mode "Best performance" while building (2.8).
