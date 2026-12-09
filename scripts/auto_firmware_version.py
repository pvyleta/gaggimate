import subprocess
import datetime
import os
import tempfile

Import("env")

def get_firmware_specifier_build_flag():
    # Fork (pvyleta/gaggimate): GM_BUILD_VERSION pins the version, so that fork/scripts/ci/compare_images.sh can build two
    # commits whose images differ only where their code does. Unset or empty, the version comes from git.
    pinned = os.environ.get("GM_BUILD_VERSION", "")
    if pinned:
        print("Build version: " + pinned + " (pinned by GM_BUILD_VERSION)")
        return "#define BUILD_GIT_VERSION \"" + pinned + "\""
    # Only v* release tags count; nightly, db and one-off release tags (scripts/release.sh) must not leak into the version.
    # Fork (pvyleta/gaggimate): nor do the tags of its test builds, v<X>.<Y>.<Z>-g<sha>. A hash does not order by age, so a
    # build after one must not take its name; fork/scripts/release/release_fork.sh --test pins the test build's own version above.
    test_tags = "v*-g" + "[0-9a-f]" * 7
    ret = subprocess.run(["git", "describe", "--tags", "--dirty", "--match", "v*", "--exclude", test_tags],
                         stdout=subprocess.PIPE, text=True)
    build_version = ret.stdout.strip()
    if not build_version and env.GetProjectOption("custom_version_fallback", "") == "commit":
        # Fork (pvyleta/gaggimate), set only in its two envs: builds are not tagged (LEDGER D-14), so
        # stamp the commit as v0.0.0-g<sha>[-dirty]. Keep the vX.Y.Z shape: at every boot the module
        # parses its own and the controller's version (GitHubOTA), and from_string() in
        # lib/OTA/src/semver_extensions.cpp needs two dots; a bare SHA throws std::out_of_range and the
        # module restarts. 21 characters with a 7-digit SHA, inside SystemInfo.version's 24 bytes
        # (lib/NanoPbComm/proto/gaggimate.options), which cuts anything longer.
        ret = subprocess.run(["git", "describe", "--always", "--dirty", "--abbrev=7", "--exclude", "*"],
                             stdout=subprocess.PIPE, text=True)
        commit = ret.stdout.strip()
        if commit:
            build_version = "v0.0.0-g" + commit
    build_flag = "#define BUILD_GIT_VERSION \"" + build_version + "\""
    print ("Build version: " + build_version)
    return build_flag

def get_time_specifier_build_flag():
    # SOURCE_DATE_EPOCH is the usual way to pin a build time (reproducible-builds.org); GCC reads it for __DATE__ too.
    epoch = os.environ.get("SOURCE_DATE_EPOCH", "")
    if epoch:
        built = datetime.datetime.fromtimestamp(int(epoch), datetime.timezone.utc)
    else:
        built = datetime.datetime.now(datetime.timezone.utc)
    build_timestamp = built.strftime("%Y-%m-%dT%H:%M:%SZ")
    build_flag = "#define BUILD_TIMESTAMP \"" + build_timestamp + "\""
    print ("Build date: " + build_timestamp)
    return build_flag

content = (
    '#pragma once\n' +
    '#ifndef GIT_VERSION_H\n' +
    '#define GIT_VERSION_H\n' +
    get_firmware_specifier_build_flag() + '\n' +
    get_time_specifier_build_flag() + '\n'
    '#endif\n'
)

# Write to a unique temp file and swap it in atomically, so a build running in
# parallel in the same workspace never reads a truncated version.h.
fd, tmp_path = tempfile.mkstemp(dir='src', prefix='version.h.', suffix='.tmp')
try:
    with os.fdopen(fd, 'w') as f:
        f.write(content)
    os.replace(tmp_path, 'src/version.h')
except BaseException:
    os.unlink(tmp_path)
    raise
