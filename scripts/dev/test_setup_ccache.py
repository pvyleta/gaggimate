"""Tests for scripts/dev/setup_ccache.ps1 (T-59). They run the script in Windows PowerShell with throw-away folders and
a fake user environment: the real user environment variables and the real ccache folder are never read or written.

    python -m unittest discover -s scripts/dev -p "test_*.py"

Skipped where there is no powershell.exe.
"""

import os
import shutil
import subprocess
import sys
import tempfile
import textwrap
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "setup_ccache.ps1")
HOOK = os.path.join(HERE, "pio_ccache.py")
REPO = os.path.dirname(os.path.dirname(HERE))
POWERSHELL = shutil.which("powershell") if sys.platform == "win32" else None


def slashes(path):
    return path.replace("\\", "/")


@unittest.skipUnless(POWERSHELL, "needs Windows PowerShell")
class SetupCcacheTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="gm-ccache-test-")
        self.addCleanup(shutil.rmtree, self.tmp, ignore_errors=True)
        self.cache = os.path.join(self.tmp, "cache")
        # A stand-in that Get-Command finds through PATHEXT; the script never runs ccache.
        self.bin = os.path.join(self.tmp, "bin")
        os.mkdir(self.bin)
        with open(os.path.join(self.bin, "ccache.cmd"), "w") as f:
            f.write("@echo off\r\n")

    def run_ps(self, *args, path=None, script=SCRIPT):
        env = dict(os.environ)
        env["PATH"] = path if path is not None else self.bin + os.pathsep + env["PATH"]
        proc = subprocess.run(
            [POWERSHELL, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script, *args],
            capture_output=True,
            text=True,
            env=env,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
        return proc.stdout

    def run_harness(self, body):
        """Dot-sources the script with a fake user environment (a hashtable) and runs `body`."""
        harness = os.path.join(self.tmp, "harness.ps1")
        text = textwrap.dedent(
            """\
            $script:store = @{}
            . '%s' -CcacheDir '%s' -BaseDir 'C:\\base\\repo'
            function Get-UserEnv([string]$Name) { return $script:store[$Name] }
            function Set-UserEnv([string]$Name, [string]$Value) { $script:store[$Name] = $Value }
            """
            % (SCRIPT, self.cache)
        )
        with open(harness, "w") as f:
            f.write(text + textwrap.dedent(body))
        return self.run_ps(script=harness)

    def test_nothing_happens_without_ccache(self):
        ps_dir = os.path.dirname(POWERSHELL)
        out = self.run_ps("-CcacheDir", self.cache, path=ps_dir)
        self.assertIn("ccache is not on PATH", out)
        self.assertFalse(os.path.exists(self.cache))

    def test_dry_run_changes_nothing(self):
        out = self.run_ps("-DryRun", "-NoEnv", "-CcacheDir", self.cache, "-BaseDir", "C:\\base\\repo")
        self.assertIn("would", out)
        self.assertIn("base_dir = C:/base/repo", out)
        self.assertFalse(os.path.exists(self.cache))

    def test_first_run_writes_and_second_run_changes_nothing(self):
        args = ["-NoEnv", "-CcacheDir", self.cache, "-BaseDir", "C:\\base\\repo\\"]
        self.run_ps(*args)
        with open(os.path.join(self.cache, "pio_ccache.py"), "rb") as copy, open(HOOK, "rb") as source:
            self.assertEqual(copy.read(), source.read())
        conf = os.path.join(self.cache, "ccache.conf")
        with open(conf, "rb") as f:
            first = f.read()
        self.assertFalse(first.startswith(b"\xef\xbb\xbf"), "a byte order mark in ccache.conf")
        text = first.decode()
        self.assertIn("\nbase_dir = C:/base/repo\n", text)
        self.assertIn("\nhash_dir = false\n", text)
        self.assertIn("Nothing to change", self.run_ps(*args))
        with open(conf, "rb") as f:
            self.assertEqual(f.read(), first)

    def test_existing_conf_keeps_its_other_lines_and_line_endings(self):
        os.mkdir(self.cache)
        conf = os.path.join(self.cache, "ccache.conf")
        old = "max_size = 5G\r\n# a note\r\nbase_dir = D:/old\r\nbase_dir = D:/twice\r\n"
        with open(conf, "wb") as f:
            f.write(old.encode())
        self.run_ps("-NoEnv", "-CcacheDir", self.cache, "-BaseDir", "C:\\base\\repo")
        with open(conf, "rb") as f:
            self.assertEqual(
                f.read().decode(),
                "max_size = 5G\r\n# a note\r\nbase_dir = C:/base/repo\r\nhash_dir = false\r\n",
            )

    def test_default_base_dir_is_the_main_checkouts_folder(self):
        common = subprocess.run(
            ["git", "-C", REPO, "rev-parse", "--git-common-dir"], capture_output=True, text=True, check=False
        )
        if common.returncode != 0:
            self.skipTest("git cannot say where the main checkout is")
        main = os.path.dirname(os.path.abspath(os.path.join(REPO, common.stdout.strip())))
        out = self.run_ps("-DryRun", "-NoEnv", "-CcacheDir", self.cache)
        self.assertIn("base_dir = " + slashes(main), out)

    def test_user_environment_is_set_once(self):
        out = self.run_harness(
            """\
            $script:store['PLATFORMIO_EXTRA_SCRIPTS'] = 'pre:C:/Users/x/bin/pio_ccache.py'
            Invoke-Setup | Out-Null
            $script:store.GetEnumerator() | Sort-Object Name | ForEach-Object { 'STORE ' + $_.Name + '=' + $_.Value }
            Invoke-Setup
            """
        )
        hook = slashes(os.path.join(self.cache, "pio_ccache.py"))
        self.assertIn("STORE CCACHE_DIR=" + self.cache, out)
        self.assertIn("STORE PLATFORMIO_EXTRA_SCRIPTS=pre:" + hook, out)
        self.assertIn("Nothing to change", out)

    def test_merge_keeps_other_extra_scripts(self):
        entry = "pre:C:/new/pio_ccache.py"
        out = self.run_harness(
            """\
            Merge-ExtraScripts '' '%(e)s'
            Merge-ExtraScripts 'pre:C:/old/bin/pio_ccache.py' '%(e)s'
            Merge-ExtraScripts 'pre:a.py, pre:C:\\old\\pio_ccache.py, post:b.py' '%(e)s'
            Merge-ExtraScripts 'pre:a.py' '%(e)s'
            Merge-ExtraScripts 'pre:a.py, %(e)s' '%(e)s'
            """
            % {"e": entry}
        )
        self.assertEqual(
            out.splitlines(),
            [
                entry,
                entry,
                "pre:a.py, " + entry + ", post:b.py",
                "pre:a.py, " + entry,
                "pre:a.py, " + entry,
            ],
        )


if __name__ == "__main__":
    unittest.main()
