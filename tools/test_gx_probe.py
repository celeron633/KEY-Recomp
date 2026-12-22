# SPDX-License-Identifier: GPL-3.0-only
import unittest
from unittest.mock import patch

import gx_probe


REPORT = """xfb 1000 width 640 height 480
draw 1 0 0 10.49 20 primitive=0x80 vertices=6
tev[0] raster=0
draw 2 10.5 0 30 30 primitive=0xA0 vertices=4
tev[0] raster=0
tev[1] raster=1
draw 3 -1 -1 641 481 primitive=0x90 vertices=3
"""


class ProbeTests(unittest.TestCase):
    def test_pixel_center_and_order(self):
        hits = list(gx_probe.candidates(REPORT, (10, 5)))
        self.assertEqual([hit.split()[1] for hit in hits], ["2", "3"])
        self.assertIn("tev[1] raster=1", hits[0])
        self.assertNotIn("draw 3", hits[0])

    def test_invalid_pixel_and_header(self):
        for pixel in [(-1, 0), (640, 0), (0, 480)]:
            with self.assertRaises(ValueError):
                list(gx_probe.candidates(REPORT, pixel))
        with self.assertRaises(ValueError):
            list(gx_probe.candidates("", (0, 0)))

    @patch("gx_probe.subprocess.run")
    def test_window_uses_stage_copy_without_capture(self, run):
        with patch("sys.argv", ["gx_probe.py", "bell", "--window"]):
            gx_probe.main()
        self.assertEqual(run.call_args.args[0][1:], ["--stage", "1", "--stage-pos", "484", "32"])


if __name__ == "__main__":
    unittest.main()
