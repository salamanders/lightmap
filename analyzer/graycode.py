"""Gray-Code structured-light encoder/decoder and exact projector-space warper.

Decodes complementary (positive + inverse) horizontal and vertical Gray-Code
bitplane captures from an arbitrarily placed USB webcam into:
  - Pixel-exact camera <-> projector lookup tables
  - Validity mask separating illuminated physical surfaces from sky/void/dark glass
  - Projector-aligned lit RGB photograph (1920x1080) across arbitrary 3D depth jumps
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
from typing import Tuple

import cv2
import numpy as np


PROJ_W = 1920
PROJ_H = 1080
BITS_X = 10  # 1024 stripes across 1920 px (~1.875 px/stripe)
BITS_Y = 9   # 512 stripes across 1080 px (~2.11 px/stripe)


def binary_to_gray(val: np.ndarray) -> np.ndarray:
    """Convert unsigned integer array from binary to Gray code."""
    return val ^ (val >> 1)


def gray_to_binary(gray: np.ndarray, num_bits: int) -> np.ndarray:
    """Convert unsigned integer array from Gray code to binary."""
    out = gray.copy()
    shift = 1
    while shift < num_bits:
        out ^= out >> shift
        shift <<= 1
    return out


def generate_graycode_pattern(
    axis: str,
    bit_index: int,
    inverted: bool = False,
    width: int = PROJ_W,
    height: int = PROJ_H,
) -> np.ndarray:
    """Generate a single uint8 (0/255) Gray-Code stripe pattern at projector resolution."""
    if axis == "x":
        bins = (np.arange(width, dtype=np.uint32) * (1 << BITS_X)) // width
        gray = binary_to_gray(bins)
        bit = ((gray >> (BITS_X - 1 - bit_index)) & 1).astype(np.uint8)
        if inverted:
            bit = 1 - bit
        return np.broadcast_to((bit * 255)[None, :], (height, width)).copy()
    elif axis == "y":
        bins = (np.arange(height, dtype=np.uint32) * (1 << BITS_Y)) // height
        gray = binary_to_gray(bins)
        bit = ((gray >> (BITS_Y - 1 - bit_index)) & 1).astype(np.uint8)
        if inverted:
            bit = 1 - bit
        return np.broadcast_to((bit * 255)[:, None], (height, width)).copy()
    raise ValueError(f"Unknown axis: {axis}")


@dataclass
class GrayCodeResult:
    proj_w: int
    proj_h: int
    cam_w: int
    cam_h: int
    # Camera-space decoded projector coordinates (float32, -1 where invalid)
    cam_proj_x: np.ndarray
    cam_proj_y: np.ndarray
    cam_valid: np.ndarray  # bool (cam_h, cam_w)
    cam_modulation: np.ndarray  # float32 (cam_h, cam_w) in [0..255]
    # Projector-space warped buffers (proj_h, proj_w)
    projector_lit: np.ndarray       # uint8 RGB (proj_h, proj_w, 3)
    projector_dark: np.ndarray      # uint8 RGB (proj_h, proj_w, 3)
    projector_valid: np.ndarray     # uint8 (proj_h, proj_w) 0 or 255
    projector_modulation: np.ndarray  # float32 (proj_h, proj_w)
    # Projector-space back-mapping to camera coords (float32, -1 where invalid)
    proj_cam_u: np.ndarray
    proj_cam_v: np.ndarray


def _load_gray(path: Path) -> np.ndarray:
    img = cv2.imread(str(path), cv2.IMREAD_GRAYSCALE)
    if img is None:
        raise FileNotFoundError(f"Missing scan frame: {path}")
    return img.astype(np.float32)


def _load_rgb(path: Path) -> np.ndarray:
    bgr = cv2.imread(str(path), cv2.IMREAD_COLOR)
    if bgr is None:
        raise FileNotFoundError(f"Missing scan frame: {path}")
    return cv2.cvtColor(bgr, cv2.COLOR_BGR2RGB)


def decode_graycode_bundle(
    raw_dir: Path,
    proj_w: int = PROJ_W,
    proj_h: int = PROJ_H,
    min_modulation: float = 14.0,
) -> GrayCodeResult:
    """Decode a captured Gray-Code scan bundle into camera & projector-space maps."""
    dark_rgb = _load_rgb(raw_dir / "dark.png")
    lit_rgb = _load_rgb(raw_dir / "lit_white.png")
    cam_h, cam_w = dark_rgb.shape[:2]

    dark_y = cv2.cvtColor(dark_rgb, cv2.COLOR_RGB2GRAY).astype(np.float32)
    lit_y = cv2.cvtColor(lit_rgb, cv2.COLOR_RGB2GRAY).astype(np.float32)
    modulation = np.clip(lit_y - dark_y, 0.0, 255.0)

    # Adaptive bit-confidence threshold per camera pixel
    valid = modulation >= min_modulation
    bit_thresh = np.maximum(3.5, modulation * 0.08)

    gray_x = np.zeros((cam_h, cam_w), dtype=np.uint32)
    gray_y = np.zeros((cam_h, cam_w), dtype=np.uint32)

    for b in range(BITS_X):
        pos = _load_gray(raw_dir / f"gc_x_{b:02d}_pos.png")
        neg = _load_gray(raw_dir / f"gc_x_{b:02d}_neg.png")
        diff = pos - neg
        bit = (diff > 0.0).astype(np.uint32)
        gray_x |= bit << (BITS_X - 1 - b)
        # Fine LSB bits naturally blur slightly on rough siding; only enforce
        # strict confidence on the upper 7 bits to avoid speckle dropouts.
        if b < BITS_X - 3:
            valid &= np.abs(diff) >= bit_thresh

    for b in range(BITS_Y):
        pos = _load_gray(raw_dir / f"gc_y_{b:02d}_pos.png")
        neg = _load_gray(raw_dir / f"gc_y_{b:02d}_neg.png")
        diff = pos - neg
        bit = (diff > 0.0).astype(np.uint32)
        gray_y |= bit << (BITS_Y - 1 - b)
        if b < BITS_Y - 3:
            valid &= np.abs(diff) >= bit_thresh

    bin_x = gray_to_binary(gray_x, BITS_X).astype(np.float32)
    bin_y = gray_to_binary(gray_y, BITS_Y).astype(np.float32)

    # Map bin centers back to projector pixels [0..proj_w-1], [0..proj_h-1]
    scale_x = float(proj_w) / float(1 << BITS_X)
    scale_y = float(proj_h) / float(1 << BITS_Y)
    cam_proj_x = (bin_x + 0.5) * scale_x
    cam_proj_y = (bin_y + 0.5) * scale_y

    # Suppress isolated single-pixel decode noise via median consistency check
    valid_u8 = (valid.astype(np.uint8) * 255)
    valid_clean = cv2.morphologyEx(
        valid_u8, cv2.MORPH_OPEN, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (3, 3))
    ) > 0

    med_x = cv2.medianBlur(cam_proj_x, 5)
    med_y = cv2.medianBlur(cam_proj_y, 5)
    consistent = (np.abs(cam_proj_x - med_x) < 18.0) & (np.abs(cam_proj_y - med_y) < 18.0)
    valid_final = valid_clean & consistent

    cam_proj_x = np.where(valid_final, cam_proj_x, -1.0).astype(np.float32)
    cam_proj_y = np.where(valid_final, cam_proj_y, -1.0).astype(np.float32)

    # Splat/scatter valid camera pixels into projector-space buffers
    (
        proj_lit,
        proj_dark,
        proj_valid,
        proj_mod,
        proj_cam_u,
        proj_cam_v,
    ) = _splat_to_projector_space(
        lit_rgb, dark_rgb, modulation, cam_proj_x, cam_proj_y, valid_final, proj_w, proj_h
    )

    return GrayCodeResult(
        proj_w=proj_w,
        proj_h=proj_h,
        cam_w=cam_w,
        cam_h=cam_h,
        cam_proj_x=cam_proj_x,
        cam_proj_y=cam_proj_y,
        cam_valid=valid_final,
        cam_modulation=modulation,
        projector_lit=proj_lit,
        projector_dark=proj_dark,
        projector_valid=proj_valid,
        projector_modulation=proj_mod,
        proj_cam_u=proj_cam_u,
        proj_cam_v=proj_cam_v,
    )


def _splat_to_projector_space(
    lit_rgb: np.ndarray,
    dark_rgb: np.ndarray,
    modulation: np.ndarray,
    cam_proj_x: np.ndarray,
    cam_proj_y: np.ndarray,
    valid: np.ndarray,
    proj_w: int,
    proj_h: int,
) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Accumulate decoded camera samples into projector space with small-hole fill."""
    cam_h, cam_w = valid.shape
    ys, xs = np.nonzero(valid)

    # Work at half-res (960x540) to match 10-bit/9-bit stripe granularity cleanly,
    # then upsample valid interior smoothly without bridging across sky/glass voids.
    hw, hh = proj_w // 2, proj_h // 2
    px_h = np.clip((cam_proj_x[ys, xs] * 0.5).astype(np.int32), 0, hw - 1)
    py_h = np.clip((cam_proj_y[ys, xs] * 0.5).astype(np.int32), 0, hh - 1)
    flat = py_h * hw + px_h

    counts = np.bincount(flat, minlength=hw * hh).astype(np.float32).reshape(hh, hw)
    w_sum = np.maximum(counts, 1.0)

    def accum_scalar(arr: np.ndarray) -> np.ndarray:
        s = np.bincount(flat, weights=arr[ys, xs].astype(np.float64), minlength=hw * hh)
        return (s.reshape(hh, hw) / w_sum).astype(np.float32)

    lit_h = np.stack([accum_scalar(lit_rgb[..., c]) for c in range(3)], axis=-1)
    dark_h = np.stack([accum_scalar(dark_rgb[..., c]) for c in range(3)], axis=-1)
    mod_h = accum_scalar(modulation)
    u_h = accum_scalar(np.broadcast_to(np.arange(cam_w, dtype=np.float32)[None, :], (cam_h, cam_w)))
    v_h = accum_scalar(np.broadcast_to(np.arange(cam_h, dtype=np.float32)[:, None], (cam_h, cam_w)))

    hit_mask = (counts > 0).astype(np.uint8)

    # Close only tiny 1-2px stripe-sampling gaps inside solid surfaces (never > 5px full-res)
    k_close = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (5, 5))
    closed_mask = cv2.morphologyEx(hit_mask, cv2.MORPH_CLOSE, k_close)
    holes = (closed_mask > 0) & (hit_mask == 0)

    if np.any(holes):
        # Fast normalized Gaussian fill strictly limited to the small closed holes
        weight_f = hit_mask.astype(np.float32)
        w_blur = cv2.GaussianBlur(weight_f, (7, 7), 1.6)
        w_safe = np.maximum(w_blur, 1e-5)
        for c in range(3):
            filled = cv2.GaussianBlur(lit_h[..., c] * weight_f, (7, 7), 1.6) / w_safe
            lit_h[..., c] = np.where(holes, filled, lit_h[..., c])
            filled_d = cv2.GaussianBlur(dark_h[..., c] * weight_f, (7, 7), 1.6) / w_safe
            dark_h[..., c] = np.where(holes, filled_d, dark_h[..., c])
        mod_h = np.where(holes, cv2.GaussianBlur(mod_h * weight_f, (7, 7), 1.6) / w_safe, mod_h)
        u_h = np.where(holes, cv2.GaussianBlur(u_h * weight_f, (7, 7), 1.6) / w_safe, u_h)
        v_h = np.where(holes, cv2.GaussianBlur(v_h * weight_f, (7, 7), 1.6) / w_safe, v_h)

    valid_h = closed_mask > 0
    lit_h[~valid_h] = 0.0
    dark_h[~valid_h] = 0.0
    mod_h[~valid_h] = 0.0
    u_h[~valid_h] = -1.0
    v_h[~valid_h] = -1.0

    # Upsample to full 1920x1080 projector space
    proj_valid = cv2.resize(
        (valid_h.astype(np.uint8) * 255), (proj_w, proj_h), interpolation=cv2.INTER_NEAREST
    )
    proj_lit = np.clip(
        cv2.resize(lit_h, (proj_w, proj_h), interpolation=cv2.INTER_LINEAR), 0, 255
    ).astype(np.uint8)
    proj_dark = np.clip(
        cv2.resize(dark_h, (proj_w, proj_h), interpolation=cv2.INTER_LINEAR), 0, 255
    ).astype(np.uint8)
    proj_mod = cv2.resize(mod_h, (proj_w, proj_h), interpolation=cv2.INTER_LINEAR).astype(np.float32)
    proj_cam_u = cv2.resize(u_h, (proj_w, proj_h), interpolation=cv2.INTER_NEAREST).astype(np.float32)
    proj_cam_v = cv2.resize(v_h, (proj_w, proj_h), interpolation=cv2.INTER_NEAREST).astype(np.float32)

    invalid_full = proj_valid == 0
    proj_lit[invalid_full] = 0
    proj_dark[invalid_full] = 0
    proj_mod[invalid_full] = 0.0
    proj_cam_u[invalid_full] = -1.0
    proj_cam_v[invalid_full] = -1.0

    return proj_lit, proj_dark, proj_valid, proj_mod, proj_cam_u, proj_cam_v
