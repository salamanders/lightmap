"""Gemini Vision semantic 'paint-by-numbers' house feature labeler.

Sends the projector-aligned lit photograph (projector_lit.png) together with
the color-coded 3D plane-parallax depth/validity map (depth_validity_viz.png)
to Gemini Vision to obtain structured semantic regions, curved/arched window
polygons, structural polylines, and point anchors.

Automatically returns None when GEMINI_API_KEY is unset or offline mode is
requested so edge_snap.py falls back cleanly to local 3D geometric labeling.
"""

from __future__ import annotations

import base64
import json
import os
import urllib.error
import urllib.request
from typing import Any, Dict, Optional

import cv2
import numpy as np


DEFAULT_GEMINI_MODEL = "gemini-2.5-flash"

PBN_SYSTEM_PROMPT = """You are an architectural computer-vision assistant building a "paint-by-numbers" feature map for a nighttime house projection mapping show.

You are given TWO perfectly pixel-aligned 16:9 images of a house exterior from the projector's optical perspective:
1. Image 1: Lit photograph of the house illuminated by the projector.
2. Image 2: 3D plane-parallax depth & validity map:
   - Black = sky/void or specular dark window glass (no projector return)
   - Deep violet = recessed openings/bays (window recesses, recessed entries)
   - Cool cyan/blue = main planar facade wall
   - Warm orange/magenta = foreground 3D elements closer to the projector (trees, bushes, benches, porch, chimney/eaves)
   - Bright white lines = crisp 3D depth jumps

Return ONLY valid JSON (no markdown fences) with coordinates normalized to integers in [0, 1000] where (0,0) is top-left and (1000,1000) is bottom-right.

CRITICAL RULES:
- Identify EVERY window glass opening (`window_pane`) accurately so projector light NEVER shines into rooms. For curved or arched windows, trace the curved arch with 10-16 polygon vertices (set `"shape": "arched"` in `meta`) rather than a rectangle.
- Separate `window_pane` (glass only) from `window_sill` (horizontal bottom ledge) and `window_frame` (trim).
- Distinguish steeply sloped gable eaves (`roof_eave`), short horizontal cornice returns (`eave_return`), stepped chimney shelves (`chimney_shoulder`), `gutter`, `downspout`, `wall_corner`, `porch_rail`, `stair_rail`, `retaining_wall`, `bench_top`, and `ground_edge`.
- Focus on big, clean "paint-by-numbers" architectural & landscape shapes (trees, bushes, walls, chimney, doors, windows), NOT individual leaves.

JSON schema:
{
  "regions": [
    {
      "id": "unique_id",
      "type": "flat_wall|window_pane|window_frame|door|roof|tree|bush|porch|chimney|ground|sky_void",
      "polygon": [[x, y], ...],
      "confidence": 0.0-1.0,
      "meta": {}
    }
  ],
  "polylines": [
    {
      "id": "unique_id",
      "type": "roof_eave|eave_return|chimney_shoulder|gutter|downspout|window_sill|window_frame_top|window_frame_left|window_frame_right|wall_corner|porch_rail|stair_rail|retaining_wall|bench_top|ground_edge",
      "points": [[x, y], ...],
      "parent_region_id": "optional_region_id_or_empty"
    }
  ],
  "anchors": [
    {
      "id": "unique_id",
      "type": "tree_crown|chimney_top|gable_peak|door_center|downspout_bottom|porch_post_top",
      "pos": [x, y],
      "parent_id": "optional_region_id_or_empty"
    }
  ]
}
"""


def _encode_jpeg_b64(rgb: np.ndarray, target_w: int = 1280, target_h: int = 720) -> str:
    resized = cv2.resize(rgb, (target_w, target_h), interpolation=cv2.INTER_AREA)
    bgr = cv2.cvtColor(resized, cv2.COLOR_RGB2BGR)
    ok, buf = cv2.imencode(".jpg", bgr, [int(cv2.IMWRITE_JPEG_QUALITY), 88])
    if not ok:
        raise RuntimeError("Failed to encode JPEG for Gemini Vision request")
    return base64.b64encode(buf.tobytes()).decode("ascii")


def _extract_json_text(raw_text: str) -> Dict[str, Any]:
    text = raw_text.strip()
    if text.startswith("```"):
        lines = text.splitlines()
        if lines and lines[0].startswith("```"):
            lines = lines[1:]
        if lines and lines[-1].strip() == "```":
            lines = lines[:-1]
        text = "\n".join(lines).strip()
    start = text.find("{")
    end = text.rfind("}")
    if start < 0 or end <= start:
        raise ValueError("No JSON object found in Gemini response")
    return json.loads(text[start : end + 1])


def query_gemini_paint_by_numbers(
    projector_lit_rgb: np.ndarray,
    depth_viz_rgb: np.ndarray,
    model: str = DEFAULT_GEMINI_MODEL,
    timeout_sec: float = 45.0,
) -> Optional[Dict[str, Any]]:
    """Query Gemini Vision for semantic paint-by-numbers regions and polylines.

    Returns parsed dict with normalized [0..1000] coordinates, or None if
    GEMINI_API_KEY is missing or the API request fails.
    """
    api_key = os.environ.get("GEMINI_API_KEY", "").strip()
    if not api_key:
        print("[Gemini] GEMINI_API_KEY not set; using local 3D geometric paint-by-numbers fallback.")
        return None

    lit_b64 = _encode_jpeg_b64(projector_lit_rgb)
    depth_b64 = _encode_jpeg_b64(depth_viz_rgb)

    payload = {
        "contents": [
            {
                "role": "user",
                "parts": [
                    {"text": PBN_SYSTEM_PROMPT},
                    {"inline_data": {"mime_type": "image/jpeg", "data": lit_b64}},
                    {"inline_data": {"mime_type": "image/jpeg", "data": depth_b64}},
                ],
            }
        ],
        "generationConfig": {
            "temperature": 0.1,
            "responseMimeType": "application/json",
        },
    }

    url = f"https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent?key={api_key}"
    req = urllib.request.Request(
        url,
        data=json.dumps(payload).encode("utf-8"),
        headers={"Content-Type": "application/json"},
        method="POST",
    )

    try:
        with urllib.request.urlopen(req, timeout=timeout_sec) as resp:
            body = json.loads(resp.read().decode("utf-8"))
        candidates = body.get("candidates", [])
        if not candidates:
            print("[Gemini] Empty candidates response; falling back to local 3D geometry.")
            return None
        parts = candidates[0].get("content", {}).get("parts", [])
        text = "".join(p.get("text", "") for p in parts if "text" in p)
        parsed = _extract_json_text(text)
        if not isinstance(parsed, dict) or "regions" not in parsed:
            print("[Gemini] Unexpected JSON shape; falling back to local 3D geometry.")
            return None
        print(
            f"[Gemini] Received {len(parsed.get('regions', []))} regions, "
            f"{len(parsed.get('polylines', []))} polylines, "
            f"{len(parsed.get('anchors', []))} anchors from {model}."
        )
        return parsed
    except (urllib.error.URLError, TimeoutError, ValueError, KeyError, OSError) as exc:
        print(f"[Gemini] Vision API call failed ({exc}); falling back to local 3D geometry.")
        return None
