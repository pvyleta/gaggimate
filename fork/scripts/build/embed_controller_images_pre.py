"""Pre-build hook of env:display-headless-n16r8 (SQ-02 D10, T-31, firmware-update.md 11.3).

Writes src/display/controllerimages/controller_images.h and controller_images_blob.S from the two slot builds that
fork/scripts/build/build_controller_images.sh left there (fork/scripts/build/embed_controller_images.py). Without them the module is built without
the controller images, never updates the controller, and this says so. With images from another build than the module's own,
the build stops. Listed after auto_firmware_version.py, which writes the module's version into src/version.h first.
"""

import os
import re
import sys

Import("env")  # noqa: F821

project = env["PROJECT_DIR"]  # noqa: F821
sys.path.insert(0, os.path.join(project, "fork", "scripts", "build"))
import embed_controller_images as embed  # noqa: E402

directory = os.path.join(project, "src", "display", "controllerimages")

version_h = os.path.join(project, "src", "version.h")
try:
    with open(version_h, "r", encoding="utf-8") as f:
        match = re.search(r'#define BUILD_GIT_VERSION "([^"]*)"', f.read())
except OSError as error:
    sys.stderr.write("embed_controller_images: cannot read the module's version stamp (%s); list this script after "
                     "scripts/auto_firmware_version.py in extra_scripts\n" % error)
    env.Exit(1)  # noqa: F821
if not match:
    sys.stderr.write("embed_controller_images: %s has no BUILD_GIT_VERSION\n" % version_h)
    env.Exit(1)  # noqa: F821
version = match.group(1)

try:
    images = embed.read_pair(directory)
    embed.write_artifacts(directory, images, version)
except ValueError as error:
    sys.stderr.write("embed_controller_images: %s\n" % error)
    env.Exit(1)  # noqa: F821

if images is None:
    print("embed_controller_images: WARNING: no controller images; this module will not update the controller. "
          "Run fork/scripts/build/build_controller_images.sh, then build again.")
else:
    print("embed_controller_images: %s" % embed.describe(images))
    blob_obj = os.path.join(env.subst("$BUILD_DIR"), "src", "display", "controllerimages",  # noqa: F821
                            embed.BLOB + ".o")
    for image in images:
        env.Depends(blob_obj, image["path"])  # noqa: F821
