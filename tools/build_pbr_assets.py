#!/usr/bin/env python3
"""Build compact native PBR atlases from the original SPEEDWORLD v12 textures.

Atlas layout matches native material IDs:
0 asphalt, 1 grass/soil, 2 timber, 3 foliage, 4 automotive paint,
5 tinted glass, 6 concrete/metal, 7 brick/rock.
The generated RGBA files are raw pixels to keep the Android runtime decoder tiny.
"""
from __future__ import annotations
import base64, json, re, struct, zlib
from io import BytesIO
from pathlib import Path
from PIL import Image, ImageEnhance, ImageFilter, ImageOps

ROOT = Path(__file__).resolve().parents[1]
HTML = ROOT / "index.html"
OUT = ROOT / "AndroidTest/app/src/main/assets/materials"
TILE = 128
COLS, ROWS = 4, 2

def load_assets():
    text = HTML.read_text(encoding="utf-8")
    match = re.search(r"const\s+ASSETS\s*=\s*(\{.*?\});\s*</script>", text, re.DOTALL)
    if not match:
        raise RuntimeError("Could not find embedded ASSETS in index.html")
    return json.loads(match.group(1))

def decode_texture(uri: str) -> Image.Image:
    return Image.open(BytesIO(base64.b64decode(uri.split(",", 1)[1]))).convert("RGB")

def tile_for(tex, name):
    im = tex[name].copy()
    if name == "ground":
        im = ImageEnhance.Color(im).enhance(1.18)
        im = ImageEnhance.Brightness(im).enhance(0.88)
    if name == "wood":
        im = ImageEnhance.Color(im).enhance(0.76)
    if name == "roof":
        im = ImageEnhance.Color(im).enhance(0.55)
        im = ImageEnhance.Brightness(im).enhance(0.60)
    im = ImageOps.fit(im, (TILE, TILE), method=Image.Resampling.LANCZOS)
    return im

def make_height(im, seed):
    lum = im.convert("L")
    # Preserve the original material relief and add restrained multi-scale grain.
    fine = lum.filter(ImageFilter.FIND_EDGES).filter(ImageFilter.GaussianBlur(0.45))
    broad = lum.filter(ImageFilter.GaussianBlur(5.0))
    px, fp, bp = lum.load(), fine.load(), broad.load()
    out = Image.new("L", lum.size)
    op = out.load()
    for y in range(TILE):
        for x in range(TILE):
            v = int(px[x,y] * 0.76 + fp[x,y] * 0.42 - bp[x,y] * 0.18)
            # Stable sub-pixel-like grain, not random per build.
            n = ((x*73856093 ^ y*19349663 ^ seed*83492791) & 255) - 127
            op[x,y] = max(0, min(255, v + int(n*0.055)))
    return out

def make_normal(height, strength=2.8):
    p = height.load()
    out = Image.new("RGBA", height.size)
    q = out.load()
    for y in range(TILE):
        ym, yp = (y-1) % TILE, (y+1) % TILE
        for x in range(TILE):
            xm, xp = (x-1) % TILE, (x+1) % TILE
            dx = (p[xp,y]-p[xm,y]) / 255.0 * strength
            dy = (p[x,yp]-p[x,ym]) / 255.0 * strength
            nx, ny, nz = -dx, -dy, 1.0
            length = (nx*nx+ny*ny+nz*nz) ** 0.5
            q[x,y] = (int((nx/length*0.5+0.5)*255),
                      int((ny/length*0.5+0.5)*255),
                      int((nz/length*0.5+0.5)*255), 255)
    return out

def make_orm(height, roughness, metallic):
    h = height.load()
    out = Image.new("RGBA", height.size)
    q = out.load()
    for y in range(TILE):
        for x in range(TILE):
            local = h[x,y] / 255.0
            # R=AO, G=roughness, B=metalness.
            ao = max(0.68, min(1.0, 0.91 + (local-0.5)*0.16))
            r = max(0.04, min(1.0, roughness + (local-0.5)*0.08))
            q[x,y] = (int(ao*255), int(r*255), int(metallic*255), 255)
    return out

def atlas(images):
    out = Image.new("RGBA", (COLS*TILE, ROWS*TILE))
    for i, im in enumerate(images):
        if im.mode != "RGBA": im = im.convert("RGBA")
        out.paste(im, ((i%COLS)*TILE, (i//COLS)*TILE))
    return out

def write_raw(image, filename):
    image.save(OUT / filename, format="PNG", optimize=True)
    (OUT / (filename + ".rgba")).write_bytes(image.tobytes())

def main():
    assets = load_assets()
    source = {k: decode_texture(v) for k,v in assets["tex"].items()}
    # Material IDs used by the native world mesh.
    specs = [
        ("pave", 0.92, 0.00, 2.0),
        ("ground", 0.96, 0.00, 3.2),
        ("wood", 0.78, 0.00, 2.3),
        ("ground", 0.94, 0.00, 2.6),
        ("car", 0.24, 0.52, 0.75),
        ("roof", 0.12, 0.04, 0.35),
        ("floor", 0.82, 0.02, 1.7),
        ("brick", 0.88, 0.00, 2.4),
    ]
    bases, normals, orms, heights = [], [], [], []
    for i,(name,rough,metal,strength) in enumerate(specs):
        base = tile_for(source, name)
        if i == 1:
            base = Image.blend(base, Image.new("RGB", base.size, (64,91,48)), 0.24)
        elif i == 3:
            base = Image.blend(base, Image.new("RGB", base.size, (39,91,42)), 0.42)
        elif i == 5:
            base = Image.blend(base, Image.new("RGB", base.size, (48,91,112)), 0.52)
        elif i == 7:
            base = Image.blend(base, Image.new("RGB", base.size, (104,91,75)), 0.28)
        height = make_height(base, i)
        bases.append(base.convert("RGBA"))
        heights.append(height.convert("RGBA"))
        normals.append(make_normal(height, strength))
        orms.append(make_orm(height, rough, metal))
    OUT.mkdir(parents=True, exist_ok=True)
    write_raw(atlas(bases), "albedo.png")
    write_raw(atlas(normals), "normal.png")
    write_raw(atlas(orms), "orm.png")
    write_raw(atlas(heights), "height.png")
    print("Generated native PBR material atlases (512x256 RGBA): albedo, normal, ORM, height")

if __name__ == "__main__":
    main()
