import sys, os, time
sys.path.insert(0, os.path.dirname(__file__))
from test_display_sim import *  # noqa
from test_display_sim import DrinksGrindTests as _B

class Scratch(_B):
    def shot(self, name):
        open(f"/tmp/s_{name}.bmp", "wb").write(self.post("/sim/screenshot"))

    def test_zz_shots(self):
        self.grind_drink()
        self.tap(268, 40, 268, 220); self.shot("sheet"); self.tap(268, 200, 268, 30)
        time.sleep(1)
        self.tap(67, 104); self.shot("ready_grind")
        self.tap(268, 60); time.sleep(1); self.shot("plan"); self.tap(268, 60)
        self.tap(*self.START); self.wait(["grind_active==1"], 5, "grind")
        self.tap(*self.START); self.wait(["grind_active==0"], 5, "stop")
        time.sleep(1); self.shot("ready_brew")
        self.tap(*self.START); self.wait(["process.active==true"], 5, "brew")
        time.sleep(6); self.shot("running")
        self.tap(*self.START); self.wait(["process.active==false"], 5, "stop")
        time.sleep(1); self.shot("done")
        self.tap(*self.START); time.sleep(1); self.shot("graph")
