#!/usr/bin/env python3
"""Extract the original SPEEDWORLD v12 packed vehicle meshes for the native Android build.

The source game's geometry is embedded in index.html as ASSETS.cars. This script
converts the packed indexed meshes to a compact, little-endian native mesh format
that the C++ Android app loads through AAssetManager.
"""
from __future__ import annotations

import base64
import json
import re
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HTML = ROOT / "index.html"
OUT = ROOT / "AndroidTest" / "app" / "src" / "main" / "assets" / "models"
VERTEX = struct.Struct("<14f")


def unpack_mesh(mesh: dict, material_map: dict[int, int]) -> list[bytes]:
    raw = base64.b64decode(mesh["b"])
    nv, ni = int(mesh["nv"]), int(mesh["ni"])
    offset = 0

    pos_offset = offset
    offset += nv * 3 * 2
    uv_offset = offset
    offset += nv * 2 * 2
    normal_offset = offset
    offset += nv * 3
    if offset & 1:
        offset += 1
    index_offset = offset

    if len(raw) < index_offset + ni * 2:
        raise ValueError("packed mesh data is truncated")

    groups = mesh.get("g") or [[0, ni, 0]]
    group_index = 0
    vertices: list[bytes] = []

    for p in range(ni):
        while group_index + 1 < len(groups) and p >= groups[group_index][0] + groups[group_index][1]:
            group_index += 1
        group_id = int(groups[group_index][2])
        material = float(material_map.get(group_id, 6))

        index = struct.unpack_from("<H", raw, index_offset + p * 2)[0]
        px, py, pz = struct.unpack_from("<hhh", raw, pos_offset + index * 6)
        u, v = struct.unpack_from("<hh", raw, uv_offset + index * 4)
        nx, ny, nz = struct.unpack_from("<bbb", raw, normal_offset + index * 3)

        k = float(mesh["k"])
        vertices.append(VERTEX.pack(
            px * k, py * k, pz * k,
            nx / 127.0, ny / 127.0, nz / 127.0,
            u / 4096.0, v / 4096.0,
            material,
            1.0, 1.0, 1.0, 1.0, 0.0
        ))
    return vertices


def load_assets() -> dict:
    text = HTML.read_text(encoding="utf-8")
    match = re.search(r"const\s+ASSETS\s*=\s*(\{.*?\});\s*</script>", text, re.DOTALL)
    if not match:
        raise RuntimeError("Could not find the embedded const ASSETS object in index.html")
    return json.loads(match.group(1))


def write_model(name: str, model: dict) -> Path:
    body = unpack_mesh(model["body"], {0: 4, 1: 5, 2: 6})
    wheels = model["wheels"]
    if len(wheels) != 4:
        raise ValueError(f"{name}: expected four wheel meshes, found {len(wheels)}")

    path = OUT / f"vehicle_{name}.swm"
    with path.open("wb") as f:
        f.write(b"SWM1")
        f.write(struct.pack("<II", len(body), len(wheels)))
        for vertex in body:
            f.write(vertex)
        for wheel in wheels:
            centre = wheel["c"]
            wheel_vertices = unpack_mesh(wheel, {0: 6})
            f.write(struct.pack("<4fI",
                                float(centre[0]), float(centre[1]), float(centre[2]),
                                float(wheel["r"]), len(wheel_vertices)))
            for vertex in wheel_vertices:
                f.write(vertex)
    return path


def main() -> None:
    assets = load_assets()
    OUT.mkdir(parents=True, exist_ok=True)
    models = assets.get("cars", {})
    names = ("beatall", "landy", "toyo", "tristar")
    written = []
    for name in names:
        if name not in models:
            raise RuntimeError(f"Original car mesh '{name}' is missing from index.html")
        path = write_model(name, models[name])
        written.append((path.name, path.stat().st_size))
    print("Extracted original SPEEDWORLD v12 vehicle meshes:")
    for name, size in written:
        print(f"  {name}: {size:,} bytes")


if __name__ == "__main__":
    main()
