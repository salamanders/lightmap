#!/usr/bin/env python3
"""One-time house scan analyzer CLI for lightmap.

Decodes a Gray-Code structured-light capture bundle from raw_scan/, computes
uncalibrated 3D plane-parallax depth, labels semantic 'paint-by-numbers'
features via Gemini Vision (with automatic offline 3D geometric fallback),
snaps every polygon/polyline to real 3D edges, and writes the cached
scene_map.json + blackout_mask.png + label_map.png + depth_map.png bundle.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from edge_snap import build_and_write_scene_map
from gemini_pbn import DEFAULT_GEMINI_MODEL, query_gemini_paint_by_numbers
from graycode import decode_graycode_bundle
from parallax3d import compute_plane_parallax_3d
from sim_house_gen import generate_sim_scan_bundle


def main() -> int:
    ap = argparse.ArgumentParser(description="lightmap one-time structured-light & paint-by-numbers scan analyzer")
    ap.add_argument("--raw-dir", type=Path, required=True, help="Directory containing dark.png, lit_white.png & gc_*.png")
    ap.add_argument("--out-dir", type=Path, required=True, help="Output cache directory for scene_map.json & masks")
    ap.add_argument("--offline", action="store_true", help="Skip Gemini Vision API and use local 3D geometric fallback")
    ap.add_argument("--model", default=DEFAULT_GEMINI_MODEL, help="Gemini Vision model name")
    ap.add_argument("--sim-house", default="", help="Optional: synthesize raw scan first from virtual house preset")
    args = ap.parse_args()

    source_label = "live_webcam"
    if args.sim_house:
        generate_sim_scan_bundle(args.sim_house, args.raw_dir)
        source_label = f"sim_house:{args.sim_house}"
    elif (args.raw_dir / "capture_meta.json").exists():
        try:
            meta = json.loads((args.raw_dir / "capture_meta.json").read_text(encoding="utf-8"))
            if meta.get("preset"):
                source_label = f"sim_house:{meta['preset']}"
        except OSError:
            pass

    print(f"[Analyze] Step 1/4: Decoding Gray-Code structured-light frames in {args.raw_dir}...")
    gc = decode_graycode_bundle(args.raw_dir)
    valid_pct = 100.0 * float((gc.projector_valid > 0).mean())
    print(f"[Analyze]   Decoded projector surface coverage: {valid_pct:.1f}%")

    print("[Analyze] Step 2/4: Estimating uncalibrated 3D plane-parallax depth...")
    p3d = compute_plane_parallax_3d(gc)
    print(f"[Analyze]   Estimated epipolar axis: ({p3d.epipolar_axis_cam[0]:.3f}, {p3d.epipolar_axis_cam[1]:.3f})")

    gemini_raw = None
    if not args.offline:
        print(f"[Analyze] Step 3/4: Requesting semantic paint-by-numbers map ({args.model})...")
        gemini_raw = query_gemini_paint_by_numbers(gc.projector_lit, p3d.viz_rgb, model=args.model)
    else:
        print("[Analyze] Step 3/4: --offline set; using local 3D geometric paint-by-numbers analyzer.")

    print(f"[Analyze] Step 4/4: Snapping edges, building links & writing cache to {args.out_dir}...")
    scene = build_and_write_scene_map(
        gc=gc,
        p3d=p3d,
        gemini_raw=gemini_raw,
        out_dir=args.out_dir,
        source_label=source_label,
        gemini_model=args.model,
    )

    print(
        f"[Analyze] Done! Regions={len(scene['regions'])}, "
        f"Polylines={len(scene['polylines'])}, "
        f"Anchors={len(scene['anchors'])}, "
        f"Scale={scene['scan_metadata']['facade_scale_px_per_meter_est']} px/m"
    )
    for k, v in scene["links"].items():
        print(f"[Analyze]   link.{k}: {len(v)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
