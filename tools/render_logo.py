#!/usr/bin/env python3
"""Rasterize assets/icons/khiyar.svg into crisp RGBA PNG and multi-size Windows ICO."""

import os
import re
import sys
import xml.etree.ElementTree as ET
from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SVG_PATH = os.path.join(ROOT, "assets", "icons", "khiyar.svg")
PNG_PATH = os.path.join(ROOT, "assets", "icons", "khiyar.png")
ICO_PATH = os.path.join(ROOT, "assets", "icons", "khiyar.ico")

TOKEN_RE = re.compile(r"[MmLlHhVvCcSsZz]|[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?")


def parse_color(hex_str):
    s = hex_str.strip().lstrip("#")
    if len(s) == 3:
        s = "".join(ch * 2 for ch in s)
    return (int(s[0:2], 16), int(s[2:4], 16), int(s[4:6], 16), 255)


def sample_cubic(p0, p1, p2, p3, steps=48):
    pts = []
    for i in range(1, steps + 1):
        t = i / steps
        u = 1.0 - t
        x = (u ** 3) * p0[0] + 3 * (u ** 2) * t * p1[0] + 3 * u * (t ** 2) * p2[0] + (t ** 3) * p3[0]
        y = (u ** 3) * p0[1] + 3 * (u ** 2) * t * p1[1] + 3 * u * (t ** 2) * p2[1] + (t ** 3) * p3[1]
        pts.append((x, y))
    return pts


def parse_svg_path(d, scale):
    tokens = TOKEN_RE.findall(d)
    idx = 0
    cmd = None
    cx = cy = 0.0
    sx = sy = 0.0
    last_cp = None
    subpaths = []
    cur = []

    def next_f():
        nonlocal idx
        val = float(tokens[idx])
        idx += 1
        return val

    while idx < len(tokens):
        t = tokens[idx]
        if re.match(r"^[A-Za-z]$", t):
            cmd = t
            idx += 1
        if cmd in ("M", "m"):
            x, y = next_f(), next_f()
            if cmd == "m":
                x += cx
                y += cy
            if cur:
                subpaths.append(cur)
            cur = [(x * scale, y * scale)]
            cx, cy = x, y
            sx, sy = x, y
            last_cp = None
            cmd = "L" if cmd == "M" else "l"
        elif cmd in ("L", "l"):
            x, y = next_f(), next_f()
            if cmd == "l":
                x += cx
                y += cy
            cur.append((x * scale, y * scale))
            cx, cy = x, y
            last_cp = None
        elif cmd in ("H", "h"):
            x = next_f()
            if cmd == "h":
                x += cx
            cur.append((x * scale, cy * scale))
            cx = x
            last_cp = None
        elif cmd in ("V", "v"):
            y = next_f()
            if cmd == "v":
                y += cy
            cur.append((cx * scale, y * scale))
            cy = y
            last_cp = None
        elif cmd in ("C", "c"):
            x1, y1, x2, y2, x, y = next_f(), next_f(), next_f(), next_f(), next_f(), next_f()
            if cmd == "c":
                x1 += cx; y1 += cy
                x2 += cx; y2 += cy
                x += cx; y += cy
            pts = sample_cubic((cx * scale, cy * scale), (x1 * scale, y1 * scale),
                               (x2 * scale, y2 * scale), (x * scale, y * scale))
            cur.extend(pts)
            last_cp = (x2, y2)
            cx, cy = x, y
        elif cmd in ("S", "s"):
            x2, y2, x, y = next_f(), next_f(), next_f(), next_f()
            if cmd == "s":
                x2 += cx; y2 += cy
                x += cx; y += cy
            if last_cp is not None:
                x1 = 2 * cx - last_cp[0]
                y1 = 2 * cy - last_cp[1]
            else:
                x1, y1 = cx, cy
            pts = sample_cubic((cx * scale, cy * scale), (x1 * scale, y1 * scale),
                               (x2 * scale, y2 * scale), (x * scale, y * scale))
            cur.extend(pts)
            last_cp = (x2, y2)
            cx, cy = x, y
        elif cmd in ("Z", "z"):
            if cur:
                subpaths.append(cur)
                cur = []
            cx, cy = sx, sy
            last_cp = None
            cmd = None
        else:
            raise ValueError(f"Unsupported SVG command: {cmd}")
    if cur:
        subpaths.append(cur)
    return subpaths


def main():
    tree = ET.parse(SVG_PATH)
    root = tree.getroot()
    vb = [float(v) for v in root.attrib.get("viewBox", "0 0 460 460").split()]
    vb_w, vb_h = vb[2], vb[3]

    # Parse simple CSS classes from <style>
    class_fills = {}
    for el in root.iter():
        if el.tag.endswith("style") and el.text:
            for m in re.finditer(r"\.([A-Za-z0-9_-]+)\s*\{[^}]*fill\s*:\s*([^;\s}]+)", el.text):
                class_fills[m.group(1)] = parse_color(m.group(2))

    # Render at 2048x2048 (8x supersampling for 256x256)
    hi = 2048
    scale = hi / max(vb_w, vb_h)
    img = Image.new("RGBA", (hi, hi), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)

    for el in root.iter():
        if not el.tag.endswith("path"):
            continue
        cls = el.attrib.get("class", "").strip()
        fill = class_fills.get(cls)
        if not fill and "fill" in el.attrib:
            fill = parse_color(el.attrib["fill"])
        if not fill:
            continue
        for poly in parse_svg_path(el.attrib["d"], scale):
            if len(poly) >= 3:
                draw.polygon(poly, fill=fill)

    png256 = img.resize((256, 256), Image.Resampling.LANCZOS)
    png256.save(PNG_PATH, "PNG")

    ico_sizes = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]
    img.save(ICO_PATH, format="ICO", sizes=ico_sizes)
    print(f"Wrote {PNG_PATH} and {ICO_PATH}")


if __name__ == "__main__":
    sys.exit(main())
