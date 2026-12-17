# The simulator embeds src/display/webassets/web_ui.bin through a static .S with .incbin, a dependency
# SCons cannot see. Declare it explicitly, and drop a blob object that is older than the .bin as a safety net
# (SCons decides by content signature, so merely touching the .S does not rebuild it).
import os
import subprocess
import sys

Import("env")

PROJECT_DIR = env["PROJECT_DIR"]
WEB_UI_BIN = os.path.join(PROJECT_DIR, "src", "display", "webassets", "web_ui.bin")
BLOB_OBJ = os.path.join(env.subst("$BUILD_DIR"), "sim", "web", "web_ui_blob_sim.o")

env.Depends(BLOB_OBJ, WEB_UI_BIN)

if os.path.exists(BLOB_OBJ) and os.path.exists(WEB_UI_BIN) and os.path.getmtime(WEB_UI_BIN) > os.path.getmtime(BLOB_OBJ):
    os.remove(BLOB_OBJ)
    print("sim_webui_dep: web_ui.bin changed, re-embedding the WebUI blob")

# A device build without a web build leaves the empty placeholder bundle (embed_webui_pre.py), which the simulator
# would embed and serve as no page at all.
MANIFEST = os.path.join(PROJECT_DIR, "src", "display", "webassets", "web_ui_manifest.h")
if os.path.exists(MANIFEST):
    with open(MANIFEST, encoding="utf-8") as f:
        if "WEB_ASSETS_COUNT = 0u;" in f.read():
            print("sim_webui_dep: the embedded WebUI is the empty placeholder; run scripts/build_webui.sh to serve the real one")

subprocess.check_call([sys.executable, env.subst("$PROJECT_DIR/scripts/generate_machine_profile_schema.py")])
