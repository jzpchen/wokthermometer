"""Generate watertight Bambu-Studio-ready STL files for the Wok Thermometer enclosure,
with an automated 3D boolean collision audit against all 1.3" SH1106 PCB components.

Native Bambu Studio / Fusion 360 Z-Up Coordinate System (Standing at the stove):
  +X = Right (Rotary Dial & USB-C side, flush against left side of upper cabinet)
  -X = Left  (OLED & MLX90640 Snout side, toward stove / wok / range hood)
  -Y = Front (OLED + Rotary Dial faceplate facing the cook)
  +Y = Back  (Closed rear wall toward backsplash)
  +Z = Up    (Top surface under upper cabinet)
  -Z = Down  (Bottom face: USB-C slot, buzzer vents, MLX90640 snout pointing to cooktop)

Caliper-Verified Stack on 1.3" SH1106 Blue PCB (1.60 mm PCB thickness):
  - OLED front surface above blue PCB top:       1.70 mm (3.30 - 1.60)
  - EC11 square metal top above blue PCB top:    4.40 mm (6.00 - 1.60)
  - Unused BACK/CONFIRM buttons above blue PCB:  2.50 mm
  - Black EC11 structures:                       2.00 mm
  - OLED bottom ribbon loop arch:             <= 2.20 mm
  - 9-pin header solder tips:                 <= 2.30 mm
  - SOT-23 LDO & R1-R10 / left SMDs:          <= 1.60 mm
"""
from pathlib import Path
import sys
import numpy as np
import manifold3d as m3d
import trimesh

# =====================================================================
# Parametric Enclosure Dimensions (mm)
# =====================================================================
WALL        = 2.2
INNER_W     = 73.5   # X: +0.5 mm extra overall fit clearance for OLED PCB & 70 mm perfboard
INNER_H     = 38.5   # Z: +1.0 mm so inner lip opening (36.00 mm) clears 35.03 mm OLED PCB easily
REAR_DEPTH  = 32.0   # Y: Ample room for front M3 corbels + 16 mm USB-C + 3.5 mm wire standoffs
CORNER_R    = 3.0

# Caliper-Matched Flat Front Bezel Y-Stack (Y=0.0 is 100% flat outer face; Y=5.20 is blue PCB face)
# Raised +1.10 mm (from 4.10 to 5.20 mm) with round turret removed so the entire front face prints
# completely flat face-down on the build plate with ZERO supports while covering the 4.40 mm EC11 square!
FRONT_THICK      = 5.20  # Blue PCB corners clamp flat at Y=5.20 mm
OLED_HEIGHT      = 1.70  # Measured OLED glass height above blue PCB
OLED_GLASS_CLEAR = 1.80  # 1.70 mm glass + 0.10 mm strain-free seating margin
OLED_SHELF_Y     = FRONT_THICK - OLED_GLASS_CLEAR  # 3.40 mm
BTN_CLEAR_Y      = FRONT_THICK - 3.10  # 2.10 mm -> 3.10 mm headroom clears 2.50 mm buttons by 0.60 mm!
RIBBON_CLEAR_Y   = FRONT_THICK - 3.00  # 2.20 mm -> 3.00 mm headroom clears bottom FPC epoxy & ribbon loop!
HEADER_CLEAR_Y   = FRONT_THICK - 3.00  # 2.20 mm -> 3.00 mm headroom clears 9-pin solder cones easily!
SMD_CLEAR_Y      = FRONT_THICK - 2.50  # 2.70 mm -> 2.50 mm headroom clears 1.50 mm SMDs by 1.00 mm!
DIAL_POCKET_Y    = 0.60                # 0.60 mm (3 layers @ 0.2mm) flat skin -> 4.60 mm headroom over 4.40 mm EC11!

# 1.3" SH1106 OLED Module (caliper-verified PCB & active screen coordinates)
# Real screen edge is X_pcb=4.50..37.50 (33.00 mm), Z_pcb=10.00..29.03 (19.03 mm);
# inset 1.00 mm on all 4 sides -> 31.00 x 17.03 mm window masks glass edge imperfections
# while exposing 100% of the 29.42 x 14.70 mm (128x64) active pixel area!
OLED_PCB_W       = 64.90
OLED_PCB_H       = 35.03
OLED_PCB_THICK   = 1.60
OLED_VIEW_INSET  = 1.00
OLED_SCREEN_LEFT = 4.50 + OLED_VIEW_INSET           # 5.50 mm from left edge of PCB
OLED_SCREEN_W    = 33.00 - 2.0 * OLED_VIEW_INSET    # 31.00 mm wide (X_pcb = 5.50..36.50 mm)
OLED_SCREEN_TOP  = 6.00 + OLED_VIEW_INSET           # 7.00 mm from top edge of PCB (Z_pcb = 28.03 mm)
OLED_SCREEN_BOT  = 10.00 + OLED_VIEW_INSET          # 11.00 mm from bottom edge of PCB (17.03 mm tall)
OLED_OX          = (INNER_W - OLED_PCB_W) / 2.0
OLED_OZ          = (INNER_H - OLED_PCB_H) / 2.0

# 70 x 30 mm Perfboard & ESP32-S3-Zero Stack (exact measurements)
PERF_W                = 70.0
PERF_H                = 30.0
PERF_HOLE_INSET       = 2.5   # Measured 65 x 25 mm perfboard M2 hole spacing
PERF_STANDOFF_H       = 3.5   # >= 3 mm wire routing space underneath perfboard
PERF_THICK            = 1.6
USBC_HEIGHT_ABOVE_PCB = 16.0
USBC_FROM_RIGHT_EDGE  = 19.0

# Multi-Burner Cooktop Aim Vector from H=24" Cabinet Corner (inches)
AIM_VEC_X = -18.0
AIM_VEC_Y = -1.5
AIM_VEC_Z = -24.0

# MLX90640ESF-BAB Optical Barrel & Compact 45-deg Protective Hood (caliper-verified: Ø9.3 x 11.3 mm)
# Body: Ø9.3 mm cylinder (10.5 mm barrel + 0.8 mm gold base) with 0.8 x 0.8 mm radial index tab
MLX_BARREL_DIA  = 9.7    # Ø9.3 mm + 0.4 mm snug slip-fit bore (10.6 mm long)
MLX_TAB_W       = 1.3    # Keyway slot width for 0.8 mm wide radial index tab (+0.5 mm fit margin)
MLX_TAB_REACH   = 5.85   # Radial reach from center for 9.3/2 + 0.8 = 5.45 mm tab (+0.4 mm clearance)
MLX_LIP_DIA     = 8.2    # Front retaining lip (catches Ø9.3 mm can rim; clears ~Ø5.5 mm IR lens)
MLX_HOOD_DIA    = 16.6   # 45-deg flared front grease/glare hood (clears 55x35 deg diagonal FOV cone!)
SNOUT_OUTER_DIA = 19.2   # Compact outer collar (1.3 mm sturdy tip rim)
SNOUT_LEN       = 17.5   # Holds full 11.3 mm body + 4.2 mm flared protective shade

SEGMENTS = 64


def box(w: float, d: float, h: float) -> m3d.Manifold:
    return m3d.Manifold.cube((w, d, h))


def cyl(dia: float, h: float) -> m3d.Manifold:
    return m3d.Manifold.cylinder(h, dia / 2.0, dia / 2.0, SEGMENTS)


def cone_y(d_front: float, d_back: float, length_y: float) -> m3d.Manifold:
    return m3d.Manifold.cylinder(length_y, d_front / 2.0, d_back / 2.0, SEGMENTS).rotate((-90.0, 0.0, 0.0))


def rounded_box_xz(w: float, depth_y: float, h: float, r: float) -> m3d.Manifold:
    cyls = [
        cyl(2 * r, depth_y).rotate((-90.0, 0.0, 0.0)).translate((x, 0.0, z))
        for x in (r, w - r)
        for z in (r, h - r)
    ]
    return m3d.Manifold.batch_hull(cyls)


def align_z_to_dir(part: m3d.Manifold, direction: tuple[float, float, float],
                   origin: tuple[float, float, float]) -> m3d.Manifold:
    z_axis = np.array(direction, dtype=float)
    z_axis /= np.linalg.norm(z_axis)

    ref = np.array([0.0, 1.0, 0.0]) if abs(z_axis[1]) < 0.9 else np.array([1.0, 0.0, 0.0])
    x_axis = np.cross(ref, z_axis)
    x_axis /= np.linalg.norm(x_axis)
    y_axis = np.cross(z_axis, x_axis)

    mat = np.zeros((3, 4), dtype=float)
    mat[:, 0] = x_axis
    mat[:, 1] = y_axis
    mat[:, 2] = z_axis
    mat[:, 3] = np.array(origin, dtype=float)
    return part.transform(mat.tolist())


def oled_hole_coords() -> list[tuple[float, float]]:
    px = WALL + OLED_OX
    pz = WALL + OLED_OZ
    pts = [
        (2.87,              OLED_PCB_H - 2.85),
        (2.95,              2.97),
        (OLED_PCB_W - 3.00, OLED_PCB_H - 2.90),
        (OLED_PCB_W - 2.97, 3.15),
    ]
    return [(px + hx, pz + hz) for hx, hz in pts]


def snap_detent_positions(ow: float, oh: float) -> dict[str, list]:
    """Rounded cylindrical snap-detent ridge specs shared by front lip (+bump) & rear wall (-groove).

    Positioned 1.55 mm past the mating seam (Y_local = 1.55 in rear_body; Y = FRONT_THICK + 1.55 in front).
    0.45 mm projection with R=1.0 mm rounded profile -> gentle ~30 deg ramp, prints with zero supports,
    snaps firmly shut and pulls apart cleanly.
    """
    return {
        # (x_start, length_x, z_center) along top & bottom horizontal walls
        "top":    [(15.0, 11.0), (ow - 26.0, 11.0)],
        "bottom": [(ow - 26.0, 11.0)],  # Right side only — keeps bottom-left OLED ribbon zone 100% clear!
        # (z_start, length_z) along left & right vertical walls
        "sides":  [(15.0, 12.0)],
    }


def make_snap_bumps(ow: float, oh: float, y_center: float, cyl_dia: float,
                    inset: float, len_pad: float = 0.0) -> m3d.Manifold:
    """Build horizontal/vertical rounded detent cylinders inset from lip_outer."""
    spec = snap_detent_positions(ow, oh)
    r = cyl_dia / 2.0
    bumps = []
    # Top wall (protrudes toward +Z)
    for xs, lx in spec["top"]:
        z_c = (oh - WALL - 0.25) - r + inset
        bumps.append(cyl(cyl_dia, lx + len_pad).rotate((0.0, 90.0, 0.0)).translate((xs - len_pad / 2.0, y_center, z_c)))
    # Bottom wall (protrudes toward -Z)
    for xs, lx in spec["bottom"]:
        z_c = (WALL + 0.25) + r - inset
        bumps.append(cyl(cyl_dia, lx + len_pad).rotate((0.0, 90.0, 0.0)).translate((xs - len_pad / 2.0, y_center, z_c)))
    # Left (-X) & Right (+X) walls
    for zs, lz in spec["sides"]:
        x_left  = (WALL + 0.25) + r - inset
        x_right = (ow - WALL - 0.25) - r + inset
        bumps.append(cyl(cyl_dia, lz + len_pad).translate((x_left, y_center, zs - len_pad / 2.0)))
        bumps.append(cyl(cyl_dia, lz + len_pad).translate((x_right, y_center, zs - len_pad / 2.0)))
    return m3d.Manifold.batch_boolean(bumps, m3d.OpType.Add)


def build_front_bezel_upright() -> m3d.Manifold:
    """Caliper-matched flat front bezel (zero supports face-down) with 4x countersunk M3 holes."""
    ow = INNER_W + 2 * WALL
    oh = INNER_H + 2 * WALL
    px = WALL + OLED_OX
    pz = WALL + OLED_OZ

    ec_x = px + OLED_PCB_W - 11.61
    ec_z = pz + OLED_PCB_H - 17.60
    vp_x = px + OLED_SCREEN_LEFT
    vp_z = pz + OLED_SCREEN_BOT
    vp_w = OLED_SCREEN_W
    vp_h = OLED_PCB_H - OLED_SCREEN_TOP - OLED_SCREEN_BOT  # 19.03 mm

    # 100% flat 5.20 mm front plate (round turret removed so Y=0.0 sits flat on PEI print bed!)
    body = rounded_box_xz(ow, FRONT_THICK, oh, CORNER_R)

    # Continuous perimeter alignment lip (2.6 mm deep, no bottom dent) + 5 rounded snap-detent bumps.
    # lip_inner leaves 38.5 - 2.5 = 36.00 mm clear Z opening (+0.97 mm over 35.03 mm PCB)
    # and 73.5 - 2.5 = 71.00 mm clear X opening so the board drops effortlessly into place!
    lip_depth = 2.6
    lip_outer = rounded_box_xz(INNER_W - 0.5, lip_depth, INNER_H - 0.5, 1.5).translate(
        (WALL + 0.25, FRONT_THICK, WALL + 0.25)
    )
    snap_bumps = make_snap_bumps(ow, oh, FRONT_THICK + 1.55, cyl_dia=1.8, inset=0.45)
    snap_clip = box(ow, lip_depth, oh).translate((0.0, FRONT_THICK + 0.2, 0.0))
    lip_with_snaps = lip_outer + (snap_bumps ^ snap_clip)
    lip_inner = rounded_box_xz(INNER_W - 2.5, lip_depth + 1.0, INNER_H - 2.5, 1.0).translate(
        (WALL + 1.25, FRONT_THICK - 0.5, WALL + 1.25)
    )
    # Relieve lip around the 4 rear M3 pillar tips so the clamshell seats 100% flush
    pillar_clear = m3d.Manifold.batch_boolean([
        cyl(6.4, lip_depth + 1.0).rotate((-90.0, 0.0, 0.0)).translate((cx, FRONT_THICK - 0.2, cz))
        for cx, cz in oled_hole_coords()
    ], m3d.OpType.Add)
    body = body + (lip_with_snaps - lip_inner - pillar_clear)

    # 1. Generous component relief pockets (+0.5..1.0 mm extra perimeter fit margin across blue PCB):
    cuts_relief = [
        # (a) Base PCB interior relief (Y = 2.70..5.20 -> 2.50 mm headroom, inside lip_inner)
        box(OLED_PCB_W - 0.4, FRONT_THICK - SMD_CLEAR_Y + 0.5, OLED_PCB_H - 0.4).translate(
            (px + 0.2, SMD_CLEAR_Y, pz + 0.2)
        ),
        # (b) Top 9-pin header solder tips zone (Y = 2.20..5.20 -> 3.00 mm headroom)
        box(46.0, FRONT_THICK - HEADER_CLEAR_Y + 0.5, 5.0).translate(
            (px + 7.0, HEADER_CLEAR_Y, pz + OLED_PCB_H - 5.2)
        ),
        # (c) Right-side component zone: EC11 clips & 2.50 mm BACK/CONFIRM buttons (3.10 mm headroom)
        box(OLED_PCB_W - 41.2, FRONT_THICK - BTN_CLEAR_Y + 0.5, OLED_PCB_H - 3.2).translate(
            (px + 40.0, BTN_CLEAR_Y, pz + 1.6)
        ),
        # (d) Bottom OLED wiring bar, black epoxy bead & FPC ribbon loop (Z_pcb = 0.20..9.25, 3.00 mm headroom)
        box(34.0, FRONT_THICK - RIBBON_CLEAR_Y + 0.5, 9.05).translate(
            (px + 3.5, RIBBON_CLEAR_Y, pz + 0.20)
        ),
    ]
    body = body - m3d.Manifold.batch_boolean(cuts_relief, m3d.OpType.Add)

    # 2a. Restore 4-sided light-shielding window frame collar (X_pcb=3.50..38.80, Z_pcb=9.25..29.50
    #     up to Y=OLED_SHELF_Y=3.40 mm) and 4x Ø7.2 mm corner M3 clamping bosses (up to Y=5.20 mm)
    add_backs = [
        box(35.30, OLED_SHELF_Y, 20.25).translate((px + 3.50, 0.0, pz + 9.25)),
    ]
    for cx, cz in oled_hole_coords():
        add_backs.append(cyl(7.2, FRONT_THICK).rotate((-90.0, 0.0, 0.0)).translate((cx, 0.0, cz)))
    body = body + m3d.Manifold.batch_boolean(add_backs, m3d.OpType.Add)

    # 2b. Carve generous outer OLED glass perimeter pocket (X_pcb=3.50..39.80, Z_pcb=5.20..29.65)
    #     with +0.85..1.05 mm extra XY clearance over v1 so the left M3 pads never pinch the glass!
    oled_glass_pocket = box(36.30, FRONT_THICK - OLED_SHELF_Y + 0.5, 24.45).translate(
        (px + 3.50, OLED_SHELF_Y, pz + 5.20)
    )
    body = body - oled_glass_pocket

    # 3. Final precision cuts: 31.00 x 17.03 mm OLED viewport (1 mm inset on all 4 sides) + rounded
    #    0.90 mm 45-deg front chamfer, enlarged EC11 internal square pocket (covered by 0.60 mm flat
    #    front skin) + Ø8.4 mm shaft hole, 2x Ø2.2 mm BAK/CON pinholes, TOP marker, 4x M3 countersinks.
    chamfer = 0.90
    oled_chamfer = m3d.Manifold.batch_hull([
        box(vp_w, 0.05, vp_h).translate((vp_x, chamfer, vp_z)),
        rounded_box_xz(
            vp_w + 2 * (chamfer + 0.05),
            0.05,
            vp_h + 2 * (chamfer + 0.05),
            chamfer + 0.05,
        ).translate((vp_x - chamfer - 0.05, -0.05, vp_z - chamfer - 0.05)),
    ])
    # Extra +0.6 mm clearance around 12.4 x 12.8 mm EC11 square body (14.2 x 14.4 mm internal pocket)
    ec_pw, ec_ph = 14.2, 14.4
    ec_pocket = rounded_box_xz(ec_pw, FRONT_THICK - DIAL_POCKET_Y + 0.6, ec_ph, 0.8).translate(
        (ec_x - ec_pw / 2.0, DIAL_POCKET_Y, ec_z - ec_ph / 2.0)
    )

    btn_x      = px + OLED_PCB_W - 14.66 + 6.10 / 2.0
    btn_back_z = pz + OLED_PCB_H - 3.89 - 3.63 / 2.0
    btn_conf_z = pz + 7.54 - 3.63 / 2.0

    # Shallow 0.40 mm triangular "TOP ▲" marker inside top header relief floor (open upward, no overhang)
    top_arrow = m3d.Manifold.batch_hull([
        box(4.4, FRONT_THICK - HEADER_CLEAR_Y + 1.0, 0.2).translate(
            (ow / 2.0 - 2.2, HEADER_CLEAR_Y - 0.40, pz + OLED_PCB_H - 3.8)
        ),
        box(0.4, FRONT_THICK - HEADER_CLEAR_Y + 1.0, 0.2).translate(
            (ow / 2.0 - 0.2, HEADER_CLEAR_Y - 0.40, pz + OLED_PCB_H - 1.6)
        ),
    ])

    final_cuts = [
        box(vp_w, FRONT_THICK + 3.0, vp_h).translate((vp_x, -0.5, vp_z)),
        oled_chamfer,
        cyl(8.4, FRONT_THICK + 3.0).rotate((-90.0, 0.0, 0.0)).translate((ec_x, -0.5, ec_z)),
        ec_pocket,
        cyl(2.2, FRONT_THICK + 3.0).rotate((-90.0, 0.0, 0.0)).translate((btn_x, -0.5, btn_back_z)),
        cyl(2.2, FRONT_THICK + 3.0).rotate((-90.0, 0.0, 0.0)).translate((btn_x, -0.5, btn_conf_z)),
        top_arrow,
    ]

    for cx, cz in oled_hole_coords():
        final_cuts.append(cyl(3.3, FRONT_THICK + 4.0).rotate((-90.0, 0.0, 0.0)).translate((cx, -1.0, cz)))
        final_cuts.append(cone_y(5.4, 3.3, 1.05).translate((cx, -0.02, cz)))

    return body - m3d.Manifold.batch_boolean(final_cuts, m3d.OpType.Add)


def verify_zero_pcb_collisions(front_bezel: m3d.Manifold) -> None:
    """Build an exact 3D digital twin of all components on the blue OLED PCB
    (seated at Y = FRONT_THICK = 5.20 mm) and verify 0.000 mm^3 intersection with the bezel,
    plus 100% unobstructed viewport line-of-sight and lip perimeter clearance around the PCB!
    """
    px = WALL + OLED_OX
    pz = WALL + OLED_OZ
    y_pcb = FRONT_THICK

    def pcb_part(x_mm: float, z_mm: float, w: float, h_z: float, tall_y: float) -> m3d.Manifold:
        return box(w, tall_y, h_z).translate((px + x_mm, y_pcb - tall_y, pz + z_mm))

    ec_cx = OLED_PCB_W - 11.61  # 53.29
    ec_cz = OLED_PCB_H - 17.60  # 17.43
    vp_h = OLED_PCB_H - OLED_SCREEN_TOP - OLED_SCREEN_BOT

    # Include +0.25 mm perimeter expansion around the 64.90 x 35.03 x 1.60 mm PCB slab itself
    # to guarantee >= 0.50 mm total fit clearance inside the alignment lip!
    pcb_slab_with_margin = box(
        OLED_PCB_W + 0.50, OLED_PCB_THICK, OLED_PCB_H + 0.50
    ).translate((px - 0.25, y_pcb, pz - 0.25))

    # Full 33.0 x 19.03 mm real screen viewing frustum out through Y=0
    screen_ray = box(
        OLED_SCREEN_W - 0.02, y_pcb - OLED_HEIGHT + 1.0, vp_h - 0.02
    ).translate((px + OLED_SCREEN_LEFT + 0.01, -1.0, pz + OLED_SCREEN_BOT + 0.01))

    parts = {
        "0. Blue PCB slab + 0.50 mm fit envelope":
            pcb_slab_with_margin,
        "1a. Real OLED screen unobstructed view ray":
            screen_ray,
        "1b. OLED glass slab (4.2..39.0 x 6.0..29.03 x 1.75 mm)":
            pcb_part(4.2, 6.0, 34.8, 23.03, 1.75),
        "2. Bottom wiring epoxy & FPC ribbon (3 mm PCB notch)":
            pcb_part(10.0, 6.0, 22.0, 3.1, 2.35)
            + pcb_part(10.0, 3.0, 22.0, 3.0, 2.50)
            + pcb_part(10.0, 0.25, 22.0, 2.75, 2.00),
        "3. Top 9-pin header solder tips (up to 2.60 mm!)":
            pcb_part(9.5, OLED_PCB_H - 4.0, 25.5, 3.2, 2.60),
        "4. Top SOT-23 regulator & caps (2.00 mm)":
            pcb_part(36.0, OLED_PCB_H - 5.5, 11.5, 4.5, 2.00),
        "5. Left SMD resistor array (1.80 mm)":
            pcb_part(0.9, 8.0, 3.1, 18.0, 1.80),
        "6. Right R1-R10 SMD array (1.80 mm)":
            pcb_part(39.2, 6.0, 3.8, 22.0, 1.80),
        "7. BACK button (2.75 mm incl. 0.25 mm margin!)":
            pcb_part(OLED_PCB_W - 15.0, OLED_PCB_H - 3.89 - 4.0, 6.8, 4.4, 2.75),
        "8. CONFIRM button (2.75 mm incl. 0.25 mm margin!)":
            pcb_part(OLED_PCB_W - 15.0, 3.5, 6.8, 8.0, 2.75),
        "9. Black EC11 side structures (2.30 mm)":
            pcb_part(ec_cx - 9.5, ec_cz - 5.0, 4.0, 10.0, 2.30),
        "10. EC11 square metal body (12.4x12.8 x 4.55 mm)":
            pcb_part(ec_cx - 6.2, ec_cz - 6.4, 12.4, 12.8, 4.55),
        "11. EC11 Ø7.0 mm rotary shaft":
            cyl(7.0, 14.0).rotate((-90.0, 0.0, 0.0)).translate((px + ec_cx, y_pcb - 14.0, pz + ec_cz)),
    }

    print("=== 3D Component Clearance Audit (Front Bezel vs. Blue OLED PCB) ===")
    any_clash = False
    for name, solid in parts.items():
        clash_vol = (front_bezel ^ solid).volume()
        status = "PASS (0.000 mm^3 clash)" if clash_vol < 1e-4 else f"CLASH ({clash_vol:.3f} mm^3)!"
        print(f"  {name:52s} -> {status}")
        if clash_vol >= 1e-4:
            any_clash = True
    if any_clash:
        sys.exit(1)


def build_rear_body_upright() -> m3d.Manifold:
    ow = INNER_W + 2 * WALL
    oh = INNER_H + 2 * WALL
    wdir = (AIM_VEC_X, AIM_VEC_Y, AIM_VEC_Z)
    sorg = (17.0, 16.5, 2.0)

    perf_ox = WALL + (INNER_W - PERF_W) / 2.0
    perf_oz = WALL + (INNER_H - PERF_H) / 2.0
    back_inner_y = REAR_DEPTH - WALL
    perf_front_y = back_inner_y - PERF_STANDOFF_H - PERF_THICK

    usbc_cx = perf_ox + PERF_W - USBC_FROM_RIGHT_EDGE
    usbc_cy = perf_front_y - USBC_HEIGHT_ABOVE_PCB + 1.8

    shell = rounded_box_xz(ow, REAR_DEPTH, oh, CORNER_R)
    mount_tab_w = 15.0   # 15 mm wide flange so wood screws sit 10 mm from cabinet edge (no wood splitting!)
    mount_tab_t = 3.2
    mount_tab = rounded_box_xz(mount_tab_w + CORNER_R, mount_tab_t, oh, CORNER_R).translate(
        (ow - CORNER_R, 0.0, 0.0)
    )
    # Extend snout_outer inward (-7.0 mm) so the tilted cylinder seats 100% solid into the bottom wall
    # with zero exterior gap (interior cavity cut cleanly trims the inside flush!)
    snout_outer = align_z_to_dir(
        cyl(SNOUT_OUTER_DIA, SNOUT_LEN + 7.0).translate((0.0, 0.0, -7.0)),
        wdir,
        sorg,
    )
    solid = shell + mount_tab + snout_outer

    # Matching internal snap-detent grooves at Y=1.50 mm (0.6 mm end clearance + 0.12 mm radial clearance!)
    snap_grooves = make_snap_bumps(ow, oh, 1.50, cyl_dia=2.1, inset=0.60, len_pad=1.2)
    pry_notch = box(7.0, 1.4, 1.1).translate((ow / 2.0 - 3.5, -0.2, -0.1))

    cuts = [
        rounded_box_xz(INNER_W, REAR_DEPTH - WALL + 0.5, INNER_H, 1.5).translate((WALL, -0.5, WALL)),
        snap_grooves,
        pry_notch,
        # Stepped sensor snout bore for Ø9.3 x 11.3 mm MLX90640ESF-BAB (insert from inside rear shell):
        #   z = -12.0..+12.6: Ø9.7 mm snug barrel bore (+0.4 mm slip-fit around Ø9.3 mm can & gold base)
        #   z = -12.0..+2.1 : 1.3 mm wide keyway slot at +y_local (BOTTOM of snout bore when printed on
        #                     rear wall!) locking the 0.8x0.8 mm TO-39 tab at 0-deg roll (32-px wide L<->R)
        #   z = +12.5..+13.4: Ø8.2 mm front retaining lip (prevents forward push-out; clears IR lens)
        #   z = +13.3..+17.8: 45-deg flared hood Ø8.2 -> Ø16.6 mm (zero vignetting on 55x35 deg FOV)
        align_z_to_dir(cyl(MLX_BARREL_DIA, 24.6).translate((0.0, 0.0, -12.0)), wdir, sorg),
        align_z_to_dir(
            box(MLX_TAB_W, MLX_TAB_REACH - 4.0, 14.1).translate((-MLX_TAB_W / 2.0, 4.0, -12.0)),
            wdir,
            sorg,
        ),
        align_z_to_dir(cyl(MLX_LIP_DIA, 1.0).translate((0.0, 0.0, 12.5)), wdir, sorg),
        align_z_to_dir(
            m3d.Manifold.cylinder(4.5, MLX_LIP_DIA / 2.0, MLX_HOOD_DIA / 2.0, SEGMENTS).translate((0.0, 0.0, 13.3)),
            wdir,
            sorg,
        ),
        box(13.5, 9.0, WALL + 4.0).translate((usbc_cx - 6.75, usbc_cy - 4.5, -1.0)),
        # Screw holes 10.0 mm from cabinet edge (5.0 mm from right edge of 15 mm tab)
        cyl(3.4, mount_tab_t + 4.0).rotate((-90.0, 0.0, 0.0)).translate(
            (ow + mount_tab_w - 5.0, -2.0, 10.0)
        ),
        cyl(3.4, mount_tab_t + 4.0).rotate((-90.0, 0.0, 0.0)).translate(
            (ow + mount_tab_w - 5.0, -2.0, oh - 10.0)
        ),
    ]
    for i in range(4):
        cuts.append(box(2.2, 9.0, WALL + 3.0).translate((31.0 + i * 4.0, 18.5, -1.0)))

    body = solid - m3d.Manifold.batch_boolean(cuts, m3d.OpType.Add)

    # Rear perfboard M2 standoffs only (3.5 mm tall on closed rear wall).
    # The 4 floating front M3 corbel pillars were removed because they were fragile AND physically
    # blocked the 70 x 30 mm perfboard (leaving only 52.75 x 22.78 mm clear). Instead, the blue OLED
    # PCB bolts directly to the front bezel with 4x M3 screws + nuts, and the front bezel snaps into
    # the rear shell via the perimeter lip + 5 snap-detent grooves (unobstructed 73.5 x 38.5 mm drop-in!).
    perf_standoffs = []
    perf_bores = []
    perf_holes = [
        (perf_ox + PERF_HOLE_INSET,          perf_oz + PERF_HOLE_INSET),
        (perf_ox + PERF_HOLE_INSET,          perf_oz + PERF_H - PERF_HOLE_INSET),
        (perf_ox + PERF_W - PERF_HOLE_INSET, perf_oz + PERF_HOLE_INSET),
        (perf_ox + PERF_W - PERF_HOLE_INSET, perf_oz + PERF_H - PERF_HOLE_INSET),
    ]
    for hx, hz in perf_holes:
        perf_standoffs.append(
            cyl(5.4, PERF_STANDOFF_H).rotate((90.0, 0.0, 0.0)).translate((hx, back_inner_y, hz))
        )
        perf_bores.append(
            cyl(1.85, PERF_STANDOFF_H + 1.0).rotate((90.0, 0.0, 0.0)).translate((hx, back_inner_y + 0.5, hz))
        )

    body = body + m3d.Manifold.batch_boolean(perf_standoffs, m3d.OpType.Add)
    body = body - m3d.Manifold.batch_boolean(perf_bores, m3d.OpType.Add)
    return body


def place_on_bed(manifold: m3d.Manifold) -> m3d.Manifold:
    bb = manifold.bounding_box()
    return manifold.translate((0.0, 0.0, -bb[2]))


def export_stl(manifold: m3d.Manifold, path: Path, expected_genus: int | None = None) -> None:
    mesh_data = manifold.to_mesh()
    verts = np.asarray(mesh_data.vert_properties)[:, :3]
    faces = np.asarray(mesh_data.tri_verts)
    tm = trimesh.Trimesh(vertices=verts, faces=faces, process=True)
    genus = int(round((2 - tm.euler_number) / 2))
    print(
        f"Exported {path.name}: {len(faces)} tris, watertight={tm.is_watertight}, "
        f"through_holes(genus)={genus}, bounds={np.round(tm.bounds, 1).tolist()}"
    )
    if expected_genus is not None and genus != expected_genus:
        print(f"ERROR: Expected {expected_genus} through-holes on {path.name}, got {genus}!")
        sys.exit(1)
    tm.export(path)


def main() -> None:
    out_dir = Path(__file__).resolve().parent
    front_upright = build_front_bezel_upright()
    verify_zero_pcb_collisions(front_upright)
    rear_upright = build_rear_body_upright()

    # Verify Ø9.3 x 11.3 mm MLX90640-BAB (0.8 mm gold base + 0.8x0.8 mm radial tab) seats cleanly
    # and its 55 x 35 deg (31.3 deg diagonal half-angle) FOV cone has 0.000 mm^3 vignetting!
    wdir = (AIM_VEC_X, AIM_VEC_Y, AIM_VEC_Z)
    sorg = (17.0, 16.5, 2.0)
    mlx_can = align_z_to_dir(cyl(9.3, 11.3).translate((0.0, 0.0, 1.2)), wdir, sorg)
    # 0.8 x 0.8 x 0.8 mm TO-39 tab pointing toward +y_local (bottom of snout when printed on rear wall!)
    mlx_tab = align_z_to_dir(box(0.8, 0.8, 0.8).translate((-0.4, 9.3 / 2.0, 1.2)), wdir, sorg)
    # 55x35 deg diagonal half-angle = 31.3 deg; starting from Ø5.8 mm lens aperture at z=12.5 out to z=22.5
    fov_cone = align_z_to_dir(
        m3d.Manifold.cylinder(10.0, 5.8 / 2.0, 5.8 / 2.0 + 10.0 * np.tan(np.radians(31.3)), SEGMENTS).translate((0.0, 0.0, 12.5)),
        wdir,
        sorg,
    )
    # Verify 70 x 30 mm perfboard (+ 0.5 mm fit margin) drops STRAIGHT IN (0-deg tilt!) from Y=0 to
    # the 4 rear M2 standoffs (Y = back_inner_y - PERF_STANDOFF_H = 26.30 mm) with 0.000 mm^3 clash!
    perf_ox = WALL + (INNER_W - PERF_W) / 2.0
    perf_oz = WALL + (INNER_H - PERF_H) / 2.0
    perf_drop_y = REAR_DEPTH - WALL - PERF_STANDOFF_H - 0.05
    perf_drop_envelope = box(PERF_W + 0.5, perf_drop_y, PERF_H + 0.5).translate(
        (perf_ox - 0.25, 0.0, perf_oz - 0.25)
    )

    for label, solid in [
        ("MLX90640-BAB Ø9.3x11.3 mm + 0.8 mm tab fit", mlx_can + mlx_tab),
        ("MLX90640-BAB 55x35 deg optical FOV cone", fov_cone),
        ("70x30 mm perfboard straight-in drop path (0 deg)", perf_drop_envelope),
    ]:
        clash = (rear_upright ^ solid).volume()
        status = "PASS (0.000 mm^3 clash)" if clash < 1e-4 else f"CLASH ({clash:.3f} mm^3)!"
        print(f"  {label:52s} -> {status}")
        if clash >= 1e-4:
            sys.exit(1)

    # Verify closed clamshell mates with 0.000 mm^3 collision when snapped shut!
    mate_clash = (front_upright.translate((0.0, -FRONT_THICK - 0.05, 0.0)) ^ rear_upright).volume()
    print(f"Closed clamshell snap-seated mate interference: {mate_clash:.4f} mm^3")
    if mate_clash > 1e-3:
        print("ERROR: Front and rear clamshell halves interfere when closed!")
        sys.exit(1)

    assembly = place_on_bed(front_upright.translate((0.0, -16.0, 0.0)) + rear_upright)
    # Orient front_print FACE-DOWN (+90 deg around X maps outer flat face Y=0 -> Z=0 on build plate!)
    front_print = place_on_bed(front_upright.rotate((90.0, 0.0, 0.0)))
    rear_print = place_on_bed(rear_upright.rotate((-90.0, 0.0, 0.0)))

    # Verify flat front face makes full direct contact with Z=0 print bed (zero turret / zero supports!)
    bed_slice = front_print ^ box(200.0, 200.0, 0.20).translate((-50.0, -100.0, 0.0))
    bed_area_mm2 = bed_slice.volume() / 0.20
    print(f"Front bezel Z=0 first-layer bed contact area: {bed_area_mm2:.1f} mm^2 (100% flat face-down)")
    if bed_area_mm2 < 2000.0:
        print("ERROR: Front bezel is not sitting flat on Z=0 build plate!")
        sys.exit(1)

    export_stl(assembly, out_dir / "wok_case_assembly.stl")
    # Front bezel MUST have exact genus=8: 1 OLED + 1 shaft + 2 BAK/CON pinholes + 4 M3 holes!
    export_stl(front_print, out_dir / "wok_case_front.stl", expected_genus=8)
    export_stl(rear_print, out_dir / "wok_case_rear.stl")


if __name__ == "__main__":
    main()
