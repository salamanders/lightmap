# `scene_map.json` v1 Schema & Cache Bundle Contract

This document defines the exact on-disk cache contract written by the one-time Python scan analyzer (`analyzer/analyze_scan.py`) and read at startup by the C++26/GLES3 runtime (`lightmap_vis`).

Once written to `--cache-dir` (default: `~/.local/share/lightmap/cache/`), `lightmap_vis` loads these files directly on every subsequent boot with **zero webcam involvement and zero rescanning** unless `--rescan` is explicitly passed.

---

## Cache Directory Layout

```text
<cache_dir>/
├── scene_map.json         # Structured feature graph, polylines, regions & cross-feature links
├── blackout_mask.png      # 1920x1080 8-bit grayscale (R8): 255 = STRICT #000000 blackout (window_pane + sky_void)
├── label_map.png          # 1920x1080 8-bit grayscale (R8): semantic paint-by-numbers class ID per pixel
├── depth_map.png          # 1920x1080 8-bit grayscale (R8): normalized relative plane-parallax depth (128 = main wall)
├── projector_lit.png      # 1920x1080 RGB8: projector-aligned lit photo (kept for diagnostics / --debug-pbn)
└── preview_pbn.png        # 1920x1080 RGB8: human-readable colored paint-by-numbers diagnostic preview
```

### Coordinate System Convention
- All coordinates in `scene_map.json` are in **projector pixel space** `(x, y)` where `(0, 0)` is top-left and `(width, height)` is bottom-right (default `1920 × 1080`).
- `depth_rel` is a signed relative plane-parallax depth scalar in `[-1.0, +1.0]`:
  - `0.0` = dominant planar wall (`H_facade`)
  - `> 0.0` = closer to the projector than the wall (`tree`, `bush`, `porch`, `overhanging_eave`, `gutter`, `downspout`)
  - `< 0.0` = recessed behind the wall (`window_recess`, `door_recess`, setback wall)
- In `depth_map.png` (`R8`), pixel value `d = clamp(round(128 + depth_rel * 127), 0, 255)`.

### Paint-by-Numbers Class IDs (`label_map.png`)

| ID | Class Name | Blackout by Default? | Typical Role in Diorama |
| :---: | :--- | :---: | :--- |
| `0` | `sky_void` | **YES (`255`)** | Outside house / sky / no structured-light return |
| `1` | `flat_wall` | No | Siding/brick wall surfaces, subtle shadow/wash canvas, climbers |
| `2` | `window_pane` | **YES (`255`)** | Window glass — strictly `#000000`, never projected onto |
| `3` | `window_frame` | No | Window trim/shutters — garlands, peeking elves, frost accents |
| `4` | `door` | No | Entry/garage doors — wreaths, peeking critters, bows |
| `5` | `roof` | No | Visible sloped roof area above eave — Santa, reindeer, snow |
| `6` | `tree` | No | Tree canopy — gnome grappling hooks, hanging ornaments, owls, star topper |
| `7` | `bush` | No | Shrubs/hedges — snowmen, glowing berries, foxes, gnome ladders |
| `8` | `porch` | No | Porch overhang, steps, posts — nutcrackers, lanterns, dreidels |
| `9` | `chimney` | No | Chimney stack — Santa/elf climbs, gentle magical smoke wisps |
| `10` | `ground` | No | Snow line / walkway / lawn edge — gnome launchpads, sleds, deer |
| `11` | `trim_fascia` | No | Decorative horizontal/vertical architectural trim bands |

---

## `scene_map.json` v1 Specification

### Top-Level Structure

```json
{
  "schema_version": 1,
  "generated_utc": "2026-12-06T02:14:09Z",
  "projector": {
    "width": 1920,
    "height": 1080
  },
  "scan_metadata": {
    "source": "live_webcam",
    "semantic_backend": "gemini",
    "gemini_model": "gemini-2.5-flash",
    "valid_surface_ratio": 0.74,
    "facade_scale_px_per_meter_est": 185.0
  },
  "masks": {
    "blackout": "blackout_mask.png",
    "labels": "label_map.png",
    "depth": "depth_map.png"
  },
  "regions": [ ... ],
  "polylines": [ ... ],
  "anchors": [ ... ],
  "links": {
    "eave_above_windows": [ ... ],
    "stacked_window_pairs": [ ... ],
    "tree_launch_sites": [ ... ],
    "eave_to_downspout_joints": [ ... ],
    "adjacent_window_pairs": [ ... ],
    "bush_to_tree_hops": [ ... ]
  }
}
```

### Key Field Notes
- **`facade_scale_px_per_meter_est`**: Automatically estimated from standard architectural priors (e.g. median window width ≈ `0.9 m` or door height ≈ `2.05 m`, falling back to `height / 6.0`). Used by the C++26 puppet engine so elves (~`0.35–0.55 m` tall visually), gnomes, ornaments, snowflakes, and icicles automatically scale harmoniously whether the projector is 15 ft or 50 ft from the house!
- **`regions[]`**: Typed 2D **general polygons** (`id`, `type`, `bbox [x, y, w, h]`, `centroid [x, y]`, `depth_rel`, `polygon [[x, y], ...]`, `confidence`, optional `meta` such as `crown_pt` for `tree`, `sill_id` for `window_pane`, or `shape: "arched"` for curved arched windows whose multi-point contour preserves the rounded top without clipping trim).
- **`polylines[]`**: Edge-snapped structural segments (`id`, `type` in `roof_eave | eave_return | chimney_shoulder | gutter | downspout | window_sill | window_frame_top | window_frame_left | window_frame_right | wall_corner | porch_rail | stair_rail | retaining_wall | bench_top | ground_edge`, `points [[x, y], ...]`, `length_px`, `slope_deg` distinguishing flat ledges `|slope_deg| <= 8°` from steeply pitched gable rakes, `depth_rel`, `normal_2d [nx, ny]` pointing outward/upward, optional `parent_region_id`).
- **`anchors[]`**: Special high-value point features (`tree_crown`, `chimney_top`, `gable_peak`, `door_center`, `downspout_bottom`, `porch_post_top`).
- **`links`**: Precomputed spatial relationships so the Vignette Director can query multi-feature choreography in `O(1)` without geometry searches during playback:
  - `eave_above_windows`: `roof_eave` segments directly above a `window_sill` within drop range `[0.8× .. 3.5×]` character height → powers *Elf Roof-to-Window Present Pass*, *Icicle Fishing*, *Rope Ladder Delivery*.
  - `stacked_window_pairs`: vertically aligned upper and lower `window_sill` ledges (or `chimney_shoulder` → `window_sill`) → extends multi-story present-passing relays down the full height of the facade!
  - `tree_launch_sites`: pairs a `tree` region with nearby `ground_edge`, `retaining_wall`, `bench_top`, `bush`, or `window_sill` launch platforms → powers *Gnome Grappling-Hook Ornament Decorating* and *Gnome Star-Topper Hoist*.
  - `eave_to_downspout_joints`: connects a `gutter`/`roof_eave` end to the top of a `downspout` → powers *Elf Firepole Slide* and *Squirrel Gutter-to-Spout Express*.
  - `adjacent_window_pairs`: neighboring `window_sill` ledges at similar height or diagonal proximity → powers *Snowball Toss Across Windows*, *Elf String-Light Pass*, *Lantern Signaling*.
  - `bush_to_tree_hops`: nearby `bush` and `tree` pairs → powers *Squirrel Acorn Leap*, *Gnome Zipline*, *Robin/Cardinal Hop*.

---

## Complete Annotated Example (`suburban_colonial`)

```json
{
  "schema_version": 1,
  "generated_utc": "2026-12-06T02:14:09Z",
  "projector": { "width": 1920, "height": 1080 },
  "scan_metadata": {
    "source": "sim_house:suburban_colonial",
    "semantic_backend": "gemini",
    "gemini_model": "gemini-2.5-flash",
    "valid_surface_ratio": 0.72,
    "facade_scale_px_per_meter_est": 190.0
  },
  "masks": {
    "blackout": "blackout_mask.png",
    "labels": "label_map.png",
    "depth": "depth_map.png"
  },
  "regions": [
    {
      "id": "wall_main",
      "type": "flat_wall",
      "bbox": [310, 265, 1180, 650],
      "centroid": [900, 590],
      "depth_rel": 0.0,
      "confidence": 0.98,
      "polygon": [[310, 265], [1490, 265], [1490, 915], [310, 915]]
    },
    {
      "id": "win_upper_left",
      "type": "window_pane",
      "bbox": [460, 385, 165, 210],
      "centroid": [542, 490],
      "depth_rel": -0.18,
      "confidence": 0.96,
      "blackout": true,
      "polygon": [[460, 385], [625, 385], [625, 595], [460, 595]],
      "meta": { "sill_id": "sill_upper_left" }
    },
    {
      "id": "win_upper_right",
      "type": "window_pane",
      "bbox": [1175, 385, 165, 210],
      "centroid": [1257, 490],
      "depth_rel": -0.18,
      "confidence": 0.96,
      "blackout": true,
      "polygon": [[1175, 385], [1340, 385], [1340, 595], [1175, 595]],
      "meta": { "sill_id": "sill_upper_right" }
    },
    {
      "id": "door_front",
      "type": "door",
      "bbox": [825, 650, 150, 265],
      "centroid": [900, 782],
      "depth_rel": -0.06,
      "confidence": 0.95,
      "polygon": [[825, 650], [975, 650], [975, 915], [825, 915]]
    },
    {
      "id": "tree_left_pine",
      "type": "tree",
      "bbox": [65, 310, 290, 620],
      "centroid": [210, 650],
      "depth_rel": 0.58,
      "confidence": 0.94,
      "polygon": [[210, 310], [295, 520], [355, 860], [65, 860], [125, 520]],
      "meta": { "crown_pt": [210, 318], "foliage": "evergreen" }
    },
    {
      "id": "bush_right_hedge",
      "type": "bush",
      "bbox": [1140, 795, 320, 135],
      "centroid": [1300, 862],
      "depth_rel": 0.34,
      "confidence": 0.91,
      "polygon": [[1140, 855], [1210, 800], [1390, 800], [1460, 865], [1455, 930], [1145, 930]]
    },
    {
      "id": "chimney_right",
      "type": "chimney",
      "bbox": [1320, 95, 115, 170],
      "centroid": [1377, 180],
      "depth_rel": -0.04,
      "confidence": 0.90,
      "polygon": [[1320, 95], [1435, 95], [1435, 265], [1320, 265]]
    }
  ],
  "polylines": [
    {
      "id": "eave_main",
      "type": "roof_eave",
      "points": [[285, 262], [900, 260], [1515, 263]],
      "length_px": 1230.0,
      "slope_deg": 0.1,
      "depth_rel": 0.14,
      "normal_2d": [0.0, -1.0]
    },
    {
      "id": "gutter_main",
      "type": "gutter",
      "points": [[288, 272], [1512, 273]],
      "length_px": 1224.0,
      "slope_deg": 0.0,
      "depth_rel": 0.16,
      "normal_2d": [0.0, -1.0]
    },
    {
      "id": "sill_upper_left",
      "type": "window_sill",
      "parent_region_id": "win_upper_left",
      "points": [[444, 602], [641, 602]],
      "length_px": 197.0,
      "slope_deg": 0.0,
      "depth_rel": 0.05,
      "normal_2d": [0.0, -1.0]
    },
    {
      "id": "sill_upper_right",
      "type": "window_sill",
      "parent_region_id": "win_upper_right",
      "points": [[1159, 602], [1356, 602]],
      "length_px": 197.0,
      "slope_deg": 0.0,
      "depth_rel": 0.05,
      "normal_2d": [0.0, -1.0]
    },
    {
      "id": "downspout_right",
      "type": "downspout",
      "points": [[1485, 274], [1487, 580], [1484, 912]],
      "length_px": 638.0,
      "slope_deg": 90.0,
      "depth_rel": 0.09,
      "normal_2d": [1.0, 0.0]
    },
    {
      "id": "corner_left",
      "type": "wall_corner",
      "points": [[310, 268], [310, 912]],
      "length_px": 644.0,
      "slope_deg": 90.0,
      "depth_rel": 0.02,
      "normal_2d": [-1.0, 0.0]
    },
    {
      "id": "porch_rail_center",
      "type": "porch_rail",
      "points": [[685, 818], [818, 818]],
      "length_px": 133.0,
      "slope_deg": 0.0,
      "depth_rel": 0.24,
      "normal_2d": [0.0, -1.0]
    },
    {
      "id": "ground_snowline",
      "type": "ground_edge",
      "points": [[60, 922], [960, 920], [1860, 925]],
      "length_px": 1800.0,
      "slope_deg": 0.1,
      "depth_rel": 0.12,
      "normal_2d": [0.0, -1.0]
    }
  ],
  "anchors": [
    { "id": "crown_left_pine", "type": "tree_crown", "pos": [210, 318], "parent_id": "tree_left_pine" },
    { "id": "top_chimney", "type": "chimney_top", "pos": [1377, 96], "parent_id": "chimney_right" },
    { "id": "center_door", "type": "door_center", "pos": [900, 745], "parent_id": "door_front" }
  ],
  "links": {
    "eave_above_windows": [
      { "eave_id": "eave_main", "eave_x": 542, "eave_y": 262, "sill_id": "sill_upper_left", "drop_px": 340.0 },
      { "eave_id": "eave_main", "eave_x": 1257, "eave_y": 263, "sill_id": "sill_upper_right", "drop_px": 339.0 }
    ],
    "stacked_window_pairs": [],
    "tree_launch_sites": [
      { "tree_id": "tree_left_pine", "launch_type": "ground_edge", "launch_id": "ground_snowline", "launch_pos": [340, 920], "target_zone": [[130, 420], [285, 760]] }
    ],
    "eave_to_downspout_joints": [
      { "gutter_id": "gutter_main", "downspout_id": "downspout_right", "joint_pos": [1485, 274] }
    ],
    "adjacent_window_pairs": [
      { "sill_a": "sill_upper_left", "sill_b": "sill_upper_right", "dist_px": 715.0 }
    ],
    "bush_to_tree_hops": []
  }
}
```
