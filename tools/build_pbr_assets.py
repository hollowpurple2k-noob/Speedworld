#!/usr/bin/env python3
"""Build compact native PBR atlases from the original SPEEDWORLD v12 textures.

Atlas layout matches native material IDs:
0 asphalt, 1 grass, 2 timber, 3 foliage, 4 original v12 paint, 5 glass,
6 concrete, 7 rock, 8 brick, 9 roof, 10 dirt/gravel, 11 metallic trim, 12 CC0 modern-car PBR.
The generated RGBA files are raw pixels to keep the Android runtime decoder tiny.
"""
from __future__ import annotations
import base64, json, re
from io import BytesIO
from pathlib import Path
from PIL import Image, ImageEnhance, ImageFilter, ImageOps

ROOT = Path(__file__).resolve().parents[1]
HTML = ROOT / "index.html"
OUT = ROOT / "AndroidTest/app/src/main/assets/materials"
TILE = 128
COLS, ROWS = 4, 4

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
    # The generated 4x2 surface sheet supplies the environment materials.
    sheet_bytes = base64.b64decode((ROOT / "tools/generated_surface_atlas.jpg.b64").read_text().strip())
    sheet = Image.open(BytesIO(sheet_bytes)).convert("RGB")
    sw, sh = sheet.size
    if sw % 4 or sh % 2:
        raise RuntimeError(f"Generated surface sheet must be 4x2, got {sw}x{sh}")
    generated = []
    for row in range(2):
        for col in range(4):
            tile = sheet.crop((col*sw//4,row*sh//2,(col+1)*sw//4,(row+1)*sh//2))
            generated.append(ImageOps.fit(tile,(TILE,TILE),method=Image.Resampling.LANCZOS))
    # Material IDs must match the C++ world mesh. Vehicle colour palette is
    # retained from v12; glass is a physically tinted, low-roughness surface.
    car_path=ROOT/"tools/cc0_car_basecolor.png"
    modern_car = Image.open(car_path).convert("RGB") if car_path.exists() else source["car"]
    modern_car = ImageOps.fit(modern_car,(TILE,TILE),method=Image.Resampling.LANCZOS)
    original_car = ImageOps.fit(source["car"],(TILE,TILE),method=Image.Resampling.LANCZOS)
    glass = Image.new("RGB",(TILE,TILE))
    gp = glass.load()
    for y in range(TILE):
        for x in range(TILE):
            streak = max(0.0,1.0-abs((x+y*0.42)-72.0)/15.0)
            gp[x,y] = (int(23+streak*28),int(43+streak*49),int(58+streak*65))
    foliage = Image.blend(generated[2],Image.new("RGB",(TILE,TILE),(43,78,34)),0.36)
    rock = Image.blend(generated[3],Image.new("RGB",(TILE,TILE),(105,103,95)),0.18)
    bases = [
        generated[0], generated[2], generated[7], foliage,
        original_car, glass, generated[4], rock
    ]
    metal = Image.blend(generated[4],Image.new("RGB",(TILE,TILE),(150,160,172)),0.48)
    bases.extend([generated[5], generated[6], generated[1], metal, modern_car])
    specs = [
        (0.92,0.00,2.0), (0.96,0.00,3.2), (0.78,0.00,2.3),
        (0.94,0.00,2.6), (0.22,0.72,0.0), (0.10,0.04,0.0),
        (0.82,0.02,1.7), (0.88,0.00,2.4), (0.86,0.00,2.6),
        (0.72,0.00,1.8), (0.96,0.00,3.0), (0.28,0.82,0.9),
        (0.22,0.72,0.0)
    ]
    normals, orms, heights = [], [], []
    for i,(rough,metal,strength) in enumerate(specs):
        base = bases[i].convert("RGB")
        if i in (4,5):
            height = Image.new("L",(TILE,TILE),128)
        else:
            height = make_height(base,i)
        normals.append(make_normal(height,strength) if strength>0 else
                       Image.new("RGBA",(TILE,TILE),(128,128,255,255)))
        orms.append(make_orm(height,rough,metal))
        heights.append(height.convert("RGBA"))
    # Preserve the CC0 model's artist-authored tangent normal and glTF
    # metallic-roughness channels instead of deriving them from its albedo.
    normal_path=ROOT/"tools/cc0_car_normal.png"
    if normal_path.exists():
        normals[12]=ImageOps.fit(Image.open(normal_path).convert("RGBA"),(TILE,TILE),method=Image.Resampling.LANCZOS)
    mr_path=ROOT/"tools/cc0_car_metalrough.png"
    if mr_path.exists():
        mr=ImageOps.fit(Image.open(mr_path).convert("RGB"),(TILE,TILE),method=Image.Resampling.LANCZOS)
        channels=mr.split()
        ao=Image.new("L",(TILE,TILE),255)
        alpha=Image.new("L",(TILE,TILE),255)
        orms[12]=Image.merge("RGBA",(ao,channels[1],channels[2],alpha))
    OUT.mkdir(parents=True, exist_ok=True)
    write_raw(atlas([im.convert("RGBA") for im in bases]), "albedo.png")
    write_raw(atlas(normals), "normal.png")
    write_raw(atlas(orms), "orm.png")
    write_raw(atlas(heights), "height.png")
    print("Generated native PBR atlas set: 13 materials, 512x512 RGBA.")

if __name__ == "__main__":
    main()
