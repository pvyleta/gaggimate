# How to re-check the evidence

## 7. How to re-check the evidence

Pinned commits (full SHAs):

| Repo | SHA |
|---|---|
| `jniebuhr/gaggimate` (`master`) | `459b16fcb5ec35d0652d3036f5bf4049be7865c2` |
| `banoz/CoffeeHat` (`HEAD`) | `47d08f2ea9fd151b9f994b2859b9594ec646e6f3` |
| `Zer0-bit/gaggiuino` (`release/stm32-blackpill`) | `bddc57a63552b921a9f54024e41bc04965fa8dd8` |
| `Zer0-bit/gaggiuino` (`main`) | `6d5594ede5fe674a9756a2af6e803ab3d873c1b1` |

Fetch the V3 schematic and README at the pinned commit:

```bash
SHA=47d08f2ea9fd151b9f994b2859b9594ec646e6f3
B=https://raw.githubusercontent.com/banoz/CoffeeHat/$SHA/Hardware/GaggiaBoard_V3
curl -sL -o GaggiaBoard_V3.sch $B/EAGLE/GaggiaBoard_V3.sch
curl -sL -o README_v3.md       $B/README.md
```

The `.sch` is Eagle XML. List which nets touch the BlackPill (U1):

```python
import sys, xml.etree.ElementTree as ET
sys.stdout.reconfigure(encoding="utf-8")   # needed on Windows (cp1252 console)
root = ET.parse("GaggiaBoard_V3.sch").getroot()
nets = {}
for sheet in root.findall("drawing/schematic/sheets/sheet"):
    for net in sheet.findall("nets/net"):
        for seg in net.findall("segment"):
            for pr in seg.findall("pinref"):
                nets.setdefault(net.get("name"), set()).add((pr.get("part"), pr.get("pin")))
for name, pins in sorted(nets.items()):
    if any(p[0] == "U1" for p in pins):
        print(name, sorted(pins))
```

Gaggiuino legacy firmware facts (ADC class, zero-cross edge, pins):

```bash
SHA=bddc57a63552b921a9f54024e41bc04965fa8dd8
B=https://raw.githubusercontent.com/Zer0-bit/gaggiuino/$SHA
curl -sL $B/src/pindef.h
curl -sL $B/src/peripherals/pressure_sensor.cpp | head -20
curl -sL $B/src/peripherals/pump.h | grep -n ZC_MODE
```

GaggiMate facts are in this checkout: see the file and line references in gaggimate.md section 5.
The BlackPill clock facts (L-139) are in the STM32 core under
`%USERPROFILE%\.platformio\packages\framework-arduinoststm32\variants\STM32F4xx\F411C(C-E)(U-Y)\`.
