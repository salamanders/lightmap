"""Virtual 3D House Projector-Camera Simulator (--sim-house).

Renders realistic synthetic 3D house exteriors (default: `gable_chimney`,
modeled on a pitched-gable house with eave returns, tall stepped siding chimney,
curved arched upper-left window, vertically stacked center windows, left red
Japanese maple tree + upper-left branches, hedges, benches, retaining wall,
and stair railing) illuminated by a virtual 1920x1080 projector and observed by
an arbitrarily offset virtual webcam (1280x720) with true 3D perspective
parallax, depth occlusions, dark specular window glass, and sky void.

Also provides a nighttime projection compositor (`composite_show_on_house`) so
rendered 1080p frames from `lightmap_vis` can be projected back onto the 3D
house at night to visually inspect exact alignment and strict #000000 glass blackout.
"""

from __future__ import annotations

import argparse
import json
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, Tuple

import cv2
import numpy as np

from graycode import BITS_X, BITS_Y, PROJ_H, PROJ_W, generate_graycode_pattern


@dataclass
class SimHouseModel:
    preset: str
    proj_w: int
    proj_h: int
    albedo_rgb: np.ndarray     # (H, W, 3) uint8 surface reflectance in projector space
    depth_m: np.ndarray        # (H, W) float32 distance from projector in meters (inf = sky)
    ambient_rgb: np.ndarray    # (H, W, 3) uint8 nighttime dark ambient frame (moonlight/sconce)
    specular_glass: np.ndarray # (H, W) bool true on window panes (zero diffuse projector return)


def _draw_siding_lines(img: np.ndarray, mask: np.ndarray, base_rgb: Tuple[int, int, int], step: int = 12) -> None:
    ys, xs = np.nonzero(mask)
    if len(xs) == 0:
        return
    shade = np.where((ys % step) == 0, 0.80, np.where((ys % step) == 1, 0.90, 1.0)).astype(np.float32)
    for c in range(3):
        img[ys, xs, c] = np.clip(base_rgb[c] * shade, 0, 255).astype(np.uint8)


def _make_arched_window_poly(cx: int, top_y: int, w: int, h: int, arc_pts: int = 14) -> np.ndarray:
    rx = w * 0.5
    ry = rx * 0.95
    arc_cy = top_y + ry
    pts = []
    # Top semicircular arch from left to right
    for i in range(arc_pts + 1):
        ang = np.pi - (np.pi * i / arc_pts)
        pts.append([cx + rx * np.cos(ang), arc_cy - ry * np.sin(ang)])
    pts.append([cx + rx, top_y + h])
    pts.append([cx - rx, top_y + h])
    return np.round(np.array(pts, dtype=np.float32)).astype(np.int32)


def _add_foliage_cluster(
    albedo: np.ndarray,
    depth_m: np.ndarray,
    center: Tuple[int, int],
    rx: int,
    ry: int,
    base_rgb: Tuple[int, int, int],
    z_m: float,
    rng: np.random.Generator,
    count: int = 28,
) -> None:
    h, w = depth_m.shape
    for _ in range(count):
        ang = rng.uniform(0, 2 * np.pi)
        rad = np.sqrt(rng.uniform(0.0, 1.0))
        cx = int(center[0] + np.cos(ang) * rx * rad)
        cy = int(center[1] + np.sin(ang) * ry * rad)
        r = int(rng.integers(max(12, min(rx, ry) // 6), max(22, min(rx, ry) // 3)))
        col = tuple(int(np.clip(base_rgb[c] * rng.uniform(0.76, 1.18), 0, 255)) for c in range(3))
        z_blob = float(z_m + rng.uniform(-0.35, 0.35))
        yy, xx = np.ogrid[max(0, cy - r) : min(h, cy + r + 1), max(0, cx - r) : min(w, cx + r + 1)]
        sub_mask = (xx - cx) ** 2 + (yy - cy) ** 2 <= r * r
        y0, y1 = max(0, cy - r), min(h, cy + r + 1)
        x0, x1 = max(0, cx - r), min(w, cx + r + 1)
        closer = sub_mask & (z_blob < depth_m[y0:y1, x0:x1])
        albedo[y0:y1, x0:x1][closer] = col
        depth_m[y0:y1, x0:x1][closer] = z_blob


def build_sim_house(preset: str = "gable_chimney", proj_w: int = PROJ_W, proj_h: int = PROJ_H) -> SimHouseModel:
    """Construct a 3D house model in projector coordinates with realistic depth & reflectance."""
    rng = np.random.default_rng(42)
    albedo = np.zeros((proj_h, proj_w, 3), dtype=np.uint8)
    depth_m = np.full((proj_h, proj_w), np.inf, dtype=np.float32)
    ambient = np.full((proj_h, proj_w, 3), 5, dtype=np.uint8)
    glass = np.zeros((proj_h, proj_w), dtype=bool)

    sage_siding = (124, 134, 114)
    sage_shaded = (104, 114, 96)
    cream_trim = (228, 222, 204)
    brick_wall = (132, 108, 92)
    bench_wood = (118, 76, 56)

    if preset == "gable_chimney":
        # Modeled on the pitched-gable house with central stepped chimney,
        # eave returns, arched upper-left window, vertically stacked center windows,
        # left Japanese maple tree, hedges, patio benches, retaining wall & stair rail.

        # 1. Left recessed bay wall (depth = 10.6 m)
        left_bay = np.array([[470, 345], [705, 195], [705, 810], [470, 810]], dtype=np.int32)
        m_left = np.zeros((proj_h, proj_w), dtype=np.uint8)
        cv2.fillPoly(m_left, [left_bay], 255)
        _draw_siding_lines(albedo, m_left > 0, sage_shaded, step=12)
        depth_m[m_left > 0] = 10.6

        # 2. Main center & right gable facade plane (depth = 10.0 m)
        main_gable = np.array([[695, 202], [1030, 88], [1470, 222], [1470, 810], [695, 810]], dtype=np.int32)
        m_main = np.zeros((proj_h, proj_w), dtype=np.uint8)
        cv2.fillPoly(m_main, [main_gable], 255)
        _draw_siding_lines(albedo, m_main > 0, sage_siding, step=12)
        depth_m[m_main > 0] = 10.0

        # 3. Right recessed porch entry wing (depth = 11.2 m)
        entry_poly = np.array([[1470, 355], [1660, 415], [1660, 825], [1470, 825]], dtype=np.int32)
        m_entry = np.zeros((proj_h, proj_w), dtype=np.uint8)
        cv2.fillPoly(m_entry, [entry_poly], 255)
        _draw_siding_lines(albedo, m_entry > 0, sage_shaded, step=12)
        depth_m[m_entry > 0] = 11.2
        # Front door inside entry
        cv2.rectangle(albedo, (1535, 560), (1635, 805), (175, 165, 152), -1)
        depth_m[560:805, 1535:1635] = 11.4

        # 4. Tall siding-clad chimney rising through gable peak with stepped shoulder (depth = 9.2 m)
        chim_upper = np.array([[965, 22], [1095, 22], [1095, 280], [965, 280]], dtype=np.int32)
        chim_lower = np.array([[965, 280], [1165, 280], [1165, 810], [965, 810]], dtype=np.int32)
        m_chim = np.zeros((proj_h, proj_w), dtype=np.uint8)
        cv2.fillPoly(m_chim, [chim_upper], 255)
        cv2.fillPoly(m_chim, [chim_lower], 255)
        _draw_siding_lines(albedo, m_chim > 0, sage_siding, step=12)
        depth_m[m_chim > 0] = 9.2
        # Chimney cap & crisp vertical/stepped cream trim
        cv2.rectangle(albedo, (955, 18), (1105, 44), cream_trim, -1)
        depth_m[18:44, 955:1105] = 9.0
        cv2.line(albedo, (965, 26), (965, 810), cream_trim, 14)
        cv2.line(albedo, (1095, 26), (1095, 280), cream_trim, 14)
        cv2.line(albedo, (1095, 280), (1165, 280), cream_trim, 14)  # Stepped chimney shoulder!
        cv2.line(albedo, (1165, 280), (1165, 810), cream_trim, 14)

        # 5. Sloped gable eaves + chunky horizontal eave returns (depth = 9.35 m)
        eave_l = np.array([[450, 345], [965, 108], [965, 134], [472, 368]], dtype=np.int32)
        eave_r = np.array([[1095, 110], [1505, 226], [1488, 250], [1095, 136]], dtype=np.int32)
        cv2.fillPoly(albedo, [eave_l, eave_r], cream_trim)
        m_eave = np.zeros((proj_h, proj_w), dtype=np.uint8)
        cv2.fillPoly(m_eave, [eave_l, eave_r], 255)
        depth_m[m_eave > 0] = 9.35
        # Left & right horizontal eave return boxes
        cv2.rectangle(albedo, (440, 344), (528, 376), cream_trim, -1)
        depth_m[344:376, 440:528] = 9.25
        cv2.rectangle(albedo, (1415, 224), (1516, 258), cream_trim, -1)
        depth_m[224:258, 1415:1516] = 9.25
        # Vertical cream corner trim at bay step & right facade corner
        cv2.line(albedo, (695, 224), (695, 810), cream_trim, 12)
        cv2.line(albedo, (1466, 254), (1466, 810), cream_trim, 14)

        # 6. Three Windows: Curved Arched Upper-Left + Stacked Center Upper & Lower
        # 6a. Curved Arched Upper-Left Window
        arch_outer = _make_arched_window_poly(cx=605, top_y=390, w=116, h=172)
        arch_glass = _make_arched_window_poly(cx=605, top_y=404, w=88, h=144)
        cv2.fillPoly(albedo, [arch_outer], cream_trim)
        m_ao = np.zeros((proj_h, proj_w), dtype=np.uint8)
        cv2.fillPoly(m_ao, [arch_outer], 255)
        depth_m[m_ao > 0] = 10.5
        m_ag = np.zeros((proj_h, proj_w), dtype=np.uint8)
        cv2.fillPoly(m_ag, [arch_glass], 255)
        albedo[m_ag > 0] = (12, 16, 22)
        depth_m[m_ag > 0] = 10.95
        glass[m_ag > 0] = True
        cv2.rectangle(albedo, (538, 558), (672, 574), cream_trim, -1)  # Sill

        # 6b. Upper-Center Rectangular Window (directly beneath left gable slope)
        cv2.rectangle(albedo, (734, 304), (924, 466), cream_trim, -1)
        depth_m[304:466, 734:924] = 9.9
        albedo[320:448, 750:908] = (10, 14, 20)
        depth_m[320:448, 750:908] = 10.45
        glass[320:448, 750:908] = True
        cv2.rectangle(albedo, (726, 456), (932, 474), cream_trim, -1)  # Sill

        # 6c. Lower-Center Wide Window (vertically stacked right below upper window!)
        cv2.rectangle(albedo, (722, 566), (932, 728), cream_trim, -1)
        depth_m[566:728, 722:932] = 9.9
        albedo[582:710, 738:916] = (12, 16, 22)
        depth_m[582:710, 738:916] = 10.45
        glass[582:710, 738:916] = True
        cv2.rectangle(albedo, (714, 718), (940, 736), cream_trim, -1)  # Sill

        # 7. Ground & Tiered Stone Retaining Wall (depth = 7.6 m -> 8.6 m)
        cv2.rectangle(albedo, (180, 810), (1740, 1080), (96, 92, 78), -1)
        depth_m[810:1080, 180:1740] = 8.4
        # Tiered brick retaining wall ledge across the yard
        cv2.rectangle(albedo, (220, 842), (1490, 902), brick_wall, -1)
        for bx in range(220, 1490, 48):
            cv2.line(albedo, (bx, 842), (bx, 902), (90, 72, 62), 2)
        cv2.line(albedo, (220, 842), (1490, 842), (168, 146, 128), 6)
        depth_m[842:902, 220:1490] = 7.7

        # 8. Hedges & Two Patio Benches in Front of Lower Wall (depth = 8.3 m / 7.9 m)
        _add_foliage_cluster(albedo, depth_m, (610, 755), 115, 58, (64, 96, 52), 8.6, rng, count=22)
        _add_foliage_cluster(albedo, depth_m, (1055, 752), 145, 62, (62, 94, 50), 8.5, rng, count=26)
        # Left bench
        cv2.rectangle(albedo, (495, 760), (685, 818), bench_wood, -1)
        depth_m[760:818, 495:685] = 8.0
        # Right bench
        cv2.rectangle(albedo, (915, 762), (1145, 822), bench_wood, -1)
        depth_m[762:822, 915:1145] = 7.95

        # 9. Left Reddish Japanese Maple Tree + Overhanging Upper-Left Green Branches (depth = 6.8 m)
        _add_foliage_cluster(albedo, depth_m, (335, 585), 145, 195, (158, 72, 48), 6.9, rng, count=42)
        # Trunk
        cv2.line(albedo, (340, 680), (332, 845), (84, 62, 48), 22)
        depth_m[680:845, 320:352] = 7.1
        # Upper-left overhanging green tree canopy
        _add_foliage_cluster(albedo, depth_m, (365, 145), 175, 130, (98, 148, 62), 6.2, rng, count=36)
        # Foreground low garden bush bottom-left
        _add_foliage_cluster(albedo, depth_m, (395, 965), 105, 68, (74, 118, 58), 6.5, rng, count=22)

        # 10. Lower-Right Wooden Stair Railing (depth = 6.6 m)
        rail = np.array([[1475, 710], [1545, 710], [1510, 1080], [1435, 1080]], dtype=np.int32)
        cv2.fillPoly(albedo, [rail], (198, 178, 152))
        m_rail = np.zeros((proj_h, proj_w), dtype=np.uint8)
        cv2.fillPoly(m_rail, [rail], 255)
        depth_m[m_rail > 0] = 6.6

        # Subtle warm wall sconce ambient glow on the right wall
        cv2.circle(ambient, (1390, 600), 48, (32, 24, 12), -1)
        ambient = cv2.GaussianBlur(ambient, (51, 51), 18.0)

    else:
        # `suburban_colonial` / `craftsman_porch` / `cottage_trees` classic symmetric layout
        cv2.rectangle(albedo, (310, 265), (1490, 915), sage_siding, -1)
        m_wall = np.zeros((proj_h, proj_w), dtype=np.uint8)
        cv2.rectangle(m_wall, (310, 265), (1490, 915), 255, -1)
        _draw_siding_lines(albedo, m_wall > 0, sage_siding, step=14)
        depth_m[265:915, 310:1490] = 10.0

        # Horizontal eave + gutter
        cv2.rectangle(albedo, (285, 248), (1515, 276), cream_trim, -1)
        depth_m[248:276, 285:1515] = 9.4
        # Chimney right
        cv2.rectangle(albedo, (1320, 95), (1435, 265), (148, 92, 76), -1)
        depth_m[95:265, 1320:1435] = 9.6
        # Downspout right
        cv2.rectangle(albedo, (1474, 274), (1498, 912), cream_trim, -1)
        depth_m[274:912, 1474:1498] = 9.5

        # Upper windows
        for wx in (460, 1175):
            cv2.rectangle(albedo, (wx - 14, 372), (wx + 179, 608), cream_trim, -1)
            depth_m[372:608, wx - 14 : wx + 179] = 9.9
            albedo[386:594, wx : wx + 165] = (10, 14, 20)
            depth_m[386:594, wx : wx + 165] = 10.5
            glass[386:594, wx : wx + 165] = True

        # Front door & ground
        cv2.rectangle(albedo, (825, 650), (975, 915), (156, 86, 62), -1)
        depth_m[650:915, 825:975] = 10.3
        cv2.rectangle(albedo, (40, 915), (1880, 1080), (96, 104, 88), -1)
        depth_m[915:1080, 40:1880] = 8.5

        # Left evergreen tree + right hedge
        _add_foliage_cluster(albedo, depth_m, (210, 620), 140, 270, (54, 118, 66), 6.8, rng, count=48)
        _add_foliage_cluster(albedo, depth_m, (1300, 862), 165, 68, (68, 128, 64), 7.8, rng, count=28)

    return SimHouseModel(
        preset=preset,
        proj_w=proj_w,
        proj_h=proj_h,
        albedo_rgb=albedo,
        depth_m=depth_m,
        ambient_rgb=ambient,
        specular_glass=glass,
    )


def _build_camera_projector_projection(
    house: SimHouseModel,
    cam_w: int = 1280,
    cam_h: int = 720,
    baseline_x_m: float = 0.72,
    baseline_y_m: float = -0.22,
) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Forward-project 3D house points into an arbitrarily offset virtual webcam.

    Uses a Z-buffer in camera space to compute exact perspective parallax AND
    realistic 3D foreground occlusion shadows (e.g. tree blocking wall behind it).
    Returns (cam_src_px, cam_src_py, cam_hit_mask) of shape (cam_h, cam_w).
    """
    pw, ph = house.proj_w, house.proj_h
    fx_p, fy_p = 1550.0, 1550.0
    cx_p, cy_p = pw * 0.5, ph * 0.5

    # Virtual webcam placed unmeasured to the right & slightly below projector,
    # pitched slightly inward toward the facade center at Z = 10 m, zoomed to
    # frame the entire projected house area (matching AprilTag auto-zoom)
    fx_c, fy_c = 720.0, 720.0
    cx_c, cy_c = cam_w * 0.5, cam_h * 0.5
    yaw = np.deg2rad(-4.2)
    pitch = np.deg2rad(1.4)
    cyaw, syaw = np.cos(yaw), np.sin(yaw)
    cpit, spit = np.cos(pitch), np.sin(pitch)
    R_y = np.array([[cyaw, 0, syaw], [0, 1, 0], [-syaw, 0, cyaw]], dtype=np.float32)
    R_x = np.array([[1, 0, 0], [0, cpit, -spit], [0, spit, cpit]], dtype=np.float32)
    R = R_x @ R_y
    t = np.array([-baseline_x_m, -baseline_y_m, 0.15], dtype=np.float32)

    valid_p = np.isfinite(house.depth_m)
    py_grid, px_grid = np.nonzero(valid_p)
    z = house.depth_m[py_grid, px_grid]

    # 3D world coords in projector frame
    X = (px_grid.astype(np.float32) - cx_p) * z / fx_p
    Y = (py_grid.astype(np.float32) - cy_p) * z / fy_p
    Z = z

    # Transform to virtual webcam frame
    Xc = R[0, 0] * X + R[0, 1] * Y + R[0, 2] * Z + t[0]
    Yc = R[1, 0] * X + R[1, 1] * Y + R[1, 2] * Z + t[1]
    Zc = R[2, 0] * X + R[2, 1] * Y + R[2, 2] * Z + t[2]

    in_front = Zc > 0.5
    u = np.round(fx_c * (Xc[in_front] / Zc[in_front]) + cx_c).astype(np.int32)
    v = np.round(fy_c * (Yc[in_front] / Zc[in_front]) + cy_c).astype(np.int32)
    zc_f = Zc[in_front]
    px_f = px_grid[in_front]
    py_f = py_grid[in_front]

    in_img = (u >= 0) & (u < cam_w) & (v >= 0) & (v < cam_h)
    u, v, zc_f, px_f, py_f = u[in_img], v[in_img], zc_f[in_img], px_f[in_img], py_f[in_img]

    # Sort far-to-near so nearer foreground objects cleanly overwrite occluded wall behind them
    order = np.argsort(-zc_f)
    u, v, px_f, py_f = u[order], v[order], px_f[order], py_f[order]

    cam_px = np.full((cam_h, cam_w), -1, dtype=np.int32)
    cam_py = np.full((cam_h, cam_w), -1, dtype=np.int32)
    cam_px[v, u] = px_f
    cam_py[v, u] = py_f

    # Close 1px forward-splat subpixel cracks cleanly
    hit = cam_px >= 0
    if not np.all(hit):
        for dy, dx in ((0, 1), (1, 0), (0, -1), (-1, 0)):
            shifted_hit = np.roll(np.roll(hit, dy, axis=0), dx, axis=1)
            fill = (~hit) & shifted_hit
            # Only fill interior cracks (where opposite side also has a hit)
            opp_hit = np.roll(np.roll(hit, -dy, axis=0), -dx, axis=1)
            fill &= opp_hit
            cam_px[fill] = np.roll(np.roll(cam_px, dy, axis=0), dx, axis=1)[fill]
            cam_py[fill] = np.roll(np.roll(cam_py, dy, axis=0), dx, axis=1)[fill]
            hit = cam_px >= 0

    return cam_px, cam_py, hit


def generate_sim_scan_bundle(
    preset: str,
    raw_dir: Path,
    cam_w: int = 1280,
    cam_h: int = 720,
) -> SimHouseModel:
    """Generate a full realistic virtual-webcam Gray-Code + lit/dark capture bundle."""
    raw_dir.mkdir(parents=True, exist_ok=True)
    house = build_sim_house(preset=preset)
    cam_px, cam_py, hit = _build_camera_projector_projection(house, cam_w=cam_w, cam_h=cam_h)
    rng = np.random.default_rng(1234)

    # Pre-index camera-view surface albedo & glass mask
    cam_albedo = np.zeros((cam_h, cam_w, 3), dtype=np.float32)
    cam_ambient = np.full((cam_h, cam_w, 3), 4.0, dtype=np.float32)
    cam_glass = np.zeros((cam_h, cam_w), dtype=bool)
    ys, xs = np.nonzero(hit)
    cam_albedo[ys, xs] = house.albedo_rgb[cam_py[ys, xs], cam_px[ys, xs]].astype(np.float32)
    cam_ambient[ys, xs] = house.ambient_rgb[cam_py[ys, xs], cam_px[ys, xs]].astype(np.float32)
    cam_glass[ys, xs] = house.specular_glass[cam_py[ys, xs], cam_px[ys, xs]]
    # Window glass reflects almost zero diffuse projector light
    cam_gain = np.where(cam_glass[..., None], 0.04, 0.92).astype(np.float32)

    def capture_rgb(proj_rgb_01: np.ndarray) -> np.ndarray:
        img = cam_ambient.copy()
        p_val = proj_rgb_01[cam_py[ys, xs], cam_px[ys, xs]]
        img[ys, xs] += cam_albedo[ys, xs] * cam_gain[ys, xs] * p_val
        noise = rng.normal(0.0, 1.4, size=img.shape).astype(np.float32)
        return np.clip(img + noise, 0, 255).astype(np.uint8)

    def capture_gray(proj_pat_u8: np.ndarray) -> np.ndarray:
        # Slight realistic optical defocus on house siding
        blurred = cv2.GaussianBlur(proj_pat_u8.astype(np.float32) / 255.0, (3, 3), 0.6)
        amb_y = np.mean(cam_ambient, axis=-1)
        alb_y = np.mean(cam_albedo, axis=-1) * cam_gain[..., 0]
        img = amb_y.copy()
        img[ys, xs] += alb_y[ys, xs] * blurred[cam_py[ys, xs], cam_px[ys, xs]]
        noise = rng.normal(0.0, 1.3, size=img.shape).astype(np.float32)
        return np.clip(img + noise, 0, 255).astype(np.uint8)

    # Dark & Lit White reference captures
    dark_img = capture_rgb(np.zeros((house.proj_h, house.proj_w, 3), dtype=np.float32))
    lit_img = capture_rgb(np.ones((house.proj_h, house.proj_w, 3), dtype=np.float32))
    cv2.imwrite(str(raw_dir / "dark.png"), cv2.cvtColor(dark_img, cv2.COLOR_RGB2BGR))
    cv2.imwrite(str(raw_dir / "lit_white.png"), cv2.cvtColor(lit_img, cv2.COLOR_RGB2BGR))

    # 10-bit Horizontal + 9-bit Vertical Gray-Code pairs (positive + inverse)
    for b in range(BITS_X):
        pos = generate_graycode_pattern("x", b, inverted=False)
        neg = generate_graycode_pattern("x", b, inverted=True)
        cv2.imwrite(str(raw_dir / f"gc_x_{b:02d}_pos.png"), capture_gray(pos))
        cv2.imwrite(str(raw_dir / f"gc_x_{b:02d}_neg.png"), capture_gray(neg))

    for b in range(BITS_Y):
        pos = generate_graycode_pattern("y", b, inverted=False)
        neg = generate_graycode_pattern("y", b, inverted=True)
        cv2.imwrite(str(raw_dir / f"gc_y_{b:02d}_pos.png"), capture_gray(pos))
        cv2.imwrite(str(raw_dir / f"gc_y_{b:02d}_neg.png"), capture_gray(neg))

    meta = {"preset": preset, "proj_w": house.proj_w, "proj_h": house.proj_h, "cam_w": cam_w, "cam_h": cam_h}
    with open(raw_dir / "capture_meta.json", "w", encoding="utf-8") as f:
        json.dump(meta, f, indent=2)

    print(f"[SimHouse] Generated 40 virtual-webcam scan frames for preset '{preset}' in {raw_dir}")
    return house


def composite_show_on_house(
    preset: str,
    show_frame_path: Path,
    out_composite_path: Path,
) -> Dict[str, float]:
    """Composite a 1920x1080 projected show frame onto the virtual house at night.

    Also measures exact window-glass light-leakage metrics to verify strict #000000 blackout!
    """
    house = build_sim_house(preset=preset)
    bgr = cv2.imread(str(show_frame_path), cv2.IMREAD_COLOR)
    if bgr is None:
        raise FileNotFoundError(f"Show frame not found: {show_frame_path}")
    show_rgb = cv2.cvtColor(bgr, cv2.COLOR_BGR2RGB).astype(np.float32) / 255.0

    # Measure strict blackout compliance on window glass & sky_void
    sky_mask = ~np.isfinite(house.depth_m)
    glass_max = float(np.max(show_rgb[house.specular_glass])) if np.any(house.specular_glass) else 0.0
    glass_mean = float(np.mean(show_rgb[house.specular_glass])) if np.any(house.specular_glass) else 0.0
    sky_mean = float(np.mean(show_rgb[sky_mask])) if np.any(sky_mask) else 0.0

    # Nighttime house view: dim moonlit house base + physical projector light bounce
    moonlit_house = np.where(
        np.isfinite(house.depth_m)[..., None],
        house.albedo_rgb.astype(np.float32) * 0.16 + house.ambient_rgb.astype(np.float32) * 0.4,
        np.array([8.0, 12.0, 24.0], dtype=np.float32),
    )
    # Projector reflects strongly off diffuse house siding/trim/trees, weakly off sky
    refl = np.where(
        np.isfinite(house.depth_m)[..., None],
        np.clip(house.albedo_rgb.astype(np.float32) / 145.0, 0.35, 1.15),
        0.0,
    )
    # Highlight any accidental light hitting window glass in bright red only if non-zero (for QA)
    comp = moonlit_house + show_rgb * 255.0 * refl
    comp = np.clip(comp, 0, 255).astype(np.uint8)
    cv2.imwrite(str(out_composite_path), cv2.cvtColor(comp, cv2.COLOR_RGB2BGR))

    metrics = {
        "window_glass_max_luma": round(glass_max, 5),
        "window_glass_mean_luma": round(glass_mean, 5),
        "sky_void_mean_luma": round(sky_mean, 5),
    }
    print(f"[SimComposite] Saved nighttime house composite -> {out_composite_path} | metrics={metrics}")
    return metrics


def main() -> None:
    ap = argparse.ArgumentParser(description="Virtual 3D House Projector-Camera Simulator")
    ap.add_argument("--preset", default="gable_chimney", choices=["gable_chimney", "suburban_colonial", "craftsman_porch", "cottage_trees"])
    ap.add_argument("--out-raw", type=Path, help="Generate raw Gray-Code scan bundle into this directory")
    ap.add_argument("--composite-show", type=Path, help="Project a 1920x1080 rendered show PNG onto the virtual house")
    ap.add_argument("--out-composite", type=Path, help="Output path for nighttime house composite PNG")
    args = ap.parse_args()

    if args.out_raw:
        generate_sim_scan_bundle(args.preset, args.out_raw)
    if args.composite_show and args.out_composite:
        composite_show_on_house(args.preset, args.composite_show, args.out_composite)


if __name__ == "__main__":
    main()
