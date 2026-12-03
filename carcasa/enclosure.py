"""
LedController_V2 enclosure - DIN rail, screwed lid, PETG.  (same concept as led_dimmer carcasa v2)
Board coordinates: bx = kicad_x - 67.13, by = 71.45 - kicad_y  (board 50 x 45, R5 corners)
Z: floor bottom = 0
"""
from build123d import *

# ---------------- parameters ----------------
BW, BH = 50.0, 45.0
CLR = 0.6
WALL = 2.0
FLOOR = 2.0
STANDOFF = 3.2                 # PCB bottom above floor (Q1 DPAK on bottom side, 2.4 mm)
PCB_T = 1.6
HEADROOM = 6.6                 # L1 = XAL6060, 6.1 mm tall
LID_T = 2.0
LIP_D, LIP_T, LIP_CLR = 2.0, 1.4, 0.25
R_OUT = 3.0

Z_PCB = FLOOR + STANDOFF
Z_TOP = Z_PCB + PCB_T
Z_LID = Z_TOP + HEADROOM

def kx(x): return x - 67.13
def ky(y): return 71.45 - y

HOLES = [(kx(71.2), ky(30.55)), (kx(113.25), ky(30.47)),
         (kx(112.95), ky(67.69)), (kx(70.9), ky(67.4))]
TERM = (kx(74.76) - 0.8, kx(109.63) + 0.8, ky(35.83) - 0.8)     # J2..J4 x0, x1, inner edge y
J1 = (kx(76.69) - 0.6, kx(87.69) + 0.6)                          # JST EH horizontal, plug from bottom edge
J5 = (kx(95.05) - 0.5, kx(108.55) + 1.0, ky(64.72) + 0.8)        # JST EH vertical, plug from top
ANT = (kx(111.6), ky(63.19), ky(47.99))                          # ESP32-C3 antenna: x0, y0, y1
L1C = (kx(72.39), kx(80.95), ky(56.3), ky(46.92))                # inductor courtyard
LEDS = [(kx(92.75), ky(44.53), 1.0),   # LED1 pwr
        (kx(107.38), ky(40.13), 1.0),  # LED2 status
        (kx(92.96), ky(67.12), 0.9)]   # LED3 data (next to J5 window)

cx0, cx1, cy0, cy1 = -CLR, BW + CLR, -CLR, BH + CLR
ox0, ox1, oy0, oy1 = cx0 - WALL, cx1 + WALL, cy0 - WALL, cy1 + WALL
OW, OH = ox1 - ox0, oy1 - oy0
OCX, OCY = (ox0 + ox1) / 2, (oy0 + oy1) / 2

def rbox(w, h, d, r, x, y, z):
    with BuildPart() as p:
        with BuildSketch(Plane.XY.offset(z)):
            with Locations((x, y)):
                RectangleRounded(w, h, r) if r > 0 else Rectangle(w, h)
        extrude(amount=d)
    return p.part

def box(x0, x1, y0, y1, z0, z1):
    return Box(x1 - x0, y1 - y0, z1 - z0, align=(Align.MIN, Align.MIN, Align.MIN)).moved(Location((x0, y0, z0)))

# ---------------- base ----------------
base = rbox(OW, OH, Z_LID, R_OUT, OCX, OCY, 0)
base -= rbox(cx1 - cx0, cy1 - cy0, Z_LID, R_OUT - WALL + 0.8, OCX, OCY, FLOOR)

for (x, y) in HOLES:
    base += Cylinder(3.5, STANDOFF, align=(Align.CENTER, Align.CENTER, Align.MIN)).moved(Location((x, y, FLOOR)))
    base -= Cylinder(1.3, Z_PCB - 0.8, align=(Align.CENTER, Align.CENTER, Align.MAX)).moved(Location((x, y, Z_PCB)))

# J2-J4 screw terminals: top wall open above PCB, wires enter from the top edge
base -= box(TERM[0], TERM[1], TERM[2], oy1 + 5, Z_TOP + 0.6, Z_LID + 10)
# J1 horizontal JST: window in bottom wall (closed by lid)
base -= box(J1[0], J1[1], oy0 - 5, cy0 + 1, Z_TOP + 0.2, Z_LID + 10)
# J5 vertical JST: notch in bottom wall + lid window
base -= box(J5[0], J5[1], oy0 - 5, J5[2], Z_TOP + 0.6, Z_LID + 10)

def wall_slots(xc, ys):
    global base
    for y in ys:
        with BuildPart() as sl:
            with BuildSketch(Plane.YZ.offset(xc)):
                with Locations((y, (FLOOR + 2.0 + Z_LID - 1.5) / 2)):
                    SlotOverall(Z_LID - 1.5 - FLOOR - 2.0, 1.8, rotation=90)
            extrude(amount=WALL + 2, both=True)
        base -= sl.part
N_SL = 5
ANT_SL = [ANT[1] + 1.5 + i * (ANT[2] - ANT[1] - 3) / (N_SL - 1) for i in range(N_SL)]
wall_slots(cx1 + WALL / 2, ANT_SL)                                   # right wall, ESP32 antenna
L1_SL = [L1C[2] - 0.5 + i * (L1C[3] - L1C[2] + 1) / (N_SL - 1) for i in range(N_SL)]
wall_slots(cx0 - WALL / 2, L1_SL)                                    # left wall, next to L1

# DIN clip: rail centre offset up by CLIP_DY so the latch tab clears the bottom edge
CLIP_DY = 3.4
CLIP_HOLES = [(-17, -5), (17, -5), (0, 8)]
BOSS_H = 2.5                                         # floor bosses, clip screws M3x6 self-tap from the back
for (x, y) in CLIP_HOLES:
    p = (OCX + x, OCY + CLIP_DY + y)
    base += Cylinder(3.5, BOSS_H, align=(Align.CENTER, Align.CENTER, Align.MIN)).moved(Location((p[0], p[1], FLOOR)))
    base -= Cylinder(1.25, FLOOR + BOSS_H - 0.5, align=(Align.CENTER, Align.CENTER, Align.MIN)).moved(Location((p[0], p[1], -0.01)))

# ---------------- lid ----------------
lid = rbox(OW, OH, LID_T, R_OUT, OCX, OCY, Z_LID)
lw, lh = (cx1 - cx0) - 2 * LIP_CLR, (cy1 - cy0) - 2 * LIP_CLR
lip = rbox(lw, lh, LIP_D, 1.5, OCX, OCY, Z_LID - LIP_D)
lip -= rbox(lw - 2 * LIP_T, lh - 2 * LIP_T, LIP_D, 0.8, OCX, OCY, Z_LID - LIP_D)
lid += lip
lid -= box(J1[0], J1[1], cy0 - 1, cy0 + LIP_T + LIP_CLR + 0.5, Z_LID - LIP_D - 1, Z_LID)   # lip clear at J1
for (x, y) in HOLES:
    lid += Cylinder(3.25, Z_LID - Z_TOP, align=(Align.CENTER, Align.CENTER, Align.MIN)).moved(Location((x, y, Z_TOP)))
    lid -= Cylinder(1.7, 40).moved(Location((x, y, Z_LID)))
for (x, y, r) in LEDS:
    lid -= Cylinder(r, 40).moved(Location((x, y, Z_LID)))
for y in ANT_SL:
    lid -= rbox(cx1 - ANT[0] - 2.0, 1.8, 10, 0.85, (ANT[0] + cx1 - 2.0) / 2, y, Z_LID - 1)
for i in range(4):
    vx = L1C[0] + 0.5 + i * (L1C[1] - L1C[0] - 1.0) / 3
    lid -= rbox(1.8, L1C[3] - L1C[2] + 1.0, 10, 0.85, vx, (L1C[2] + L1C[3]) / 2, Z_LID - 1)
lid -= box(TERM[0], TERM[1], TERM[2], oy1 + 5, Z_TOP, Z_LID + 10)
lid -= box(J5[0], J5[1], oy0 - 5, J5[2], Z_TOP, Z_LID + 10)
with BuildPart() as lbl:
    with BuildSketch(Plane.XY.offset(Z_LID + LID_T - 0.6)):
        with Locations((29.5, 18.5)):
            Text("LED CTRL V2", 4.0, font_style=FontStyle.BOLD)
    extrude(amount=1)
lid -= lbl.part

# ---------------- DIN clip (compact, printed plate-down) ----------------
# clip frame: y=0 = rail centre, rail flanges at +-17.5
PT = 3.0
G0, G1 = PT + 0.2, PT + 1.4
PX = OW / 2 - 1.7                      # plate half width
WX = PX - 2.0                          # window half width
plate = box(-PX, PX, -28.5, 21.5, 0, PT)
plate -= box(-WX, WX, -26.5, -17.2, -1, PT + 1)       # latch window
plate -= box(-7, 7, -29.5, -24.5, -1, PT + 1)         # tab exit
slider = box(-6, 6, -25.5, -17.7, 0, PT)
tab = box(-6, 6, -33.0, -24.5, 0, PT)
tab -= box(-3, 3, -32.25, -29.75, -1, PT + 1)         # screwdriver slot
beams = box(-WX - 0.5, WX + 0.5, -22.5, -21.5, 0, PT) # 1.0 mm spring beams
c = plate + slider + tab + beams

def hook(pts, x0, x1):
    with BuildPart() as h:
        with BuildSketch(Plane.YZ.offset(x0)):
            Polygon(*pts, align=None)
        extrude(amount=x1 - x0)
    return h.part
fixed = [(17.7, PT), (20.5, PT), (20.5, G1 + 1.6), (15.7, G1 + 1.6), (15.7, G1), (17.7, G1)]
latch = [(-20.5, PT), (-17.7, PT), (-17.7, G1), (-15.5, G1), (-18.5, G1 + 2.6), (-20.5, G1 + 2.6)]
c += hook(fixed, -18, 18)
c += hook(latch, -6, 6)
for (x, y) in CLIP_HOLES:
    c -= Cylinder(1.7, 20).moved(Location((x, y, 0)))
clip_part = c

if __name__ == "__main__":
    for name, part in (("base", base), ("lid", lid), ("din_clip", clip_part)):
        export_stl(part, f"out/{name}.stl", tolerance=0.02, angular_tolerance=0.2)
        export_step(part, f"out/{name}.step")
        bb = part.bounding_box()
        print(name, part.is_valid, round(part.volume / 1000, 1), "cm3",
              [round(v, 1) for v in (bb.size.X, bb.size.Y, bb.size.Z)])
    # clip placed under base for previews
    placed = clip_part.mirror(Plane.XY).moved(Location((OCX, OCY + CLIP_DY, 0)))
    export_stl(placed, "out/_clip_placed.stl")
    pcb = rbox(BW, BH, PCB_T, 5, BW / 2, BH / 2, Z_PCB)
    for (x, y) in HOLES: pcb -= Cylinder(1.6, 10).moved(Location((x, y, Z_PCB)))
    export_stl(pcb, "out/_pcb.stl")
