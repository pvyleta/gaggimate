"""Which versions the site's flash page offers (site_firmware.py).

    python -m unittest discover -s fork/scripts/release -p "test_site_firmware.py"
"""

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import site_firmware as sf  # noqa: E402


def release(tag, day, test=False, draft=False, files=sf.FILES):
    return {
        "tag_name": tag,
        "published_at": f"2026-12-{day:02}T10:00:00Z",
        "prerelease": test,
        "draft": draft,
        "assets": [{"name": name} for name in files],
    }


def tags(releases):
    return [v["tag"] for v in sf.choose(releases)]


class Choose(unittest.TestCase):
    def test_newest_first_releases_before_test_builds(self):
        listed = [release("v1-ga", 9, test=True), release("v1-m1", 1), release("v1-m2", 5), release("v1-gb", 3, test=True)]
        self.assertEqual(tags(listed), ["v1-m2", "v1-m1", "v1-ga", "v1-gb"])
        self.assertEqual(sf.choose(listed)[2], {"tag": "v1-ga", "date": "2026-12-09", "test": True})

    def test_keeps_the_last_few_of_each(self):
        listed = [release(f"v1-m{n}", n) for n in range(1, 10)] + [release(f"v1-g{n}", n, test=True) for n in range(1, 10)]
        self.assertEqual(tags(listed), ["v1-m9", "v1-m8", "v1-m7", "v1-m6", "v1-m5", "v1-g9", "v1-g8", "v1-g7"])

    def test_leaves_out_drafts_and_incomplete_or_oddly_named_ones(self):
        listed = [
            release("v1-m1", 1, draft=True),
            release("v1-m2", 2, files=sf.BLACKPILL),
            release("../v1", 3),
            release("v1-m4", 4, files=(*sf.FILES, "mateuino.apk")),
        ]
        self.assertEqual(tags(listed), ["v1-m4"])


class Manifest(unittest.TestCase):
    def test_writes_the_merged_image_at_zero(self):
        self.assertEqual(sf.manifest("v1-m1")["version"], "v1-m1")
        self.assertEqual(sf.manifest("v1-m1")["builds"][0]["parts"], [{"path": sf.MODULE, "offset": 0}])


if __name__ == "__main__":
    unittest.main()
