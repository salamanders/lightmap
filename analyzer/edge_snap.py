"""Local 3D edge snapping, curved-arch window preservation, offline fallback,
spatial link graph construction, and cache bundle writer.

Takes either Gemini Vision's normalized paint-by-numbers proposals OR runs a
purely local 3D plane-parallax + intensity geometric analyzer when offline,
snaps every feature onto crisp 3D depth/albedo edges, enforces strict #000000
blackout over window_pane (rectangular or curved/arched) and sky_void, and
writes scene_map.json + R8 masks + diagnostic preview_pbn.png.
"""

from __future__ import annotations

import datetime
import json
import math
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import cv2
import numpy as np

from graycode import GrayCodeResult
from parallax3d import Parallax3DResult


LABEL_IDS: Dict[str, int] = {
    "sky_void": 0,
    "flat_wall": 1,
    "window_pane": 2,
    "window_frame": 3,
    "door": 4,
    "roof": 5,
    "tree": 6,
    "bush": 7,
    "porch": 8,
    "chimney": 9,
    "ground": 10,
    "trim_fascia": 11,
}

# Diagnostic paint-by-numbers preview palette (RGB)
PREVIEW_COLORS: Dict[int, Tuple[int, int, int]] = {
    0: (14, 18, 32),      # sky_void
    1: (92, 132, 118),    # flat_wall
    2: (220, 42, 65),     # window_pane (red = strict #000000 blackout!)
    3: (242, 224, 152),   # window_frame
    4: (168, 108, 66),    # door
    5: (106, 94, 136),    # roof
    6: (52, 168, 86),     # tree
    7: (118, 198, 92),    # bush
    8: (184, 146, 108),   # porch
    9: (148, 120, 106),   # chimney
    10: (174, 162, 138),  # ground
    11: (250, 240, 195),  # trim_fascia
}


def _compute_combined_gradient(lit_rgb: np.ndarray, depth_grad: np.ndarray) -> np.ndarray:
    gray = cv2.cvtColor(lit_rgb, cv2.COLOR_RGB2GRAY).astype(np.float32) / 255.0
    gx = cv2.Sobel(gray, cv2.CV_32F, 1, 0, ksize=3)
    gy = cv2.Sobel(gray, cv2.CV_32F, 0, 1, ksize=3)
    igrad = np.hypot(gx, gy)
    p98 = max(float(np.percentile(igrad, 98)), 0.05)
    igrad = np.clip(igrad / p98, 0.0, 1.0)
    return np.clip(0.62 * depth_grad + 0.38 * igrad, 0.0, 1.0)


def _snap_polyline(
    pts: List[List[float]],
    grad: np.ndarray,
    corridor_px: int = 16,
) -> List[List[float]]:
    """Snap polyline vertices perpendicularly onto the strongest local 3D+albedo edge."""
    if len(pts) < 2:
        return pts
    h, w = grad.shape
    snapped: List[List[float]] = []
    n = len(pts)

    for idx, (x, y) in enumerate(pts):
        # Local tangent from neighbors
        p_prev = pts[max(0, idx - 1)]
        p_next = pts[min(n - 1, idx + 1)]
        tx = float(p_next[0] - p_prev[0])
        ty = float(p_next[1] - p_prev[1])
        tlen = math.hypot(tx, ty)
        if tlen < 1e-4:
            snapped.append([round(float(x), 1), round(float(y), 1)])
            continue
        nx, ny = -ty / tlen, tx / tlen

        best_score = -1.0
        best_x, best_y = float(x), float(y)
        for off in range(-corridor_px, corridor_px + 1):
            sx = int(round(x + nx * off))
            sy = int(round(y + ny * off))
            if 1 <= sx < w - 1 and 1 <= sy < h - 1:
                # Slight proximity preference so we don't jump to unrelated distant edges
                gval = float(grad[sy, sx])
                score = gval - 0.012 * abs(off)
                if score > best_score:
                    best_score = score
                    best_x, best_y = float(sx), float(sy)
        # Only accept snap if there's a meaningful edge nearby
        if best_score > 0.20:
            snapped.append([round(best_x, 1), round(best_y, 1)])
        else:
            snapped.append([round(float(x), 1), round(float(y), 1)])
    return snapped


def _snap_window_polygon_preserve_arch(
    poly: List[List[float]],
    grad: np.ndarray,
    valid_mask: np.ndarray,
    lit_gray: np.ndarray,
    max_radial_px: int = 12,
) -> List[List[float]]:
    """Snap window_pane polygon radially onto glass-vs-trim boundaries while
    strictly preserving curved/arched tops (never collapsing to a rectangle)."""
    if len(poly) < 3:
        return poly
    h, w = grad.shape
    arr = np.array(poly, dtype=np.float32)
    cx, cy = float(np.mean(arr[:, 0])), float(np.mean(arr[:, 1]))

    refined: List[List[float]] = []
    for px, py in arr:
        rx = float(px - cx)
        ry = float(py - cy)
        rlen = math.hypot(rx, ry)
        if rlen < 4.0:
            refined.append([round(float(px), 1), round(float(py), 1)])
            continue
        ux, uy = rx / rlen, ry / rlen
        best_score = -1.0
        best_x, best_y = float(px), float(py)
        for off in range(-max_radial_px, max_radial_px + 1):
            sx = int(round(px + ux * off))
            sy = int(round(py + uy * off))
            if 2 <= sx < w - 2 and 2 <= sy < h - 2:
                # Look for transition from dark/invalid interior to brighter trim exterior
                in_x = int(np.clip(round(sx - ux * 3.0), 0, w - 1))
                in_y = int(np.clip(round(sy - uy * 3.0), 0, h - 1))
                out_x = int(np.clip(round(sx + ux * 3.0), 0, w - 1))
                out_y = int(np.clip(round(sy + uy * 3.0), 0, h - 1))
                contrast = max(0.0, float(lit_gray[out_y, out_x]) - float(lit_gray[in_y, in_x])) / 255.0
                val_jump = 0.35 if (valid_mask[out_y, out_x] > 0 and valid_mask[in_y, in_x] == 0) else 0.0
                score = float(grad[sy, sx]) * 0.55 + contrast * 0.65 + val_jump - 0.015 * abs(off)
                if score > best_score:
                    best_score = score
                    best_x, best_y = float(sx), float(sy)
        if best_score > 0.28:
            refined.append([round(best_x, 1), round(best_y, 1)])
        else:
            refined.append([round(float(px), 1), round(float(py), 1)])
    return refined


def _polyline_metrics(
    pts: List[List[float]],
    depth_rel: np.ndarray,
    valid: np.ndarray,
) -> Tuple[float, float, float, List[float]]:
    """Compute length_px, slope_deg, median depth_rel, and outward/upward normal_2d."""
    if len(pts) < 2:
        return 0.0, 0.0, 0.0, [0.0, -1.0]
    length = 0.0
    for i in range(len(pts) - 1):
        length += math.hypot(pts[i + 1][0] - pts[i][0], pts[i + 1][1] - pts[i][1])

    dx = pts[-1][0] - pts[0][0]
    dy = pts[-1][1] - pts[0][1]
    slope_deg = math.degrees(math.atan2(dy, dx))
    # Normalize slope_deg into [-90, 90] so horizontal is ~0 and vertical is ~90
    if slope_deg > 90.0:
        slope_deg -= 180.0
    elif slope_deg < -90.0:
        slope_deg += 180.0

    # Normal perpendicular to overall segment, biased upward (-Y) for horizontal/sloped ledges
    seg_len = max(math.hypot(dx, dy), 1e-5)
    nx, ny = -dy / seg_len, dx / seg_len
    if abs(slope_deg) < 65.0 and ny > 0.0:
        nx, ny = -nx, -ny

    # Sample depth along polyline
    h, w = depth_rel.shape
    samples: List[float] = []
    for i in range(len(pts) - 1):
        x0, y0 = pts[i]
        x1, y1 = pts[i + 1]
        steps = max(4, int(math.hypot(x1 - x0, y1 - y0) / 10.0))
        for s in range(steps + 1):
            t = s / float(steps)
            sx = int(np.clip(round(x0 + (x1 - x0) * t), 0, w - 1))
            sy = int(np.clip(round(y0 + (y1 - y0) * t), 0, h - 1))
            if valid[sy, sx]:
                samples.append(float(depth_rel[sy, sx]))
    med_d = float(np.median(samples)) if samples else 0.0
    return round(length, 1), round(slope_deg, 1), round(med_d, 3), [round(nx, 3), round(ny, 3)]


def _polygon_bbox_centroid_depth(
    poly: List[List[float]],
    depth_rel: np.ndarray,
    valid: np.ndarray,
) -> Tuple[List[int], List[float], float]:
    h, w = depth_rel.shape
    arr = np.round(np.array(poly, dtype=np.float32)).astype(np.int32)
    arr[:, 0] = np.clip(arr[:, 0], 0, w - 1)
    arr[:, 1] = np.clip(arr[:, 1], 0, h - 1)
    x, y, bw, bh = cv2.boundingRect(arr)
    mask = np.zeros((h, w), dtype=np.uint8)
    cv2.fillPoly(mask, [arr], 255)
    ys, xs = np.nonzero(mask)
    if len(xs) > 0:
        cx, cy = float(np.mean(xs)), float(np.mean(ys))
        vals = depth_rel[(mask > 0) & valid]
        med_d = float(np.median(vals)) if len(vals) > 0 else 0.0
    else:
        cx, cy = float(x + bw * 0.5), float(y + bh * 0.5)
        med_d = 0.0
    return [int(x), int(y), int(bw), int(bh)], [round(cx, 1), round(cy, 1)], round(med_d, 3)


def _offline_geometric_pbn(
    gc: GrayCodeResult,
    p3d: Parallax3DResult,
) -> Dict[str, Any]:
    """Purely local 3D plane-parallax + intensity paint-by-numbers fallback.

    Runs automatically whenever GEMINI_API_KEY is absent or --offline-scan is set.
    Separates sky_void, foreground trees/bushes/retaining wall/benches, main facade
    wall, chimney stack + stepped shoulder, curved/arched and rectangular window panes
    with window sills & frames, sloped gable roof eaves + eave returns, and vertical
    wall corners/downspouts.
    """
    h, w = gc.proj_h, gc.proj_w
    valid = gc.projector_valid > 0
    lit_rgb = gc.projector_lit
    lit_gray = cv2.cvtColor(lit_rgb, cv2.COLOR_RGB2GRAY)
    hsv = cv2.cvtColor(lit_rgb, cv2.COLOR_RGB2HSV)
    depth = p3d.depth_rel

    regions: List[Dict[str, Any]] = []
    polylines: List[Dict[str, Any]] = []
    anchors: List[Dict[str, Any]] = []

    # 1. Sky / Void: invalid pixels connected to top or left/right outer borders
    inv_u8 = (~valid).astype(np.uint8) * 255
    num_cc, cc_labels, cc_stats, _ = cv2.connectedComponentsWithStats(inv_u8, connectivity=8)
    sky_mask = np.zeros((h, w), dtype=np.uint8)
    interior_holes = np.zeros((h, w), dtype=np.uint8)
    for cid in range(1, num_cc):
        x, y, bw, bh, area = cc_stats[cid]
        if area < 400:
            continue
        touches_top_or_side = (y <= 3) or (x <= 3) or (x + bw >= w - 4)
        if touches_top_or_side:
            sky_mask[cc_labels == cid] = 255
        else:
            # Enclosed dark/invalid opening inside the house silhouette -> candidate window_pane!
            interior_holes[cc_labels == cid] = 255

    # Also detect low-albedo dark recessed glass regions even if they got faint return
    dark_recess = (
        valid
        & (lit_gray < 42)
        & (depth < -0.04)
        & (np.arange(h)[:, None] < int(h * 0.78))
    ).astype(np.uint8) * 255
    dark_recess = cv2.morphologyEx(
        dark_recess, cv2.MORPH_OPEN, cv2.getStructuringElement(cv2.MORPH_RECT, (7, 7))
    )
    win_candidates = cv2.bitwise_or(interior_holes, dark_recess)
    win_candidates = cv2.morphologyEx(
        win_candidates, cv2.MORPH_CLOSE, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (9, 9))
    )

    # 2. Foreground foliage (trees & bushes) via positive 3D parallax + organic hue/texture
    # Compute local texture variance to distinguish foliage from flat architectural planes
    gray_f = lit_gray.astype(np.float32)
    mean_g = cv2.GaussianBlur(gray_f, (9, 9), 2.5)
    var_g = cv2.GaussianBlur((gray_f - mean_g) ** 2, (9, 9), 2.5)
    std_g = np.sqrt(np.maximum(var_g, 0.0))

    # Foliage color cues: green or autumn red/rust leaves, or high foreground parallax + texture
    hue = hsv[..., 0]
    sat = hsv[..., 1]
    val = hsv[..., 2]
    is_green = (hue >= 28) & (hue <= 92) & (sat >= 42) & (val >= 28)
    is_red_maple = ((hue <= 18) | (hue >= 165)) & (sat >= 65) & (val >= 35)
    foliage_fg = (
        valid
        & (depth > 0.22)
        & (is_green | is_red_maple | (std_g > 11.0))
        & (np.arange(h)[:, None] < int(h * 0.90))
    ).astype(np.uint8) * 255
    foliage_fg = cv2.morphologyEx(
        foliage_fg, cv2.MORPH_CLOSE, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (15, 15))
    )
    foliage_fg = cv2.morphologyEx(
        foliage_fg, cv2.MORPH_OPEN, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (13, 13))
    )

    num_fg, fg_labels, fg_stats, _ = cv2.connectedComponentsWithStats(foliage_fg, connectivity=8)
    tree_idx = 0
    bush_idx = 0
    foliage_mask_all = np.zeros((h, w), dtype=np.uint8)
    for cid in range(1, num_fg):
        x, y, bw, bh, area = fg_stats[cid]
        if area < 4500:
            continue
        # Ignore thin architectural stair rails/benches misclassified as foliage
        if bh < 45 or bw < 45:
            continue
        blob = (fg_labels == cid).astype(np.uint8) * 255
        contours, _ = cv2.findContours(blob, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
        if not contours:
            continue
        cnt = max(contours, key=cv2.contourArea)
        eps = 0.018 * cv2.arcLength(cnt, True)
        approx = cv2.approxPolyDP(cnt, eps, True).reshape(-1, 2)
        if len(approx) < 4:
            continue
        poly = [[float(px), float(py)] for px, py in approx]

        # Classify tall/elevated canopies as `tree`, low wide shrubs as `bush`
        is_tree = (bh > h * 0.20) or (y < h * 0.45 and area > 7000)
        # Fill interior holes of each foliage contour so leaf gaps are never misread as windows
        cv2.drawContours(foliage_mask_all, [cnt], -1, 255, -1)
        if is_tree:
            tree_idx += 1
            tid = f"tree_{tree_idx}"
            # Topmost point of canopy = tree_crown
            top_i = int(np.argmin(cnt[:, 0, 1]))
            crown_pt = [float(cnt[top_i, 0, 0]), float(cnt[top_i, 0, 1])]
            regions.append(
                {
                    "id": tid,
                    "type": "tree",
                    "polygon": poly,
                    "confidence": 0.86,
                    "meta": {"crown_pt": crown_pt},
                }
            )
            anchors.append(
                {
                    "id": f"crown_{tid}",
                    "type": "tree_crown",
                    "pos": crown_pt,
                    "parent_id": tid,
                }
            )
        else:
            bush_idx += 1
            regions.append(
                {
                    "id": f"bush_{bush_idx}",
                    "type": "bush",
                    "polygon": poly,
                    "confidence": 0.84,
                    "meta": {},
                }
            )

    # Dilate foliage mask slightly so leaf gaps next to trees are excluded from windows
    foliage_excl = cv2.dilate(
        foliage_mask_all, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (23, 23)), iterations=1
    )

    # 3. Extract Window Panes (preserving curved/arched tops!) + Window Sills + Frames
    win_clean = cv2.bitwise_and(win_candidates, cv2.bitwise_not(foliage_excl))
    win_cnts, _ = cv2.findContours(win_clean, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
    win_idx = 0
    window_masks = np.zeros((h, w), dtype=np.uint8)
    for cnt in win_cnts:
        area = cv2.contourArea(cnt)
        if area < 2800 or area > (w * h * 0.16):
            continue
        x, y, bw, bh = cv2.boundingRect(cnt)
        if bw < 45 or bh < 55 or y < int(h * 0.14) or (y + bh) > int(h * 0.78):
            continue
        if (area / float(bw * bh)) < 0.58:
            continue
        # Must be surrounded by valid architectural wall (evaluate strictly on the exterior ring!)
        pad = 24
        x0, y0 = max(0, x - pad), max(0, y - pad)
        x1, y1 = min(w, x + bw + pad), min(h, y + bh + pad)
        pane_local = np.zeros((h, w), dtype=np.uint8)
        cv2.drawContours(pane_local, [cnt], -1, 255, -1)
        ext_ring = (pane_local[y0:y1, x0:x1] == 0)
        ring_valid_mask = valid[y0:y1, x0:x1] & ext_ring
        ring_ratio = float(np.count_nonzero(ring_valid_mask)) / max(1.0, float(np.count_nonzero(ext_ring)))
        if ring_ratio < 0.55:
            continue
        ring_depths = depth[y0:y1, x0:x1][ring_valid_mask]
        if len(ring_depths) == 0 or float(np.median(ring_depths)) > 0.22:
            continue

        win_idx += 1
        wid = f"win_{win_idx}"
        sill_id = f"sill_{win_idx}"

        # Detect whether the top edge is curved/arched vs rectangular
        top_slice_y = y + max(2, int(bh * 0.08))
        mid_slice_y = y + max(4, int(bh * 0.35))
        top_w = int(np.count_nonzero(pane_local[top_slice_y, x : x + bw]))
        mid_w = max(1, int(np.count_nonzero(pane_local[mid_slice_y, x : x + bw])))
        is_arched = (top_w / float(mid_w)) < 0.74

        # Use finer Douglas-Peucker epsilon for arched windows so the curve stays smooth!
        eps_factor = 0.006 if is_arched else 0.018
        approx = cv2.approxPolyDP(cnt, eps_factor * cv2.arcLength(cnt, True), True).reshape(-1, 2)
        if len(approx) < 4:
            continue
        poly = [[float(px), float(py)] for px, py in approx]
        cv2.fillPoly(window_masks, [approx.astype(np.int32)], 255)

        regions.append(
            {
                "id": wid,
                "type": "window_pane",
                "polygon": poly,
                "confidence": 0.92,
                "blackout": True,
                "meta": {
                    "sill_id": sill_id,
                    "shape": "arched" if is_arched else "rectangular",
                },
            }
        )

        # Window sill sits cleanly right below the window pane (+6px onto trim)
        sill_y = float(min(h - 4, y + bh + 6))
        sill_x0 = float(max(0, x - 12))
        sill_x1 = float(min(w - 1, x + bw + 12))
        polylines.append(
            {
                "id": sill_id,
                "type": "window_sill",
                "parent_region_id": wid,
                "points": [[sill_x0, sill_y], [sill_x1, sill_y]],
            }
        )
        polylines.append(
            {
                "id": f"frame_left_{win_idx}",
                "type": "window_frame_left",
                "parent_region_id": wid,
                "points": [[float(max(0, x - 8)), float(y + bh)], [float(max(0, x - 8)), float(y)]],
            }
        )
        polylines.append(
            {
                "id": f"frame_right_{win_idx}",
                "type": "window_frame_right",
                "parent_region_id": wid,
                "points": [[float(min(w - 1, x + bw + 8)), float(y + bh)], [float(min(w - 1, x + bw + 8)), float(y)]],
            }
        )

    # 4. House Silhouette & Roofline (isolated strictly to architectural walls above ground!)
    # Exclude ground band (bottom 24%), foliage, and high-parallax yard foreground
    arch_wall = (
        valid
        & (sky_mask == 0)
        & (foliage_excl == 0)
        & (depth < 0.25)
        & (np.arange(h)[:, None] < int(h * 0.76))
    ).astype(np.uint8) * 255
    arch_wall = cv2.bitwise_or(arch_wall, window_masks)
    arch_wall = cv2.morphologyEx(
        arch_wall, cv2.MORPH_CLOSE, cv2.getStructuringElement(cv2.MORPH_RECT, (19, 19))
    )
    arch_wall = cv2.morphologyEx(
        arch_wall, cv2.MORPH_OPEN, cv2.getStructuringElement(cv2.MORPH_RECT, (15, 15))
    )

    # Keep only the largest connected architectural facade mass
    h_cnts, _ = cv2.findContours(arch_wall, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
    house_body = np.zeros((h, w), dtype=np.uint8)
    if h_cnts:
        main_cnt = max(h_cnts, key=cv2.contourArea)
        cv2.drawContours(house_body, [main_cnt], -1, 255, -1)
        wall_approx = cv2.approxPolyDP(main_cnt, 0.008 * cv2.arcLength(main_cnt, True), True).reshape(-1, 2)
        regions.append(
            {
                "id": "wall_main",
                "type": "flat_wall",
                "polygon": [[float(px), float(py)] for px, py in wall_approx],
                "confidence": 0.93,
                "meta": {},
            }
        )

    col_has_house = np.any(house_body > 0, axis=0)
    hx_indices = np.nonzero(col_has_house)[0]
    if len(hx_indices) > 80:
        hx0, hx1 = int(hx_indices[0]), int(hx_indices[-1])

        # Sample top profile y_top(x) every 8 px across the true facade width
        xs_prof = np.arange(hx0 + 8, hx1 - 8, 8)
        ys_prof = np.array(
            [int(np.argmax(house_body[:, x] > 0)) for x in xs_prof], dtype=np.float32
        )

        # Detect tall narrow chimney protrusion rising steeply above surrounding gable/roof
        pad_r = 14
        yp_pad = np.pad(ys_prof, pad_r, mode="edge")
        med_top = np.array(
            [float(np.median(yp_pad[i : i + 2 * pad_r + 1])) for i in range(len(ys_prof))],
            dtype=np.float32,
        )
        chimney_cols = (med_top - ys_prof) > 36.0
        chimney_x_range: Optional[Tuple[int, int]] = None
        if np.any(chimney_cols):
            runs = []
            in_run = False
            rs = 0
            for idx_c, flag in enumerate(chimney_cols):
                if flag and not in_run:
                    rs = idx_c
                    in_run = True
                elif not flag and in_run:
                    runs.append((rs, idx_c - 1))
                    in_run = False
            if in_run:
                runs.append((rs, len(chimney_cols) - 1))
            if runs:
                r0, r1 = max(runs, key=lambda r: r[1] - r[0])
                cx0, cx1 = int(xs_prof[r0]), int(xs_prof[r1])
                cy_top = float(np.min(ys_prof[r0 : r1 + 1]))
                if 45 <= (cx1 - cx0) <= w * 0.22:
                    chimney_x_range = (cx0, cx1)
                    cy_bot = float(min(h * 0.76, cy_top + max(180.0, h * 0.65)))
                    regions.append(
                        {
                            "id": "chimney_main",
                            "type": "chimney",
                            "polygon": [
                                [float(cx0), cy_top],
                                [float(cx1), cy_top],
                                [float(cx1), cy_bot],
                                [float(cx0), cy_bot],
                            ],
                            "confidence": 0.90,
                            "meta": {},
                        }
                    )
                    anchors.append(
                        {
                            "id": "top_chimney",
                            "type": "chimney_top",
                            "pos": [round((cx0 + cx1) * 0.5, 1), round(cy_top, 1)],
                            "parent_id": "chimney_main",
                        }
                    )
                    polylines.append(
                        {
                            "id": "chimney_edge_left",
                            "type": "wall_corner",
                            "parent_region_id": "chimney_main",
                            "points": [[float(cx0), cy_top + 12.0], [float(cx0), float(h * 0.74)]],
                        }
                    )
                    # Search for a stepped chimney shoulder right beside the chimney
                    sh_x0 = min(w - 1, cx1 + 4)
                    sh_x1 = min(w - 1, cx1 + 95)
                    sh_y0 = int(cy_top + 110)
                    sh_y1 = int(min(h * 0.55, cy_top + 360))
                    if sh_x1 > sh_x0 + 20 and sh_y1 > sh_y0 + 20:
                        sh_patch = p3d.depth_grad[sh_y0:sh_y1, sh_x0:sh_x1]
                        row_s = np.mean(sh_patch, axis=1)
                        if float(np.max(row_s)) > 0.22:
                            sy_best = float(sh_y0 + int(np.argmax(row_s)))
                            polylines.append(
                                {
                                    "id": "chimney_shoulder_right",
                                    "type": "chimney_shoulder",
                                    "parent_region_id": "chimney_main",
                                    "points": [[float(cx1), sy_best], [float(sh_x1 - 15), sy_best]],
                                }
                            )

        # Fit roof eaves cleanly across the upper gable/roof (ignoring recessed lower side wings)
        roof_mask_pts = np.ones(len(xs_prof), dtype=bool)
        if chimney_x_range is not None:
            roof_mask_pts &= ~((xs_prof >= chimney_x_range[0] - 10) & (xs_prof <= chimney_x_range[1] + 10))
        # Trim lower side-entry wings where roofline jumps sharply downward by > 70px
        dy_step = np.abs(np.diff(ys_prof, prepend=ys_prof[0]))
        big_drops = np.nonzero((dy_step > 70.0) & roof_mask_pts)[0]
        for bd in big_drops:
            if bd > len(xs_prof) * 0.65 and ys_prof[bd] > np.median(ys_prof) + 45:
                roof_mask_pts[bd:] = False
            elif bd < len(xs_prof) * 0.35 and ys_prof[bd - 1] > np.median(ys_prof) + 45:
                roof_mask_pts[:bd] = False

        rx = xs_prof[roof_mask_pts]
        ry = ys_prof[roof_mask_pts]

        if len(rx) >= 6:
            peak_idx = int(np.argmin(ry))
            peak_x, peak_y = float(rx[peak_idx]), float(ry[peak_idx])
            end_y_avg = 0.5 * (float(ry[0]) + float(ry[-1]))
            is_gable = (end_y_avg - peak_y) > 45.0 and (0.15 * len(rx) < peak_idx < 0.85 * len(rx))

            if is_gable:
                anchors.append(
                    {
                        "id": "gable_peak_main",
                        "type": "gable_peak",
                        "pos": [round(peak_x, 1), round(peak_y, 1)],
                        "parent_id": "wall_main",
                    }
                )
                lx, ly = rx[: peak_idx + 1], ry[: peak_idx + 1]
                if len(lx) >= 3:
                    m_l, b_l = np.polyfit(lx, ly, 1)
                    polylines.append(
                        {
                            "id": "eave_gable_left",
                            "type": "roof_eave",
                            "points": [
                                [float(lx[0]), float(m_l * lx[0] + b_l)],
                                [float(lx[-1]), float(m_l * lx[-1] + b_l)],
                            ],
                        }
                    )
                    polylines.append(
                        {
                            "id": "eave_return_left",
                            "type": "eave_return",
                            "points": [
                                [float(max(0, lx[0] - 22)), float(m_l * lx[0] + b_l + 6)],
                                [float(lx[0] + 55), float(m_l * lx[0] + b_l + 6)],
                            ],
                        }
                    )
                rx_r, ry_r = rx[peak_idx:], ry[peak_idx:]
                if len(rx_r) >= 3:
                    m_r, b_r = np.polyfit(rx_r, ry_r, 1)
                    polylines.append(
                        {
                            "id": "eave_gable_right",
                            "type": "roof_eave",
                            "points": [
                                [float(rx_r[0]), float(m_r * rx_r[0] + b_r)],
                                [float(rx_r[-1]), float(m_r * rx_r[-1] + b_r)],
                            ],
                        }
                    )
                    polylines.append(
                        {
                            "id": "eave_return_right",
                            "type": "eave_return",
                            "points": [
                                [float(rx_r[-1] - 55), float(m_r * rx_r[-1] + b_r + 6)],
                                [float(min(w - 1, rx_r[-1] + 22)), float(m_r * rx_r[-1] + b_r + 6)],
                            ],
                        }
                    )
            else:
                m_h, b_h = np.polyfit(rx, ry, 1)
                eave_pts = [
                    [float(rx[0]), float(m_h * rx[0] + b_h)],
                    [float(rx[len(rx) // 2]), float(m_h * rx[len(rx) // 2] + b_h)],
                    [float(rx[-1]), float(m_h * rx[-1] + b_h)],
                ]
                polylines.append({"id": "eave_main", "type": "roof_eave", "points": eave_pts})
                polylines.append(
                    {
                        "id": "gutter_main",
                        "type": "gutter",
                        "points": [[p[0], p[1] + 10.0] for p in eave_pts],
                    }
                )

        # Outer vertical wall corners (left & right main gable edges)
        if len(rx) >= 2:
            polylines.append(
                {
                    "id": "corner_left",
                    "type": "wall_corner",
                    "points": [[float(rx[0] + 12), float(ry[0] + 18)], [float(rx[0] + 12), float(h * 0.74)]],
                }
            )
            polylines.append(
                {
                    "id": "corner_right",
                    "type": "wall_corner",
                    "points": [[float(rx[-1] - 12), float(ry[-1] + 18)], [float(rx[-1] - 12), float(h * 0.74)]],
                }
            )

    # 5. Lower ground_edge / retaining_wall horizontal ledge via depth jump in lower third
    lower_y0, lower_y1 = int(h * 0.70), int(h * 0.92)
    row_edge = np.mean(p3d.depth_grad[lower_y0:lower_y1, int(w * 0.12) : int(w * 0.88)], axis=1)
    if len(row_edge) > 0 and float(np.max(row_edge)) > 0.14:
        ledge_y = float(lower_y0 + int(np.argmax(row_edge)))
        polylines.append(
            {
                "id": "retaining_wall_main",
                "type": "retaining_wall",
                "points": [[float(w * 0.12), ledge_y], [float(w * 0.50), ledge_y], [float(w * 0.88), ledge_y]],
            }
        )
        ground_y = min(float(h - 24), ledge_y + 42.0)
    else:
        ground_y = float(h * 0.86)

    polylines.append(
        {
            "id": "ground_snowline",
            "type": "ground_edge",
            "points": [[60.0, ground_y], [float(w * 0.5), ground_y], [float(w - 60), ground_y]],
        }
    )

    return {"regions": regions, "polylines": polylines, "anchors": anchors}


def _convert_normalized_gemini(raw: Dict[str, Any], w: int, h: int) -> Dict[str, Any]:
    """Scale Gemini normalized [0..1000] coordinates into projector pixels."""
    sx, sy = w / 1000.0, h / 1000.0
    out_regions = []
    for r in raw.get("regions", []):
        poly = [[float(p[0]) * sx, float(p[1]) * sy] for p in r.get("polygon", []) if len(p) == 2]
        if len(poly) < 3:
            continue
        meta = dict(r.get("meta", {}))
        if "crown_pt" in meta and len(meta["crown_pt"]) == 2:
            meta["crown_pt"] = [float(meta["crown_pt"][0]) * sx, float(meta["crown_pt"][1]) * sy]
        out_regions.append(
            {
                "id": str(r.get("id", f"reg_{len(out_regions)+1}")),
                "type": str(r.get("type", "flat_wall")),
                "polygon": poly,
                "confidence": float(r.get("confidence", 0.85)),
                "blackout": str(r.get("type", "")) in ("window_pane", "sky_void"),
                "meta": meta,
            }
        )
    out_polylines = []
    for pl in raw.get("polylines", []):
        pts = [[float(p[0]) * sx, float(p[1]) * sy] for p in pl.get("points", []) if len(p) == 2]
        if len(pts) < 2:
            continue
        item: Dict[str, Any] = {
            "id": str(pl.get("id", f"poly_{len(out_polylines)+1}")),
            "type": str(pl.get("type", "roof_eave")),
            "points": pts,
        }
        if pl.get("parent_region_id"):
            item["parent_region_id"] = str(pl["parent_region_id"])
        out_polylines.append(item)
    out_anchors = []
    for a in raw.get("anchors", []):
        pos = a.get("pos", [])
        if len(pos) != 2:
            continue
        out_anchors.append(
            {
                "id": str(a.get("id", f"anc_{len(out_anchors)+1}")),
                "type": str(a.get("type", "tree_crown")),
                "pos": [round(float(pos[0]) * sx, 1), round(float(pos[1]) * sy, 1)],
                "parent_id": str(a.get("parent_id", "")),
            }
        )
    return {"regions": out_regions, "polylines": out_polylines, "anchors": out_anchors}


def _eval_polyline_y_at_x(pts: List[List[float]], x: float) -> Optional[float]:
    for i in range(len(pts) - 1):
        x0, y0 = pts[i]
        x1, y1 = pts[i + 1]
        lo, hi = min(x0, x1), max(x0, x1)
        if lo - 2.0 <= x <= hi + 2.0:
            if abs(x1 - x0) < 1e-4:
                return 0.5 * (y0 + y1)
            t = np.clip((x - x0) / (x1 - x0), 0.0, 1.0)
            return float(y0 + t * (y1 - y0))
    return None


def _build_spatial_links(
    regions: List[Dict[str, Any]],
    polylines: List[Dict[str, Any]],
    scale_px_per_m: float,
) -> Dict[str, List[Dict[str, Any]]]:
    """Precompute O(1) cross-feature choreography links for the C++26 Vignette Director."""
    eaves = [p for p in polylines if p["type"] in ("roof_eave", "gutter", "chimney_shoulder")]
    sills = [p for p in polylines if p["type"] == "window_sill"]
    downspouts = [p for p in polylines if p["type"] == "downspout"]
    launch_ledges = [
        p for p in polylines if p["type"] in ("ground_edge", "retaining_wall", "bench_top", "window_sill", "porch_rail")
    ]
    trees = [r for r in regions if r["type"] == "tree"]
    bushes = [r for r in regions if r["type"] == "bush"]

    # 1. eave_above_windows
    eave_above_windows: List[Dict[str, Any]] = []
    for sill in sills:
        sx = 0.5 * (sill["points"][0][0] + sill["points"][-1][0])
        sy = 0.5 * (sill["points"][0][1] + sill["points"][-1][1])
        best_eave = None
        best_drop = 1e9
        best_ey = 0.0
        for eave in eaves:
            ey = _eval_polyline_y_at_x(eave["points"], sx)
            if ey is None:
                continue
            drop = sy - ey
            if 0.6 * scale_px_per_m <= drop <= 4.2 * scale_px_per_m and drop < best_drop:
                best_drop = drop
                best_eave = eave
                best_ey = ey
        if best_eave is not None:
            eave_above_windows.append(
                {
                    "eave_id": best_eave["id"],
                    "eave_x": round(sx, 1),
                    "eave_y": round(best_ey, 1),
                    "sill_id": sill["id"],
                    "drop_px": round(best_drop, 1),
                }
            )

    # 2. stacked_window_pairs (vertically aligned multi-story sills)
    stacked_window_pairs: List[Dict[str, Any]] = []
    for i, s_top in enumerate(sills):
        tx = 0.5 * (s_top["points"][0][0] + s_top["points"][-1][0])
        ty = 0.5 * (s_top["points"][0][1] + s_top["points"][-1][1])
        for j, s_bot in enumerate(sills):
            if i == j:
                continue
            bx = 0.5 * (s_bot["points"][0][0] + s_bot["points"][-1][0])
            by = 0.5 * (s_bot["points"][0][1] + s_bot["points"][-1][1])
            dy = by - ty
            if abs(bx - tx) <= max(110.0, 0.7 * scale_px_per_m) and 0.6 * scale_px_per_m <= dy <= 3.5 * scale_px_per_m:
                stacked_window_pairs.append(
                    {
                        "upper_sill_id": s_top["id"],
                        "lower_sill_id": s_bot["id"],
                        "drop_px": round(dy, 1),
                    }
                )

    # 3. adjacent_window_pairs
    adjacent_window_pairs: List[Dict[str, Any]] = []
    for i in range(len(sills)):
        ax = 0.5 * (sills[i]["points"][0][0] + sills[i]["points"][-1][0])
        ay = 0.5 * (sills[i]["points"][0][1] + sills[i]["points"][-1][1])
        for j in range(i + 1, len(sills)):
            bx = 0.5 * (sills[j]["points"][0][0] + sills[j]["points"][-1][0])
            by = 0.5 * (sills[j]["points"][0][1] + sills[j]["points"][-1][1])
            dist = math.hypot(bx - ax, by - ay)
            if abs(by - ay) < 1.2 * scale_px_per_m and 0.6 * scale_px_per_m <= dist <= 5.5 * scale_px_per_m:
                adjacent_window_pairs.append(
                    {"sill_a": sills[i]["id"], "sill_b": sills[j]["id"], "dist_px": round(dist, 1)}
                )

    # 4. tree_launch_sites
    tree_launch_sites: List[Dict[str, Any]] = []
    for tree in trees:
        bx, by, bw, bh = tree["bbox"]
        tcx, tcy = tree["centroid"]
        best_launch = None
        best_dist = 1e9
        for ledge in launch_ledges:
            for p0, p1 in zip(ledge["points"][:-1], ledge["points"][1:]):
                # Prefer a launch spot slightly to the side & below the canopy center
                lx = float(np.clip(tcx + (bw * 0.55 if tcx < 960 else -bw * 0.55), min(p0[0], p1[0]), max(p0[0], p1[0])))
                ly = _eval_polyline_y_at_x([p0, p1], lx)
                if ly is None or ly < by + bh * 0.35:
                    continue
                d = math.hypot(lx - tcx, ly - (by + bh))
                if d < best_dist:
                    best_dist = d
                    best_launch = (ledge, [round(lx, 1), round(ly, 1)])
        if best_launch is not None:
            ledge, lpos = best_launch
            tree_launch_sites.append(
                {
                    "tree_id": tree["id"],
                    "launch_type": ledge["type"],
                    "launch_id": ledge["id"],
                    "launch_pos": lpos,
                    "target_zone": [
                        [round(bx + bw * 0.18, 1), round(by + bh * 0.18, 1)],
                        [round(bx + bw * 0.82, 1), round(by + bh * 0.78, 1)],
                    ],
                }
            )

    # 5. eave_to_downspout_joints
    eave_to_downspout_joints: List[Dict[str, Any]] = []
    for ds in downspouts:
        top_pt = min(ds["points"], key=lambda p: p[1])
        for eave in eaves:
            for ep in eave["points"]:
                if math.hypot(ep[0] - top_pt[0], ep[1] - top_pt[1]) < 90.0:
                    eave_to_downspout_joints.append(
                        {
                            "gutter_id": eave["id"],
                            "downspout_id": ds["id"],
                            "joint_pos": [round(top_pt[0], 1), round(top_pt[1], 1)],
                        }
                    )
                    break

    # 6. bush_to_tree_hops
    bush_to_tree_hops: List[Dict[str, Any]] = []
    for bush in bushes:
        for tree in trees:
            dist = math.hypot(bush["centroid"][0] - tree["centroid"][0], bush["centroid"][1] - tree["centroid"][1])
            if dist <= 3.8 * scale_px_per_m:
                bush_to_tree_hops.append(
                    {"bush_id": bush["id"], "tree_id": tree["id"], "dist_px": round(dist, 1)}
                )

    return {
        "eave_above_windows": eave_above_windows,
        "stacked_window_pairs": stacked_window_pairs,
        "tree_launch_sites": tree_launch_sites,
        "eave_to_downspout_joints": eave_to_downspout_joints,
        "adjacent_window_pairs": adjacent_window_pairs,
        "bush_to_tree_hops": bush_to_tree_hops,
    }


def _estimate_facade_scale(regions: List[Dict[str, Any]], proj_h: int) -> float:
    """Estimate projector pixels per physical meter from architectural priors."""
    estimates: List[float] = []
    for r in regions:
        _, _, bw, bh = r["bbox"]
        if r["type"] == "window_pane" and bw >= 45:
            # Typical residential window width ~0.95m (or ~1.4m for wide picture windows)
            aspect = bw / max(float(bh), 1.0)
            est_w_m = 1.35 if aspect > 1.25 else 0.95
            estimates.append(bw / est_w_m)
        elif r["type"] == "door" and bh >= 120:
            estimates.append(bh / 2.05)
    if estimates:
        return round(float(np.clip(np.median(estimates), 80.0, 340.0)), 1)
    return round(proj_h / 6.0, 1)


def build_and_write_scene_map(
    gc: GrayCodeResult,
    p3d: Parallax3DResult,
    gemini_raw: Optional[Dict[str, Any]],
    out_dir: Path,
    source_label: str = "live_webcam",
    gemini_model: str = "gemini-2.5-flash",
) -> Dict[str, Any]:
    """Snap semantic labels to 3D edges, enforce blackout masks, and write cache bundle."""
    out_dir.mkdir(parents=True, exist_ok=True)
    h, w = gc.proj_h, gc.proj_w
    valid = gc.projector_valid > 0
    lit_gray = cv2.cvtColor(gc.projector_lit, cv2.COLOR_RGB2GRAY)
    grad = _compute_combined_gradient(gc.projector_lit, p3d.depth_grad)

    if gemini_raw is not None:
        semantic = _convert_normalized_gemini(gemini_raw, w, h)
        backend = "gemini"
    else:
        semantic = _offline_geometric_pbn(gc, p3d)
        backend = "local_geometric_fallback"

    # Refine regions & snap curved/arched window polygons
    final_regions: List[Dict[str, Any]] = []
    for r in semantic.get("regions", []):
        poly = r["polygon"]
        if r["type"] == "window_pane":
            poly = _snap_window_polygon_preserve_arch(poly, grad, gc.projector_valid, lit_gray)
        bbox, centroid, depth_med = _polygon_bbox_centroid_depth(poly, p3d.depth_rel, valid)
        entry: Dict[str, Any] = {
            "id": r["id"],
            "type": r["type"],
            "bbox": bbox,
            "centroid": centroid,
            "depth_rel": depth_med,
            "confidence": round(float(r.get("confidence", 0.85)), 2),
            "polygon": [[round(p[0], 1), round(p[1], 1)] for p in poly],
        }
        if r["type"] in ("window_pane", "sky_void"):
            entry["blackout"] = True
        if r.get("meta"):
            entry["meta"] = r["meta"]
        final_regions.append(entry)

    # Snap structural polylines onto 3D depth + albedo edges & compute slope_deg
    final_polylines: List[Dict[str, Any]] = []
    for pl in semantic.get("polylines", []):
        snapped_pts = _snap_polyline(pl["points"], grad, corridor_px=14)
        length_px, slope_deg, depth_med, normal_2d = _polyline_metrics(snapped_pts, p3d.depth_rel, valid)
        if length_px < 18.0:
            continue
        item: Dict[str, Any] = {
            "id": pl["id"],
            "type": pl["type"],
            "points": snapped_pts,
            "length_px": length_px,
            "slope_deg": slope_deg,
            "depth_rel": depth_med,
            "normal_2d": normal_2d,
        }
        if pl.get("parent_region_id"):
            item["parent_region_id"] = pl["parent_region_id"]
        final_polylines.append(item)

    final_anchors = semantic.get("anchors", [])
    scale_px_per_m = _estimate_facade_scale(final_regions, h)
    links = _build_spatial_links(final_regions, final_polylines, scale_px_per_m)

    # Render label_map.png (R8) in painter's order: wall/roof -> chimney/door/porch -> foliage -> window_pane
    label_map = np.zeros((h, w), dtype=np.uint8)
    paint_order = [
        "ground",
        "roof",
        "flat_wall",
        "porch",
        "chimney",
        "door",
        "window_frame",
        "trim_fascia",
        "tree",
        "bush",
        "window_pane",
        "sky_void",
    ]
    for cls in paint_order:
        cid = LABEL_IDS.get(cls, 1)
        for r in final_regions:
            if r["type"] == cls:
                pts_i = np.round(np.array(r["polygon"], dtype=np.float32)).astype(np.int32)
                cv2.fillPoly(label_map, [pts_i], cid)

    # Construct STRICT blackout_mask.png (R8): 255 = pure #000000 blackout
    # 1) Union of all sky_void pixels + invalid pixels touching exterior sky
    blackout = np.zeros((h, w), dtype=np.uint8)
    inv_u8 = (~valid).astype(np.uint8) * 255
    num_cc, cc_labels, cc_stats, _ = cv2.connectedComponentsWithStats(inv_u8, connectivity=8)
    for cid in range(1, num_cc):
        x, y, bw, bh, area = cc_stats[cid]
        if area > 350 and (y <= 3 or x <= 3 or x + bw >= w - 4):
            blackout[cc_labels == cid] = 255
    blackout[label_map == LABEL_IDS["sky_void"]] = 255

    # 2) All window_pane polygons with conservative 5px safety margin (never crossing sill below)
    win_mask = np.zeros((h, w), dtype=np.uint8)
    for r in final_regions:
        if r["type"] == "window_pane":
            pts_i = np.round(np.array(r["polygon"], dtype=np.float32)).astype(np.int32)
            cv2.fillPoly(win_mask, [pts_i], 255)
    if np.any(win_mask > 0):
        k_safe = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (9, 9))
        win_safe = cv2.dilate(win_mask, k_safe, iterations=1)
        # Protect window_sill strips right below panes so elves can stand brightly on the sill
        sill_protect = np.zeros((h, w), dtype=np.uint8)
        for pl in final_polylines:
            if pl["type"] == "window_sill":
                pts_i = np.round(np.array(pl["points"], dtype=np.float32)).astype(np.int32)
                cv2.polylines(sill_protect, [pts_i], False, 255, thickness=10)
        # Keep core pane + 2px anti-discretization guard guaranteed 255 even next to sill
        win_core = cv2.dilate(win_mask, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (5, 5)), iterations=1)
        win_safe = cv2.bitwise_and(win_safe, cv2.bitwise_not(sill_protect))
        win_safe = cv2.bitwise_or(win_safe, win_core)
        blackout = cv2.bitwise_or(blackout, win_safe)

    # Save masks & lit photo
    cv2.imwrite(str(out_dir / "blackout_mask.png"), blackout)
    cv2.imwrite(str(out_dir / "label_map.png"), label_map)
    cv2.imwrite(str(out_dir / "depth_map.png"), p3d.depth_u8)
    cv2.imwrite(str(out_dir / "projector_lit.png"), cv2.cvtColor(gc.projector_lit, cv2.COLOR_RGB2BGR))
    cv2.imwrite(str(out_dir / "depth_validity_viz.png"), cv2.cvtColor(p3d.viz_rgb, cv2.COLOR_RGB2BGR))

    # Render diagnostic colored paint-by-numbers preview
    preview = _render_pbn_preview(gc.projector_lit, label_map, blackout, final_polylines, final_anchors, links)
    cv2.imwrite(str(out_dir / "preview_pbn.png"), cv2.cvtColor(preview, cv2.COLOR_RGB2BGR))

    scene_map: Dict[str, Any] = {
        "schema_version": 1,
        "generated_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "projector": {"width": w, "height": h},
        "scan_metadata": {
            "source": source_label,
            "semantic_backend": backend,
            "gemini_model": gemini_model if backend == "gemini" else "",
            "valid_surface_ratio": round(float(np.mean(valid)), 3),
            "facade_scale_px_per_meter_est": scale_px_per_m,
        },
        "masks": {
            "blackout": "blackout_mask.png",
            "labels": "label_map.png",
            "depth": "depth_map.png",
        },
        "regions": final_regions,
        "polylines": final_polylines,
        "anchors": final_anchors,
        "links": links,
    }

    with open(out_dir / "scene_map.json", "w", encoding="utf-8") as f:
        json.dump(scene_map, f, indent=2)

    return scene_map


def _render_pbn_preview(
    lit_rgb: np.ndarray,
    label_map: np.ndarray,
    blackout: np.ndarray,
    polylines: List[Dict[str, Any]],
    anchors: List[Dict[str, Any]],
    links: Dict[str, List[Dict[str, Any]]],
) -> np.ndarray:
    """Create a crystal-clear paint-by-numbers diagnostic overlay image (RGB8)."""
    h, w = label_map.shape
    color_layer = np.zeros((h, w, 3), dtype=np.uint8)
    for cid, rgb in PREVIEW_COLORS.items():
        color_layer[label_map == cid] = rgb

    # Blend 55% semantic paint-by-numbers over 45% lit house photo
    out = cv2.addWeighted(lit_rgb, 0.45, color_layer, 0.55, 0)
    # Show strict blackout hatched dark crimson/navy outline
    b_edges = cv2.Canny(blackout, 80, 160) > 0
    out[b_edges] = (255, 65, 95)

    poly_colors = {
        "roof_eave": (255, 220, 60),
        "eave_return": (255, 180, 40),
        "chimney_shoulder": (255, 140, 40),
        "gutter": (255, 245, 110),
        "window_sill": (70, 255, 240),
        "window_frame_left": (190, 230, 255),
        "window_frame_right": (190, 230, 255),
        "downspout": (255, 110, 240),
        "wall_corner": (255, 150, 210),
        "porch_rail": (120, 255, 140),
        "stair_rail": (120, 255, 180),
        "retaining_wall": (245, 195, 120),
        "bench_top": (255, 200, 150),
        "ground_edge": (220, 235, 255),
    }
    for pl in polylines:
        pts_i = np.round(np.array(pl["points"], dtype=np.float32)).astype(np.int32)
        col = poly_colors.get(pl["type"], (255, 255, 255))
        cv2.polylines(out, [pts_i], False, col, thickness=4, lineType=cv2.LINE_AA)
        mid = pts_i[len(pts_i) // 2]
        cv2.putText(
            out,
            pl["type"],
            (int(mid[0]) + 6, int(mid[1]) - 6),
            cv2.FONT_HERSHEY_SIMPLEX,
            0.52,
            col,
            2,
            cv2.LINE_AA,
        )

    for anc in anchors:
        px, py = int(round(anc["pos"][0])), int(round(anc["pos"][1]))
        cv2.circle(out, (px, py), 9, (255, 255, 80), -1, cv2.LINE_AA)
        cv2.circle(out, (px, py), 11, (20, 20, 20), 2, cv2.LINE_AA)
        cv2.putText(out, anc["type"], (px + 12, py + 4), cv2.FONT_HERSHEY_SIMPLEX, 0.55, (255, 255, 140), 2, cv2.LINE_AA)

    # Draw precomputed cross-feature choreography links as dashed-style arrows
    for lnk in links.get("eave_above_windows", []):
        p0 = (int(lnk["eave_x"]), int(lnk["eave_y"]))
        p1 = (int(lnk["eave_x"]), int(lnk["eave_y"] + lnk["drop_px"]))
        cv2.arrowedLine(out, p0, p1, (80, 240, 255), 2, cv2.LINE_AA, tipLength=0.08)
    for lnk in links.get("tree_launch_sites", []):
        p0 = (int(lnk["launch_pos"][0]), int(lnk["launch_pos"][1]))
        tz = lnk["target_zone"]
        p1 = (int(0.5 * (tz[0][0] + tz[1][0])), int(0.5 * (tz[0][1] + tz[1][1])))
        cv2.arrowedLine(out, p0, p1, (110, 255, 110), 2, cv2.LINE_AA, tipLength=0.08)

    return out
