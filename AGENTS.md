# Specification: `lightmap` — Autonomous 3D-Mapped Holiday House Projection Diorama

---

# Part 1: Goals, Experience & Non-Negotiable Product Invariants

## Vision & Mission
**`lightmap`** turns the exterior of any house into a **calm, silent, living storybook holiday diorama** mapped automatically to the house's real physical architecture and landscape.

The user experience has two clean phases:
1. **One-Time Hands-Free Setup:** Point a projector at the front or side of a house, casually place a USB webcam anywhere nearby pointing at the same scene (no tape measure, no rigid bracket), and let `lightmap` automatically map the house's major features into a clean **"paint-by-numbers"** 3D feature map — walls, sloped or flat roof eaves, eave returns, chimney shoulders, gutters, drain spouts, window frames and sills (rectangular or arched), doors, porch/stair rails, retaining walls, benches, trees, and bushes.
2. **Steady-State Nightly Show (Webcam Unplugged):** Unplug the webcam. On every subsequent evening, `lightmap` loads the cached house map immediately and runs a continuous, peaceful holiday diorama where dozens of procedural vignettes adapt natively to the real facade — gnomes launching grappling hooks to hang ornaments on trees, elves dangling from roof eaves handing presents down to windowsill elves, winter wildlife perching on ledges, snowmen, gentle snow accumulating on real sills, shimmering icicles, fairy lights, and inclusive winter traditions.

## Non-Negotiable Product Goals & Invariants

1. **Zero manual adjustment or calibration UI:** Scanning and feature detection MUST be 100% automatic. Never require a human to drag polygons, click corners, measure camera baselines, or hand-tweak masks in a GUI.
2. **Big "paint-by-numbers" features over per-leaf precision:** Focus on cleanly locating major architectural and landscape features (`flat_wall`, `wall_edge`/`wall_corner`, `roof_eave`, `eave_return`, `chimney_shoulder`, `gutter`, `downspout`, `window_sill`, `window_frame`/`trim`, `window_pane`, `door`, `porch_rail`/`stair_rail`, `retaining_wall`/`bench_top`, `chimney`, `tree`, `bush`, `ground`, `sky_void`) accurately snapped to real edges — not microscopic foliage geometry.
3. **Arbitrary, unmeasured webcam placement during setup:** Sitting or clipping the webcam anywhere near the projector (on top of it or a few feet away on a tripod) must work automatically without measuring distances or angles.
4. **Cache once, unplug webcam, never auto-rescan:** Once a house map is cached to disk, subsequent boots MUST load it immediately and NEVER project calibration patterns or re-analyze the scene unless explicitly triggered (`--rescan`). Steady-state playback must never require or wait for a webcam.
5. **STRICT `#000000` blackout on window glass (`window_pane`) and `sky_void`:** Light MUST NEVER be projected through window glass (rectangular or curved/arched) into rooms inside the house, nor wasted into the sky or neighboring yards. Windowsills, frames, trim, and shutters ARE illuminated and interactive; glass interiors stay strictly `#000000`.
6. **Calm, silent, continuous ambient storybook diorama:** No audio, no music/FM sync, no strobe flashes, no jarring house-wide concert spectacles or full-house blackouts. Ambient winter magic runs continuously while 3–5 concurrent vignettes gently enter, play charming beats, and rotate quietly.
7. **High-readability stylized 2.5D storybook aesthetic:** Illustrated, high-contrast articulated characters and crisp architectural light effects designed to read clearly on siding, brick, stucco, and foliage from across the street, obeying gravity (icicles and dangling characters always hang straight down even on steeply sloped gable eaves).
8. **House-agnostic procedural choreography & pluggable themes:** Never hardcode a single house layout. Every vignette declares its required/optional feature slots and adapts procedurally to *any* scanned facade, with graceful fallback on simple walls. Ship a massive flagship Winter/Holiday catalog first (`--theme christmas`, see `docs/VIGNETTE_CATALOG.md`) structured cleanly around pluggable holiday themes (`halloween`, `autumn`, etc.).

---

# Part 2: Implementation Choices & Technical Architecture

## Platform & Runtime Choices (Inherited from `salamanders/butterfly`)

- **Target Hardware:** **Raspberry Pi 4B** (BCM2711 Cortex-A72, VideoCore VI) driving a **1920×1080 @ 60 Hz** HD projector with pure `#000000` background, plus a scan-only USB UVC webcam and internet access during the one-time scan.
- **Two-Language Split:**
  - **Real-time runtime & pattern projector (`lightmap_vis`):** **C++26 (`-std=c++26`) + OpenGL ES 3.0 + Raylib (`PLATFORM=PLATFORM_DRM`, `GRAPHICS=GRAPHICS_API_OPENGL_ES3`)** — zero X11/Wayland compositor overhead, hardware VSync page-flipping, and all 4 Cortex-A72 cores dedicated to the show (`num_threads(4)`).
  - **One-time scan analyzer (`analyzer/`):** **Python 3 (OpenCV + NumPy + Gemini Vision API)** — invoked *only* during the initial scan or `--rescan` (never during nightly playback) to decode structured light, compute uncalibrated 3D plane-parallax, obtain semantic paint-by-numbers labels from Gemini, snap edges locally (with an offline geometric fallback), and write the cached `scene_map.json` + masks.
- **Pi 4B Constraints:**
  - Leave `gpu_mem` untouched in `/boot/firmware/config.txt` (default 64/76 MB so Linux CMA retains full RAM for `v3d`).
  - Embed all GLSL ES 3.00 shaders and illustrated RGBA8 character/prop atlases into `.rodata` at compile time (`LM_EMBED_BINARY`) so playback has zero disk asset dependencies beyond the per-house scan cache (`~/.local/share/lightmap/cache/` or `--cache-dir`).
  - Enforce the strict `#000000` window-glass & sky/void blackout via a dedicated **final GPU mask pass** rendered strictly *last* immediately before frame swap.

### Strategies Reused Directly from `salamanders/butterfly`

| Strategy from `butterfly` | How `lightmap` Reuses / Adapts It |
| :--- | :--- |
| **Zero-compositor DRM/KMS + GLES3 (`Raylib 5.5` + `patches/raylib-drm-gles3.patch`)** | Exact same display initialization, hardware VSync page-flipping, and headless GBM/EGL (`/dev/dri/renderD128`) support for CI/dev rendering & `--screenshot`. |
| **Compile-time `.rodata` binary embedding (`cpp26.hpp` / `BF_EMBED_BINARY` → `LM_EMBED_BINARY`)** | Embeds GLSL ES 3.00 shaders and RGBA8 storybook character/prop atlases directly into `lightmap_vis`. |
| **`GL_TEXTURE_2D_ARRAY` + single-call instanced rendering (`glDrawElementsInstanced`)** | Batches articulated 2.5D puppet limbs, props, ornaments, snowflakes, fairy-light bulbs, and foliage sparkles in minimal draw calls on VideoCore VI. |
| **USB V4L2 discovery (`/dev/v4l/by-id` + `bus_info` `"usb-"`) & `V4L2_CID_ZOOM_ABSOLUTE` auto-zoom** | Used *exclusively* during the one-time scan phase (`--rescan` or empty cache) to frame the entire projected house area on the camera sensor before Gray-Code capture. |
| **4-Corner `tag36h11` AprilTag zoom lock (`libapriltag`)** | Runs as Step 1 of the scan (bounded timeout, non-blocking) to maximize camera sensor utilization before projecting Gray-Code stripes. |
| **Final-pass `#000000` GPU blackout overlay** | Adapted from `butterfly`'s per-frame head blackout circle to a full-resolution `blackout_mask.png` (`R8` texture) covering all `window_pane` glass and `sky_void` pixels, rendered last before swap. |
| **OpenMP multi-core CPU simulation** | Since the webcam is unplugged during steady-state playback, `lightmap` uses all **4 Cortex-A72 cores** (`num_threads(4)`) for Verlet physics, IK solving, snow/particle sim, and vignette updates. |
| **`--wait-hardware`, `--headless`, `--frames`, `--screenshot`, systemd service** | Preserved for unattended nightly operation on Pi 4B and automated visual verification in dev. |

---

## System Architecture Overview

```text
┌────────────────────────────────────────────────────────────────────────────┐
│                     PHASE A: ONE-TIME HOUSE SCAN                           │
│           (Only when cache missing OR --rescan is passed)                  │
│                                                                            │
│  [C++26 lightmap_vis --scan-capture]                                       │
│   1. Open USB V4L2 webcam (/dev/v4l/by-id), lock manual exposure/WB        │
│   2. Project 4x tag36h11 AprilTags -> step V4L2_CID_ZOOM_ABSOLUTE          │
│   3. Capture dark frame (all #000000) + lit frames (all #FFFFFF, multi-EV) │
│   4. Project 10-bit H + 10-bit V Gray-Code pairs (normal + inverse, ~40f)  │
│   5. Write raw capture bundle to <cache_dir>/raw_scan/                     │
│                               │                                            │
│                               ▼                                            │
│  [Python 3 analyzer/analyze_scan.py]  (OpenCV + NumPy + Gemini API)        │
│   1. Decode Gray-Code bitplanes -> pixel-exact cam<->proj lookup tables    │
│   2. Compute validity mask (surfaces vs sky/void/dark glass)               │
│   3. Warp lit RGB photo into 1920x1080 projector space (projector_lit.png) │
│   4. Fit dominant facade homography H_facade (RANSAC) -> plane-parallax    │
│      3D depth map + surface discontinuity / edge map (zero tape-measure!)  │
│   5. Send projector_lit.png + depth/edge viz to Gemini Vision API          │
│      -> structured "paint-by-numbers" semantic regions & feature polylines │
│   6. Locally snap Gemini polylines/masks to real 3D depth & image edges    │
│      (with local-only geometric fallback if offline/API unavailable)       │
│   7. Extract canonical feature graph -> write scene_map.json + masks:      │
│      - scene_map.json (typed architectural & landscape feature graph)      │
│      - blackout_mask.png (1920x1080 R8: window_pane + sky/void blackout)   │
│      - label_map.png     (1920x1080 R8: semantic paint-by-numbers IDs)     │
│      - depth_map.png     (1920x1080 R16/R8: relative 3D plane-parallax Z)  │
│      - preview_pbn.png   (diagnostic colored paint-by-numbers overlay)     │
└────────────────────────────────────────────────────────────────────────────┘
                                │
                  (Unplug USB webcam! Cached on disk)
                                │
                                ▼
┌────────────────────────────────────────────────────────────────────────────┐
│               PHASE B: STEADY-STATE NIGHTLY SHOW (1080p60)                 │
│              [C++26 lightmap_vis --theme christmas]                        │
│                                                                            │
│   1. Load cached scene_map.json + blackout_mask + label_map + depth_map    │
│   2. Instantiate Feature Spatial Index & Ambient Layer (snow, icicles,     │
│      gutter fairy lights, tree ornaments, subtle snow accumulation)        │
│   3. Vignette Director selects 3-5 non-overlapping feature-matched         │
│      vignettes from active Theme Pack, rotating smoothly every 45-90s      │
│   4. 4-Core OpenMP Update Loop (60 Hz):                                    │
│      - 2.5D Skeletal IK puppet solvers (arms, legs, torso tilt, head gaze) │
│      - Verlet physics solver (grappling ropes, present chains, scarves,    │
│        dangling elves, swinging lanterns, icicle drips)                    │
│      - Snowfall & landing physics against real sill/eave/branch polylines  │
│   5. OpenGL ES 3.0 Render Pipeline (VideoCore VI, 1080p60):                │
│      Pass 1: Architectural FX (snow ledges, trim garlands, fairy lights)   │
│      Pass 2: Depth-layered 2.5D Illustrated Puppets & Props (instanced)    │
│      Pass 3: Procedural Ropes, Ribbons, Trails & Soft Glow Particles       │
│      Pass 4: MANDATORY Final #000000 Blackout Mask (window glass + sky)    │
│      Swap -> Hardware VSync DRM/KMS page flip                              │
└────────────────────────────────────────────────────────────────────────────┘
```

---

## Repository Directory Layout

```text
lightmap/
├── AGENTS.md                        # This authoritative architectural specification
├── README.md                        # Project overview, rig setup, CLI & quickstart
├── docs/
│   ├── SCENE_MAP_SCHEMA.md          # scene_map.json v1 spec, mask formats & example
│   └── VIGNETTE_CATALOG.md          # Complete 48-vignette Winter/Holiday catalog
├── lightmap_vis/                    # C++26 / OpenGL ES 3.0 Pi 4B engine (Makefile)
│   ├── Makefile                     # -std=c++26 -O3 -mcpu=cortex-a72 -fopenmp
│   ├── lightmap.service             # Systemd unit (--theme christmas --wait-hardware)
│   ├── patches/
│   │   └── raylib-drm-gles3.patch   # Inherited from butterfly
│   ├── assets/                      # Embedded at compile time into .rodata
│   │   ├── atlas_elves.png          # 1024x1024 RGBA8 articulated elf parts
│   │   ├── atlas_gnomes.png         # 1024x1024 RGBA8 articulated gnome parts
│   │   ├── atlas_wildlife.png       # 1024x1024 RGBA8 owls, squirrels, deer, cardinals, foxes
│   │   ├── atlas_icons.png          # 1024x1024 RGBA8 Santa, reindeer, snowmen, nutcrackers, gingerbread
│   │   └── atlas_props.png          # 1024x1024 RGBA8 ornaments, presents, grappling hooks, ladders, menorah, lanterns
│   ├── shaders/                     # GLSL ES 3.00 shaders embedded into .rodata
│   │   ├── puppet_quad.vert/.frag   # Instanced 2.5D articulated storybook sprite pass
│   │   ├── ribbon_rope.vert/.frag   # Procedural Verlet ropes, grappling hooks, garlands, icicles
│   │   ├── arch_fx.vert/.frag       # Snow ledges, fairy lights, subtle shimmer & rim glow
│   │   ├── particle.vert/.frag      # Instanced snowflakes, sparkles, lantern embers
│   │   ├── pattern_gen.vert/.frag   # GPU Gray-Code stripe & AprilTag pattern generator
│   │   └── blackout.vert/.frag      # Mandatory final #000000 window-glass & sky mask pass
│   └── src/
│       ├── main.cpp                 # CLI, DRM/KMS/GBM init, scan vs playback mode, render loop
│       ├── cpp26.hpp                # LM_EMBED_BINARY compile-time .rodata embedding
│       ├── scanner.hpp              # AprilTag zoom lock + Gray-Code capture orchestrator
│       ├── camera_v4l2.hpp          # USB V4L2 discovery, manual exposure lock, zoom control
│       ├── scene_map.hpp            # scene_map.json + PNG mask loader & feature spatial index
│       ├── rig_ik.hpp               # 2.5D skeletal puppet rig + 2-bone analytical IK solver
│       ├── verlet.hpp               # Fast multi-core Verlet rope/chain/cloth/pendulum solver
│       ├── renderer_gl.hpp          # GLES3 instanced batches, texture arrays & blackout pass
│       ├── director.hpp             # Calm ambient diorama scheduler & feature slot allocator
│       ├── theme.hpp                # Pluggable Theme interface & Vignette registry
│       ├── themes/
│       │   └── christmas/           # Flagship Winter/Holiday vignette implementations
│       └── sim_house.hpp            # Virtual 3D House Projector-Camera Simulator (--sim-house)
└── analyzer/                        # Python 3 one-time scan analyzer (NOT used during playback)
    ├── requirements.txt             # opencv-python-headless, numpy, pillow, google-genai
    ├── analyze_scan.py              # CLI entrypoint: raw_scan/ -> scene_map.json + masks
    ├── graycode.py                  # Gray-Code decoding, validity mask & projector-space warp
    ├── parallax3d.py                # RANSAC dominant facade homography + plane-parallax 3D depth
    ├── gemini_pbn.py                # Gemini Vision paint-by-numbers semantic labeling + prompt
    ├── edge_snap.py                 # Local 3D depth & gradient snapping + offline fallback
    └── sim_house_gen.py             # Offline test-fixture generator for synthetic house scans
```

---

## Technical Deep Dive by Subsystem

### 1. Structured-Light Scanning & Arbitrary-Placement 3D Geometry

Because the user places the USB webcam anywhere near the projector without measuring distances or angles, `lightmap` avoids fragile pre-calibrated stereo assumptions:

1. **Step 1 — AprilTag Zoom Lock:**
   - Reuses `butterfly`'s `tag36h11` 4-corner AprilTag pass and `V4L2_CID_ZOOM_ABSOLUTE` stepping so the full `1920×1080` projector frustum fills the webcam sensor cleanly (with `4.5%` border safety margin).
   - Locks V4L2 auto-exposure (`V4L2_CID_EXPOSURE_AUTO`) and auto-white-balance (`V4L2_CID_AUTO_WHITE_BALANCE`) once stabilized on an all-white test frame so Gray-Code intensities stay consistent across all bitplanes.
2. **Step 2 — Reference Captures:**
   - **Dark frame (`dark.png`):** All `#000000` (measures ambient streetlight / moonlight / lit interior windows!). Note: a bright interior room light visible in `dark.png` is an extra high-confidence signal that a region is `window_pane` glass!
   - **Lit frame(s) (`lit_white.png`, plus optional `lit_bright.png`):** All `#FFFFFF` at full projector luminance. Subtracting `dark` from `lit_white` yields the **projector-modulation albedo image** `M(u, v) = max(0, I_white - I_dark)`.
3. **Step 3 — Coarse-to-Medium Gray-Code Sweep (~4–6 seconds):**
   - Projects `10` horizontal bitplanes (`0..1023` covering `1920` px at ~2 px blocks, matching the `"paint-by-numbers"` granularity without excessive sensitivity to rough siding) and `9` vertical bitplanes (`0..511` covering `1080` px at ~2 px blocks), each paired with its **bit-inverted complement** (`(10 + 9) × 2 = 38` patterns).
   - Waiting ~2–3 VSync frames (~50 ms) per pattern for webcam rolling-shutter + pipeline latency takes `38 × ~120 ms ≈ 4.5 seconds`.
   - For every camera pixel `(u, v)`, bit `b` is `1` if `I_pos(u,v) > I_neg(u,v)` and confident if `|I_pos - I_neg| > τ_bit` (adaptive threshold based on `M(u, v)`).
   - Decoding Gray-Code → binary yields an exact, noise-free projector coordinate `(px, py)` for every illuminated surface pixel in the camera image.
4. **Step 4 — Exact Projector-Space Warping & Validity Mask:**
   - Scatter/splat decoded `(u, v) → (px, py)` into a `1920×1080` projector-space buffer (with small morphological hole-filling `≤ 5px` on valid surfaces, never bridging across large sky/glass voids).
   - Produces:
     - `projector_lit.png` (`1920×1080` RGB): What the house looks like **from the projector's exact optical perspective**, pixel-for-pixel aligned even across 3D depth jumps (trees 6m closer than the wall still land on the exact projector pixels that hit them!).
     - `projector_valid.png` (`1920×1080` R8): `255` where structured-light decoded cleanly, `0` in `sky`/`void` or low-return specular `window_pane` glass.
5. **Step 5 — Uncalibrated Plane-Parallax 3D Depth (`parallax3d.py`):**
   - Fits the **dominant wall plane homography `H_facade`** using RANSAC on the dense camera↔projector correspondences `(u, v) ↔ (px, py)`.
   - For every valid projector pixel `(px, py)`, computes the **epipolar plane-parallax residual**:
     $$\vec{\Delta}(px, py) = \mathbf{p}_{\text{cam}}(px, py) - H_{\text{facade}}^{-1}(px, py)$$
   - Projects $\vec{\Delta}$ onto the dominant parallax direction (epipolar axis estimated automatically via PCA/SVD of residuals!).
   - The signed scalar `parallax_z(px, py)` immediately and cleanly separates:
     - `parallax_z ≈ 0`: Main planar walls (`flat_wall`), wall trim, flat doors.
     - `parallax_z > +τ_fg`: Foreground 3D objects closer to the projector (`tree`, `bush`, `porch_post`, `porch_rail`, `overhanging_eave`, `gutter`).
     - `parallax_z < -τ_bg`: Recessed surfaces (`window_recess`, `door_recess`, deep alcoves, side setback walls).
     - High `|∇parallax_z|`: Razor-sharp 3D silhouette edges (exact rooflines, tree/bush outlines, downspout edges, wall corners, windowsill lips!).
   - Zero physical measurement of camera position is ever required.

---

### 2. Automatic "Paint-by-Numbers" Feature Detection (Gemini + 3D Edge Snapping)

The goal is NOT per-leaf geometry — it is a clean, reliable **"paint-by-numbers"** map of the house's major architectural and landscape features:

#### Canonical Semantic Feature Taxonomy
- **Area / Region Features (Paint-by-Numbers Classes):**
  1. `flat_wall` — Main unobstructed wall surfaces (siding, brick, stucco) safe for shadows, wall-climbing characters, subtle light washes.
  2. `window_pane` — **GLASS ONLY.** Automatically added to `blackout_mask.png` (`#000000` strictly enforced!).
  3. `door` — Entry/garage doors (safe for wreaths, garlands, door-knocker/peeking vignettes).
  4. `roof` — Visible sloped roof surface above the eave.
  5. `tree` — Trees (evergreen or deciduous canopies) — targets for gnome grappling hooks, hanging ornaments, owls, star toppers.
  6. `bush` — Low shrubs/hedges/planters — targets for peeking snowmen, glowing berries, foraging wildlife, sled jumps.
  7. `porch` — Porch overhang/columns/steps area.
  8. `chimney` — Brick/siding chimney stack — prime target for Santa & elf climbs.
  9. `ground` — Snow-covered lawn/walkway/driveway edge at the bottom of the projection.
  10. `sky_void` — Sky, beyond-house space, neighboring structures. Automatically added to `blackout_mask.png` (`#000000` strictly enforced!).
- **Structural Linear & Anchor Features (Polylines with Orientation, Slope & Depth):**
  1. `roof_eave` — Horizontal **or steeply sloped gable rake** roof edge overhang (`slope_deg` stored per segment so sleds/squirrels/elves follow the exact slope while icicles always hang vertically in gravity `+Y`).
  2. `eave_return` / `chimney_shoulder` — Short horizontal cornice returns, gable brackets, and stepped chimney shoulders (prime elevated perches for owls, reindeer, elves, and vertical present relays).
  3. `gutter` — Gutter line along horizontal eaves (fairy lights trace it, ornaments clip on, wildlife scampers along it).
  4. `downspout` — Vertical/angled drainage pipe (elves firepole-slide down it, candy-cane stripes wrap it, snowmen climb it).
  5. `window_sill` — Horizontal bottom ledge beneath a `window_pane` (elves balance on it, snow piles up, menorahs/lanterns/cardinals perch here).
  6. `window_frame` / `trim` — Perimeter framing (including **curved arched tops**) & shutters around windows/doors/fascia (garlands drape, elves peek around corners).
  7. `wall_edge` / `wall_corner` — Vertical structural corners, bay step-backs, and chimney trim edges (candy-cane barber pole, gingerbread climbers, peeking characters).
  8. `porch_rail` / `stair_rail` — Horizontal or sloped porch/stair railings (marching nutcrackers, dreidel spinning, lantern line, perched birds).
  9. `retaining_wall` / `bench_top` — Low yard masonry ledges, patio benches, and planters (gnome grappling launchpads, curled foxes, snowmen).
  10. `tree_crown` — Apex point + canopy perimeter of each `tree` (star topper target, grappling-hook anchor arcs).

#### Multi-Signal Gemini + Local Edge-Snapping Pipeline (`gemini_pbn.py` & `edge_snap.py`)
1. **Input Package Sent to Gemini:**
   - Image 1: `projector_lit.png` (downscaled to e.g. `1280×720` JPEG for fast API latency — exact aspect ratio `16:9` matching `1920×1080`, normalized `[0..1000]` coordinates).
   - Image 2: `depth_validity_viz.png` — a clean color-coded visualization where `sky_void` is black, foreground depth (`tree`/`bush`/`eave`) is warm magenta/orange, main `flat_wall` is neutral cyan/blue, and recessed low-return areas (`window_pane`) are dark violet, with bright white contour lines at strong 3D depth jumps.
   - Structured JSON-schema prompt instructing Gemini to return:
     - Semantic regions (class, **multi-point polygon** supporting curved/arched windows and organic foliage, bounding box, confidence, parent/child links e.g. `window_sill` linked to its `window_pane`).
     - Structural polylines (`roof_eave`, `eave_return`, `chimney_shoulder`, `gutter`, `downspout`, `window_sill`, `window_frame`, `wall_corner`, `porch_rail`, `stair_rail`, `retaining_wall`, `bench_top`) in normalized `[0..1000]` coordinates.
2. **Local Geometric Refinement & Snapping (`edge_snap.py`):**
   - **Window Glass Safety Expansion & Curved Arch Preservation:** Never approximate `window_pane` masks as axis-aligned rectangles! Preserve curved/arched window polygons (e.g., arched upper-story windows) by snapping contour vertices radially onto the local inner glass-vs-trim gradient edge, intersecting with low-reflectance / dark-frame-lit masks, and dilating conservatively (`~4–6 px`) up to (but NOT covering) the bright `window_sill` and curved outer `window_frame` trim. Guarantees zero projector spill into rooms while keeping arched trim crisp and usable.
   - **Sky/Void Blackout Fusion:** Union Gemini's `sky_void` mask with `projector_valid == 0` outside detected dark doors/trees so no light ever leaks past the roofline or house edges.
   - **Polyline Edge Snapping & Slope Tagging:** For every Gemini polyline (`roof_eave`, `eave_return`, `chimney_shoulder`, `window_sill`, `downspout`, `wall_corner`, `retaining_wall`), search a local perpendicular corridor (`±18 px`) in the combined gradient map `G = α|∇parallax_z| + β|∇albedo|`, fit a snapped piecewise-linear polyline, and compute `slope_deg` so sloped gable eaves vs. horizontal ledges are explicitly tagged.
   - **Spatial Relationship Graph:** Automatically precomputes useful cross-feature links in `scene_map.json` — e.g.:
     - `eave_above_windows`: pairs of `(roof_eave_segment, window_sill_id, drop_distance_px)` → directly powers "Elves hanging off roof edge handing presents to windowsill elf"!
     - `stacked_window_pairs`: vertically aligned upper/lower `window_sill` pairs → extends present-passing relays across multiple stories!
     - `tree_launch_sites`: pairs of `(tree_id, nearby_ground_or_bush_or_bench_or_retaining_wall_or_sill)` → directly powers "Gnomes firing grappling hooks into trees"!
     - `eave_to_downspout_joints`: `(gutter_end, downspout_top)` → directly powers "Elf sliding down the drain spout from the roof"!
3. **Offline / API-Failure Fallback:**
   - If the Pi has no internet during `--rescan` or Gemini fails after retries, `edge_snap.py` falls back cleanly to local OpenCV 3D heuristics:
     - `projector_valid == 0` at top/edges → `sky_void`
     - `parallax_z > +τ` + high texture variance → `tree` / `bush`
     - Dark low-return regions (rectangular or arched contours) embedded inside `flat_wall` → `window_pane` + bottom edge as `window_sill`
     - Topmost long horizontal or pitched gable depth/validity boundary → `roof_eave` / `gutter`
     - Strong vertical depth/intensity edges → `wall_corner` / `downspout`
   - Ensures `lightmap` is never bricked if the internet drops!

---

### 3. Rendering Architecture & Pi 4B VideoCore VI Performance Budget

Target: **1920×1080 @ 60.0 FPS** (`16.6 ms` frame budget, aiming for `< 8 ms` GPU + `< 6 ms` CPU across 4 Cortex-A72 cores).

1. **Stylized 2.5D Illustrated Storybook Art + Procedural IK/Verlet:**
   - Characters (elves, gnomes, owls, squirrels, deer, cardinals, foxes, snowmen, Santa, reindeer, nutcrackers, gingerbread climbers) are built from **articulated 2.5D part rigs** (torso, head, hat/beard, upper/lower arms, upper/lower legs, held prop) textured from embedded `1024×1024` RGBA8 part-atlases loaded into a `GL_TEXTURE_2D_ARRAY`.
   - **2-Bone Analytical IK (`rig_ik.hpp`):** Drives hands to grab exact physical roof edges, hold dangling ropes, reach toward a partner elf's present, or aim a grappling-hook launcher at a tree branch; drives feet to plant cleanly onto steeply sloped gable eaves, horizontal eave returns, uneven windowsills, chimney shoulders, or bush tops.
   - **Verlet Physics Chains (`verlet.hpp`):** Runs 8–12 constraint iterations/frame for grappling hook ropes, hanging elf chains, swinging presents, fairy-light catenary sags, dangling scarves/pom-pom hats, and hanging ornaments swaying gently in virtual winter breezes.
   - **Gravity vs. Surface Tangent Discipline:** On sloped gable eaves (`|slope_deg| > 8°`), snow pillows conform to the slope, sleds/squirrels travel along the tangent vector, and **icicles / hanging elves / swinging lanterns ALWAYS orient vertically along screen gravity (`+Y`)** — never sticking out sideways perpendicular to a pitched roof!
   - **High-Contrast Nighttime Projection Shading (`puppet_quad.frag`):**
     - Bold warm storybook palette with crisp dark-ink outlines (which blend cleanly into the house surface) plus bright warm rim-lighting (`rim_boost`) so silhouettes pop dramatically on rough brick, wood siding, or dark pine needles from 30–100 feet away!
     - Subtle depth-aware scaling (`scale_px` modulated by `depth_map` and feature physical size) so characters perched on closer bushes/benches vs. further upper eaves feel naturally proportionate.
2. **4-Pass OpenGL ES 3.0 Pipeline:**
   - **Pass 1 — Architectural Base Magic (`arch_fx`):** Gentle snow accumulation pillows along `roof_eave`, `eave_return`, `chimney_shoulder`, `window_sill`, `porch_rail`, `retaining_wall`, and `tree` tops; slowly growing/shimmering gravity-vertical icicles under `gutter`/`roof_eave`/`window_sill`; warm catenary fairy lights & pine garlands along `gutter`/`trim` (including arched window trim!); twinkling ornaments already hung in `tree` canopies.
   - **Pass 2 — Articulated 2.5D Characters & Props (`puppet_quad`):** Single/few instanced draw calls (`glDrawElementsInstanced`) sorted back-to-front per puppet layer (typically 200–600 total limb/prop quads = `< 32 KB/frame` VBO upload).
   - **Pass 3 — Procedural Ropes, Trails & Soft Particles (`ribbon_rope` + `particle`):** Triangle-strip Verlet ropes/grappling lines/candy-cane downspout wraps + instanced gentle snowfall, lantern glow halos, and subtle magic dust sparkles (max ~1,500 snowflakes/particles).
   - **Pass 4 — MANDATORY Final `#000000` Blackout Mask (`blackout`):** Full-screen quad sampling `blackout_mask.png` (`R8`, `GL_LINEAR`) that writes pure `vec4(0.0, 0.0, 0.0, 1.0)` over every `window_pane` (including curved arched panes) and `sky_void` pixel (with a soft 2px anti-aliased feather edge on the *outside* of the blackout so edges look crisp without bleeding into glass). Drawn strictly **last** before `EndDrawing()` / DRM page flip.

---

## Calm Ambient Ecosystem & Emergent Supply-Chain Director (`director.hpp` & `world_sim.hpp`)

- **No acts, no blackouts, no strobe spectacles.** The house always feels like a peaceful, enchanted miniature winter village — inspired by the *Blue Ball Machine*, where independent clusters of characters pursue their own local goals while subtly interacting when tokens or paths cross so the diorama never feels like a canned repeating loop.
- **Shared Physical Token Economy (`WorldBlackboard`):**
  - Real holiday tokens (wrapped presents, glossy ornaments, snowballs, candy canes) travel continuously across the house's scanned architecture from station to station:
    - **Roof / Chimney Dispenser** → slides gently along sloped `roof_eave` polylines (occasionally nudged along by a scampering **Gutter Squirrel**)
    - **Multi-Story Elf Relay** (`links.eave_above_windows` + `stacked_window_pairs`) → dangling roof elf catches a passing gift, waits for handshake with the upper windowsill elf, who lowers it on a pulley ribbon to the lower windowsill elf
    - **Ledge Courier Highway** (`retaining_wall` / `ground_edge` / `porch_rail`) → autonomous **Courier Gnomes** and **Nutcrackers** pick up delivered gifts/ornaments and carry them along the ledge toward the trees or gift stacks
    - **Tree Grappling-Hook Crew** (`links.tree_launch_sites`) → receives ornaments from couriers via live handshake, fires a brass grappling hook on a Verlet rope into a random branch of the `tree`, zips the ornament up, and leaves it swaying gently in the canopy!
- **Subtle Cross-Agent Awareness & Micro-Reactions:**
  - Every agent publishes its `{pos, vel, state, carryingTokenId}` to `WorldBlackboard` each frame and queries neighbors within `~120–220 px`:
    - **Gaze tracking:** Owls, Santa, Snowmen, Cardinals, Elves, and Gnomes subtly tilt/turn toward nearby passing gifts or neighbors.
    - **Gentle social beats:** A Snowman tips its top hat when a Courier Gnome walks past; a Sleeping Red Fox briefly perks up when someone steps nearby before curling back asleep; a Red Cardinal hops excitedly with tiny sparkle motes as a present lowers past its sill; crossing couriers pause briefly to wave/nod; a Gutter Squirrel darts away playfully if it gets near the Snowy Owl.
- **Persistent Ambient Layer (always softly running):**
  - Gentle snowfall drifting downward and visibly accumulating/melting subtly on real `window_sill`, `roof_eave`, `eave_return`, `chimney_shoulder`, `porch_rail`, and `retaining_wall` ledges.
  - Warm twinkling fairy lights draped softly along `gutter`/`roof_eave` and `window_frame` trim.
  - Ornaments hung in `tree` canopies **persist** gently swaying for several minutes (building up a decorated tree organically before softly twinkling away to make room for new deliveries).
  - Slow, subtle gravity-vertical icicles shimmering along eaves and sills.
- **Graceful Degradation:** Even if pointed at a simple facade (say, just 1 wall + 1 window + 1 tree, or an indoor wall during testing), the station graph wires only the detected features and scales concurrency smoothly so the diorama ALWAYS feels alive and intentional.

---

## Virtual 3D House Simulator (`--sim-house`)

To develop, test, and visually verify the entire pipeline without setting up a physical projector outside every evening:
- `--sim-house <preset>` renders a virtual 3D house from an offset virtual webcam's perspective while `lightmap_vis` runs its **actual** AprilTag + Gray-Code structured-light projection!
- **4 Built-In Presets:**
  1. `gable_chimney` *(Primary Reference Preset)*: Steep pitched gable roof with horizontal eave returns, tall stepped central/right siding chimney with vertical corner trim, recessed left bay with an arched upper window, vertically stacked center upper/lower rectangular windows, left Japanese maple tree + overhanging upper-left branches, hedges, patio benches, low tiered retaining wall, and lower-right stair railing.
  2. `suburban_colonial`: Classic symmetric two-story colonial with long horizontal gutter, right downspout, central porch, left pine tree, and right hedge.
  3. `craftsman_porch`: Broad low-pitched Craftsman facade with deep porch columns, wide porch rail, and flanking shrubs.
  4. `cottage_trees`: Asymmetric storybook cottage nestled between two foreground evergreens.
- Outputs a genuine `raw_scan/` capture bundle → fed directly into `analyzer/analyze_scan.py` → produces a real `scene_map.json` + masks → loaded by `lightmap_vis --headless --frames N --screenshot out.png`!
- Also supports `--sim-preview-composite` to composite the projected holiday show *back onto the virtual 3D house at night* so developers can visually inspect exact alignment of elves on sloped eaves and windowsills, gnomes grappling trees, and strict `#000000` blackout hugging arched and rectangular window glass!

---

## CLI Interface & Systemd Service

```bash
./lightmap_vis [options]
```

| Flag | Description |
| :--- | :--- |
| `--theme NAME` | Active holiday theme pack (default: `christmas`) |
| `--cache-dir PATH` | Directory for cached `scene_map.json` & masks (default: `~/.local/share/lightmap/cache`) |
| `--rescan` | Force a fresh USB webcam AprilTag + Gray-Code + Gemini paint-by-numbers scan, overwriting cache |
| `--offline-scan` | During `--rescan`, skip Gemini API and use local 3D geometric paint-by-numbers fallback |
| `--sim-house PRESET` | Run virtual 3D house simulator (`gable_chimney`, `suburban_colonial`, `craftsman_porch`, `cottage_trees`) for camera-free scan & playback testing |
| `--debug-pbn` | Project the colored paint-by-numbers feature map & polylines onto the house for diagnostic inspection |
| `--frames N` | Run `N` frames and exit cleanly (`0` = run indefinitely) |
| `--headless` | Force offscreen `1920×1080` GBM/EGL rendering on `/dev/dri/renderD128` |
| `--wait-hardware` | Poll `/sys/class/drm/card*-HDMI-A-*/status` every `500 ms` until a projector is connected |
| `--screenshot PATH` | Save final rendered frame of a `--frames N` run to PNG |

`lightmap.service` runs:
```ini
ExecStart=/home/benjamin/lightmap/lightmap_vis/lightmap_vis --theme christmas --wait-hardware
```

---

## Phased Implementation Roadmap

- **Phase 1 — Scanning, 3D Parallax & Paint-by-Numbers Pipeline + Virtual House Simulator:**
  - Port `butterfly`'s DRM/KMS/GLES3 shell, `cpp26.hpp`, V4L2 camera driver, and AprilTag auto-zoom.
  - Build GPU Gray-Code pattern generator (`pattern_gen`), capture loop (`scanner.hpp`), and Virtual 3D House Simulator (`sim_house.hpp`, including the `gable_chimney` reference preset).
  - Implement Python `analyzer/` (`graycode.py`, `parallax3d.py`, `gemini_pbn.py`, `edge_snap.py`) outputting `scene_map.json`, `blackout_mask.png`, `label_map.png`, `depth_map.png`, and `preview_pbn.png` (including curved arched-window contour snapping and sloped-eave tagging).
  - Verify end-to-end scan on all 4 synthetic house presets + real webcam test.
- **Phase 2 — Core 2.5D Puppet/IK/Verlet Engine, Blackout Mask & First Signature Vignettes:**
  - Implement `scene_map.hpp`, `rig_ik.hpp`, `verlet.hpp`, `renderer_gl.hpp` (all 4 GLES3 passes including mandatory Pass 4 window/sky blackout), and `director.hpp`.
  - Generate/embed crisp illustrated RGBA8 storybook part-atlases.
  - Implement persistent Ambient Layer (sloped & flat snow ledges, gravity-vertical icicles, fairy lights) + the first 6 signature vignettes (including **Gnome Grappling-Hook Tree Decorating** and **Elf Roof-to-Window Present Pass**).
- **Phase 3 — Full 48-Vignette Flagship Winter/Holiday Catalog:**
  - Implement all 6 families from `docs/VIGNETTE_CATALOG.md` (Elves, Gnomes, Winter Wildlife, Classic Christmas Icons, Architectural Magic, Inclusive Winter/Multi-Tradition Touches).
  - Stress-test 1080p60 frame pacing on Raspberry Pi 4B VideoCore VI across diverse house geometries.
- **Phase 4 — Field Hardening & Theme Extensibility:**
  - Real-world nighttime outdoor tuning (dark siding multi-exposure lit frames, streetlamp rejection, glossy window glare handling).
  - Package `lightmap.service` and document adding new holiday themes (`--theme halloween`, etc.).
