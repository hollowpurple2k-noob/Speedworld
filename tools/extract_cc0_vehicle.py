#!/usr/bin/env python3
"""Convert the CC0 realistic modern-car GLB into SPEEDWORLD's SWM1 vehicle format."""
from __future__ import annotations
import json, struct
from pathlib import Path
from PIL import Image
from io import BytesIO

ROOT=Path(__file__).resolve().parents[1]
GLB=ROOT/"tools/realistic_modern_car.glb"
OUT=ROOT/"AndroidTest/app/src/main/assets/models"
SCALE=2.4
VERTEX=struct.Struct("<14f")
COMPONENT={5120:("b",1),5121:("B",1),5122:("h",2),5123:("H",2),5125:("I",4),5126:("f",4)}
WIDTH={"SCALAR":1,"VEC2":2,"VEC3":3,"VEC4":4}

def parse_glb(path):
    data=path.read_bytes()
    magic,version,total=struct.unpack_from("<4sII",data,0)
    if magic!=b"glTF" or version!=2 or total!=len(data):
        raise ValueError("Invalid GLB 2.0 file")
    offset=12; document=None; binary=None
    while offset+8<=len(data):
        length,kind=struct.unpack_from("<II",data,offset);offset+=8
        chunk=data[offset:offset+length];offset+=length
        if kind==0x4E4F534A: document=json.loads(chunk.decode("utf-8").rstrip(" \t\r\n\0"))
        elif kind==0x004E4942: binary=chunk
    if document is None or binary is None: raise ValueError("GLB JSON/BIN chunks missing")
    return document,binary

def accessor_values(doc,binary,index):
    acc=doc["accessors"][index]; view=doc["bufferViews"][acc["bufferView"]]
    fmt,size=COMPONENT[acc["componentType"]]; count=acc["count"]; width=WIDTH[acc["type"]]
    stride=view.get("byteStride",size*width)
    offset=view.get("byteOffset",0)+acc.get("byteOffset",0)
    result=[]
    for i in range(count):
        values=struct.unpack_from("<"+fmt*width,binary,offset+i*stride)
        result.append(values)
    return result

def image_bytes(doc,binary,image_index):
    item=doc["images"][image_index]
    if "bufferView" in item:
        view=doc["bufferViews"][item["bufferView"]]
        start=view.get("byteOffset",0);return binary[start:start+view["byteLength"]]
    if "uri" in item and item["uri"].startswith("data:"):
        import base64
        return base64.b64decode(item["uri"].split(",",1)[1])
    raise ValueError("Unsupported GLB image source")

def extract_textures(doc,binary):
    materials=doc.get("materials",[])
    if not materials: raise ValueError("GLB contains no material")
    pbr=materials[0].get("pbrMetallicRoughness",{})
    def save_texture(slot,filename):
        if slot is None:return
        tex_index=slot["index"]; image_index=doc["textures"][tex_index]["source"]
        image=Image.open(BytesIO(image_bytes(doc,binary,image_index))).convert("RGBA")
        image.save(ROOT/"tools"/filename)
    save_texture(pbr.get("baseColorTexture"),"cc0_car_basecolor.png")
    save_texture(materials[0].get("normalTexture"),"cc0_car_normal.png")
    save_texture(pbr.get("metallicRoughnessTexture"),"cc0_car_metalrough.png")

class DSU:
    def __init__(self,n): self.p=list(range(n))
    def find(self,x):
        while self.p[x]!=x:
            self.p[x]=self.p[self.p[x]];x=self.p[x]
        return x
    def union(self,a,b):
        a=self.find(a);b=self.find(b)
        if a!=b:self.p[b]=a

def main():
    doc,binary=parse_glb(GLB)
    extract_textures(doc,binary)
    meshes=doc.get("meshes",[])
    if not meshes: raise ValueError("GLB has no meshes")
    primitive=meshes[0]["primitives"][0]
    attrs=primitive["attributes"]
    positions=accessor_values(doc,binary,attrs["POSITION"])
    normals=accessor_values(doc,binary,attrs["NORMAL"]) if "NORMAL" in attrs else [(0,1,0)]*len(positions)
    uvs=accessor_values(doc,binary,attrs["TEXCOORD_0"]) if "TEXCOORD_0" in attrs else [(0,0)]*len(positions)
    indices=accessor_values(doc,binary,primitive["indices"]) if "indices" in primitive else [(i,) for i in range(len(positions))]
    indices=[v[0] for v in indices]
    if len(indices)%3: raise ValueError("Car mesh is not triangulated")
    dsu=DSU(len(positions))
    for i in range(0,len(indices),3):
        a,b,c=indices[i:i+3];dsu.union(a,b);dsu.union(b,c)
    components={}
    for i in range(0,len(indices),3):
        tri=indices[i:i+3];root=dsu.find(tri[0])
        components.setdefault(root,[]).append(tri)
    groups=[]
    for tris in components.values():
        used=sorted({v for tri in tris for v in tri})
        xs=[positions[v][0] for v in used];ys=[positions[v][1] for v in used];zs=[positions[v][2] for v in used]
        bounds=(min(xs),max(xs),min(ys),max(ys),min(zs),max(zs))
        groups.append({"triangles":tris,"vertices":used,"bounds":bounds,"count":len(tris)})
    # The source GLB contains many disconnected sub-islands per wheel
    # (tyre tread, sidewall, rim, spokes). Cluster them spatially into four
    # complete wheel assemblies instead of assuming one connected island each.
    buckets={(sx,sz):[] for sx in (-1,1) for sz in (-1,1)}
    wheel_ids=set()
    for g in groups:
        x0,x1,y0,y1,z0,z1=g["bounds"]
        dx,dy,dz=x1-x0,y1-y0,z1-z0
        cx,cy,cz=(x0+x1)*0.5,(y0+y1)*0.5,(z0+z1)*0.5
        if abs(cx)>0.20 and cy<0.04 and abs(cz)>0.35 and dx<0.42 and dy<0.50 and dz<0.50:
            buckets[(1 if cx>0 else -1,1 if cz>0 else -1)].append(g)
            wheel_ids.add(id(g))
    if any(not bucket for bucket in buckets.values()):
        summary=[(g["count"],tuple(round(v,3) for v in g["bounds"])) for g in groups]
        raise RuntimeError(f"Could not identify all four wheel quadrants. Components: {summary}")
    wheel_groups=[]
    for key,parts in buckets.items():
        vertices=sorted({v for g in parts for v in g["vertices"]})
        tris=[tri for g in parts for tri in g["triangles"]]
        xs=[positions[v][0] for v in vertices];ys=[positions[v][1] for v in vertices];zs=[positions[v][2] for v in vertices]
        bounds=(min(xs),max(xs),min(ys),max(ys),min(zs),max(zs))
        wheel_groups.append({"triangles":tris,"vertices":vertices,"bounds":bounds,
                             "count":len(tris),"parts":len(parts)})
    # Front axle is assumed +Z. Keep left/right wheels adjacent for steering.
    wheel_groups.sort(key=lambda g:(-((g["bounds"][4]+g["bounds"][5])*0.5),
                                    (g["bounds"][0]+g["bounds"][1])*0.5))
    body_groups=[g for g in groups if id(g) not in wheel_ids]
    def make_vertex(index,material=12,relative=None):
        p=positions[index];n=normals[index];uv=uvs[index]
        if relative is not None:p=(p[0]-relative[0],p[1]-relative[1],p[2]-relative[2])
        return VERTEX.pack(p[0]*SCALE,p[1]*SCALE,p[2]*SCALE,
                           n[0],n[1],n[2],uv[0],uv[1],float(material),
                           1.0,1.0,1.0,1.0,0.0)
    body=[]
    for g in body_groups:
        for tri in g["triangles"]:
            for idx in tri:body.append(make_vertex(idx,4))
    wheel_data=[]
    for g in wheel_groups:
        x0,x1,y0,y1,z0,z1=g["bounds"]
        centre=((x0+x1)*0.5,(y0+y1)*0.5,(z0+z1)*0.5)
        radius=max(y1-y0,z1-z0)*0.5*SCALE
        vertices=[]
        for tri in g["triangles"]:
            for idx in tri:vertices.append(make_vertex(idx,4,centre))
        wheel_data.append((centre,radius,vertices))
    if not body or any(not w[2] for w in wheel_data): raise ValueError("Converted vehicle mesh is empty")
    OUT.mkdir(parents=True,exist_ok=True)
    target=OUT/"vehicle_modern_sedan.swm"
    with target.open("wb") as f:
        f.write(b"SWM1");f.write(struct.pack("<II",len(body),4))
        for v in body:f.write(v)
        for centre,radius,vertices in wheel_data:
            f.write(struct.pack("<4fI",centre[0]*SCALE,centre[1]*SCALE,centre[2]*SCALE,
                                radius,len(vertices)))
            for v in vertices:f.write(v)
    print(f"Converted CC0 realistic modern car: {len(body)//3:,} body triangles, "
          f"{sum(len(w[2]) for w in wheel_data)//3:,} wheel triangles, "
          f"{target.stat().st_size:,} bytes")
    for i,(centre,radius,vertices) in enumerate(wheel_data):
        print(f"  wheel {i}: centre={tuple(round(v*SCALE,3) for v in centre)}, radius={radius:.3f}m")

if __name__=="__main__":main()
