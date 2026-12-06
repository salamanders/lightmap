#!/usr/bin/env python3
"""Generate crisp, high-contrast illustrated 2.5D storybook RGBA8 part-atlases
for compile-time .rodata embedding into lightmap_vis (GL_TEXTURE_2D_ARRAY).

Each atlas is 1024x1024 RGBA8 divided into a 4x4 grid of 256x256 tiles,
rendered at 2x supersampling (512x512 -> 256x256 Lanczos) with warm storybook
palettes, layered highlights, and bold dark-ink outlines for crisp legibility
on house siding, brick, and foliage from across the street.
"""

from __future__ import annotations

import math
from pathlib import Path
from typing import List, Tuple

from PIL import Image, ImageDraw, ImageFilter


TILE = 256
SS = 2  # 2x supersampling -> 512x512 per tile
S = TILE * SS
INK = (26, 20, 18, 255)


def new_tile() -> Tuple[Image.Image, ImageDraw.ImageDraw]:
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    return img, ImageDraw.Draw(img)


def finish_tile(img: Image.Image) -> Image.Image:
    return img.resize((TILE, TILE), Image.Resampling.LANCZOS)


def ellipse(d: ImageDraw.ImageDraw, cx: float, cy: float, rx: float, ry: float, fill, outline=INK, width: int = 8):
    d.ellipse([cx - rx, cy - ry, cx + rx, cy + ry], fill=fill, outline=outline, width=width)


def round_rect(d: ImageDraw.ImageDraw, box, r: int, fill, outline=INK, width: int = 8):
    d.rounded_rectangle(box, radius=r, fill=fill, outline=outline, width=width)


def poly(d: ImageDraw.ImageDraw, pts, fill, outline=INK, width: int = 8):
    d.polygon(pts, fill=fill, outline=outline, width=width)


# -----------------------------------------------------------------------------
# Atlas 0: Elves (articulated puppet parts + expressions + hats)
# Grid 4x4:
#  (0,0) Elf Head (warm rosy cheeks, bright eyes, pointed ears)
#  (1,0) Elf Torso (emerald tunic, gold belt buckle, white fur collar)
#  (2,0) Elf Limb Segment (striped sleeve / stocking)
#  (3,0) Elf Curled Boot
#  (0,1) Elf Pointy Hat (crimson/emerald with jingle bell)
#  (1,1) Elf Red Tunic Torso (variant)
#  (2,1) Elf Mitten Hand
#  (3,1) Elf Scarf Tail
# -----------------------------------------------------------------------------
def build_atlas_elves() -> Image.Image:
    atlas = Image.new("RGBA", (TILE * 4, TILE * 4), (0, 0, 0, 0))

    # (0,0) Plush Storybook Elf Head (fuller rosy cheeks, cozy chin, warm shading)
    im, d = new_tile()
    # Pointed ears tucked cleanly behind cheeks
    poly(d, [(124, 244), (48, 206), (114, 314)], (255, 202, 170, 255), width=10)
    poly(d, [(388, 244), (464, 206), (398, 314)], (255, 202, 170, 255), width=10)
    # Softly shaded round face
    ellipse(d, 256, 278, 152, 148, (255, 214, 180, 255), width=11)
    ellipse(d, 238, 250, 108, 96, (255, 228, 200, 140), outline=None)
    # Warm rosy cheeks
    ellipse(d, 170, 314, 36, 24, (255, 124, 122, 195), outline=None)
    ellipse(d, 342, 314, 36, 24, (255, 124, 122, 195), outline=None)
    # Expressive bright eyes
    for ex in (202, 310):
        ellipse(d, ex, 260, 22, 28, (30, 24, 34, 255), outline=None)
        ellipse(d, ex - 6, 248, 8, 9, (255, 255, 255, 255), outline=None)
        ellipse(d, ex + 6, 270, 4, 4, (255, 255, 255, 210), outline=None)
    # Cute button nose & happy smile
    ellipse(d, 256, 290, 15, 11, (246, 172, 146, 255), outline=None)
    d.arc([204, 304, 308, 372], start=18, end=162, fill=INK, width=10)
    # Cozy hair tufts peeking under hat
    ellipse(d, 186, 158, 58, 36, (156, 88, 42, 255), width=9)
    ellipse(d, 260, 148, 58, 36, (172, 98, 48, 255), width=9)
    ellipse(d, 330, 158, 56, 36, (156, 88, 42, 255), width=9)
    atlas.paste(finish_tile(im), (0, 0))

    # (1,0) Cozy Emerald Tunic Torso (broad rounded shoulders + flared plush skirt)
    im, d = new_tile()
    # Rounded plush torso base so shoulders and hips tuck cleanly inside with ZERO gaps
    ellipse(d, 256, 220, 146, 138, (38, 172, 82, 255), width=11)
    poly(d, [(126, 200), (386, 200), (434, 422), (78, 422)], (38, 172, 82, 255), width=11)
    # Soft sunlit highlight down front left
    poly(d, [(172, 160), (242, 160), (218, 405), (124, 405)], (78, 210, 116, 110), outline=None)
    # Fluffy white fur hem overlapping upper legs cleanly
    for hx in range(106, 418, 52):
        ellipse(d, hx, 424, 38, 32, (250, 248, 242, 255), width=8)
    # Wide leather belt & shiny gold buckle
    round_rect(d, [118, 294, 394, 352], 16, (54, 36, 28, 255), width=9)
    round_rect(d, [212, 282, 300, 364], 14, (255, 208, 54, 255), width=9)
    round_rect(d, [234, 304, 278, 342], 8, (54, 36, 28, 255), width=6)
    # Scalloped crimson jester collar
    poly(d, [(134, 122), (192, 216), (256, 158), (320, 216), (378, 122), (256, 98)], (228, 48, 56, 255), width=9)
    ellipse(d, 256, 232, 18, 18, (255, 218, 68, 255), width=7)
    atlas.paste(finish_tile(im), (TILE * 1, 0))

    # (2,0) Plush Striped Stocking / Leg Segment (FULL vertical fill y=18..494 so joints overlap seamlessly!)
    im, d = new_tile()
    round_rect(d, [132, 18, 380, 494], 116, (250, 246, 238, 255), width=12)
    for sy in range(72, 460, 74):
        d.rectangle([142, sy, 370, sy + 36], fill=(224, 48, 56, 255))
    # Subtle cylindrical volume highlight on left side
    round_rect(d, [166, 48, 224, 464], 28, (255, 255, 255, 85), outline=None)
    # Re-stroke outer ink outline cleanly over stripes
    round_rect(d, [132, 18, 380, 494], 116, fill=None, outline=INK, width=12)
    atlas.paste(finish_tile(im), (TILE * 2, 0))

    # (3,0) Chunky Curled Elf Boot (generous ankle cuff overlaps leg cleanly)
    im, d = new_tile()
    poly(d, [(126, 96), (296, 96), (308, 268), (434, 256), (470, 190), (454, 356), (120, 386)], (196, 38, 46, 255), width=12)
    ellipse(d, 456, 206, 30, 30, (255, 214, 58, 255), width=8)
    round_rect(d, [106, 76, 316, 152], 32, (250, 246, 240, 255), width=10)
    atlas.paste(finish_tile(im), (TILE * 3, 0))

    # (0,1) Plush Elf Pointy Hat (broad fur brim hugs head cleanly)
    im, d = new_tile()
    poly(d, [(66, 376), (446, 376), (362, 168), (466, 108), (236, 72), (132, 198)], (228, 44, 52, 255), width=11)
    poly(d, [(232, 98), (280, 122), (190, 354), (120, 354)], (250, 102, 98, 120), outline=None)
    round_rect(d, [46, 336, 466, 424], 42, (252, 248, 242, 255), width=10)
    ellipse(d, 456, 118, 38, 38, (255, 218, 62, 255), width=9)
    atlas.paste(finish_tile(im), (0, TILE * 1))

    # (1,1) Cozy Crimson Tunic Variant (matching plush shoulders & skirt)
    im, d = new_tile()
    ellipse(d, 256, 220, 146, 138, (218, 46, 54, 255), width=11)
    poly(d, [(126, 200), (386, 200), (434, 422), (78, 422)], (218, 46, 54, 255), width=11)
    poly(d, [(172, 160), (242, 160), (218, 405), (124, 405)], (248, 106, 102, 110), outline=None)
    for hx in range(106, 418, 52):
        ellipse(d, hx, 424, 38, 32, (250, 248, 242, 255), width=8)
    round_rect(d, [118, 294, 394, 352], 16, (54, 36, 28, 255), width=9)
    round_rect(d, [212, 282, 300, 364], 14, (255, 208, 54, 255), width=9)
    round_rect(d, [234, 304, 278, 342], 8, (54, 36, 28, 255), width=6)
    poly(d, [(134, 122), (192, 216), (256, 158), (320, 216), (378, 122), (256, 98)], (42, 178, 86, 255), width=9)
    ellipse(d, 256, 232, 18, 18, (255, 218, 68, 255), width=7)
    atlas.paste(finish_tile(im), (TILE * 1, TILE * 1))

    # (2,1) Warm Plush Mitten Hand
    im, d = new_tile()
    ellipse(d, 260, 268, 116, 132, (238, 56, 54, 255), width=11)
    ellipse(d, 152, 242, 56, 42, (238, 56, 54, 255), width=10)
    round_rect(d, [156, 352, 362, 434], 32, (252, 248, 242, 255), width=10)
    atlas.paste(finish_tile(im), (TILE * 2, TILE * 1))

    # (3,1) Plush Emerald Knit Coat Sleeve (full vertical overlap y=18..494 for arms!)
    im, d = new_tile()
    round_rect(d, [124, 18, 388, 494], 124, (42, 176, 86, 255), width=12)
    round_rect(d, [158, 48, 222, 464], 30, (98, 220, 132, 110), outline=None)
    round_rect(d, [124, 18, 388, 494], 124, fill=None, outline=INK, width=12)
    atlas.paste(finish_tile(im), (TILE * 3, TILE * 1))

    # (0,2) Plush Crimson Knit Coat Sleeve (for red-tunic elf arms!)
    im, d = new_tile()
    round_rect(d, [124, 18, 388, 494], 124, (220, 48, 56, 255), width=12)
    round_rect(d, [158, 48, 222, 464], 30, (252, 112, 108, 110), outline=None)
    round_rect(d, [124, 18, 388, 494], 124, fill=None, outline=INK, width=12)
    atlas.paste(finish_tile(im), (0, TILE * 2))

    return atlas


# -----------------------------------------------------------------------------
# Atlas 1: Garden Gnomes (tall pointy hats, lush white beards, cozy coats, Tomte)
# Grid 4x4:
#  (0,0) Gnome Full Cozy Beard + Rosy Button Nose
#  (1,0) Tall Red Gnome Hat
#  (2,0) Gnome Coat Torso (Forest/Teal with Brass Buckle)
#  (3,0) Sturdy Gnome Boot
#  (0,1) Tall Emerald Gnome Hat
#  (1,1) Nordic Yule Tomte Grey Wool Hat
#  (2,1) Gnome Warm Coat Limb
#  (3,1) Brass Grappling Hook Launcher
# -----------------------------------------------------------------------------
def build_atlas_gnomes() -> Image.Image:
    atlas = Image.new("RGBA", (TILE * 4, TILE * 4), (0, 0, 0, 0))

    # (0,0) Gnome Beard & Button Nose
    im, d = new_tile()
    poly(d, [(112, 165), (400, 165), (425, 290), (345, 428), (256, 465), (168, 428), (88, 290)], (248, 248, 252, 255), width=10)
    # Beard wave highlights
    d.arc([145, 250, 240, 390], start=20, end=155, fill=(210, 216, 228, 255), width=7)
    d.arc([272, 250, 368, 390], start=25, end=160, fill=(210, 216, 228, 255), width=7)
    # Big warm button nose peeking out under hat
    ellipse(d, 256, 172, 54, 42, (255, 182, 154, 255), width=9)
    ellipse(d, 242, 158, 16, 10, (255, 228, 215, 220), outline=None)
    atlas.paste(finish_tile(im), (0, 0))

    # (1,0) Tall Red Pointy Gnome Hat
    im, d = new_tile()
    poly(d, [(72, 425), (440, 425), (336, 180), (275, 42), (205, 155)], (222, 46, 52, 255), width=11)
    # Soft highlight stripe
    poly(d, [(250, 82), (284, 108), (195, 390), (145, 390)], (246, 98, 92, 150), outline=None)
    round_rect(d, [62, 392, 450, 448], 26, (242, 234, 220, 255), width=9)
    atlas.paste(finish_tile(im), (TILE * 1, 0))

    # (2,0) Gnome Cozy Coat Torso
    im, d = new_tile()
    ellipse(d, 256, 275, 152, 158, (38, 134, 148, 255), width=10)
    round_rect(d, [118, 286, 394, 340], 14, (74, 48, 32, 255), width=8)
    round_rect(d, [216, 276, 296, 348], 12, (255, 206, 62, 255), width=8)
    atlas.paste(finish_tile(im), (TILE * 2, 0))

    # (3,0) Sturdy Gnome Boot
    im, d = new_tile()
    round_rect(d, [130, 155, 390, 360], 68, (88, 52, 34, 255), width=10)
    round_rect(d, [118, 318, 405, 378], 22, (48, 32, 24, 255), width=8)
    atlas.paste(finish_tile(im), (TILE * 3, 0))

    # (0,1) Tall Emerald Gnome Hat
    im, d = new_tile()
    poly(d, [(72, 425), (440, 425), (336, 180), (242, 46), (175, 175)], (42, 168, 92, 255), width=11)
    round_rect(d, [62, 392, 450, 448], 26, (250, 244, 232, 255), width=9)
    atlas.paste(finish_tile(im), (0, TILE * 1))

    # (1,1) Nordic Tomte Grey Wool Hat
    im, d = new_tile()
    poly(d, [(76, 425), (436, 425), (355, 165), (275, 38), (182, 185)], (152, 160, 172, 255), width=11)
    round_rect(d, [64, 388, 448, 446], 24, (226, 68, 62, 255), width=9)
    atlas.paste(finish_tile(im), (TILE * 1, TILE * 1))

    # (2,1) Gnome Wool Sleeve Limb (full vertical overlap y=18..494)
    im, d = new_tile()
    round_rect(d, [126, 18, 386, 494], 122, (42, 144, 158, 255), width=12)
    round_rect(d, [160, 48, 224, 464], 30, (96, 196, 208, 105), outline=None)
    round_rect(d, [126, 18, 386, 494], 122, fill=None, outline=INK, width=12)
    atlas.paste(finish_tile(im), (TILE * 2, TILE * 1))

    # (3,1) Brass Grappling Hook
    im, d = new_tile()
    # Shaft
    round_rect(d, [232, 110, 280, 435], 18, (238, 190, 62, 255), width=9)
    # 3 Curved Prongs
    d.arc([95, 72, 265, 290], start=180, end=355, fill=(255, 214, 78, 255), width=26)
    d.arc([247, 72, 417, 290], start=185, end=360, fill=(255, 214, 78, 255), width=26)
    poly(d, [(102, 182), (76, 132), (138, 154)], (255, 224, 108, 255), width=7)
    poly(d, [(410, 182), (436, 132), (374, 154)], (255, 224, 108, 255), width=7)
    ellipse(d, 256, 435, 34, 34, (255, 212, 74, 255), width=8)
    ellipse(d, 256, 435, 14, 14, (0, 0, 0, 0), outline=INK, width=6)
    atlas.paste(finish_tile(im), (TILE * 3, TILE * 1))

    return atlas


# -----------------------------------------------------------------------------
# Atlas 2: Winter Wildlife (Snowy Owl, Red Cardinal, Squirrel, Curled Fox, Winter Deer)
# -----------------------------------------------------------------------------
def build_atlas_wildlife() -> Image.Image:
    atlas = Image.new("RGBA", (TILE * 4, TILE * 4), (0, 0, 0, 0))

    # (0,0) Snowy Owl Body (perched, speckled white feathers)
    im, d = new_tile()
    ellipse(d, 256, 305, 128, 155, (246, 250, 255, 255), width=10)
    # Soft feather speckles
    for fy in range(230, 410, 38):
        for fx in range(175, 345, 42):
            d.arc([fx - 12, fy - 8, fx + 12, fy + 10], start=20, end=160, fill=(176, 192, 212, 255), width=5)
    # Owl Head
    ellipse(d, 256, 152, 92, 78, (252, 254, 255, 255), width=10)
    # Golden eyes
    for ex in (218, 294):
        ellipse(d, ex, 148, 26, 26, (255, 198, 42, 255), width=7)
        ellipse(d, ex, 148, 12, 12, INK, outline=None)
        ellipse(d, ex - 5, 142, 5, 5, (255, 255, 255, 255), outline=None)
    poly(d, [(240, 168), (272, 168), (256, 196)], (245, 162, 42, 255), width=6)
    atlas.paste(finish_tile(im), (0, 0))

    # (1,0) Snowy Owl Blinking Variant
    im, d = new_tile()
    ellipse(d, 256, 305, 128, 155, (246, 250, 255, 255), width=10)
    ellipse(d, 256, 152, 92, 78, (252, 254, 255, 255), width=10)
    d.arc([192, 134, 244, 164], start=15, end=165, fill=INK, width=8)
    d.arc([268, 134, 320, 164], start=15, end=165, fill=INK, width=8)
    poly(d, [(240, 168), (272, 168), (256, 196)], (245, 162, 42, 255), width=6)
    atlas.paste(finish_tile(im), (TILE * 1, 0))

    # (2,0) Bright Crimson Red Cardinal
    im, d = new_tile()
    # Tail
    poly(d, [(140, 310), (54, 412), (108, 434), (195, 345)], (202, 28, 38, 255), width=9)
    # Plump body
    ellipse(d, 252, 300, 118, 92, (236, 36, 46, 255), width=10)
    # Crest head
    poly(d, [(255, 192), (312, 92), (358, 198)], (236, 36, 46, 255), width=9)
    ellipse(d, 316, 210, 62, 58, (236, 36, 46, 255), width=9)
    # Black face mask & orange beak
    ellipse(d, 348, 216, 28, 24, (28, 24, 28, 255), outline=None)
    ellipse(d, 336, 204, 10, 10, (255, 255, 255, 255), outline=None)
    ellipse(d, 338, 204, 6, 6, INK, outline=None)
    poly(d, [(368, 202), (432, 218), (368, 238)], (255, 146, 36, 255), width=7)
    # Wing
    ellipse(d, 224, 308, 72, 44, (194, 24, 36, 255), width=8)
    atlas.paste(finish_tile(im), (TILE * 2, 0))

    # (3,0) Gutter-Running Winter Squirrel
    im, d = new_tile()
    # Big fluffy S-tail
    ellipse(d, 142, 215, 76, 138, (186, 108, 52, 255), width=10)
    ellipse(d, 152, 205, 42, 96, (222, 152, 92, 255), outline=None)
    # Body & head
    ellipse(d, 272, 315, 96, 78, (194, 114, 56, 255), width=10)
    ellipse(d, 282, 336, 56, 48, (244, 224, 194, 255), outline=None)
    ellipse(d, 354, 228, 62, 54, (194, 114, 56, 255), width=10)
    ellipse(d, 372, 214, 12, 12, INK, outline=None)
    ellipse(d, 369, 210, 4, 4, (255, 255, 255, 255), outline=None)
    # Tiny red scarf
    round_rect(d, [286, 256, 368, 290], 14, (226, 48, 54, 255), width=7)
    atlas.paste(finish_tile(im), (TILE * 3, 0))

    # (0,1) Curled Sleeping Red Fox
    im, d = new_tile()
    # Curled body
    ellipse(d, 256, 315, 168, 112, (234, 98, 36, 255), width=10)
    # Fluffy white-tipped tail wrapped across front
    ellipse(d, 276, 368, 145, 58, (238, 112, 42, 255), width=9)
    ellipse(d, 375, 365, 58, 44, (252, 250, 246, 255), width=8)
    # Fox head resting peacefully
    poly(d, [(135, 190), (165, 118), (208, 185)], (234, 98, 36, 255), width=8)
    poly(d, [(230, 185), (275, 120), (298, 195)], (234, 98, 36, 255), width=8)
    ellipse(d, 218, 242, 86, 66, (238, 108, 40, 255), width=10)
    ellipse(d, 218, 270, 56, 32, (252, 248, 240, 255), outline=None)
    ellipse(d, 218, 278, 16, 12, INK, outline=None)
    # Peaceful closed eyes
    d.arc([168, 224, 206, 248], start=15, end=165, fill=INK, width=7)
    d.arc([230, 224, 268, 248], start=15, end=165, fill=INK, width=7)
    atlas.paste(finish_tile(im), (0, TILE * 1))

    # (1,1) Winter Reindeer / Buck
    im, d = new_tile()
    # Legs
    for lx in (175, 220, 305, 345):
        round_rect(d, [lx - 14, 310, lx + 14, 462], 12, (152, 96, 56, 255), width=8)
    # Body
    ellipse(d, 260, 295, 122, 68, (168, 108, 62, 255), width=10)
    # Neck & head
    poly(d, [(320, 265), (368, 155), (415, 172), (372, 295)], (168, 108, 62, 255), width=9)
    ellipse(d, 396, 168, 54, 38, (176, 116, 68, 255), width=9)
    # Glowing Ruby Nose!
    ellipse(d, 444, 174, 20, 20, (255, 48, 52, 255), width=7)
    ellipse(d, 438, 168, 7, 7, (255, 220, 210, 255), outline=None)
    # Antlers
    d.line([(374, 134), (345, 58), (308, 78)], fill=(224, 198, 158, 255), width=12)
    d.line([(394, 132), (412, 54), (446, 74)], fill=(224, 198, 158, 255), width=12)
    # Eye
    ellipse(d, 395, 158, 9, 9, INK, outline=None)
    atlas.paste(finish_tile(im), (TILE * 1, TILE * 1))

    return atlas


# -----------------------------------------------------------------------------
# Atlas 3: Classic Christmas Icons (Santa, Snowman, Nutcracker, Gingerbread)
# -----------------------------------------------------------------------------
def build_atlas_icons() -> Image.Image:
    atlas = Image.new("RGBA", (TILE * 4, TILE * 4), (0, 0, 0, 0))

    # (0,0) Jolly Santa Claus (upper torso + beard + hat for chimney/roof peeking)
    im, d = new_tile()
    # Red coat shoulders
    ellipse(d, 256, 405, 162, 102, (226, 36, 44, 255), width=10)
    round_rect(d, [224, 320, 288, 490], 14, (250, 248, 246, 255), width=7)
    # Face & fluffy beard
    ellipse(d, 256, 252, 108, 98, (255, 216, 186, 255), width=9)
    ellipse(d, 256, 326, 128, 94, (252, 252, 255, 255), width=10)
    # Mustache
    ellipse(d, 212, 278, 52, 24, (255, 255, 255, 255), width=7)
    ellipse(d, 300, 278, 52, 24, (255, 255, 255, 255), width=7)
    ellipse(d, 256, 258, 24, 18, (255, 148, 142, 255), width=6)
    # Twinkling eyes
    for ex in (216, 296):
        ellipse(d, ex, 224, 14, 16, INK, outline=None)
        ellipse(d, ex - 4, 218, 5, 5, (255, 255, 255, 255), outline=None)
    # Santa hat
    poly(d, [(136, 188), (376, 188), (318, 66), (420, 128), (220, 56)], (228, 36, 44, 255), width=10)
    round_rect(d, [118, 164, 394, 218], 26, (252, 252, 255, 255), width=9)
    ellipse(d, 422, 134, 32, 32, (252, 252, 255, 255), width=8)
    atlas.paste(finish_tile(im), (0, 0))

    # (1,0) Snowman Snowball (reusable for self-stacking snowman!)
    im, d = new_tile()
    ellipse(d, 256, 256, 178, 172, (242, 248, 255, 255), width=11)
    # Soft icy blue underside crescent
    d.arc([94, 96, 418, 416], start=25, end=155, fill=(190, 218, 244, 255), width=26)
    ellipse(d, 206, 192, 42, 26, (255, 255, 255, 220), outline=None)
    atlas.paste(finish_tile(im), (TILE * 1, 0))

    # (2,0) Snowman Head + Top Hat + Carrot Nose
    im, d = new_tile()
    ellipse(d, 256, 305, 128, 122, (244, 250, 255, 255), width=10)
    # Coal eyes & smile
    ellipse(d, 212, 282, 14, 14, INK, outline=None)
    ellipse(d, 300, 282, 14, 14, INK, outline=None)
    for sx, sy in ((208, 342), (232, 356), (256, 362), (280, 356), (304, 342)):
        ellipse(d, sx, sy, 9, 9, INK, outline=None)
    # Carrot nose
    poly(d, [(252, 294), (376, 316), (252, 330)], (255, 132, 28, 255), width=8)
    # Classic Top Hat with red band
    round_rect(d, [164, 58, 348, 204], 16, (38, 42, 52, 255), width=10)
    d.rectangle([168, 166, 344, 198], fill=(226, 44, 48, 255))
    round_rect(d, [104, 188, 408, 226], 18, (38, 42, 52, 255), width=10)
    atlas.paste(finish_tile(im), (TILE * 2, 0))

    # (3,0) Storybook Nutcracker Soldier
    im, d = new_tile()
    # Tall shako hat
    round_rect(d, [172, 32, 340, 148], 16, (36, 42, 58, 255), width=9)
    ellipse(d, 256, 78, 22, 22, (255, 212, 62, 255), width=6)
    # Face & white beard
    round_rect(d, [186, 148, 326, 254], 24, (255, 216, 184, 255), width=9)
    poly(d, [(196, 228), (316, 228), (286, 292), (226, 292)], (250, 250, 255, 255), width=7)
    ellipse(d, 224, 188, 11, 11, INK, outline=None)
    ellipse(d, 288, 188, 11, 11, INK, outline=None)
    # Crimson gold-braided jacket
    round_rect(d, [156, 260, 356, 412], 24, (224, 38, 44, 255), width=10)
    for by in (294, 334, 374):
        d.line([(186, by), (326, by)], fill=(255, 212, 64, 255), width=12)
    # Boots
    round_rect(d, [176, 408, 242, 482], 14, (36, 40, 48, 255), width=8)
    round_rect(d, [270, 408, 336, 482], 14, (36, 40, 48, 255), width=8)
    atlas.paste(finish_tile(im), (TILE * 3, 0))

    # (0,1) Iced Gingerbread Climber
    im, d = new_tile()
    ginger = (196, 118, 52, 255)
    # Limbs
    round_rect(d, [88, 224, 424, 292], 32, ginger, width=10)
    round_rect(d, [166, 330, 242, 476], 34, ginger, width=10)
    round_rect(d, [270, 330, 346, 476], 34, ginger, width=10)
    # Torso & head
    round_rect(d, [168, 212, 344, 376], 42, ginger, width=10)
    ellipse(d, 256, 138, 86, 82, ginger, width=10)
    # White icing details & gumdrop buttons
    ellipse(d, 224, 124, 13, 13, (252, 252, 255, 255), width=4)
    ellipse(d, 288, 124, 13, 13, (252, 252, 255, 255), width=4)
    d.arc([210, 134, 302, 194], start=20, end=160, fill=(252, 252, 255, 255), width=9)
    ellipse(d, 256, 266, 18, 18, (238, 48, 56, 255), width=5)
    ellipse(d, 256, 322, 18, 18, (46, 194, 88, 255), width=5)
    atlas.paste(finish_tile(im), (0, TILE * 1))

    return atlas


# -----------------------------------------------------------------------------
# Atlas 4: Holiday Props (Ornaments, Presents, Star Topper, Wreath, Lantern,
#          Menorah, Dreidel, Candy Cane, Paper Sky Lantern)
# -----------------------------------------------------------------------------
def build_atlas_props() -> Image.Image:
    atlas = Image.new("RGBA", (TILE * 4, TILE * 4), (0, 0, 0, 0))

    # (0,0) Glossy Crimson Ornament
    for idx, col in enumerate([
        (238, 42, 54, 255),   # (0,0) Ruby Red
        (255, 198, 42, 255),  # (1,0) Warm Gold
        (46, 168, 238, 255),  # (2,0) Ice Blue
        (56, 198, 96, 255),   # (3,0) Emerald
    ]):
        im, d = new_tile()
        round_rect(d, [212, 68, 300, 124], 12, (242, 206, 78, 255), width=8)
        d.arc([226, 26, 286, 86], start=180, end=360, fill=(242, 206, 78, 255), width=10)
        ellipse(d, 256, 288, 152, 152, col, width=10)
        # Decorative gold band
        d.arc([106, 238, 406, 338], start=12, end=168, fill=(255, 224, 108, 230), width=16)
        # Specular shine
        ellipse(d, 196, 220, 44, 28, (255, 255, 255, 215), outline=None)
        atlas.paste(finish_tile(im), (TILE * idx, 0))

    # (0,1) Wrapped Present Box (Red + Gold Ribbon) & (1,1) Emerald + Red Ribbon
    for idx, (box_c, rib_c) in enumerate([
        ((228, 44, 54, 255), (255, 212, 62, 255)),
        ((46, 174, 92, 255), (238, 52, 58, 255)),
    ]):
        im, d = new_tile()
        round_rect(d, [96, 168, 416, 446], 22, box_c, width=10)
        round_rect(d, [80, 140, 432, 204], 18, box_c, width=10)
        d.rectangle([226, 144, 286, 442], fill=rib_c)
        d.rectangle([100, 276, 412, 330], fill=rib_c)
        # Fluffy bow loops
        ellipse(d, 206, 108, 56, 36, rib_c, width=8)
        ellipse(d, 306, 108, 56, 36, rib_c, width=8)
        ellipse(d, 256, 124, 26, 26, rib_c, width=7)
        atlas.paste(finish_tile(im), (TILE * idx, TILE * 1))

    # (2,1) Glowing Golden 5-Point Star Topper
    im, d = new_tile()
    star_pts: List[Tuple[float, float]] = []
    for i in range(10):
        ang = -math.pi / 2 + i * math.pi / 5
        rad = 205.0 if i % 2 == 0 else 86.0
        star_pts.append((256.0 + rad * math.cos(ang), 266.0 + rad * math.sin(ang)))
    poly(d, star_pts, (255, 216, 56, 255), width=10)
    inner_pts = [(256.0 + (px - 256.0) * 0.55, 266.0 + (py - 266.0) * 0.55) for px, py in star_pts]
    poly(d, inner_pts, (255, 248, 176, 255), outline=None)
    atlas.paste(finish_tile(im), (TILE * 2, TILE * 1))

    # (3,1) Pine Wreath with Red Velvet Bow
    im, d = new_tile()
    ellipse(d, 256, 256, 186, 186, (38, 144, 68, 255), width=10)
    ellipse(d, 256, 256, 98, 98, (0, 0, 0, 0), outline=INK, width=9)
    # Holly berries around ring
    for i in range(12):
        ang = i * (2 * math.pi / 12)
        bx = 256 + 142 * math.cos(ang)
        by = 256 + 142 * math.sin(ang)
        ellipse(d, bx, by, 13, 13, (238, 42, 48, 255), width=4)
    # Crimson bow at top
    ellipse(d, 206, 102, 54, 34, (232, 38, 46, 255), width=8)
    ellipse(d, 306, 102, 54, 34, (232, 38, 46, 255), width=8)
    ellipse(d, 256, 112, 26, 24, (242, 62, 68, 255), width=7)
    atlas.paste(finish_tile(im), (TILE * 3, TILE * 1))

    # (0,2) Glowing Brass Menorah (Hanukkah)
    im, d = new_tile()
    gold = (252, 208, 66, 255)
    # Base & center stem
    round_rect(d, [168, 412, 344, 456], 16, gold, width=8)
    round_rect(d, [238, 165, 274, 420], 10, gold, width=8)
    # 4 concentric U-branches (8 candles + center shamash = 9!)
    for r in (62, 104, 146, 188):
        d.arc([256 - r, 215 - r * 0.35, 256 + r, 215 + r * 1.45], start=0, end=180, fill=gold, width=14)
        for sx in (256 - r, 256 + r):
            round_rect(d, [sx - 10, 152, sx + 10, 218], 6, (236, 244, 255, 255), width=5)
            # Flickering warm flame
            poly(d, [(sx, 102), (sx + 13, 138), (sx, 154), (sx - 13, 138)], (255, 198, 48, 255), width=4)
    # Center Shamash slightly higher
    round_rect(d, [244, 118, 268, 178], 6, (236, 244, 255, 255), width=5)
    poly(d, [(256, 62), (272, 102), (256, 120), (240, 102)], (255, 224, 88, 255), width=4)
    atlas.paste(finish_tile(im), (0, TILE * 2))

    # (1,2) Spinning Golden/Sapphire Dreidel
    im, d = new_tile()
    round_rect(d, [234, 68, 278, 178], 14, (255, 212, 68, 255), width=8)
    round_rect(d, [142, 166, 370, 344], 24, (44, 128, 232, 255), width=10)
    poly(d, [(148, 340), (364, 340), (256, 456)], (255, 212, 68, 255), width=10)
    # Gold diamond emblem
    poly(d, [(256, 196), (312, 254), (256, 312), (200, 254)], (255, 224, 92, 255), width=7)
    atlas.paste(finish_tile(im), (TILE * 1, TILE * 2))

    # (2,2) Hanging Warm Brass & Glass Lantern
    im, d = new_tile()
    poly(d, [(146, 152), (366, 152), (256, 78)], (196, 146, 52, 255), width=9)
    round_rect(d, [162, 152, 350, 386], 20, (255, 226, 122, 255), width=10)
    ellipse(d, 256, 268, 54, 72, (255, 250, 212, 255), outline=None)
    round_rect(d, [144, 378, 368, 424], 16, (196, 146, 52, 255), width=9)
    atlas.paste(finish_tile(im), (TILE * 2, TILE * 2))

    # (3,2) Glowing New Year Paper Sky Lantern
    im, d = new_tile()
    poly(d, [(168, 86), (344, 86), (398, 245), (342, 412), (170, 412), (114, 245)], (248, 92, 46, 255), width=10)
    ellipse(d, 256, 310, 76, 86, (255, 222, 108, 230), outline=None)
    round_rect(d, [172, 404, 340, 434], 12, (242, 186, 58, 255), width=7)
    atlas.paste(finish_tile(im), (TILE * 3, TILE * 2))

    # (0,3) Peppermint Candy Cane
    im, d = new_tile()
    d.arc([168, 66, 356, 252], start=180, end=360, fill=(252, 248, 244, 255), width=54)
    round_rect(d, [168, 154, 222, 452], 24, (252, 248, 244, 255), width=9)
    for cy in range(175, 440, 62):
        d.line([(170, cy), (220, cy + 28)], fill=(232, 38, 48, 255), width=22)
    atlas.paste(finish_tile(im), (0, TILE * 3))

    return atlas


def main() -> None:
    out_dir = Path(__file__).resolve().parent.parent / "lightmap_vis" / "assets"
    out_dir.mkdir(parents=True, exist_ok=True)
    builders = {
        "atlas_elves.png": build_atlas_elves,
        "atlas_gnomes.png": build_atlas_gnomes,
        "atlas_wildlife.png": build_atlas_wildlife,
        "atlas_icons.png": build_atlas_icons,
        "atlas_props.png": build_atlas_props,
    }
    for fname, fn in builders.items():
        img = fn()
        img.save(out_dir / fname, format="PNG", optimize=True)
        print(f"[AtlasGen] Wrote {out_dir / fname} ({img.width}x{img.height} RGBA8)")


if __name__ == "__main__":
    main()
