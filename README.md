# `lightmap` — Autonomous 3D-Mapped Holiday House Projection Diorama

Point a projector at the side of your house, plug in a webcam once for a hands-free automatic scan, unplug the webcam, and turn your house into a **calm, silent, living storybook holiday diorama** tailored to your exact rooflines, windowsills, gutters, drain spouts, chimney, trim, walls, trees, and bushes.

---

## Goals & Experience

- **Zero Manual Tweaking:** Just point the projector at your house and sit/clip a webcam anywhere nearby during initial setup — no tape measure, no manual corner dragging, no polygon editor.
- **Big "Paint-by-Numbers" Feature Awareness:** Automatically understands the house's major architectural and landscape features (`flat_wall`, `wall_edge`, `roof_eave`, `eave_return`, `chimney_shoulder`, `gutter`, `downspout`, `window_sill`, `window_frame`/`trim`, `window_pane`, `door`, `porch_rail`, `retaining_wall`, `bench_top`, `chimney`, `tree`, `bush`, `ground`, `sky_void`) so characters and effects align cleanly with real physical edges.
- **Cache Once, Unplug Webcam:** Scans once and caches the map on disk. Every subsequent evening, `lightmap` boots straight into the show with the webcam unplugged — never auto-rescanning unless explicitly triggered (`--rescan`).
- **Strict Window-Glass & Sky Blackout (`#000000`):** Light **never** shines through window glass (rectangular or curved/arched) into rooms inside the house or leaks into the sky — while windowsills, frames, and shutters come alive with perched elves, snow, and lanterns.
- **Calm, Silent, Stylized 2.5D Storybook Diorama:** Continuous gentle ambient winter magic (snow piling up on real sills, gravity-vertical icicles, twinkling fairy lights) paired with 3–5 concurrent rotating vignettes drawn from a **48-vignette Winter/Holiday catalog** (gnomes grappling-hooking ornaments onto trees, elves dangling off roof eaves passing presents to windowsill elves, winter wildlife, snowmen, classic icons, and inclusive winter traditions), structured around pluggable holiday themes.

---

## Implementation Choices

- **Target Hardware:** Raspberry Pi 4B + 1080p60 HD projector + scan-only USB UVC webcam (unplugged during steady-state playback), with internet access during the one-time scan (plus an offline geometric fallback).
- **Show Engine (`lightmap_vis`):** **C++26 + OpenGL ES 3.0 + Raylib (`PLATFORM_DRM` / `GRAPHICS_API_OPENGL_ES3`)**, reusing the zero-compositor Pi 4B rendering, `.rodata` asset embedding, `GL_TEXTURE_2D_ARRAY` instancing, V4L2/AprilTag auto-zoom, and final-pass blackout architecture from [`salamanders/butterfly`](https://github.com/salamanders/butterfly).
- **One-Time Scan Pipeline (`analyzer/`):** AprilTag auto-zoom + rapid Gray-Code structured-light sweep + lit/dark frames → **Python 3 (OpenCV + NumPy + Gemini Vision)** pixel-exact projector-space warp, uncalibrated plane-parallax 3D depth, semantic paint-by-numbers labeling, and local 3D edge snapping → cached `scene_map.json` + `R8` masks (`blackout_mask.png`, `label_map.png`, `depth_map.png`).
- **Art & Animation:** Embedded illustrated RGBA8 storybook part-atlases animated at 1080p60 with real-time 2-bone analytical Inverse Kinematics (IK), Verlet physics (ropes, grappling lines, chains, garlands), and architectural FX shaders across all 4 Cortex-A72 cores.

---

## Documentation

| Document | Contents |
| :--- | :--- |
| [`AGENTS.md`](AGENTS.md) | Authoritative product goals, invariants, technical architecture & implementation roadmap |
| [`docs/VIGNETTE_CATALOG.md`](docs/VIGNETTE_CATALOG.md) | Complete 48-vignette flagship Winter/Holiday catalog across 6 families with feature requirements & IK/physics details |
| [`docs/SCENE_MAP_SCHEMA.md`](docs/SCENE_MAP_SCHEMA.md) | `scene_map.json` v1 specification, binary/PNG mask contracts & annotated example house |

---

## Planned CLI Usage

```bash
# First-time setup (with USB webcam plugged in): scans house, caches map, starts show
GEMINI_API_KEY=... ./lightmap_vis --theme christmas

# Subsequent nights (webcam unplugged): loads cached map immediately at 1080p60
./lightmap_vis --theme christmas --wait-hardware

# Force a fresh scan after moving the projector
GEMINI_API_KEY=... ./lightmap_vis --rescan

# Camera-free end-to-end development test using Virtual 3D House Simulator
./lightmap_vis --sim-house gable_chimney --headless --frames 180 --screenshot preview.png
```
