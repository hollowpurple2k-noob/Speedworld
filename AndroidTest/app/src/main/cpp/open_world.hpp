// SPEEDWORLD native open-world layer.
// Ported from the original v12 deterministic terrain and world-layout rules.
namespace sw {

constexpr float CHUNK = 256.0f;
constexpr int GRID = 32;
constexpr int RADIUS = 3;
constexpr float ROAD_SPACING = 800.0f;
constexpr float CITY_X = -1500.0f;
constexpr float CITY_Z = 1500.0f;
constexpr float CITY_HALF = 560.0f;
constexpr float AIRPORT_X = 3600.0f;
constexpr float AIRPORT_Z = -2800.0f;
constexpr float AIRPORT_HALF_LENGTH = 700.0f;
constexpr float AIRPORT_HALF_WIDTH = 25.0f;

inline float clamp01(float x) { return std::clamp(x, 0.0f, 1.0f); }
inline float smooth(float a, float b, float x) {
    const float d = std::abs(b-a) < 0.00001f ? 1.0f : (x-a)/(b-a);
    const float t = clamp01(d);
    return t*t*(3.0f-2.0f*t);
}
inline float hash(int x, int y, int seed=0) {
    uint32_t h = static_cast<uint32_t>(x)*374761393u
               + static_cast<uint32_t>(y)*668265263u
               + static_cast<uint32_t>(seed)*2147483647u;
    h = (h ^ (h >> 13u))*1274126177u;
    h ^= h >> 16u;
    return static_cast<float>(h) / 4294967295.0f;
}
inline float noise(float x, float y) {
    const int ix=static_cast<int>(std::floor(x)), iy=static_cast<int>(std::floor(y));
    const float fx=x-static_cast<float>(ix), fy=y-static_cast<float>(iy);
    const float u=fx*fx*(3.0f-2.0f*fx), v=fy*fy*(3.0f-2.0f*fy);
    const float a=hash(ix,iy)*(1.0f-u)+hash(ix+1,iy)*u;
    const float b=hash(ix,iy+1)*(1.0f-u)+hash(ix+1,iy+1)*u;
    return a*(1.0f-v)+b*v;
}
inline float fbm(float x, float y, int octaves) {
    float sum=0.0f, amp=1.0f, total=0.0f;
    for(int i=0;i<octaves;++i) {
        sum += amp*(noise(x,y)*2.0f-1.0f);
        total += amp;
        amp *= 0.5f;
        x=x*2.03f+17.1f; y=y*2.03f-9.7f;
    }
    return sum/std::max(0.0001f,total);
}
inline float roadWarp(float t,int k) { return 140.0f*(noise(t/600.0f,k*13.7f+0.5f)*2.0f-1.0f); }
inline float roadWidth(int axis,int k) { return hash(k,axis,9)<0.3f ? 7.0f : 5.5f; }
inline float lowland(float x,float z) { return 22.0f+38.0f*fbm(x/2600.0f+9.0f,z/2600.0f,2); }
inline float mountain(float x,float z) {
    const float m=std::max(0.0f,fbm(x/3800.0f+50.0f,z/3800.0f,2)*1.7f-0.12f);
    return m*(1.0f-std::abs(fbm(x/1600.0f,z/1600.0f,2)))*190.0f;
}
inline float rawHeight(float x,float z) {
    const float b=lowland(x,z)+mountain(x,z)+3.2f*fbm(x/170.0f,z/170.0f,2);
    const float r=std::abs(fbm(x/1500.0f+300.0f,z/1500.0f,2));
    const float c=smooth(0.05f,0.012f,r)*(1.0f-smooth(40.0f,90.0f,b));
    return b*(1.0f-c)-4.0f*c;
}

struct RoadHit { float distance=1e9f, centre=0.0f, along=0.0f; int axis=0, k=0; };
inline RoadHit nearestRoad(float x,float z) {
    RoadHit best;
    for(int axis=0;axis<2;++axis) {
        const float across=axis==0?x:z, along=axis==0?z:x;
        const int k0=static_cast<int>(std::round(across/ROAD_SPACING));
        for(int k=k0-1;k<=k0+1;++k) {
            const int kk=k+(axis==1?57:0);
            const float c=k*ROAD_SPACING+roadWarp(along,kk);
            const float d=std::abs(across-c);
            if(d<best.distance) best={d,c,along,axis,kk};
        }
    }
    return best;
}
inline float cityBaseHeight() { static const float h=std::max(8.0f,rawHeight(CITY_X,CITY_Z)); return h; }
inline float airportBaseHeight() { static const float h=std::max(8.0f,rawHeight(AIRPORT_X,AIRPORT_Z)); return h; }
constexpr float LAKE_X=520.0f;
constexpr float LAKE_Z=420.0f;
constexpr float LAKE_RADIUS=170.0f;
inline float lakeSurface() { return rawHeight(LAKE_X,LAKE_Z)+8.0f; }
inline float lakeDistance(float x,float z) { return std::hypot(x-LAKE_X,z-LAKE_Z); }

inline float height(float x,float z) {
    float b=rawHeight(x,z);
    const RoadHit r=nearestRoad(x,z);
    const float hw=roadWidth(r.axis,r.k);
    if(r.distance<hw+80.0f) {
        const float px=r.axis==0?r.along:r.centre;
        const float pz=r.axis==0?r.centre:r.along;
        const float target=std::max(1.8f,lowland(px,pz)+mountain(px,pz));
        const float flat=hw+6.5f;
        const float blend=r.distance<flat?1.0f:1.0f-smooth(flat,flat+std::min(70.0f,8.0f+1.2f*std::abs(b-target)),r.distance);
        b+=(target-b)*blend;
    }
    const float dx=std::max(std::abs(x-AIRPORT_X)-(AIRPORT_HALF_LENGTH+90.0f),0.0f);
    const float dz=std::max(std::abs(z-AIRPORT_Z)-(AIRPORT_HALF_WIDTH+60.0f),0.0f);
    const float airportDistance=std::hypot(dx,dz);
    if(airportDistance<170.0f) b+=(airportBaseHeight()-b)*(1.0f-smooth(0.0f,170.0f,airportDistance));
    const float cx=std::max(std::abs(x-CITY_X)-CITY_HALF,0.0f);
    const float cz=std::max(std::abs(z-CITY_Z)-CITY_HALF,0.0f);
    const float cityDistance=std::hypot(cx,cz);
    if(cityDistance<160.0f) b+=(cityBaseHeight()-b)*(1.0f-smooth(0.0f,160.0f,cityDistance));
    // Shallow lake basin with a sloped shoreline, leaving a visible water plane.
    const float ld=lakeDistance(x,z);
    if(ld<LAKE_RADIUS+35.0f) {
        const float basin=lakeSurface()-5.0f+5.0f*smooth(0.0f,LAKE_RADIUS+35.0f,ld);
        b+=(basin-b)*(1.0f-smooth(LAKE_RADIUS,LAKE_RADIUS+35.0f,ld));
    }
    return b;
}
inline int biome(float x,float z,float h) {
    const float t=fbm(x/5200.0f+700.0f,z/5200.0f,2);
    const float m=fbm(x/4300.0f-400.0f,z/4300.0f+90.0f,2);
    const float u=fbm(x/3000.0f+200.0f,z/3000.0f-90.0f,2);
    const float v=fbm(x/6000.0f-33.0f,z/6000.0f+11.0f,2);
    if(h>150.0f) return 5;
    if(v>0.28f&&h>40.0f) return 8;
    if(u>0.38f&&h<70.0f) return 10;
    if(h<7.0f) return 4;
    if(t>0.2f) return m>0.25f?0:(m>-0.1f?11:3);
    if(t>-0.2f) return m>0.3f?7:(m>0.0f?2:(m>-0.25f?1:9));
    return m>0.05f?6:9;
}
inline constexpr float palette[12][3] = {
    {0.08f,0.42f,0.08f},{0.30f,0.65f,0.13f},{0.10f,0.32f,0.10f},
    {0.82f,0.40f,0.18f},{0.88f,0.78f,0.50f},{0.50f,0.50f,0.52f},
    {0.62f,0.38f,0.08f},{0.18f,0.33f,0.18f},{0.10f,0.09f,0.10f},
    {0.50f,0.58f,0.26f},{0.40f,0.42f,0.46f},{0.76f,0.56f,0.22f}
};
inline float surfaceGrip(float x,float z) {
    const int b=biome(x,z,height(x,z));
    const RoadHit r=nearestRoad(x,z);
    if(r.distance<roadWidth(r.axis,r.k)) return hash(r.k,r.axis,5)<0.25f?0.62f:1.08f;
    const float grips[12]={0.65f,0.75f,0.68f,0.72f,0.46f,0.58f,0.70f,0.55f,0.62f,0.72f,0.92f,0.68f};
    return grips[b];
}

inline void tri(std::vector<Vertex>& out,Vec3 a,Vec3 b,Vec3 c,Vec3 n,float mat,
                float u0,float v0,float u1,float v1,float u2,float v2,
                float cr,float cg,float cb) {
    vertex(out,a,n,u0,v0,mat,cr,cg,cb);
    vertex(out,b,n,u1,v1,mat,cr,cg,cb);
    vertex(out,c,n,u2,v2,mat,cr,cg,cb);
}
inline void quadUV(std::vector<Vertex>& out,Vec3 a,Vec3 b,Vec3 c,Vec3 d,Vec3 n,
                   float mat,float u0,float v0,float u1,float v1,
                   float cr=1.0f,float cg=1.0f,float cb=1.0f) {
    tri(out,a,c,b,n,mat,u0,v0,u0,v1,u1,v0,cr,cg,cb);
    tri(out,b,c,d,n,mat,u1,v0,u0,v1,u1,v1,cr,cg,cb);
}

inline void addWorldCollider(GameState& game,float x,float z,float hx,float hz) {
    game.worldColliders.push_back({x,z,hx,hz});
}
inline void addTreeAt(std::vector<Vertex>& out,float x,float z,float size,float ground) {
    const size_t first=out.size();
    addTree(out,x,z,size);
    for(size_t i=first;i<out.size();++i) out[i].py+=ground;
}
inline void addRockAt(std::vector<Vertex>& out,float x,float z,float size,float ground) {
    const size_t first=out.size();
    addRock(out,x,z,size);
    for(size_t i=first;i<out.size();++i) out[i].py+=ground;
}

inline void terrainChunk(std::vector<Vertex>& out,int ci,int cj) {
    const float x0=ci*CHUNK,z0=cj*CHUNK,step=CHUNK/GRID;
    // Pre-sample a 4 m lattice. Each terrain vertex then gets a central-difference
    // normal without repeatedly evaluating the multi-octave height field.
    constexpr int SIDE=GRID*2+3;
    std::vector<float> heights(static_cast<size_t>(SIDE*SIDE));
    for(int j=0;j<SIDE;++j) for(int i=0;i<SIDE;++i)
        heights[static_cast<size_t>(j*SIDE+i)]=height(x0+(i-1)*4.0f,z0+(j-1)*4.0f);
    auto emit=[&](int ix,int iz) {
        const float x=x0+(ix-1)*4.0f,z=z0+(iz-1)*4.0f;
        const float h=heights[static_cast<size_t>(iz*SIDE+ix)];
        const float hl=heights[static_cast<size_t>(iz*SIDE+ix-1)];
        const float hr=heights[static_cast<size_t>(iz*SIDE+ix+1)];
        const float hd=heights[static_cast<size_t>((iz-1)*SIDE+ix)];
        const float hu=heights[static_cast<size_t>((iz+1)*SIDE+ix)];
        const Vec3 n=normalise({hl-hr,8.0f,hd-hu});
        const int bi=biome(x,z,h);
        const float tint=0.88f+0.24f*noise(x/9.0f,z/9.0f);
        float r=palette[bi][0]*tint,g=palette[bi][1]*tint,b=palette[bi][2]*tint;
        if(bi==5) { const float snow=smooth(170.0f,230.0f,h);r=g=b=0.45f+0.5f*snow; }
        if(h<1.5f) {r=0.60f;g=0.55f;b=0.40f;}
        if(n.y<0.80f) r=g=b=0.50f;
        // Alpha carries the terrain layer mask: grass/soil below, exposed rock
        // on steep slopes and high elevations. The shader blends both PBR layers.
        const float slopeRock=smooth(0.88f,0.58f,n.y);
        const float altitudeRock=smooth(105.0f,205.0f,h);
        const float biomeRock=(bi==3||bi==4||bi==5||bi==8)?0.42f:0.0f;
        const float rockMask=std::min(0.98f,clamp01(std::max(slopeRock,altitudeRock)+biomeRock
                                     +0.10f*(noise(x/13.0f,z/13.0f)-0.5f)));
        const float baseMaterial=(bi==3||bi==4||bi==5||bi==8||bi==9)?10.0f:1.0f;
        vertex(out,{x,h,z},n,x/9.0f,z/9.0f,baseMaterial,r,g,b,rockMask);
    };
    for(int j=0;j<GRID;++j) for(int i=0;i<GRID;++i) {
        const int x=1+i*2,z=1+j*2;
        // Up-facing winding.
        emit(x,z);emit(x,z+2);emit(x+2,z);
        emit(x+2,z);emit(x,z+2);emit(x+2,z+2);
    }
}

inline void waterChunk(std::vector<Vertex>& out,int ci,int cj) {
    const float x0=ci*CHUNK,z0=cj*CHUNK;
    if(x0+CHUNK<LAKE_X-LAKE_RADIUS||x0>LAKE_X+LAKE_RADIUS||
       z0+CHUNK<LAKE_Z-LAKE_RADIUS||z0>LAKE_Z+LAKE_RADIUS) return;
    const float level=lakeSurface();
    constexpr float step=20.0f;
    const int ix0=static_cast<int>(std::floor((std::max(x0,LAKE_X-LAKE_RADIUS)-LAKE_X)/step));
    const int ix1=static_cast<int>(std::ceil((std::min(x0+CHUNK,LAKE_X+LAKE_RADIUS)-LAKE_X)/step));
    const int iz0=static_cast<int>(std::floor((std::max(z0,LAKE_Z-LAKE_RADIUS)-LAKE_Z)/step));
    const int iz1=static_cast<int>(std::ceil((std::min(z0+CHUNK,LAKE_Z+LAKE_RADIUS)-LAKE_Z)/step));
    auto emit=[&](Vec3 a,Vec3 b,Vec3 c,Vec3 d) {
        const Vec3 n={0,1,0};
        vertex(out,a,n,a.x/22.0f,a.z/22.0f,5.0f,0.46f,0.72f,0.82f,0.82f,2.0f);
        vertex(out,c,n,c.x/22.0f,c.z/22.0f,5.0f,0.46f,0.72f,0.82f,0.82f,2.0f);
        vertex(out,b,n,b.x/22.0f,b.z/22.0f,5.0f,0.46f,0.72f,0.82f,0.82f,2.0f);
        vertex(out,b,n,b.x/22.0f,b.z/22.0f,5.0f,0.46f,0.72f,0.82f,0.82f,2.0f);
        vertex(out,c,n,c.x/22.0f,c.z/22.0f,5.0f,0.46f,0.72f,0.82f,0.82f,2.0f);
        vertex(out,d,n,d.x/22.0f,d.z/22.0f,5.0f,0.46f,0.72f,0.82f,0.82f,2.0f);
    };
    for(int iz=iz0;iz<iz1;++iz) for(int ix=ix0;ix<ix1;++ix) {
        const float xa=LAKE_X+ix*step,xb=xa+step;
        const float za=LAKE_Z+iz*step,zb=za+step;
        const float mx=(xa+xb)*0.5f,mz=(za+zb)*0.5f;
        if(std::hypot(mx-LAKE_X,mz-LAKE_Z)>LAKE_RADIUS-5.0f) continue;
        emit({xa,level,za},{xb,level,za},{xa,level,zb},{xb,level,zb});
    }
}

inline void roadChunk(std::vector<Vertex>& out,int ci,int cj) {
    const float x0=ci*CHUNK,z0=cj*CHUNK,step=8.0f;
    for(int axis=0;axis<2;++axis) {
        const float along0=axis==0?z0:x0, across0=axis==0?x0:z0;
        const int kMin=static_cast<int>(std::floor((across0-180.0f)/ROAD_SPACING));
        const int kMax=static_cast<int>(std::ceil((across0+CHUNK+180.0f)/ROAD_SPACING));
        for(int k=kMin;k<=kMax;++k) {
            const int kk=k+(axis==1?57:0);
            const float hw=roadWidth(axis,kk);
            const float end=along0+CHUNK;
            for(float t=along0;t<end;t+=step) {
                const float t1=std::min(end,t+step);
                const float c0=k*ROAD_SPACING+roadWarp(t,kk);
                const float c1=k*ROAD_SPACING+roadWarp(t1,kk);
                auto point=[&](float along,float across) {
                    const float xx=axis==0?across:along;
                    const float zz=axis==0?along:across;
                    return Vec3{xx,height(xx,zz)+0.13f,zz};
                };
                const Vec3 a=point(t,c0-hw),b=point(t,c0+hw),c=point(t1,c1-hw),d=point(t1,c1+hw);
                const bool gravel=hash(kk,axis,5)<0.25f;
                quadUV(out,a,c,b,d,{0,1,0},gravel?10.0f:0.0f,
                       0.0f,t/18.0f,1.0f,t1/18.0f,
                       gravel?0.78f:0.86f,gravel?0.70f:0.86f,gravel?0.58f:0.88f);
                // Continuous pale edge paint and intermittent centre dashes.
                for(float side : {-1.0f,1.0f}) {
                    const float inset=hw-0.22f;
                    const Vec3 e0=point(t,c0+side*inset),e1=point(t,c0+side*(inset+0.12f));
                    const Vec3 e2=point(t1,c1+side*(inset+0.12f)),e3=point(t1,c1+side*inset);
                    quadUV(out,e0,e1,e3,e2,{0,1,0},6.0f,0,t/24,1,t1/24,0.82f,0.82f,0.72f);
                }
                if(static_cast<int>(std::floor(t/22.0f))%2==0) {
                    const Vec3 d0=point(t,c0-0.08f),d1=point(t,c0+0.08f);
                    const Vec3 d2=point(t1,c1+0.08f),d3=point(t1,c1-0.08f);
                    quadUV(out,d0,d1,d3,d2,{0,1,0},6.0f,0,0,1,1,0.82f,0.78f,0.62f);
                }
            }
        }
    }
}

inline uint32_t nextRand(uint32_t& s) {
    s += 0x6D2B79F5u;
    uint32_t t=s;
    t=(t^(t>>15u))*(t|1u);
    t^=t+(t^(t>>7u))*(t|61u);
    return t^(t>>14u);
}
inline float rnd(uint32_t& s) { return static_cast<float>(nextRand(s))/4294967295.0f; }

inline void cityChunk(std::vector<Vertex>& out,std::vector<WorldCollider>& colliders,int ci,int cj) {
    const float x0=ci*CHUNK,z0=cj*CHUNK;
    if(x0+CHUNK<CITY_X-CITY_HALF||x0>CITY_X+CITY_HALF||
       z0+CHUNK<CITY_Z-CITY_HALF||z0>CITY_Z+CITY_HALF) return;
    const float base=cityBaseHeight();
    // Six-by-six street grid with six 150 m blocks per axis.
    for(int i=-3;i<=3;++i) {
        const float x=CITY_X+i*150.0f;
        if(x>=x0-10&&x<=x0+CHUNK+10) {
            const float za=std::max(CITY_Z-CITY_HALF,z0),zb=std::min(CITY_Z+CITY_HALF,z0+CHUNK);
            if(zb>za) quadUV(out,{x-8,base+0.18f,za},{x+8,base+0.18f,za},
                   {x+8,base+0.18f,zb},{x-8,base+0.18f,zb},
                   {0,1,0},0,0,0,1,(zb-za)/24.0f,0.55f,0.56f,0.59f);
        }
        const float z=CITY_Z+i*150.0f;
        if(z>=z0-10&&z<=z0+CHUNK+10) {
            const float xa=std::max(CITY_X-CITY_HALF,x0),xb=std::min(CITY_X+CITY_HALF,x0+CHUNK);
            if(xb>xa) quadUV(out,{xa,base+0.19f,z-8},{xb,base+0.19f,z-8},
                   {xb,base+0.19f,z+8},{xa,base+0.19f,z+8},
                   {0,1,0},0,0,0,(xb-xa)/24.0f,1,0.55f,0.56f,0.59f);
        }
    }
    int idx=0;
    for(int bx=-3;bx<3;++bx) for(int bz=-3;bz<3;++bz) {
        const float blockX=CITY_X+(bx+0.5f)*150.0f;
        const float blockZ=CITY_Z+(bz+0.5f)*150.0f;
        for(int slot=0;slot<6;++slot) {
            if(bx==0&&bz==0&&slot==5) continue;
            if(idx>=209) { ++idx; continue; }
            uint32_t seed=static_cast<uint32_t>((idx+1)*7919u+0x31415926u);
            const float ox=((slot%3)-1)*40.0f+(rnd(seed)-0.5f)*6.0f;
            const float oz=(slot/3-0.5f)*56.0f+(rnd(seed)-0.5f)*6.0f;
            const float x=blockX+ox,z=blockZ+oz;
            const int buildingId=idx++;
            if(x<x0-22||x>x0+CHUNK+22||z<z0-22||z>z0+CHUNK+22) continue;
            bool accessible=false;
            for(int a=0;a<56;++a) if(static_cast<int>(std::floor(a*209.0f/56.0f))==buildingId) { accessible=true; break; }
            const bool central=std::hypot(x-CITY_X,z-CITY_Z)<260.0f;
            const float w=18.0f+rnd(seed)*14.0f,d=18.0f+rnd(seed)*14.0f;
            const float h=accessible?(9.0f+rnd(seed)*16.0f):(central?(45.0f+rnd(seed)*95.0f):(12.0f+rnd(seed)*48.0f));
            const float y=base+h*0.5f;
            const int facade=buildingId%6;
            const float shades[6][3]={{0.45f,0.56f,0.68f},{0.68f,0.58f,0.36f},
                {0.72f,0.43f,0.29f},{0.40f,0.56f,0.60f},{0.62f,0.48f,0.60f},{0.36f,0.58f,0.43f}};
            const float cr=shades[facade][0],cg=shades[facade][1],cb=shades[facade][2];
            const float doorwayWidth=std::min(8.0f,w*0.58f);
            if(!accessible) {
                box(out,{x,y,z},{w,h,d},8,0,cr,cg,cb);
                colliders.push_back({x,z,w*0.5f+1.8f,d*0.5f+1.8f});
            } else {
                const float wall=1.4f,side=(w-doorwayWidth)*0.5f;
                box(out,{x,base+h-wall*0.5f,z},{w,wall,d},8,0,cr,cg,cb);
                box(out,{x,base+h*0.5f,z-d*0.5f+wall*0.5f},{w,h,wall},8,0,cr,cg,cb);
                box(out,{x-w*0.5f+wall*0.5f,base+h*0.5f,z},{wall,h,d},8,0,cr,cg,cb);
                box(out,{x+w*0.5f-wall*0.5f,base+h*0.5f,z},{wall,h,d},8,0,cr,cg,cb);
                box(out,{x-side*0.5f-doorwayWidth*0.5f,base+h*0.5f,z+d*0.5f-wall*0.5f},{side,h,wall},8,0,cr,cg,cb);
                box(out,{x+side*0.5f+doorwayWidth*0.5f,base+h*0.5f,z+d*0.5f-wall*0.5f},{side,h,wall},8,0,cr,cg,cb);
                box(out,{x,base+h-0.45f,z+d*0.5f-wall*0.5f},{doorwayWidth,0.9f,wall},8,0,cr,cg,cb);
                box(out,{x,base+0.12f,z},{doorwayWidth*0.78f,0.12f,d*0.62f},6,0.12f,0.10f,0.66f,0.80f);
                box(out,{x,base+2.1f,z+d*0.5f+0.10f},{doorwayWidth*0.84f,0.12f,0.18f},6,0.4f,0.10f,0.82f,1.0f);
            }
            // Facade window ribbons, balcony bands and roof plant.
            const int floors=std::max(2,static_cast<int>(h/8.0f));
            const int windows=std::max(2,static_cast<int>(w/5.0f));
            for(int f=1;f<floors;++f) {
                const float wy=base+f*(h/floors);
                box(out,{x,wy,z+d*0.5f+0.045f},{w*0.76f,0.62f,0.07f},5,0.05f,0.30f,0.62f,0.72f);
                if(windows>3) box(out,{x-w*0.29f,wy,z+d*0.5f+0.06f},{0.10f,0.88f,0.06f},6,0,0.25f,0.28f,0.31f);
            }
            box(out,{x,base+h+0.35f,z},{w*0.48f,0.7f,d*0.35f},9,0,0.28f,0.30f,0.32f);
            if(accessible) {
                box(out,{x,base+1.8f,z+d*0.5f+0.16f},{doorwayWidth*0.92f,0.10f,0.12f},6,0.55f,0.10f,0.78f,0.96f);
            }
        }
    }
}

inline void hubChunk(std::vector<Vertex>& out,std::vector<WorldCollider>& colliders,int ci,int cj) {
    const float x0=ci*CHUNK,z0=cj*CHUNK;
    const int imin=static_cast<int>(std::floor(x0/1600.0f))-1,imax=static_cast<int>(std::floor((x0+CHUNK)/1600.0f))+1;
    const int jmin=static_cast<int>(std::floor(z0/1600.0f))-1,jmax=static_cast<int>(std::floor((z0+CHUNK)/1600.0f))+1;
    for(int i=imin;i<=imax;++i) for(int j=jmin;j<=jmax;++j) {
        const float hz=(j+0.5f+(hash(i,j,42)-0.5f)*0.5f)*1600.0f;
        const float side=hash(i,j,44)<0.5f?-1.0f:1.0f;
        const int k=2*i+1;
        const float hx=k*ROAD_SPACING+roadWarp(hz,k)+side*42.0f;
        if(hx<x0||hx>=x0+CHUNK||hz<z0||hz>=z0+CHUNK) continue;
        const float h=height(hx,hz);
        if(h<4||h>130||std::abs(height(hx+22,hz)-h)>8||std::abs(height(hx,hz+22)-h)>8) continue;
        box(out,{hx,h+3.3f,hz},{20,6.6f,15},8,0,0.42f,0.46f,0.50f);
        colliders.push_back({hx,hz,11.0f,9.0f});
        box(out,{hx,h+6.8f,hz},{21,0.55f,16},9,0,0.20f,0.24f,0.28f);
        box(out,{hx,h+2.6f,hz+7.7f},{8,4.9f,0.16f},5,0.18f,0.10f,0.50f,0.68f);
        box(out,{hx,h+1.2f,hz+7.85f},{5.5f,0.22f,0.20f},6,0.75f,0.08f,0.82f,1.0f);
        // Parking apron and repair pad.
        quadUV(out,{hx-18,h+0.08f,hz-18},{hx+18,h+0.08f,hz-18},
               {hx+18,h+0.08f,hz+18},{hx-18,h+0.08f,hz+18},
               {0,1,0},10,0,0,4,4,0.38f,0.40f,0.42f);
    }
}

inline void airportChunk(std::vector<Vertex>& out,int ci,int cj) {
    const int centreX=static_cast<int>(std::floor(AIRPORT_X/CHUNK));
    const int centreZ=static_cast<int>(std::floor(AIRPORT_Z/CHUNK));
    if(ci!=centreX||cj!=centreZ) return;
    const float h=airportBaseHeight();
    quadUV(out,{AIRPORT_X-700,h+0.16f,AIRPORT_Z-25},{AIRPORT_X+700,h+0.16f,AIRPORT_Z-25},
           {AIRPORT_X+700,h+0.16f,AIRPORT_Z+25},{AIRPORT_X-700,h+0.16f,AIRPORT_Z+25},
           {0,1,0},0,0,0,70,1,0.46f,0.48f,0.50f);
    // Main runway centreline and threshold piano marks.
    quadUV(out,{AIRPORT_X-690,h+0.22f,AIRPORT_Z-0.55f},{AIRPORT_X+690,h+0.22f,AIRPORT_Z-0.55f},
           {AIRPORT_X+690,h+0.22f,AIRPORT_Z+0.55f},{AIRPORT_X-690,h+0.22f,AIRPORT_Z+0.55f},
           {0,1,0},6,0,0,60,1,0.90f,0.90f,0.84f);
    for(int end : {-1,1}) for(int n=0;n<8;++n) {
        const float x=AIRPORT_X+end*(610.0f+n*5.0f);
        quadUV(out,{x-1.2f,h+0.23f,AIRPORT_Z-17},{x+1.2f,h+0.23f,AIRPORT_Z-17},
               {x+1.2f,h+0.23f,AIRPORT_Z+17},{x-1.2f,h+0.23f,AIRPORT_Z+17},
               {0,1,0},6,0,0,1,1,0.90f,0.90f,0.84f);
    }
    // Taxiway, apron and hangar cluster.
    quadUV(out,{AIRPORT_X-300,h+0.17f,AIRPORT_Z+35},{AIRPORT_X+300,h+0.17f,AIRPORT_Z+35},
           {AIRPORT_X+300,h+0.17f,AIRPORT_Z+58},{AIRPORT_X-300,h+0.17f,AIRPORT_Z+58},
           {0,1,0},0,0,0,30,1,0.40f,0.42f,0.44f);
    quadUV(out,{AIRPORT_X+330,h+0.18f,AIRPORT_Z+65},{AIRPORT_X+510,h+0.18f,AIRPORT_Z+65},
           {AIRPORT_X+510,h+0.18f,AIRPORT_Z+210},{AIRPORT_X+330,h+0.18f,AIRPORT_Z+210},
           {0,1,0},10,0,0,8,8,0.48f,0.49f,0.50f);
    box(out,{AIRPORT_X+400,h+8,AIRPORT_Z+165},{110,16,78},8,0,0.50f,0.54f,0.58f);
    box(out,{AIRPORT_X+400,h+16.2f,AIRPORT_Z+165},{112,0.8f,80},9,0,0.22f,0.25f,0.29f);
    box(out,{AIRPORT_X+260,h+14,AIRPORT_Z+90},{18,28,18},7,0,0.48f,0.52f,0.56f);
    box(out,{AIRPORT_X+260,h+29,AIRPORT_Z+90},{24,2,24},6,0.2f,0.18f,0.66f,0.78f);
}

inline void landmarkChunk(std::vector<Vertex>& out,int ci,int cj) {
    const float x0=ci*CHUNK,z0=cj*CHUNK;
    const int imin=static_cast<int>(std::floor(x0/1400.0f))-1,imax=static_cast<int>(std::floor((x0+CHUNK)/1400.0f))+1;
    const int jmin=static_cast<int>(std::floor(z0/1400.0f))-1,jmax=static_cast<int>(std::floor((z0+CHUNK)/1400.0f))+1;
    for(int i=imin;i<=imax;++i) for(int j=jmin;j<=jmax;++j) {
        const float x=(i+0.2f+0.6f*hash(i,j,1))*1400.0f;
        const float z=(j+0.2f+0.6f*hash(i,j,2))*1400.0f;
        if(x<x0||x>=x0+CHUNK||z<z0||z>=z0+CHUNK) continue;
        if(std::abs(x-CITY_X)<CITY_HALF+100&&std::abs(z-CITY_Z)<CITY_HALF+100) continue;
        const float h=height(x,z);
        box(out,{x,h+18,z},{3.2f,36,3.2f},6,0,0.35f,0.38f,0.40f);
        box(out,{x,h+37,z},{12,2,12},6,0.15f,0.30f,0.34f,0.38f);
        sphere(out,{x,h+42,z},{3.3f,3.3f,3.3f},6,6,8,1.5f,1.0f,0.28f,0.12f);
    }
}

inline void vegetationChunk(std::vector<Vertex>& out,std::vector<WorldCollider>& colliders,int ci,int cj) {
    const float x0=ci*CHUNK,z0=cj*CHUNK;
    const float treeDensity[12]={0.55f,0.12f,0.50f,0.06f,0.10f,0.15f,0.40f,0.30f,0.15f,0.07f,0.14f,0.01f};
    const float rockDensity[12]={0.03f,0.03f,0.04f,0.20f,0.05f,0.20f,0.03f,0.02f,0.35f,0.12f,0.01f,0.05f};
    uint32_t seed=static_cast<uint32_t>(ci*73856093u)^static_cast<uint32_t>(cj*19349663u)^7u;
    for(int gz=0;gz<6;++gz) for(int gx=0;gx<6;++gx) {
        const float x=x0+(gx+rnd(seed))*CHUNK/6.0f;
        const float z=z0+(gz+rnd(seed))*CHUNK/6.0f;
        const float h=height(x,z);
        if(h<1.3f) continue;
        const RoadHit road=nearestRoad(x,z);
        if(road.distance<roadWidth(road.axis,road.k)+9.0f) continue;
        if(std::abs(x-CITY_X)<CITY_HALF+35&&std::abs(z-CITY_Z)<CITY_HALF+35) continue;
        if(std::abs(x-AIRPORT_X)<AIRPORT_HALF_LENGTH+110&&std::abs(z-AIRPORT_Z)<AIRPORT_HALF_WIDTH+110) continue;
        if(std::abs(height(x+3,z)-h)>2||std::abs(height(x,z+3)-h)>2) continue;
        const int b=biome(x,z,h);
        const float r1=rnd(seed),r2=rnd(seed),r3=rnd(seed),r4=rnd(seed);
        if(r1<rockDensity[b]) {
            const float s=(b==3||b==5||b==8)&&r4>0.92f?2.2f:0.55f+r4*1.3f;
            addRockAt(out,x,z,s,h);
            colliders.push_back({x,z,s*0.9f,s*0.9f});
            continue;
        }
        if(r2<treeDensity[b]) {
            const float scale=0.75f+0.5f*r3;
            colliders.push_back({x,z,1.8f*scale,1.8f*scale});
            if(b==3||b==4||b==8) {
                // Arid and volcanic plants use a narrow trunk with sparse branches.
                box(out,{x,h+2.2f*scale,z},{0.42f*scale,4.4f*scale,0.42f*scale},2,0,0.48f,0.42f,0.30f);
                box(out,{x+0.75f*scale,h+2.2f*scale,z},{1.65f*scale,0.28f*scale,0.28f*scale},3,0,0.28f,0.38f,0.20f);
                box(out,{x-0.70f*scale,h+2.8f*scale,z},{1.45f*scale,0.28f*scale,0.28f},3,0,0.28f,0.38f,0.20f);
            } else {
                const float canopy=(b==0||b==2)?1.0f:0.78f;
                addTreeAt(out,x,z,scale*4.4f*canopy,h);
            }
        }
    }
}

inline void buildChunk(std::vector<Vertex>& out,std::vector<Vertex>& water,std::vector<WorldCollider>& colliders,int ci,int cj) {
    terrainChunk(out,ci,cj);
    waterChunk(water,ci,cj);
    roadChunk(out,ci,cj);
    vegetationChunk(out,colliders,ci,cj);
    cityChunk(out,colliders,ci,cj);
    hubChunk(out,colliders,ci,cj);
    airportChunk(out,ci,cj);
    landmarkChunk(out,ci,cj);
}
inline void rebuildWorld(GameState& game) {
    std::vector<Vertex> mesh;
    std::vector<Vertex> water;
    std::vector<WorldCollider> colliders;
    mesh.reserve(700000);
    water.reserve(30000);
    colliders.reserve(1800);
    const int cx=static_cast<int>(std::floor(game.worldX/CHUNK));
    const int cz=static_cast<int>(std::floor(game.worldZ/CHUNK));
    for(int j=-RADIUS;j<=RADIUS;++j)
        for(int i=-RADIUS;i<=RADIUS;++i)
            buildChunk(mesh,water,colliders,cx+i,cz+j);
    game.worldVertices.swap(mesh);
    game.worldWaterVertices.swap(water);
    game.worldColliders.swap(colliders);
    game.worldChunkX=cx; game.worldChunkZ=cz; game.worldDirty=false;
    LOGI("Open world streamed: centre chunk %d,%d | %zu vertices | 7x7 chunks",
         cx,cz,game.worldVertices.size());
}
inline void ensureWorld(GameState& game) {
    const int cx=static_cast<int>(std::floor(game.worldX/CHUNK));
    const int cz=static_cast<int>(std::floor(game.worldZ/CHUNK));
    if(game.worldDirty||cx!=game.worldChunkX||cz!=game.worldChunkZ) rebuildWorld(game);
}
inline void drawWorld(GameState& game,const Mat4& projection,const Mat4& view) {
    ensureWorld(game);
    if(game.worldVertices.empty()) return;
    const bool createdVbo=(game.worldVbo==0);
    if(createdVbo) glGenBuffers(1,&game.worldVbo);
    glBindBuffer(GL_ARRAY_BUFFER,game.worldVbo);
    if(createdVbo||game.worldUploadedChunkX!=game.worldChunkX||game.worldUploadedChunkZ!=game.worldChunkZ||
       game.worldUploadedCount!=game.worldVertices.size()) {
        glBufferData(GL_ARRAY_BUFFER,static_cast<GLsizeiptr>(game.worldVertices.size()*sizeof(Vertex)),
                     game.worldVertices.data(),GL_STATIC_DRAW);
        game.worldUploadedChunkX=game.worldChunkX;
        game.worldUploadedChunkZ=game.worldChunkZ;
        game.worldUploadedCount=game.worldVertices.size();
    }
    glUseProgram(game.program);
    glUniformMatrix4fv(game.locProjection,1,GL_FALSE,projection.m);
    glUniformMatrix4fv(game.locView,1,GL_FALSE,view.m);
    glUniform1f(game.locTime,game.timeSeconds);
    const float sunAngle=(game.timeOfDay-6.0f)*PI/12.0f;
    const Vec3 sunWorld=normalise({std::cos(sunAngle),std::max(0.08f,std::sin(sunAngle)),0.32f});
    const Vec3 sunView=normalise({view.m[0]*sunWorld.x+view.m[4]*sunWorld.y+view.m[8]*sunWorld.z,
                                  view.m[1]*sunWorld.x+view.m[5]*sunWorld.y+view.m[9]*sunWorld.z,
                                  view.m[2]*sunWorld.x+view.m[6]*sunWorld.y+view.m[10]*sunWorld.z});
    const float daylight=0.48f+0.52f*std::max(0.0f,std::sin(sunAngle));
    glUniform3f(game.locSunDirection,sunView.x,sunView.y,sunView.z);
    glUniform3f(game.locSunColour,1.0f,0.76f+0.21f*daylight,0.56f+0.37f*daylight);
    glUniform1i(game.locTexture,0);
    glUniform1i(game.locNormalTexture,1);
    glUniform1i(game.locOrmTexture,2);
    glUniform1i(game.locHeightTexture,3);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D,game.atlas);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D,game.normalAtlas?game.normalAtlas:game.atlas);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D,game.ormAtlas?game.ormAtlas:game.atlas);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D,game.heightAtlas?game.heightAtlas:game.atlas);
    glActiveTexture(GL_TEXTURE0);
    const GLsizei stride=static_cast<GLsizei>(sizeof(Vertex));
    glEnableVertexAttribArray(0);glEnableVertexAttribArray(1);glEnableVertexAttribArray(2);
    glEnableVertexAttribArray(3);glEnableVertexAttribArray(4);glEnableVertexAttribArray(5);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,px)));
    glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,nx)));
    glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,u)));
    glVertexAttribPointer(3,1,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,material)));
    glVertexAttribPointer(4,4,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,cr)));
    glVertexAttribPointer(5,1,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,emission)));
    glEnable(GL_DEPTH_TEST);
    glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(game.worldVertices.size()));
    for(GLuint i=0;i<6;++i) glDisableVertexAttribArray(i);

    // Copy opaque colour before the transparent lake pass. The water shader
    // distorts this image with animated surface normals for screen-space refraction.
    if(!game.worldWaterVertices.empty()&&game.waterSceneTexture) {
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D,game.waterSceneTexture);
        glCopyTexSubImage2D(GL_TEXTURE_2D,0,0,0,0,0,game.width,game.height);
        glUseProgram(game.program);
        glUniformMatrix4fv(game.locProjection,1,GL_FALSE,projection.m);
        glUniformMatrix4fv(game.locView,1,GL_FALSE,view.m);
        glUniform1f(game.locTime,game.timeSeconds);
        const float sunAngle=(game.timeOfDay-6.0f)*PI/12.0f;
        const Vec3 sunWorld=normalise({std::cos(sunAngle),std::max(0.08f,std::sin(sunAngle)),0.32f});
        const Vec3 sunView=normalise({view.m[0]*sunWorld.x+view.m[4]*sunWorld.y+view.m[8]*sunWorld.z,
                                      view.m[1]*sunWorld.x+view.m[5]*sunWorld.y+view.m[9]*sunWorld.z,
                                      view.m[2]*sunWorld.x+view.m[6]*sunWorld.y+view.m[10]*sunWorld.z});
        const float daylight=0.48f+0.52f*std::max(0.0f,std::sin(sunAngle));
        glUniform3f(game.locSunDirection,sunView.x,sunView.y,sunView.z);
        glUniform3f(game.locSunColour,1.0f,0.76f+0.21f*daylight,0.56f+0.37f*daylight);
        glUniform1i(game.locTexture,0);
        glUniform1i(game.locNormalTexture,1);
        glUniform1i(game.locOrmTexture,2);
        glUniform1i(game.locHeightTexture,3);
        glUniform1i(game.locSceneTexture,4);
        glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,game.atlas);
        glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,game.normalAtlas?game.normalAtlas:game.atlas);
        glActiveTexture(GL_TEXTURE2);glBindTexture(GL_TEXTURE_2D,game.ormAtlas?game.ormAtlas:game.atlas);
        glActiveTexture(GL_TEXTURE3);glBindTexture(GL_TEXTURE_2D,game.heightAtlas?game.heightAtlas:game.atlas);
        glActiveTexture(GL_TEXTURE4);glBindTexture(GL_TEXTURE_2D,game.waterSceneTexture);
        if(!game.worldWaterVbo) glGenBuffers(1,&game.worldWaterVbo);
        glBindBuffer(GL_ARRAY_BUFFER,game.worldWaterVbo);
        if(game.worldWaterUploadedChunkX!=game.worldChunkX||
           game.worldWaterUploadedChunkZ!=game.worldChunkZ||
           game.worldWaterUploadedCount!=game.worldWaterVertices.size()) {
            glBufferData(GL_ARRAY_BUFFER,
                         static_cast<GLsizeiptr>(game.worldWaterVertices.size()*sizeof(Vertex)),
                         game.worldWaterVertices.data(),GL_STATIC_DRAW);
            game.worldWaterUploadedChunkX=game.worldChunkX;
            game.worldWaterUploadedChunkZ=game.worldChunkZ;
            game.worldWaterUploadedCount=game.worldWaterVertices.size();
        }
        glEnableVertexAttribArray(0);glEnableVertexAttribArray(1);glEnableVertexAttribArray(2);
        glEnableVertexAttribArray(3);glEnableVertexAttribArray(4);glEnableVertexAttribArray(5);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,px)));
        glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,nx)));
        glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,u)));
        glVertexAttribPointer(3,1,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,material)));
        glVertexAttribPointer(4,4,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,cr)));
        glVertexAttribPointer(5,1,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,emission)));
        glEnable(GL_BLEND);glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glEnable(GL_DEPTH_TEST);glDepthMask(GL_TRUE);
        glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(game.worldWaterVertices.size()));
        glDisable(GL_BLEND);
        for(GLuint i=0;i<6;++i) glDisableVertexAttribArray(i);
        glActiveTexture(GL_TEXTURE0);
    }
}
inline void appendAutomotiveDetails(std::vector<Vertex>& out,const GameState& game,
                                     float ground,float cs,float sn) {
    std::vector<Vertex> detail;
    detail.reserve(2400);
    // Exterior trim and aero pieces inspired by the original v12 vehicle builders.
    box(detail,{0.0f,0.02f,2.17f},{1.52f,0.12f,0.25f},6,0.0f,0.045f,0.052f,0.060f);
    box(detail,{0.0f,0.10f,2.22f},{1.02f,0.18f,0.10f},6,0.0f,0.025f,0.030f,0.036f);
    box(detail,{0.0f,-0.20f,-2.17f},{1.60f,0.13f,0.22f},6,0.0f,0.035f,0.040f,0.046f);
    box(detail,{0.0f,-0.27f,-2.24f},{0.92f,0.08f,0.12f},6,0.0f,0.018f,0.020f,0.024f);
    for(float side : {-1.0f,1.0f}) {
        box(detail,{side*0.58f,0.12f,2.27f},{0.34f,0.13f,0.08f},6,1.45f,1.0f,0.84f,0.56f);
        box(detail,{side*0.58f,0.13f,-2.25f},{0.35f,0.12f,0.08f},6,1.05f,0.95f,0.035f,0.025f);
        box(detail,{side*1.02f,-0.17f,0.0f},{0.15f,0.11f,2.55f},6,0.0f,0.035f,0.040f,0.048f);
        box(detail,{side*0.98f,0.37f,1.05f},{0.16f,0.16f,0.28f},6,0.0f,0.055f,0.062f,0.070f);
        box(detail,{side*1.08f,0.39f,1.05f},{0.06f,0.10f,0.18f},5,0.0f,0.14f,0.22f,0.28f);
        box(detail,{side*1.01f,0.46f,0.12f},{0.035f,0.055f,0.30f},11,0.0f,0.58f,0.60f,0.62f);
        // Brake discs and calipers sit just inside the source wheel meshes.
        for(float axleZ : {-1.43f,1.43f}) {
            cylinderX(detail,side*0.90f,0.30f,axleZ,0.255f,0.045f,11,24);
            box(detail,{side*0.90f,0.31f,axleZ+0.17f},{0.11f,0.22f,0.12f},6,0.0f,0.48f,0.12f,0.055f);
        }
    }
    // Fine front/rear badges, plate and a restrained hood crease.
    box(detail,{0.0f,0.04f,2.285f},{0.28f,0.035f,0.025f},11,0.0f,0.48f,0.52f,0.55f);
    box(detail,{0.0f,0.12f,-2.285f},{0.38f,0.12f,0.025f},6,0.0f,0.72f,0.75f,0.76f);
    for(const Vertex& source:detail) {
        Vertex v=source;
        const float lx=source.px,lz=source.pz;
        const float nx=source.nx,nz=source.nz;
        v.px=game.worldX+cs*lx+sn*lz;
        v.py=ground+source.py;
        v.pz=game.worldZ-sn*lx+cs*lz;
        v.nx=cs*nx+sn*nz;
        v.nz=-sn*nx+cs*nz;
        out.push_back(v);
    }
}

inline void appendModernVehicleLights(std::vector<Vertex>& out,const GameState& game,
                                         float ground,float yOffset,float cs,float sn) {
    std::vector<Vertex> lamps;
    for(float side : {-1.0f,1.0f}) {
        box(lamps,{side*0.57f,0.10f,1.92f},{0.34f,0.09f,0.035f},6,1.55f,1.0f,0.88f,0.66f);
        box(lamps,{side*0.59f,0.02f,-1.92f},{0.36f,0.10f,0.035f},6,1.20f,0.96f,0.025f,0.018f);
        box(lamps,{side*0.59f,0.02f,-1.94f},{0.10f,0.055f,0.025f},6,1.35f,1.0f,0.12f,0.04f);
    }
    for(const Vertex& source:lamps) {
        Vertex v=source;
        const float lx=source.px,lz=source.pz;
        const float nx=source.nx,nz=source.nz;
        v.px=game.worldX+cs*lx+sn*lz;
        v.py=ground+source.py+yOffset;
        v.pz=game.worldZ-sn*lx+cs*lz;
        v.nx=cs*nx+sn*nz;
        v.nz=-sn*nx+cs*nz;
        out.push_back(v);
    }
}

inline void buildPlayer(std::vector<Vertex>& out,const GameState& game) {
    const float cs=std::cos(game.yaw),sn=std::sin(game.yaw);
    const float ground=height(game.worldX,game.worldZ);
    const int selected=std::clamp(game.selectedVehicle,0,4);
    const NativeVehicleMesh& vehicle=game.originalVehicles[static_cast<size_t>(selected)];
    float vehicleYOffset=0.0f;
    if(selected==4&&vehicle.loaded) {
        for(size_t wheel=0;wheel<4;++wheel)
            vehicleYOffset=std::max(vehicleYOffset,vehicle.wheelRadii[wheel]-vehicle.wheelCentres[wheel].y);
    }
    if(vehicle.loaded) {
        auto appendBody=[&](const Vertex& source) {
            Vertex v=source;
            const float lx=source.px,lz=-source.pz;
            const float nx=source.nx,nz=-source.nz;
            v.px=game.worldX+cs*lx+sn*lz;
            v.py=ground+source.py+vehicleYOffset;
            v.pz=game.worldZ-sn*lx+cs*lz;
            v.nx=cs*nx+sn*nz;
            v.nz=-sn*nx+cs*nz;
            out.push_back(v);
        };
        for(const Vertex& v:vehicle.body) appendBody(v);
        const float spinC=std::cos(game.wheelRotation),spinS=std::sin(game.wheelRotation);
        for(size_t wheel=0;wheel<4;++wheel) {
            const Vec3 centre=vehicle.wheelCentres[wheel];
            const float steerAngle=(selected==4&&wheel<2)?game.steering*0.42f:0.0f;
            const float steerC=std::cos(steerAngle),steerS=std::sin(steerAngle);
            for(const Vertex& source:vehicle.wheels[wheel]) {
                Vertex v=source;
                const float localY=spinC*source.py+spinS*source.pz;
                const float localZ=-spinS*source.py+spinC*source.pz;
                const float rawX=centre.x+source.px;
                const float rawZ=centre.z+localZ;
                const float lx=steerC*rawX+steerS*rawZ;
                const float ly=centre.y+localY;
                const float lz=-( -steerS*rawX+steerC*rawZ );
                const float ny=spinC*source.ny+spinS*source.nz;
                const float rawNormalZ=-( -spinS*source.ny+spinC*source.nz );
                const float normalX=steerC*source.nx+steerS*rawNormalZ;
                const float normalZ=-steerS*source.nx+steerC*rawNormalZ;
                v.px=game.worldX+cs*lx+sn*lz;
                v.py=ground+ly+vehicleYOffset;
                v.pz=game.worldZ-sn*lx+cs*lz;
                v.nx=cs*normalX+sn*normalZ;
                v.ny=ny;
                v.nz=-sn*normalX+cs*normalZ;
                out.push_back(v);
            }
        }
        if(selected<4) appendAutomotiveDetails(out,game,ground,cs,sn);
        else appendModernVehicleLights(out,game,ground,vehicleYOffset,cs,sn);
    } else {
        const size_t first=out.size();
        addCar(out,0.0f,0.0f,1.12f,true,0.62f,0.035f,0.055f);
        for(size_t i=first;i<out.size();++i) {
            Vertex& v=out[i];
            const float lx=v.px,lz=v.pz;
            v.px=game.worldX+cs*lx+sn*lz;
            v.pz=game.worldZ-sn*lx+cs*lz;
            const float nx=v.nx,nz=v.nz;
            v.nx=cs*nx+sn*nz;v.nz=-sn*nx+cs*nz;
            v.py+=ground;
        }
    }
    sphere(out,{game.worldX,ground+0.035f,game.worldZ},{1.25f,0.035f,2.0f},0,5,9,
           0,0.20f,0.20f,0.22f);
}
inline void updateDriving(GameState& game,float dt) {
    game.timeSeconds+=dt;
    game.timeOfDay=std::fmod(game.timeOfDay+dt*0.03f,24.0f);
    const float ground=height(game.worldX,game.worldZ);
    const int b=biome(game.worldX,game.worldZ,ground);
    game.currentBiome=b;
    const float grip=surfaceGrip(game.worldX,game.worldZ);
    const float forwardX=-std::sin(game.yaw),forwardZ=-std::cos(game.yaw);
    const float rightX=std::cos(game.yaw),rightZ=-std::sin(game.yaw);
    float forwardSpeed=game.velocityX*forwardX+game.velocityZ*forwardZ;
    float lateral=game.velocityX*rightX+game.velocityZ*rightZ;
    const float maxSpeed=78.0f;
    if(game.throttle&&!game.brake) forwardSpeed+=13.5f*dt;
    if(game.brake) forwardSpeed-=22.0f*dt;
    const float rolling=game.throttle?0.12f:0.55f;
    forwardSpeed*=std::exp(-rolling*dt-0.0019f*std::abs(forwardSpeed)*dt);
    forwardSpeed=std::clamp(forwardSpeed,-9.0f,maxSpeed);
    const float steerFactor=0.10f+std::min(1.0f,std::abs(forwardSpeed)/24.0f)*0.95f;
    if(std::abs(forwardSpeed)>0.4f)
        game.yaw+=game.steering*steerFactor*dt*(forwardSpeed<0?-1.0f:1.0f);
    lateral*=std::exp(-(2.2f+grip*7.0f)*dt);
    game.velocityX=forwardX*forwardSpeed+rightX*lateral;
    game.velocityZ=forwardZ*forwardSpeed+rightZ*lateral;
    game.worldX+=game.velocityX*dt;
    game.worldZ+=game.velocityZ*dt;

    // Resolve car-vs-world contacts in the streamed chunk set.
    // The car footprint is expanded around trees, rocks, garages and city buildings.
    for(const WorldCollider& obstacle:game.worldColliders) {
        const float hx=obstacle.halfX+1.18f;
        const float hz=obstacle.halfZ+1.92f;
        const float dx=game.worldX-obstacle.x;
        const float dz=game.worldZ-obstacle.z;
        if(std::abs(dx)>=hx||std::abs(dz)>=hz) continue;
        const float px=hx-std::abs(dx),pz=hz-std::abs(dz);
        if(px<pz) {
            const float sign=dx>=0.0f?1.0f:-1.0f;
            game.worldX=obstacle.x+sign*hx;
            if(game.velocityX*sign<0.0f) game.velocityX=-game.velocityX*0.12f;
            game.velocityZ*=0.72f;
        } else {
            const float sign=dz>=0.0f?1.0f:-1.0f;
            game.worldZ=obstacle.z+sign*hz;
            if(game.velocityZ*sign<0.0f) game.velocityZ=-game.velocityZ*0.12f;
            game.velocityX*=0.72f;
        }
    }
    game.speed=std::hypot(game.velocityX,game.velocityZ);
    const int activeVehicle=std::clamp(game.selectedVehicle,0,4);
    const NativeVehicleMesh& wheelModel=game.originalVehicles[static_cast<size_t>(activeVehicle)];
    const float wheelRadius=(wheelModel.loaded&&wheelModel.wheelRadii[0]>0.1f)?wheelModel.wheelRadii[0]:0.291f;
    game.wheelRotation=std::fmod(game.wheelRotation+game.speed*dt/wheelRadius,6.2831853f);
    game.carOffset=0.0f;
    game.worldDistance=std::hypot(game.worldX,game.worldZ);
    game.currentElevation=height(game.worldX,game.worldZ);
}
inline Vec3 cameraForward(const GameState& game) {
    return {-std::sin(game.yaw),0.0f,-std::cos(game.yaw)};
}

} // namespace sw
