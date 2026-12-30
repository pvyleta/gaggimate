"""PlatformIO extra script: run the C and C++ compilers through ccache. For a developer's PC, not used by CI.

fork/scripts/dev/setup_ccache.ps1 installs it on a PC and sets what it needs (environment.md section 2.7, T-59).
It is loaded for every PlatformIO project through the user environment variable
    PLATFORMIO_EXTRA_SCRIPTS=pre:<path of this file, with forward slashes>
The cache is in the user environment variable CCACHE_DIR, outside AppData on purpose: the Claude desktop app is a
packaged app, and Windows redirects its child processes' writes under AppData\\Local to a private copy. The ccache.conf
there sets base_dir to the folder that holds the main checkout, and hash_dir = false, so that the worktrees in it and next
to it share one cache.
Statistics: ccache -s. Bypass it for one build: set CCACHE_DISABLE=1. Remove it: delete PLATFORMIO_EXTRA_SCRIPTS.
If ccache is not on PATH, this script does nothing.

It wraps the process launch (SPAWN) rather than the CC and CXX variables:
- the platform sets CC and CXX after pre scripts run, and the libraries copy the environment before post scripts run;
- on Windows, SCons moves a long command's arguments into an @file and keeps only the first word, which must stay the
  compiler (ccache reads the @file itself);
- the command lines stay as they are, so SCons does not rebuild everything when ccache is turned on or off, and
  compile_commands.json is unchanged.
A link through g++ goes through ccache too; ccache sees no -c and runs the linker directly. ccache refuses to cache
sources with .incbin (the embedded web UI and controller images), so those are always compiled.

-DLV_CONF_PATH holds the checkout's full path, which base_dir does not make relative, so in a new worktree ccache would run
the preprocessor on every file of a display build before it finds the entry. The hook leaves that option out of the hash
and puts the content of the file it names in.
"""

import os
import re
import shutil

Import("env")  # noqa: F821

# Called by its bare name, found on the build's PATH: a long command sits close to the length limit of cmd.exe, which
# PlatformIO checks without the ccache prefix.
found = shutil.which("ccache", path=env["ENV"].get("PATH"))  # noqa: F821
# PlatformIO appends the variable to every env's extra_scripts, and an env that copies another's list gets it twice.
if found and not env.get("CCACHE_SPAWN_WRAPPED"):  # noqa: F821
    env["CCACHE_SPAWN_WRAPPED"] = True  # noqa: F821
    spawn = env["SPAWN"]  # noqa: F821

    def is_compiler(program):
        name = os.path.basename(program.strip('"')).lower()
        if name.endswith(".exe"):
            name = name[:-4]
        return name.endswith(("-gcc", "-g++", "-cc", "-c++")) or name in ("gcc", "g++", "cc", "c++")

    # From the options and not from a command's arguments: on Windows those can be in an @file.
    flags = env.GetProjectOption("build_flags", "")  # noqa: F821
    flags = " ".join(flags) if isinstance(flags, (list, tuple)) else flags
    lv_conf = re.search(r'-DLV_CONF_PATH="?([^"\s]+)', flags.replace("\\", "/").replace('/"', '"'))
    ccache_settings = {}
    if lv_conf and os.path.isfile(lv_conf.group(1)):
        ccache_settings = {"CCACHE_IGNOREOPTIONS": "-DLV_CONF_PATH=*", "CCACHE_EXTRAFILES": lv_conf.group(1)}

    def ccache_spawn(sh, escape, cmd, args, spawn_env):
        if args and is_compiler(args[0]):
            args = ["ccache"] + list(args)
            spawn_env = {**spawn_env, **ccache_settings}
        return spawn(sh, escape, cmd, args, spawn_env)

    env["SPAWN"] = ccache_spawn  # noqa: F821
