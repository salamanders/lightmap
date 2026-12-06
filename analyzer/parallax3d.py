"""Uncalibrated plane-parallax 3D depth estimation from Gray-Code correspondences.

Requires ZERO physical measurement of the webcam's position or angle relative
to the projector. Fits the dominant planar house facade homography H_facade
via RANSAC, projects per-pixel camera residuals onto the automatically
estimated epipolar parallax axis, and emits:
  - Signed relative depth map depth_rel in [-1.0, +1.0] (0.0 = main wall)
  - Normalized R8 depth_map.png (128 = main wall)
  - 3D depth-discontinuity edge map
  - High-contrast depth_validity_viz.png for Gemini Vision semantic labeling
"""

from __future__ import annotations

from dataclasses import dataclass

import cv2
import numpy as np

from graycode import GrayCodeResult


@dataclass
class Parallax3DResult:
    homography_proj_to_cam: np.ndarray  # 3x3 float64
    epipolar_axis_cam: np.ndarray       # 2D unit vector in camera pixels
    depth_rel: np.ndarray               # float32 (H, W) in [-1.0, +1.0]
    depth_u8: np.ndarray                # uint8 (H, W), 128 = main facade wall
    depth_grad: np.ndarray              # float32 (H, W) in [0..1]
    viz_rgb: np.ndarray                 # uint8 RGB (H, W, 3) for Gemini / diagnostics


def compute_plane_parallax_3d(gc: GrayCodeResult) -> Parallax3DResult:
    """Compute uncalibrated relative 3D plane-parallax depth in projector space."""
    h, w = gc.proj_h, gc.proj_w
    valid = gc.projector_valid > 0

    ys, xs = np.nonzero(valid)
    if len(xs) < 200:
        raise RuntimeError(f"Insufficient valid structured-light pixels ({len(xs)}) for 3D parallax.")

    # Subsample uniformly for fast, accurate RANSAC dominant facade homography
    step = max(1, len(xs) // 16000)
    sub_x = xs[::step].astype(np.float32)
    sub_y = ys[::step].astype(np.float32)
    sub_u = gc.proj_cam_u[ys[::step], xs[::step]].astype(np.float32)
    sub_v = gc.proj_cam_v[ys[::step], xs[::step]].astype(np.float32)

    pts_proj = np.stack([sub_x, sub_y], axis=-1)
    pts_cam = np.stack([sub_u, sub_v], axis=-1)

    H, inliers = cv2.findHomography(pts_proj, pts_cam, cv2.RANSAC, ransacReprojThreshold=2.5)
    if H is None:
        H = np.eye(3, dtype=np.float64)

    # Evaluate predicted camera coords of the dominant facade plane across all valid pixels
    px_f = xs.astype(np.float64)
    py_f = ys.astype(np.float64)
    denom = H[2, 0] * px_f + H[2, 1] * py_f + H[2, 2]
    denom = np.where(np.abs(denom) < 1e-8, 1e-8, denom)
    pred_u = (H[0, 0] * px_f + H[0, 1] * py_f + H[0, 2]) / denom
    pred_v = (H[1, 0] * px_f + H[1, 1] * py_f + H[1, 2]) / denom

    du = gc.proj_cam_u[ys, xs].astype(np.float64) - pred_u
    dv = gc.proj_cam_v[ys, xs].astype(np.float64) - pred_v

    # Estimate dominant epipolar parallax axis automatically via SVD of outlier residuals
    mag = np.hypot(du, dv)
    off_plane = mag > 2.0
    if np.count_nonzero(off_plane) >= 50:
        res_mat = np.stack([du[off_plane], dv[off_plane]], axis=-1)
        # Clip extreme noise before SVD
        p98 = np.percentile(mag[off_plane], 98)
        keep = mag[off_plane] <= max(p98, 4.0)
        res_mat = res_mat[keep]
        _, _, vt = np.linalg.svd(res_mat, full_matrices=False)
        axis = vt[0]
    else:
        axis = np.array([1.0, 0.0], dtype=np.float64)

    axis = axis / max(np.linalg.norm(axis), 1e-9)
    signed_parallax = du * axis[0] + dv * axis[1]

    # Orient sign consistently: foreground elements (trees/bushes/porch/retaining wall)
    # sit predominantly in the lower/outer thirds and have larger positive parallax;
    # recessed openings (windows/doors) sit interior and have smaller negative parallax.
    # Use the 90th vs 10th percentile asymmetry + lower-quarter heuristic to orient +Z = closer.
    q95 = float(np.percentile(signed_parallax, 95))
    q05 = float(np.percentile(signed_parallax, 5))
    lower_mask = py_f > (0.68 * h)
    if np.count_nonzero(lower_mask) > 200:
        lower_med = float(np.median(signed_parallax[lower_mask]))
        if abs(lower_med) > 1.0 and lower_med < 0.0:
            axis = -axis
            signed_parallax = -signed_parallax
    elif abs(q05) > abs(q95) * 1.25:
        axis = -axis
        signed_parallax = -signed_parallax

    # Re-center main facade median to 0 and normalize smoothly into [-1.0, +1.0]
    facade_zero = float(np.median(signed_parallax[mag <= 3.0])) if np.any(mag <= 3.0) else 0.0
    signed_parallax -= facade_zero

    scale = max(float(np.percentile(np.abs(signed_parallax), 97)), 8.0)
    depth_rel = np.zeros((h, w), dtype=np.float32)
    depth_rel[ys, xs] = np.clip(signed_parallax / scale, -1.0, 1.0).astype(np.float32)

    # Edge-preserving bilateral filter on valid pixels to keep crisp 3D silhouettes
    depth_smooth = cv2.bilateralFilter(depth_rel, d=7, sigmaColor=0.12, sigmaSpace=7.0)
    depth_rel = np.where(valid, depth_smooth, 0.0).astype(np.float32)

    depth_u8 = np.full((h, w), 128, dtype=np.uint8)
    depth_u8[valid] = np.clip(np.round(128.0 + depth_rel[valid] * 127.0), 0, 255).astype(np.uint8)
    depth_u8[~valid] = 0

    # 3D silhouette discontinuity gradient
    gx = cv2.Sobel(depth_rel, cv2.CV_32F, 1, 0, ksize=3)
    gy = cv2.Sobel(depth_rel, cv2.CV_32F, 0, 1, ksize=3)
    dgrad = np.hypot(gx, gy)
    # Also include validity boundary transitions (rooflines & window-glass borders)
    v_edge = cv2.Canny(gc.projector_valid, 80, 160).astype(np.float32) / 255.0
    dgrad_norm = np.clip(dgrad / max(float(np.percentile(dgrad[valid], 98)), 0.05), 0.0, 1.0)
    depth_grad = np.clip(np.maximum(dgrad_norm, v_edge * 0.9), 0.0, 1.0).astype(np.float32)

    viz_rgb = _build_depth_validity_viz(depth_rel, valid, depth_grad)

    return Parallax3DResult(
        homography_proj_to_cam=H,
        epipolar_axis_cam=axis,
        depth_rel=depth_rel,
        depth_u8=depth_u8,
        depth_grad=depth_grad,
        viz_rgb=viz_rgb,
    )


def _build_depth_validity_viz(
    depth_rel: np.ndarray,
    valid: np.ndarray,
    depth_grad: np.ndarray,
) -> np.ndarray:
    """Create a high-contrast RGB visualization of 3D plane-parallax for Gemini Vision.

    - Black: sky_void / dark specular glass (invalid)
    - Deep violet/indigo: recessed surfaces (window recesses, door alcoves, setback bays)
    - Cool cyan/blue: main planar facade wall (depth_rel ~ 0)
    - Warm orange/magenta: foreground 3D objects (trees, bushes, benches, porch, chimney/eaves)
    - Bright white contours: strong 3D depth silhouette jumps
    """
    h, w = depth_rel.shape
    viz = np.zeros((h, w, 3), dtype=np.float32)

    # Piecewise color ramp in [-1, 1]
    d = depth_rel
    # Main wall baseline: cool cyan-blue (40, 145, 195)
    r = np.where(d >= 0.0, 40.0 + 215.0 * np.clip(d * 1.4, 0.0, 1.0), 40.0 + 45.0 * np.clip(-d * 1.6, 0.0, 1.0))
    g = np.where(d >= 0.0, 145.0 - 45.0 * np.clip(d * 1.4, 0.0, 1.0), 145.0 - 115.0 * np.clip(-d * 1.6, 0.0, 1.0))
    b = np.where(d >= 0.0, 195.0 - 135.0 * np.clip(d * 1.4, 0.0, 1.0), 195.0 - 35.0 * np.clip(-d * 1.6, 0.0, 1.0))

    viz[..., 0] = r
    viz[..., 1] = g
    viz[..., 2] = b
    viz[~valid] = 0.0

    # Overlay bright crisp 3D depth-jump contours
    contour = np.clip((depth_grad - 0.35) / 0.45, 0.0, 1.0)[..., None]
    viz = viz * (1.0 - contour * 0.75) + 255.0 * (contour * 0.75)
    return np.clip(viz, 0, 255).astype(np.uint8)
