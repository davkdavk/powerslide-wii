#!/usr/bin/env python3
"""Writes STAND-IN car tuning so the port can be tested without store.pf.

These are NOT the game's values. Only the resting numbers are grounded: gravity
comes from the .phy files and wheel sizes from the feral max model. The rest is
picked to be stable and drivable. With store.pf baked, never run this.

usage: make_standin_tuning.py <wii_data folder>
"""
import sys
from pathlib import Path

def spline(name, points, hscale=1.0, vscale=1.0):
    assert len(points) == 11
    return f"{name}={{{','.join(str(round(p, 5)) for p in points)}}}\n{name} hscale={hscale}\n{name} vscale={vscale}\n"

PARAMS = """
mass=45
collision radius=7
centre of gravity={0,-1.6,0.4}
cockpit={0,1,0}
core base={0,1,0}
wheelbase back={4.4,-1.55,-5.3}
wheelbase front={3.9,-1.85,6.6}
roof back radius=1.5
roof back={2.2,3.2,-3}
roof front radius=1.5
roof front={2,2.4,2.5}
body radius=1.5
body base 0={0,1.4,0}
wheel radii={1.93,2.25}
air density translation=0.00002
air density rotation=0.96
moment of inertia={1100,1300,520}
idle revs start=1000
idle revs end=1500
gear rev ratio=0.0126
rev ratio={0.35,0.55,0.78,1.0}
change down={0,4200,4800,5200}
change up={7800,7800,7800,1000000}
max travel=1.5
front suspension=1.0
rising damp=0.8
front brake=0.9
back brake=0.7
velocity scale=1
transmission drag=0.0008
diff slip=0.5
front wheel drive=0
acceleration factor=0.0022
turn finish=0.6
high front traction=0.5
low front traction=0.5
high rear traction=0.46
low rear traction=0.5
wheel velocity sub=1
easy_oversteer=1
""".lstrip()

GRAPHS = (spline("wheel under ground d_d", [0, .15, .32, .55, .9, 1.5, 2.5, 4, 6, 8.5, 12], 2)
    + spline("wheel under ground v_v", [0.5 * i for i in range(11)], 0.1)
    + spline("wheel under ground d_dv", [0] * 11)
    + spline("wheel under ground v_dv", [0] * 11)
    + "".join(spline(f"traction for velocity {n}", [0, .5, .85, 1, 1, .97, .94, .92, .9, .88, .86]) for n in range(16))
    + spline("rev power", [.7, .8, .9, .95, 1, 1, 1, .95, .85, .7, .5], 0.001)
    + spline("suspension traction", [0, .55, 1, 1.35, 1.6, 1.8, 1.95, 2.05, 2.1, 2.15, 2.2], 2)
    + spline("Steer", [0, .03, .07, .12, .17, .22, .27, .32, .37, .42, .47], 10)
    + spline("collision d_d", [0.5 * i for i in range(11)])
    + spline("collision v_v", [0.8 * i for i in range(11)], 0.1)
    + spline("collision d_dv", [0] * 11) + spline("collision v_dv", [0] * 11)
    + "".join(spline(f"freq {n}", [1] * 11) + spline(f"volume {n}", [.2] * 11) for n in range(3)))

root = Path(sys.argv[1])
if (root / "powerslide.str").exists():
    sys.exit("powerslide.str is already there: this folder has the real settings, leaving it alone")
for rel, text in {"data/cars/feral max/data/default/params.str": PARAMS,
                  "data/cars/global/data/default/params.str": PARAMS,
                  "data/cars/global/data/default/graphs.str": GRAPHS,
                  "data/misc/car_misc.str": "gravity force=0.03\n"}.items():
    path = root / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(bytes(b ^ 0xED for b in text.encode()))
    print("wrote", path)
