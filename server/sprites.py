"""Cheap Gemini Flash-Lite 1-bit 64x64 sprite generator for AI-invented Mossglen buildings."""

from __future__ import annotations

import asyncio
import base64
import io
import os
from typing import Literal, Optional

from google import genai
from google.genai import types
from PIL import Image, ImageDraw
from pydantic import BaseModel, Field

SPRITE_W = 64
SPRITE_H = 64
SPRITE_BYTES = (SPRITE_W * SPRITE_H) // 8  # 512 bytes

# 4x4 Bayer ordered dithering matrix (0..15) matching Mossglen's e-paper renderer
BAYER4 = (
    (0, 8, 2, 10),
    (12, 4, 14, 6),
    (3, 11, 1, 9),
    (15, 7, 13, 5),
)

# 4 scenic open hillside terrace slots on the 400x300 CrowPanel diorama
CUSTOM_SLOTS = [
    (44, 178),
    (122, 144),
    (276, 136),
    (354, 174),
]


class ShapePrimitive(BaseModel):
    kind: Literal["rect", "circle", "line", "triangle"]
    x1: int = Field(..., ge=0, le=63)
    y1: int = Field(..., ge=0, le=63)
    x2: int = Field(..., ge=0, le=63)
    y2: int = Field(..., ge=0, le=63)
    x3: Optional[int] = Field(None, ge=0, le=63, description="Only used for triangle")
    y3: Optional[int] = Field(None, ge=0, le=63, description="Only used for triangle")
    fill: Literal["none", "black", "white", "dither"] = "none"
    stroke: Literal["none", "black", "white"] = "black"


class SpriteBlueprint(BaseModel):
    shapes: list[ShapePrimitive] = Field(
        ...,
        min_length=6,
        max_length=28,
        description="6 to 28 clean geometric primitives forming a charming 1-bit pixel building on a 64x64 canvas (ground line at y=58).",
    )


def _rasterize_blueprint(bp: SpriteBlueprint) -> tuple[bytes, bytes]:
    """Rasterize a SpriteBlueprint to (512-byte 1-bit MSB bitmap, PNG preview bytes)."""
    # Draw on 8-bit grayscale canvas: 255=white, 128=dither, 0=black
    img = Image.new("L", (SPRITE_W, SPRITE_H), 255)
    draw = ImageDraw.Draw(img)

    fill_map = {"none": None, "black": 0, "white": 255, "dither": 128}
    stroke_map = {"none": None, "black": 0, "white": 255}

    for s in bp.shapes:
        f_col = fill_map[s.fill]
        s_col = stroke_map[s.stroke]
        if s.kind == "rect":
            x0, x1 = sorted((s.x1, s.x2))
            y0, y1 = sorted((s.y1, s.y2))
            draw.rectangle([x0, y0, x1, y1], fill=f_col, outline=s_col)
        elif s.kind == "circle":
            x0, x1 = sorted((s.x1, s.x2))
            y0, y1 = sorted((s.y1, s.y2))
            draw.ellipse([x0, y0, x1, y1], fill=f_col, outline=s_col)
        elif s.kind == "line":
            draw.line([s.x1, s.y1, s.x2, s.y2], fill=(s_col if s_col is not None else 0), width=1)
        elif s.kind == "triangle":
            x3 = s.x3 if s.x3 is not None else s.x1
            y3 = s.y3 if s.y3 is not None else s.y2
            draw.polygon([(s.x1, s.y1), (s.x2, s.y2), (x3, y3)], fill=f_col, outline=s_col)

    # Convert to 1-bit MSB-first packed bitmap (1 = black pixel, 0 = white pixel for Adafruit drawBitmap)
    px = img.load()
    packed = bytearray(SPRITE_BYTES)
    preview = Image.new("1", (SPRITE_W, SPRITE_H), 1)  # 1=white, 0=black
    p_px = preview.load()

    for y in range(SPRITE_H):
        for x in range(SPRITE_W):
            val = px[x, y]
            if val < 64:
                is_black = True
            elif val > 192:
                is_black = False
            else:
                # 50% ordered Bayer dithering for cozy woodcut shading
                is_black = BAYER4[y & 3][x & 3] < 8
            if is_black:
                packed[(y * SPRITE_W + x) // 8] |= 0x80 >> (x & 7)
                p_px[x, y] = 0

    buf = io.BytesIO()
    preview.resize((SPRITE_W * 3, SPRITE_H * 3), Image.NEAREST).save(buf, format="PNG")
    return bytes(packed), buf.getvalue()


async def generate_building_sprite(name: str, pitch: str, buff: str) -> dict:
    """Use the cheap Gemini Flash-Lite model to design a 64x64 1-bit building sprite."""
    api_key = os.environ.get("GEMINI_API_KEY") or os.environ.get("GOOGLE_API_KEY")
    if not api_key:
        raise RuntimeError("GEMINI_API_KEY is not set in server/.env")

    model = os.environ.get("GEMINI_MODEL", "gemini-2.5-flash-lite")
    client = genai.Client(api_key=api_key)

    prompt = f"""Design a charming Playdate-style 1-bit black-and-white pixel-art architectural icon on a 64x64 canvas (x: 0..63, y: 0..63) for a cozy solarpunk desk village building:
- Name: {name}
- Description: {pitch}
- Perk: {buff}

Drawing rules:
- Ground baseline is y=58; keep the building centered horizontally around x=32 (roughly x=8..56, y=8..58).
- Start with larger structural shapes (walls, roof, dome, tower, arch) using fill="white" or fill="dither" with stroke="black".
- Add charming details (windows, door, hanging chimes, lantern circles, weathervane lines, vines, steam lines) using stroke="black" or fill="black".
- Use 10 to 22 clean shapes so the silhouette is unmistakable on a 400x300 e-paper screen.
"""

    def _call() -> SpriteBlueprint:
        resp = client.models.generate_content(
            model=model,
            contents=prompt,
            config=types.GenerateContentConfig(
                response_mime_type="application/json",
                response_schema=SpriteBlueprint,
                temperature=0.6,
            ),
        )
        return SpriteBlueprint.model_validate_json(resp.text)

    bp = await asyncio.to_thread(_call)
    raw_512, png_bytes = _rasterize_blueprint(bp)
    return {
        "model": model,
        "shape_count": len(bp.shapes),
        "bitmap_b64": base64.b64encode(raw_512).decode("ascii"),
        "png_b64": base64.b64encode(png_bytes).decode("ascii"),
    }
