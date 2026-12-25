#!/usr/bin/env python3
"""Convert six CC-BY premium GLB vehicles into compact SPEEDWORLD SWM1 meshes and per-car PBR atlases."""
from __future__ import annotations
import json, math, struct, base64
from pathlib import Path
from io import BytesIO
from PIL import Image, ImageOps, ImageChops

ROOT=Path(__file__).resolve().parents[1]
SRC=ROOT/"tools/premium_vehicles"
OUT=ROOT/"AndroidTest/app/src/main/assets"
VERTEX=struct.Struct("<14f")
COMP={5120:("b",1),5121:("B",1),5122:("h",2),5123:("H",2),5125:("I",4),5126:("f",4)}
WIDTH={"SCALAR":1,"VEC2":2,"VEC3":3,"VEC4":4}
TILE=128; COLS=8; ROWS=16
VEHICLES=[
 ("flagship-luxury-saloon","models/premium_flagship_luxury_saloon.swm"),
 ("v12-grand-tourer","models/premium_v12_grand_tourer.swm"),
 ("mid-engine-supercar","models/premium_mid_engine_supercar.swm"),
 ("electric-luxury-fastback","models/premium_electric_luxury_fastback.swm"),
 ("luxury-suv","models/premium_luxury_suv.swm"),
 ("luxury-crew-cab-pickup","models/premium_luxury_crew_cab_pickup.swm"),
]
WHEEL_NAMES=("wheel_fl","wheel_fr","wheel_rl","wheel_rr")

def parse_glb(path):
    data=path.read_bytes()
    magic,version,total=struct.unpack_from("<4sII",data,0)
    if magic!=b"glTF" or version!=2 or total!=len(data): raise ValueError(f"Invalid GLB: {path}")
    off=12; doc=None; binary=None
    while off+8<=len(data):
        n,k=struct.unpack_from("<II",data,off);off+=8
        chunk=data[off:off+n];off+=n
        if k==0x4E4F534A: doc=json.loads(chunk.decode("utf-8").rstrip(" \t\r\n\0"))
        elif k==0x004E4942: binary=chunk
    if doc is None or binary is None: raise ValueError("Missing GLB JSON/BIN chunk")
    return doc,binary

def accessor(doc,binary,index):
    a=doc["accessors"][index]
    if "sparse" in a: raise ValueError("Sparse accessors are not supported")
    view=doc["bufferViews"][a["bufferView"]]
    fmt,size=COMP[a["componentType"]]; width=WIDTH[a["type"]]
    stride=view.get("byteStride",size*width)
    off=view.get("byteOffset",0)+a.get("byteOffset",0)
    vals=[]
    for i in range(a["count"]):
        row=struct.unpack_from("<"+fmt*width,binary,off+i*stride)
        if a.get("normalized"):
            if a["componentType"] in (5120,5122):
                bits=8 if size==1 else 16
                row=tuple(max(-1.0,v/float((1<<(bits-1))-1)) for v in row)
            elif a["componentType"] in (5121,5123):
                bits=8 if size==1 else 16
                row=tuple(v/float((1<<bits)-1) for v in row)
        vals.append(row)
    return vals

def matmul(a,b):
    return [sum(a[k*4+r]*b[c*4+k] for k in range(4)) for c in range(4) for r in range(4)]

def node_matrix(node):
    if "matrix" in node: return list(node["matrix"])
    t=node.get("translation",[0,0,0]); q=node.get("rotation",[0,0,0,1]); s=node.get("scale",[1,1,1])
    x,y,z,w=q
    # Column-major rotation matrix, with scale applied to basis columns.
    return [
      (1-2*(y*y+z*z))*s[0], (2*(x*y+z*w))*s[0], (2*(x*z-y*w))*s[0], 0,
      (2*(x*y-z*w))*s[1], (1-2*(x*x+z*z))*s[1], (2*(y*z+x*w))*s[1], 0,
      (2*(x*z+y*w))*s[2], (2*(y*z-x*w))*s[2], (1-2*(x*x+y*y))*s[2], 0,
      t[0],t[1],t[2],1]

def transform_point(m,p):
    x,y,z=p
    return (m[0]*x+m[4]*y+m[8]*z+m[12],
            m[1]*x+m[5]*y+m[9]*z+m[13],
            m[2]*x+m[6]*y+m[10]*z+m[14])

def transform_normal(m,n):
    # Normalised rotation-only transform; source car parts use uniform unit scale.
    x,y,z=n
    q=(m[0]*x+m[4]*y+m[8]*z,
       m[1]*x+m[5]*y+m[9]*z,
       m[2]*x+m[6]*y+m[10]*z)
    l=math.sqrt(max(1e-12,sum(v*v for v in q)))
    return tuple(v/l for v in q)

def image_blob(doc,binary,index):
    item=doc["images"][index]
    if "bufferView" in item:
        v=doc["bufferViews"][item["bufferView"]]
        start=v.get("byteOffset",0)
        return binary[start:start+v["byteLength"]]
    if item.get("uri","").startswith("data:"):
        return base64.b64decode(item["uri"].split(",",1)[1])
    raise ValueError(f"Unsupported external image in GLB: {item}")

def source_image(doc,binary,texture_info):
    if not texture_info: return None
    ti=doc["textures"][texture_info["index"]]
    return Image.open(BytesIO(image_blob(doc,binary,ti["source"]))).convert("RGBA")

def fit_tile(image,default):
    if image is None: return Image.new("RGBA",(TILE,TILE),default)
    return ImageOps.fit(image,(TILE,TILE),method=Image.Resampling.LANCZOS)

def build_atlases(doc,binary,slug):
    mats=doc.get("materials",[])
    if len(mats)>COLS*ROWS: raise ValueError(f"{slug}: {len(mats)} materials exceeds atlas capacity")
    albedo=Image.new("RGBA",(COLS*TILE,ROWS*TILE),(255,255,255,255))
    normal=Image.new("RGBA",(COLS*TILE,ROWS*TILE),(128,128,255,255))
    orm=Image.new("RGBA",(COLS*TILE,ROWS*TILE),(255,255,0,255))
    for idx,m in enumerate(mats):
        pbr=m.get("pbrMetallicRoughness",{})
        factor=pbr.get("baseColorFactor",[1,1,1,1])
        base=fit_tile(source_image(doc,binary,pbr.get("baseColorTexture")),
                      tuple(int(max(0,min(1,v))*255) for v in factor))
        if pbr.get("baseColorTexture"):
            tint=Image.new("RGBA",(TILE,TILE),tuple(int(max(0,min(1,v))*255) for v in factor))
            base=ImageChops.multiply(base,tint)
        n=fit_tile(source_image(doc,binary,m.get("normalTexture")),(128,128,255,255))
        mr=source_image(doc,binary,pbr.get("metallicRoughnessTexture"))
        ao=Image.new("L",(TILE,TILE),255)
        rough=Image.new("L",(TILE,TILE),int(max(0,min(1,pbr.get("roughnessFactor",1)))*255))
        metal=Image.new("L",(TILE,TILE),int(max(0,min(1,pbr.get("metallicFactor",1)))*255))
        if mr:
            mr=ImageOps.fit(mr,(TILE,TILE),method=Image.Resampling.LANCZOS)
            rough=ImageChops.multiply(mr.getchannel("G"),rough)
            metal=ImageChops.multiply(mr.getchannel("B"),metal)
        occ=m.get("occlusionTexture")
        if occ:
            im=fit_tile(source_image(doc,binary,occ),(255,255,255,255))
            ao=im.getchannel("R")
        packed=Image.merge("RGBA",(ao,rough,metal,Image.new("L",(TILE,TILE),255)))
        x=(idx%COLS)*TILE; y=(idx//COLS)*TILE
        albedo.paste(base,(x,y)); normal.paste(n,(x,y)); orm.paste(packed,(x,y))
    folder=OUT/"materials/vehicles";folder.mkdir(parents=True,exist_ok=True)
    for image,suffix in ((albedo,"albedo"),(normal,"normal"),(orm,"orm")):
        (folder/f"{slug}_{suffix}.rgba").write_bytes(image.tobytes())
    return len(mats)

def make_vertex(p,n,uv,material,emission=0.0):
    return VERTEX.pack(*p,*n,*uv,float(material),1.0,1.0,1.0,1.0,float(emission))

def convert_mesh(doc,binary,slug,target):
    scene=doc["scenes"][0]
    nodes=doc["nodes"]; meshes=doc["meshes"]; materials=doc.get("materials",[])
    body=[]; wheels=[[] for _ in range(4)]; centres=[None]*4
    wheel_indices={name:i for i,name in enumerate(WHEEL_NAMES)}
    visited=set()
    def visit(node_idx,parent):
        if node_idx in visited: return
        visited.add(node_idx)
        node=nodes[node_idx]
        world=matmul(parent,node_matrix(node))
        name=node.get("name","").lower()
        wheel_id=next((v for k,v in wheel_indices.items() if k in name),None)
        pivot=(world[12],world[13],world[14]) if wheel_id is not None else (0,0,0)
        if wheel_id is not None: centres[wheel_id]=pivot
        if "mesh" in node:
            dest=wheels[wheel_id] if wheel_id is not None else body
            mesh=meshes[node["mesh"]]
            for prim in mesh.get("primitives",[]):
                if prim.get("mode",4)!=4: continue
                attrs=prim["attributes"]
                pos=accessor(doc,binary,attrs["POSITION"])
                nor=accessor(doc,binary,attrs["NORMAL"]) if "NORMAL" in attrs else [(0,1,0)]*len(pos)
                uv=accessor(doc,binary,attrs["TEXCOORD_0"]) if "TEXCOORD_0" in attrs else [(0,0)]*len(pos)
                ids=[v[0] for v in accessor(doc,binary,prim["indices"])] if "indices" in prim else list(range(len(pos)))
                mi=prim.get("material",0)
                mat=materials[mi] if mi<len(materials) else {}
                emiss=max(mat.get("emissiveFactor",[0,0,0]))
                emiss*=mat.get("extensions",{}).get("KHR_materials_emissive_strength",{}).get("emissiveStrength",1.0)
                alpha=mat.get("pbrMetallicRoughness",{}).get("baseColorFactor",[1,1,1,1])[3]
                if mat.get("alphaMode")=="BLEND": alpha=min(alpha,0.55)
                for idx in ids:
                    pp=transform_point(world,pos[idx])
                    if wheel_id is not None: pp=(pp[0]-pivot[0],pp[1]-pivot[1],pp[2]-pivot[2])
                    nn=transform_normal(world,nor[idx])
                    u,v=uv[idx]
                    dest.append(make_vertex(pp,nn,(u,v),mi,emiss))
        for child in node.get("children",[]): visit(child,world)
    for root in scene.get("nodes",[]): visit(root,[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1])
    if not body: raise ValueError(f"{slug}: no body geometry found")
    if any(not w for w in wheels) or any(c is None for c in centres):
        raise ValueError(f"{slug}: wheel node extraction incomplete")
    radii=[]
    for i,w in enumerate(wheels):
        radius=max(math.sqrt(struct.unpack_from("<14f",w[j:j+VERTEX.size])[1]**2+
                              struct.unpack_from("<14f",w[j:j+VERTEX.size])[2]**2)
                   for j in range(0,len(w),VERTEX.size))
        radii.append(radius)
    target.parent.mkdir(parents=True,exist_ok=True)
    with target.open("wb") as f:
        f.write(b"SWM1"); f.write(struct.pack("<II",len(body)//VERTEX.size,4))
        for item in body:f.write(item)
        for i,w in enumerate(wheels):
            f.write(struct.pack("<4fI",*centres[i],radii[i],len(w)//VERTEX.size))
            for item in w:f.write(item)
    print(f"MODEL {slug}: body={len(body)//VERTEX.size:,} vertices, wheels={[len(w)//VERTEX.size for w in wheels]}, bytes={target.stat().st_size:,}")
    return centres,radii

def main():
    for slug,relative in VEHICLES:
        glb=SRC/f"{slug}.glb"
        if not glb.is_file(): raise FileNotFoundError(glb)
        doc,binary=parse_glb(glb)
        if len(doc.get("scenes",[]))<4: raise ValueError(f"{slug}: LOD/collision scenes missing")
        material_count=build_atlases(doc,binary,slug)
        convert_mesh(doc,binary,slug,OUT/relative)
        print(f"TEXTURES {slug}: {material_count} material slots, {COLS}x{ROWS} atlas, {TILE}px per material")
    print("All six premium vehicle meshes and per-material PBR atlases generated.")

if __name__=="__main__": main()
