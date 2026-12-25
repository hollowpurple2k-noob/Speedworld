#include <android/log.h>
#include <android/input.h>
#include <android/native_window.h>
#include <android/asset_manager.h>
#include <android_native_app_glue.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#define LOG_TAG "SpeedworldNative"
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

namespace {

constexpr float PI = 3.14159265358979323846f;
constexpr float ROAD_HALF_WIDTH = 5.2f;

struct Vec3 {
    float x, y, z;
};

Vec3 operator+(Vec3 a, Vec3 b) { return {a.x+b.x, a.y+b.y, a.z+b.z}; }
Vec3 operator-(Vec3 a, Vec3 b) { return {a.x-b.x, a.y-b.y, a.z-b.z}; }
Vec3 operator*(Vec3 a, float s) { return {a.x*s, a.y*s, a.z*s}; }
float dot(Vec3 a, Vec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
Vec3 normalise(Vec3 v) {
    const float length = std::sqrt(std::max(0.000001f, dot(v,v)));
    return v * (1.0f / length);
}

struct Mat4 { float m[16]{}; };

Mat4 identityMatrix() {
    Mat4 r{};
    r.m[0]=r.m[5]=r.m[10]=r.m[15]=1.0f;
    return r;
}

Mat4 multiply(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int c=0;c<4;++c)
        for (int row=0;row<4;++row)
            for (int k=0;k<4;++k)
                r.m[c*4+row] += a.m[k*4+row] * b.m[c*4+k];
    return r;
}

Mat4 translationMatrix(float x,float y,float z) {
    Mat4 r=identityMatrix(); r.m[12]=x; r.m[13]=y; r.m[14]=z; return r;
}
Mat4 rotationYMatrix(float angle) {
    Mat4 r=identityMatrix(); const float c=std::cos(angle),s=std::sin(angle);
    r.m[0]=c; r.m[2]=-s; r.m[8]=s; r.m[10]=c; return r;
}
Mat4 rotationXMatrix(float angle) {
    Mat4 r=identityMatrix(); const float c=std::cos(angle),s=std::sin(angle);
    r.m[5]=c; r.m[6]=s; r.m[9]=-s; r.m[10]=c; return r;
}

Mat4 perspective(float fovDegrees, float aspect, float nearPlane, float farPlane) {
    Mat4 r{};
    const float f = 1.0f/std::tan(fovDegrees*PI/360.0f);
    r.m[0]=f/std::max(0.2f,aspect);
    r.m[5]=f;
    r.m[10]=(farPlane+nearPlane)/(nearPlane-farPlane);
    r.m[11]=-1.0f;
    r.m[14]=(2.0f*farPlane*nearPlane)/(nearPlane-farPlane);
    return r;
}

Mat4 lookAt(Vec3 eye, Vec3 centre, Vec3 up) {
    const Vec3 f = normalise(centre-eye);
    const Vec3 s = normalise(cross(f,up));
    const Vec3 u = cross(s,f);
    Mat4 r = identityMatrix();
    r.m[0]=s.x; r.m[4]=s.y; r.m[8]=s.z;
    r.m[1]=u.x; r.m[5]=u.y; r.m[9]=u.z;
    r.m[2]=-f.x; r.m[6]=-f.y; r.m[10]=-f.z;
    r.m[12]=-dot(s,eye);
    r.m[13]=-dot(u,eye);
    r.m[14]=dot(f,eye);
    return r;
}

struct Vertex {
    float px,py,pz;
    float nx,ny,nz;
    float u,v;
    float material;
    float cr,cg,cb,ca;
    float emission;
};

struct WorldCollider {
    float x=0.0f, z=0.0f;
    float halfX=1.0f, halfZ=1.0f;
};

struct NativeVehicleMesh {
    std::vector<Vertex> body;
    std::array<std::vector<Vertex>,4> wheels;
    std::array<Vec3,4> wheelCentres{};
    std::array<float,4> wheelRadii{};
    bool loaded=false;
};

struct GameState {
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLSurface surface = EGL_NO_SURFACE;
    EGLContext context = EGL_NO_CONTEXT;
    GLuint program = 0;
    GLuint vbo = 0;
    GLuint atlas = 0;
    GLuint normalAtlas = 0;
    GLuint ormAtlas = 0;
    GLuint heightAtlas = 0;
    GLuint waterSceneTexture = 0;
    GLuint premiumAlbedoAtlas = 0, premiumNormalAtlas = 0, premiumOrmAtlas = 0;
    GLuint premiumBodyVbo = 0;
    std::array<GLuint,4> premiumWheelVbos{};
    size_t premiumBodyVertexCount = 0;
    std::array<size_t,4> premiumWheelVertexCounts{};
    float premiumVehicleYOffset = 0.0f;
    AAssetManager* assetManager = nullptr;
    NativeVehicleMesh premiumVehicle;
    GLuint worldWaterVbo = 0;
    size_t worldWaterUploadedCount = 0;
    int worldWaterUploadedChunkX = 999998, worldWaterUploadedChunkZ = 999998;
    GLuint postBrightProgram = 0;
    GLuint postBlurProgram = 0;
    GLuint postCompositeProgram = 0;
    GLuint sceneFramebuffer = 0;
    GLuint sceneColorTexture = 0;
    GLuint sceneDepthBuffer = 0;
    GLuint bloomFramebuffer = 0;
    GLuint bloomTexture = 0;
    GLuint blurFramebuffer = 0;
    GLuint blurTexture = 0;
    GLuint postVbo = 0;
    int bloomWidth = 1;
    int bloomHeight = 1;
    bool postReady = false;
    GLint locPosition = -1;
    GLint locNormal = -1;
    GLint locUV = -1;
    GLint locMaterial = -1;
    GLint locColor = -1;
    GLint locEmission = -1;
    GLint locProjection = -1;
    GLint locView = -1;
    GLint locModel = -1;
    GLint locVehicleMode = -1;
    GLint locTime = -1;
    GLint locTexture = -1;
    GLint locNormalTexture = -1;
    GLint locOrmTexture = -1;
    GLint locHeightTexture = -1;
    GLint locSunDirection = -1;
    GLint locSunColour = -1;
    GLint locSceneTexture = -1;
    int width = 1;
    int height = 1;
    bool animating = false;
    bool throttle = false;
    bool brake = false;
    bool vehicleSelectTouch = false;
    float steering = 0.0f;
    float carOffset = 0.0f;
    float speed = 0.0f;
    float worldDistance = 0.0f;
    float timeSeconds = 0.0f;
    // Open-world simulation state. Speed is metres/second; position is world-space metres.
    GLuint worldVbo = 0;
    std::vector<Vertex> worldVertices;
    std::vector<Vertex> worldWaterVertices;
    std::vector<WorldCollider> worldColliders;
    int worldChunkX = 999999, worldChunkZ = 999999;
    int worldUploadedChunkX = 999998, worldUploadedChunkZ = 999998;
    size_t worldUploadedCount = 0;
    bool worldDirty = true;
    float worldX = 0.0f, worldZ = 0.0f, yaw = 0.0f;
    float velocityX = 0.0f, velocityZ = 0.0f;
    float currentElevation = 0.0f, timeOfDay = 9.0f;
    int currentBiome = 1;
    std::array<NativeVehicleMesh,5> originalVehicles;
    int selectedVehicle = 0;
    float wheelRotation = 0.0f;
    std::chrono::steady_clock::time_point previousFrame;
};

void vertex(std::vector<Vertex>& out, Vec3 p, Vec3 n, float u, float v,
            float material, float cr=1.0f, float cg=1.0f, float cb=1.0f,
            float ca=1.0f, float emission=0.0f) {
    out.push_back({p.x,p.y,p.z,n.x,n.y,n.z,u,v,material,cr,cg,cb,ca,emission});
}

void triangle(std::vector<Vertex>& out, Vec3 a, Vec3 b, Vec3 c, Vec3 n,
              float material, float emission=0.0f,
              float cr=1.0f, float cg=1.0f, float cb=1.0f) {
    vertex(out,a,n,0,0,material,cr,cg,cb,1,emission);
    vertex(out,b,n,1,0,material,cr,cg,cb,1,emission);
    vertex(out,c,n,1,1,material,cr,cg,cb,1,emission);
}

void quad(std::vector<Vertex>& out, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 n,
          float material, float repeatU=1.0f, float repeatV=1.0f,
          float emission=0.0f, float cr=1.0f, float cg=1.0f, float cb=1.0f) {
    vertex(out,a,n,0,0,material,cr,cg,cb,1,emission);
    vertex(out,b,n,repeatU,0,material,cr,cg,cb,1,emission);
    vertex(out,c,n,repeatU,repeatV,material,cr,cg,cb,1,emission);
    vertex(out,a,n,0,0,material,cr,cg,cb,1,emission);
    vertex(out,c,n,repeatU,repeatV,material,cr,cg,cb,1,emission);
    vertex(out,d,n,0,repeatV,material,cr,cg,cb,1,emission);
}

void box(std::vector<Vertex>& out, Vec3 c, Vec3 size, float material,
         float emission=0.0f, float cr=1, float cg=1, float cb=1) {
    const float x=size.x*0.5f, y=size.y*0.5f, z=size.z*0.5f;
    const Vec3 p000={c.x-x,c.y-y,c.z-z}, p001={c.x-x,c.y-y,c.z+z};
    const Vec3 p010={c.x-x,c.y+y,c.z-z}, p011={c.x-x,c.y+y,c.z+z};
    const Vec3 p100={c.x+x,c.y-y,c.z-z}, p101={c.x+x,c.y-y,c.z+z};
    const Vec3 p110={c.x+x,c.y+y,c.z-z}, p111={c.x+x,c.y+y,c.z+z};
    quad(out,p001,p101,p111,p011,{0,0,1},material,1,1,emission,cr,cg,cb);
    quad(out,p100,p000,p010,p110,{0,0,-1},material,1,1,emission,cr,cg,cb);
    quad(out,p000,p001,p011,p010,{-1,0,0},material,1,1,emission,cr,cg,cb);
    quad(out,p101,p100,p110,p111,{1,0,0},material,1,1,emission,cr,cg,cb);
    quad(out,p010,p011,p111,p110,{0,1,0},material,1,1,emission,cr,cg,cb);
    quad(out,p000,p100,p101,p001,{0,-1,0},material,1,1,emission,cr,cg,cb);
}

void sphere(std::vector<Vertex>& out, Vec3 centre, Vec3 scale, float material,
            int rings=7, int segments=10, float emission=0.0f,
            float cr=1, float cg=1, float cb=1) {
    for (int r=0;r<rings;++r) {
        const float lat0=-PI*0.5f+PI*static_cast<float>(r)/rings;
        const float lat1=-PI*0.5f+PI*static_cast<float>(r+1)/rings;
        for (int s=0;s<segments;++s) {
            const float lon0=2*PI*static_cast<float>(s)/segments;
            const float lon1=2*PI*static_cast<float>(s+1)/segments;
            auto point=[&](float lat,float lon) {
                return Vec3{std::cos(lat)*std::cos(lon),std::sin(lat),
                            std::cos(lat)*std::sin(lon)};
            };
            const Vec3 n00=point(lat0,lon0), n01=point(lat0,lon1);
            const Vec3 n10=point(lat1,lon0), n11=point(lat1,lon1);
            const Vec3 p00=centre+Vec3{n00.x*scale.x,n00.y*scale.y,n00.z*scale.z};
            const Vec3 p01=centre+Vec3{n01.x*scale.x,n01.y*scale.y,n01.z*scale.z};
            const Vec3 p10=centre+Vec3{n10.x*scale.x,n10.y*scale.y,n10.z*scale.z};
            const Vec3 p11=centre+Vec3{n11.x*scale.x,n11.y*scale.y,n11.z*scale.z};
            triangle(out,p00,p10,p11,normalise(n00+n10+n11),material,emission,cr,cg,cb);
            triangle(out,p00,p11,p01,normalise(n00+n11+n01),material,emission,cr,cg,cb);
        }
    }
}

void cone(std::vector<Vertex>& out, float x, float y, float z,
          float radius, float height, float material, int segments=9) {
    const Vec3 tip={x,y+height,z};
    for (int i=0;i<segments;++i) {
        const float a0=2*PI*i/segments, a1=2*PI*(i+1)/segments;
        const Vec3 p0={x+std::cos(a0)*radius,y,z+std::sin(a0)*radius};
        const Vec3 p1={x+std::cos(a1)*radius,y,z+std::sin(a1)*radius};
        triangle(out,p0,p1,tip,normalise(Vec3{std::cos((a0+a1)*0.5f),0.5f,
                                              std::sin((a0+a1)*0.5f)}),material);
        triangle(out,{x,y,z},p1,p0,{0,-1,0},material);
    }
}

void cylinderX(std::vector<Vertex>& out, float x, float y, float z,
               float radius, float width, float material, int segments=14) {
    for (int i=0;i<segments;++i) {
        const float a0=2*PI*i/segments, a1=2*PI*(i+1)/segments;
        const Vec3 p0={x-width*0.5f,y+std::cos(a0)*radius,z+std::sin(a0)*radius};
        const Vec3 p1={x-width*0.5f,y+std::cos(a1)*radius,z+std::sin(a1)*radius};
        const Vec3 q0={x+width*0.5f,y+std::cos(a0)*radius,z+std::sin(a0)*radius};
        const Vec3 q1={x+width*0.5f,y+std::cos(a1)*radius,z+std::sin(a1)*radius};
        const Vec3 n={0,std::cos((a0+a1)*0.5f),std::sin((a0+a1)*0.5f)};
        quad(out,p0,p1,q1,q0,n,material,1,1);
        triangle(out,{x-width*0.5f,y,z},p1,p0,{-1,0,0},material);
        triangle(out,{x+width*0.5f,y,z},q0,q1,{1,0,0},material);
    }
}

void addTree(std::vector<Vertex>& out, float x, float z, float size) {
    box(out,{x,size*0.52f,z},{size*0.16f,size*1.05f,size*0.16f},2);
    cone(out,x,size*0.62f,z,size*0.43f,size*0.78f,3,9);
    cone(out,x,size*1.00f,z,size*0.34f,size*0.72f,3,9);
    cone(out,x,size*1.35f,z,size*0.23f,size*0.58f,3,9);
    sphere(out,{x-size*0.25f,size*0.9f,z+size*0.1f},
           {size*0.18f,size*0.22f,size*0.18f},3,5,7);
}

void addRock(std::vector<Vertex>& out, float x, float z, float size) {
    sphere(out,{x,size*0.45f,z},{size,size*0.56f,size*0.78f},7,5,7,
           0,0.82f,0.84f,0.86f);
}

void addStreetLight(std::vector<Vertex>& out, float x, float z) {
    box(out,{x,3.1f,z},{0.13f,6.2f,0.13f},6);
    box(out,{x+(x<0?0.9f:-0.9f),6.1f,z},{1.9f,0.12f,0.14f},6);
    sphere(out,{x+(x<0?1.75f:-1.75f),6.0f,z},{0.20f,0.13f,0.20f},
           6,6,8,1.65f,1.0f,0.82f,0.52f);
}

void addCar(std::vector<Vertex>& out, float x, float z, float scale, bool player,
            float paintR, float paintG, float paintB) {
    const float y=0.62f*scale;
    const float w=1.05f*scale, l=2.15f*scale;
    // Lower shell, sculpted bonnet and rear deck.
    box(out,{x,y,z},{w*2.0f,0.48f*scale,l},4,0,paintR,paintG,paintB);
    box(out,{x,y+0.23f*scale,z-l*0.24f},{w*1.78f,0.23f*scale,l*0.43f},
        4,0,paintR*1.06f,paintG*1.06f,paintB*1.06f);
    box(out,{x,y+0.22f*scale,z+l*0.31f},{w*1.82f,0.22f*scale,l*0.30f},
        4,0,paintR*0.86f,paintG*0.86f,paintB*0.86f);
    // Cabin, windshield and rear glass.
    box(out,{x,y+0.61f*scale,z-l*0.02f},{w*1.48f,0.62f*scale,l*0.48f},5,
        0,0.55f,0.76f,0.86f);
    box(out,{x,y+0.96f*scale,z-l*0.02f},{w*1.52f,0.08f*scale,l*0.50f},
        4,0,paintR*0.82f,paintG*0.82f,paintB*0.82f);
    // Front/rear bumpers, grille and light clusters.
    box(out,{x,y-0.02f*scale,z-l*0.51f},{w*1.9f,0.18f*scale,0.12f*scale},6);
    box(out,{x,y-0.02f*scale,z+l*0.51f},{w*1.9f,0.18f*scale,0.12f*scale},6);
    box(out,{x,y+0.03f*scale,z-l*0.545f},{w*0.75f,0.13f*scale,0.025f*scale},6);
    for (float side : {-1.0f,1.0f}) {
        box(out,{x+side*w*0.70f,y+0.10f*scale,z-l*0.525f},
            {w*0.34f,0.14f*scale,0.035f*scale},6,player?1.25f:0.20f,
            1.0f,0.88f,0.62f);
        box(out,{x+side*w*0.70f,y+0.10f*scale,z+l*0.525f},
            {w*0.34f,0.12f*scale,0.035f*scale},6,0.55f,1.0f,0.12f,0.08f);
        // Four detailed tyre assemblies.
        for (float axleZ : {-0.34f,0.34f}) {
            cylinderX(out,x+side*w*0.91f,y-0.28f*scale,z+axleZ*l,
                      0.32f*scale,0.22f*scale,0,16);
            cylinderX(out,x+side*w*1.035f,y-0.28f*scale,z+axleZ*l,
                      0.17f*scale,0.035f*scale,6,12);
        }
        // Mirrors and door handles.
        box(out,{x+side*w*0.84f,y+0.36f*scale,z-l*0.10f},
            {0.20f*scale,0.12f*scale,0.18f*scale},6);
        box(out,{x+side*w*0.97f,y+0.18f*scale,z},
            {0.035f,0.045f*scale,0.32f*scale},6);
    }
}

#include "open_world.hpp"
#include "vehicle_model.hpp"

void buildTerrain(std::vector<Vertex>& v) {
    // Broad grass verge with subtle, individually shaded undulations.
    for (int side : {-1,1}) {
        for (int i=0;i<14;++i) {
            const float z0=-120.0f+i*9.5f;
            const float z1=z0+9.5f;
            const float x0=side*(ROAD_HALF_WIDTH+0.15f);
            const float x1=side*72.0f;
            const float h0=0.06f*std::sin(z0*0.11f);
            const float h1=0.06f*std::sin(z1*0.11f);
            quad(v,{x0, h0,z0},{x1,h0+0.05f,z0},
                   {x1,h1+0.05f,z1},{x0,h1,z1},{0,1,0},1,8,4);
        }

        // Faceted procedural mountain ridges behind the tree line.
        for (int i=0;i<11;++i) {
            const float z=-115.0f+i*10.0f;
            const float peakX=side*(27.0f+4.0f*std::sin(i*1.7f));
            const float peakY=10.0f+5.0f*std::sin(i*2.13f)+2.0f*std::cos(i*0.71f);
            const float edgeX=side*72.0f;
            triangle(v,{side*13.0f,0.2f,z+9.0f},{edgeX,0.2f,z+9.0f},
                       {peakX,peakY,z},{0.1f,0.8f,0.3f},7,0,0.63f,0.70f,0.72f);
            triangle(v,{side*13.0f,0.2f,z-1.0f},{peakX,peakY,z},
                       {edgeX,0.2f,z-1.0f},{0.1f,0.8f,0.3f},7,0,0.48f,0.57f,0.60f);
        }
    }
}

void buildRoad(std::vector<Vertex>& v, float distance) {
    quad(v,{-ROAD_HALF_WIDTH,0.0f,17.0f},{ROAD_HALF_WIDTH,0.0f,17.0f},
           {ROAD_HALF_WIDTH,0.0f,-135.0f},{-ROAD_HALF_WIDTH,0.0f,-135.0f},
           {0,1,0},0,2,42);
    // Shoulder strips and edge paint.
    for (float side : {-1.0f,1.0f}) {
        quad(v,{side*5.2f,0.018f,17},{side*5.55f,0.018f,17},
               {side*5.55f,0.018f,-135},{side*5.2f,0.018f,-135},
               {0,1,0},7,1,38);
        quad(v,{side*5.0f,0.025f,17},{side*5.08f,0.025f,17},
               {side*5.08f,0.025f,-135},{side*5.0f,0.025f,-135},
               {0,1,0},6,1,40);
    }
    for (int i=0;i<18;++i) {
        const float z=10.0f-std::fmod(i*8.0f+distance*0.75f,144.0f);
        quad(v,{-0.10f,0.032f,z},{0.10f,0.032f,z},
               {0.10f,0.032f,z-3.0f},{-0.10f,0.032f,z-3.0f},
               {0,1,0},6,1,1,0,0.88f,0.84f,0.68f);
    }
}

void buildEnvironment(std::vector<Vertex>& v, const GameState& game) {
    buildTerrain(v);
    buildRoad(v,game.worldDistance);

    for (int i=0;i<18;++i) {
        const float z=-8.0f-std::fmod(i*7.0f+game.worldDistance,112.0f);
        const float size=1.0f+0.24f*std::sin(i*2.1f);
        addTree(v,-(8.0f+0.4f*std::sin(i))*1.0f,z,size);
        addTree(v, (8.0f+0.4f*std::cos(i*1.3f)),z-2.2f,size*1.1f);
        if (i%2==0) {
            addRock(v,-(6.6f+0.7f*std::sin(i)),z-3.1f,0.55f);
            addRock(v, (6.7f+0.6f*std::cos(i)),z-5.0f,0.48f);
        }
        if (i%4==0) {
            addStreetLight(v,-7.1f,z-2.0f);
            addStreetLight(v, 7.1f,z-2.0f);
        }
    }

    // Guard rails, posts and reflectors.
    for (float side : {-1.0f,1.0f}) {
        box(v,{side*5.9f,0.82f,-53.0f},{0.12f,0.16f,116.0f},6);
        for (int i=0;i<24;++i) {
            const float z=-2.0f-i*4.8f;
            box(v,{side*5.9f,0.43f,z},{0.12f,0.86f,0.12f},6);
            if (i%2==0)
                box(v,{side*5.98f,0.91f,z},{0.025f,0.10f,0.24f},6,
                    0.32f,1.0f,0.70f,0.18f);
        }
    }

    // Roadside warning signs and lane-side delineators.
    for (float side : {-1.0f,1.0f}) {
        const float z=-33.0f;
        box(v,{side*7.0f,1.4f,z},{0.12f,2.8f,0.12f},6);
        box(v,{side*7.0f,3.05f,z},{1.1f,0.75f,0.10f},6,0,0.95f,0.82f,0.25f);
        for (int i=0;i<10;++i) {
            const float p=-3.0f-i*11.0f;
            box(v,{side*5.45f,0.34f,p},{0.16f,0.68f,0.18f},7,
                0.10f,0.96f,0.90f,0.62f);
        }
    }

    // Distant traffic adds scale and motion cues.
    addCar(v,-2.0f,-38.0f,0.78f,false,0.10f,0.28f,0.62f);
    addCar(v, 2.0f,-69.0f,0.80f,false,0.62f,0.62f,0.64f);
    addCar(v,-1.1f,-101.0f,0.74f,false,0.62f,0.12f,0.08f);
}

void buildPlayer(std::vector<Vertex>& v, const GameState& game) {
    addCar(v,game.carOffset*3.0f,1.4f,1.12f,true,0.62f,0.035f,0.055f);
    // Contact shadow under the car.
    sphere(v,{game.carOffset*3.0f,0.035f,1.4f},{1.25f,0.035f,2.0f},0,5,9,
           0,0.20f,0.20f,0.22f);
}

void buildTextureAtlas(GameState& game) {
    constexpr int W=256,H=256,TW=64,TH=128;
    std::vector<uint8_t> pixels(W*H*4);
    for (int mat=0;mat<8;++mat) {
        const int ox=(mat%4)*TW, oy=(mat/4)*TH;
        for (int y=0;y<TH;++y) for (int x=0;x<TW;++x) {
            const float n=std::sin((x*12.9898f+y*78.233f+mat*37.719f))*43758.5453f;
            const float noise=(n-std::floor(n))*1.0f;
            float r=0.2f,g=0.2f,b=0.2f;
            switch(mat) {
                case 0: r=0.105f+noise*0.12f; g=0.115f+noise*0.12f; b=0.125f+noise*0.13f; break;
                case 1: r=0.10f+noise*0.15f; g=0.27f+noise*0.34f; b=0.075f+noise*0.12f; break;
                case 2: r=0.20f+noise*0.20f; g=0.085f+noise*0.09f; b=0.035f+noise*0.05f; break;
                case 3: r=0.035f+noise*0.08f; g=0.20f+noise*0.28f; b=0.055f+noise*0.10f; break;
                case 4: r=0.42f+noise*0.10f; g=0.025f+noise*0.025f; b=0.045f+noise*0.035f; break;
                case 5: r=0.07f+noise*0.08f; g=0.22f+noise*0.12f; b=0.31f+noise*0.18f; break;
                case 6: r=0.28f+noise*0.32f; g=0.30f+noise*0.32f; b=0.32f+noise*0.32f; break;
                default:r=0.28f+noise*0.18f; g=0.31f+noise*0.17f; b=0.29f+noise*0.16f; break;
            }
            if (mat==0 && ((x*7+y*3)%97)<2) { r+=0.10f;g+=0.10f;b+=0.10f; }
            if (mat==1 && (y%19==0 || x%23==0)) { g*=0.74f; }
            if (mat==2 && (x%8==0)) { r*=0.62f;g*=0.60f;b*=0.56f; }
            if (mat==6 && (y%16==0)) { r*=0.72f;g*=0.72f;b*=0.72f; }
            const int idx=((oy+y)*W+(ox+x))*4;
            pixels[idx]=static_cast<uint8_t>(std::clamp(r,0.0f,1.0f)*255);
            pixels[idx+1]=static_cast<uint8_t>(std::clamp(g,0.0f,1.0f)*255);
            pixels[idx+2]=static_cast<uint8_t>(std::clamp(b,0.0f,1.0f)*255);
            pixels[idx+3]=255;
        }
    }
    glGenTextures(1,&game.atlas);
    glBindTexture(GL_TEXTURE_2D,game.atlas);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,W,H,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D,0);
}

bool loadRawMaterialTexture(AAssetManager* manager,const char* path,GLuint& texture) {
    if(!manager) return false;
    AAsset* asset=AAssetManager_open(manager,path,AASSET_MODE_BUFFER);
    if(!asset) { LOGE("PBR texture missing: %s",path); return false; }
    constexpr size_t expected=512u*512u*4u;
    const off_t length=AAsset_getLength(asset);
    if(length!=static_cast<off_t>(expected)) {
        LOGE("PBR texture has wrong size: %s (%lld)",path,static_cast<long long>(length));
        AAsset_close(asset); return false;
    }
    std::vector<uint8_t> pixels(expected);
    const int read=AAsset_read(asset,pixels.data(),expected);
    AAsset_close(asset);
    if(read!=static_cast<int>(expected)) { LOGE("PBR texture read failed: %s",path); return false; }
    glGenTextures(1,&texture);
    glBindTexture(GL_TEXTURE_2D,texture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,512,512,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D,0);
    return glGetError()==GL_NO_ERROR;
}

bool loadPbrMaterialAtlases(GameState& game,AAssetManager* manager) {
    GLuint albedo=0,normal=0,orm=0,height=0;
    const bool ok=loadRawMaterialTexture(manager,"materials/albedo.png.rgba",albedo)
        &&loadRawMaterialTexture(manager,"materials/normal.png.rgba",normal)
        &&loadRawMaterialTexture(manager,"materials/orm.png.rgba",orm)
        &&loadRawMaterialTexture(manager,"materials/height.png.rgba",height);
    if(!ok) {
        if(albedo) glDeleteTextures(1,&albedo);
        if(normal) glDeleteTextures(1,&normal);
        if(orm) glDeleteTextures(1,&orm);
        if(height) glDeleteTextures(1,&height);
        LOGE("PBR atlas load incomplete; retaining procedural fallback atlas");
        return false;
    }
    if(game.atlas) glDeleteTextures(1,&game.atlas);
    game.atlas=albedo; game.normalAtlas=normal; game.ormAtlas=orm; game.heightAtlas=height;
    LOGI("Loaded PBR atlas set: albedo + tangent normals + AO/roughness/metalness + height");
    return true;
}

bool loadRawVehicleAtlas(AAssetManager* manager,const char* path,GLuint& texture) {
    if(!manager) return false;
    constexpr int W=1024,H=2048;
    constexpr size_t expected=static_cast<size_t>(W)*H*4;
    AAsset* asset=AAssetManager_open(manager,path,AASSET_MODE_BUFFER);
    if(!asset) { LOGE("Premium vehicle atlas missing: %s",path); return false; }
    if(AAsset_getLength(asset)!=static_cast<off_t>(expected)) {
        LOGE("Premium vehicle atlas has invalid dimensions: %s",path);
        AAsset_close(asset); return false;
    }
    std::vector<uint8_t> pixels(expected);
    const int read=AAsset_read(asset,pixels.data(),expected);
    AAsset_close(asset);
    if(read!=static_cast<int>(expected)) return false;
    glGenTextures(1,&texture); glBindTexture(GL_TEXTURE_2D,texture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,W,H,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D,0);
    return glGetError()==GL_NO_ERROR;
}

void releasePremiumVehicleGpu(GameState& game) {
    if(game.premiumBodyVbo) glDeleteBuffers(1,&game.premiumBodyVbo);
    for(auto& b:game.premiumWheelVbos) if(b) glDeleteBuffers(1,&b);
    GLuint textures[]={game.premiumAlbedoAtlas,game.premiumNormalAtlas,game.premiumOrmAtlas};
    glDeleteTextures(3,textures);
    game.premiumBodyVbo=0; game.premiumWheelVbos.fill(0);
    game.premiumAlbedoAtlas=game.premiumNormalAtlas=game.premiumOrmAtlas=0;
    game.premiumBodyVertexCount=0; game.premiumWheelVertexCounts.fill(0);
    game.premiumVehicle=NativeVehicleMesh{};
}

bool activatePremiumVehicle(GameState& game,int index) {
    releasePremiumVehicleGpu(game);
    if(!sw::loadPremiumVehicle(game,game.assetManager,index)) return false;
    glGenBuffers(1,&game.premiumBodyVbo);
    glBindBuffer(GL_ARRAY_BUFFER,game.premiumBodyVbo);
    glBufferData(GL_ARRAY_BUFFER,static_cast<GLsizeiptr>(game.premiumVehicle.body.size()*sizeof(Vertex)),
                 game.premiumVehicle.body.data(),GL_STATIC_DRAW);
    game.premiumBodyVertexCount=game.premiumVehicle.body.size();
    for(size_t i=0;i<4;++i) {
        glGenBuffers(1,&game.premiumWheelVbos[i]);
        glBindBuffer(GL_ARRAY_BUFFER,game.premiumWheelVbos[i]);
        glBufferData(GL_ARRAY_BUFFER,static_cast<GLsizeiptr>(game.premiumVehicle.wheels[i].size()*sizeof(Vertex)),
                     game.premiumVehicle.wheels[i].data(),GL_STATIC_DRAW);
        game.premiumWheelVertexCounts[i]=game.premiumVehicle.wheels[i].size();
    }
    game.premiumVehicleYOffset=0.0f;
    for(size_t i=0;i<4;++i)
        game.premiumVehicleYOffset=std::max(game.premiumVehicleYOffset,
            game.premiumVehicle.wheelRadii[i]-game.premiumVehicle.wheelCentres[i].y);
    game.premiumVehicle.body.clear(); game.premiumVehicle.body.shrink_to_fit();
    for(auto& wheel:game.premiumVehicle.wheels){wheel.clear();wheel.shrink_to_fit();}
    char base[160]{},normal[160]{},orm[160]{};
    const char* slug=sw::premiumVehicleSlug(index);
    std::snprintf(base,sizeof(base),"materials/vehicles/%s_albedo.rgba",slug);
    std::snprintf(normal,sizeof(normal),"materials/vehicles/%s_normal.rgba",slug);
    std::snprintf(orm,sizeof(orm),"materials/vehicles/%s_orm.rgba",slug);
    const bool textures=loadRawVehicleAtlas(game.assetManager,base,game.premiumAlbedoAtlas)
        &&loadRawVehicleAtlas(game.assetManager,normal,game.premiumNormalAtlas)
        &&loadRawVehicleAtlas(game.assetManager,orm,game.premiumOrmAtlas);
    if(!textures) {
        releasePremiumVehicleGpu(game);
        LOGE("Premium vehicle texture load failed: %s",slug);
        return false;
    }
    game.selectedVehicle=index;
    glBindBuffer(GL_ARRAY_BUFFER,0);
    LOGI("Activated %s: %zu body vertices, 4 wheel meshes, separate 128px PBR material tiles",
         slug,game.premiumBodyVertexCount);
    return true;
}

void drawPremiumBuffer(GameState& game,GLuint buffer,size_t count,const Mat4& model,
                       const Mat4& projection,const Mat4& view) {
    if(!buffer||!count) return;
    glUseProgram(game.program);
    glUniformMatrix4fv(game.locProjection,1,GL_FALSE,projection.m);
    glUniformMatrix4fv(game.locView,1,GL_FALSE,view.m);
    const Mat4 identity=identityMatrix();
    if(game.locModel>=0) glUniformMatrix4fv(game.locModel,1,GL_FALSE,identity.m);
    if(game.locVehicleMode>=0) glUniform1f(game.locVehicleMode,0.0f);
    glUniformMatrix4fv(game.locModel,1,GL_FALSE,model.m);
    glUniform1f(game.locVehicleMode,1.0f);
    glUniform1f(game.locTime,game.timeSeconds);
    const float sunAngle=(game.timeOfDay-6.0f)*PI/12.0f;
    const Vec3 sunWorld=normalise({std::cos(sunAngle),std::max(0.08f,std::sin(sunAngle)),0.32f});
    const Vec3 sunView=normalise({view.m[0]*sunWorld.x+view.m[4]*sunWorld.y+view.m[8]*sunWorld.z,
                                  view.m[1]*sunWorld.x+view.m[5]*sunWorld.y+view.m[9]*sunWorld.z,
                                  view.m[2]*sunWorld.x+view.m[6]*sunWorld.y+view.m[10]*sunWorld.z});
    const float daylight=0.48f+0.52f*std::max(0.0f,std::sin(sunAngle));
    glUniform3f(game.locSunDirection,sunView.x,sunView.y,sunView.z);
    glUniform3f(game.locSunColour,1.0f,0.76f+0.21f*daylight,0.56f+0.37f*daylight);
    glUniform1i(game.locTexture,0); glUniform1i(game.locNormalTexture,1);
    glUniform1i(game.locOrmTexture,2); glUniform1i(game.locHeightTexture,3);
    glUniform1i(game.locSceneTexture,4);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,game.premiumAlbedoAtlas);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D,game.premiumNormalAtlas);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D,game.premiumOrmAtlas);
    glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_2D,game.heightAtlas);
    glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D,game.waterSceneTexture);
    glActiveTexture(GL_TEXTURE0);
    glBindBuffer(GL_ARRAY_BUFFER,buffer);
    const GLsizei stride=static_cast<GLsizei>(sizeof(Vertex));
    for(GLuint i=0;i<6;++i) glEnableVertexAttribArray(i);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,px)));
    glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,nx)));
    glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,u)));
    glVertexAttribPointer(3,1,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,material)));
    glVertexAttribPointer(4,4,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,cr)));
    glVertexAttribPointer(5,1,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,emission)));
    glEnable(GL_DEPTH_TEST);
    glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(count));
    for(GLuint i=0;i<6;++i) glDisableVertexAttribArray(i);
}

void drawPremiumVehicle(GameState& game,const Mat4& projection,const Mat4& view,float ground) {
    if(!game.premiumBodyVbo) return;
    const Mat4 root=multiply(translationMatrix(game.worldX,ground+game.premiumVehicleYOffset,game.worldZ),
                             rotationYMatrix(PI+game.yaw));
    drawPremiumBuffer(game,game.premiumBodyVbo,game.premiumBodyVertexCount,root,projection,view);
    for(size_t i=0;i<4;++i) {
        const Vec3 centre=game.premiumVehicle.wheelCentres[i];
        const Mat4 pivot=translationMatrix(centre.x,centre.y,centre.z);
        const bool front=i<2;
        const Mat4 steer=rotationYMatrix(front?game.steering*0.48f:0.0f);
        const Mat4 spin=rotationXMatrix(game.wheelRotation);
        const Mat4 wheel=multiply(root,multiply(pivot,multiply(steer,spin)));
        drawPremiumBuffer(game,game.premiumWheelVbos[i],game.premiumWheelVertexCounts[i],
                          wheel,projection,view);
    }
}

GLuint compileShader(GLenum type,const char* source) {
    GLuint shader=glCreateShader(type);
    glShaderSource(shader,1,&source,nullptr);
    glCompileShader(shader);
    GLint ok=GL_FALSE;
    glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
    if(ok!=GL_TRUE) {
        GLint len=0; glGetShaderiv(shader,GL_INFO_LOG_LENGTH,&len);
        std::vector<char> log(static_cast<size_t>(std::max(1,len)));
        glGetShaderInfoLog(shader,len,nullptr,log.data());
        LOGE("Shader compilation failed: %s",log.data());
        glDeleteShader(shader); return 0;
    }
    return shader;
}

GLuint createProgram() {
    static const char* vs =
        "attribute vec3 aPosition; attribute vec3 aNormal; attribute vec2 aUV;\n"
        "attribute float aMaterial; attribute vec4 aColor; attribute float aEmission;\n"
        "uniform mat4 uProjection; uniform mat4 uView; uniform mat4 uModel; uniform float uVehicleMode;\n"
        "varying vec3 vNormal; varying vec3 vViewPosition; varying vec3 vWorldPosition; varying vec2 vUV;\n"
        "varying float vMaterial; varying vec4 vColor; varying float vEmission; varying vec4 vClipPosition;\n"
        "void main(){ vec4 worldPos=uModel*vec4(aPosition,1.0); vec4 viewPos=uView*worldPos;\n"
        " vWorldPosition=worldPos.xyz; vViewPosition=viewPos.xyz; vNormal=normalize(mat3(uView*uModel)*aNormal);\n"
        " vUV=aUV; vMaterial=aMaterial; vColor=aColor; vEmission=aEmission; vClipPosition=uProjection*viewPos;\n"
        " gl_Position=uProjection*viewPos; }\n";
    static const char* fs =
        "#extension GL_OES_standard_derivatives : enable\n"
        "precision mediump float; uniform sampler2D uAtlas; uniform sampler2D uNormalAtlas; uniform sampler2D uOrmAtlas; uniform sampler2D uHeightAtlas; uniform sampler2D uSceneColor; uniform vec3 uSunDirection; uniform vec3 uSunColour; uniform float uTime; uniform float uVehicleMode;\n"
        "varying vec3 vNormal; varying vec3 vViewPosition; varying vec3 vWorldPosition; varying vec2 vUV;\n"
        "varying float vMaterial; varying vec4 vColor; varying float vEmission; varying vec4 vClipPosition;\n"
        "void main(){ vec2 localUV=fract(vUV*vec2(2.0,3.0)); if(uVehicleMode>0.5) localUV=fract(vUV); else if((vMaterial>3.5&&vMaterial<5.5)||vMaterial>11.5) localUV=clamp(vUV,vec2(0.002),vec2(0.998));\n"
        " float col=mod(vMaterial,4.0); float row=floor(vMaterial/4.0);\n"
        " vec2 cell=(vec2(col,row)); vec2 uv=(cell+localUV)/vec2(4.0,4.0); if(uVehicleMode>0.5){ cell=vec2(mod(vMaterial,8.0),floor(vMaterial/8.0)); uv=(cell+localUV)/vec2(8.0,16.0); }\n"
        " float isGrass=(1.0-step(0.01,abs(vMaterial-1.0)))*(1.0-uVehicleMode); float isDirt=(1.0-step(0.01,abs(vMaterial-10.0)))*(1.0-uVehicleMode);\n"
        " float isTerrain=max(isGrass,isDirt*(1.0-step(0.999,vColor.a))); float terrainMask=clamp(vColor.a,0.0,1.0)*isTerrain;\n"
        " vec2 rockUV=(vec2(3.0,1.0)+localUV)/vec2(4.0,4.0); float h0=texture2D(uHeightAtlas,uv).r;\n"
        " if(uVehicleMode<0.5 && (vMaterial<4.0 || (vMaterial>5.5&&vMaterial<11.5))){ vec2 viewOffset=normalize(vViewPosition.xy+vec2(0.0001))*((h0-0.5)*0.010); localUV=clamp(localUV-viewOffset,vec2(0.003),vec2(0.997)); uv=(cell+localUV)/vec2(4.0,4.0); rockUV=(vec2(3.0,1.0)+localUV)/vec2(4.0,4.0); }\n"
        " vec4 baseTex=texture2D(uAtlas,uv); vec4 rockTex=texture2D(uAtlas,rockUV); vec3 texColour=mix(baseTex.rgb,rockTex.rgb,terrainMask)*vColor.rgb;\n"
        " vec3 orm=mix(texture2D(uOrmAtlas,uv).rgb,texture2D(uOrmAtlas,rockUV).rgb,terrainMask);\n"
        " float ao=orm.r; float roughness=clamp(orm.g,0.055,1.0); float metallic=clamp(orm.b,0.0,1.0);\n"
        " vec3 N0=normalize(vNormal); vec3 dp1=dFdx(vWorldPosition); vec3 dp2=dFdy(vWorldPosition);\n"
        " vec2 duv1=dFdx(vUV); vec2 duv2=dFdy(vUV); vec3 T=normalize(dp1*duv2.y-dp2*duv1.y);\n"
        " vec3 B=normalize(-dp1*duv2.x+dp2*duv1.x);\n"
        " vec3 baseN=texture2D(uNormalAtlas,uv).xyz*2.0-1.0; vec3 rockN=texture2D(uNormalAtlas,rockUV).xyz*2.0-1.0;\n"
        " vec3 mapN=mix(baseN,rockN,terrainMask); vec3 N=normalize(mat3(T,B,N0)*mapN);\n"        " vec3 L=normalize(uSunDirection); vec3 V=normalize(-vViewPosition); vec3 H=normalize(L+V);\n"
        " float NoL=max(dot(N,L),0.0); float NoV=max(dot(N,V),0.001); float NoH=max(dot(N,H),0.0); float VoH=max(dot(V,H),0.0);\n"
        " float a=roughness*roughness; float a2=a*a; float d=NoH*NoH*(a2-1.0)+1.0;\n"
        " float D=a2/max(0.001,3.14159265*d*d); float k=(roughness+1.0); k=k*k*0.125;\n"
        " float Gv=NoV/(NoV*(1.0-k)+k); float Gl=NoL/(NoL*(1.0-k)+k);\n"
        " vec3 F0=mix(vec3(0.04),texColour,metallic); vec3 F=F0+(1.0-F0)*pow(1.0-VoH,5.0);\n"
        " vec3 specular=(D*Gv*Gl*F)/max(0.001,4.0*NoV*max(NoL,0.001));\n"
        " vec3 diffuse=(1.0-F)*(1.0-metallic)*texColour/3.14159265;\n"
        " vec3 sunColour=uSunColour; vec3 ambient=texColour*(0.17+0.13*max(N.y,0.0))*ao;\n"
        " vec3 lit=ambient+(diffuse+specular)*sunColour*NoL*2.0; lit+=texColour*vEmission;\n"
        " float isPaint=max(1.0-step(0.01,abs(vMaterial-4.0)),1.0-step(0.01,abs(vMaterial-12.0))); isPaint=max(isPaint,uVehicleMode*(1.0-step(0.72,roughness))); float coatF=pow(1.0-VoH,5.0);\n"
        " float coatSpec=pow(max(NoH,0.0),mix(180.0,320.0,1.0-roughness))*0.42*NoL; lit+=vec3(coatSpec*(0.20+0.80*coatF))*isPaint;\n"
        " if(uVehicleMode>0.5){ vec2 suv=clamp((vClipPosition.xy/max(0.001,vClipPosition.w))*0.5+0.5,vec2(0.002),vec2(0.998)); vec3 R=reflect(-V,N); vec2 ruv=clamp(suv+R.xy*(0.025+0.095*(1.0-roughness)),vec2(0.002),vec2(0.998)); vec3 sceneReflection=texture2D(uSceneColor,ruv).rgb; float fres=pow(1.0-NoV,5.0); float reflectWeight=clamp((metallic*0.38+(1.0-roughness)*0.14+fres*0.16),0.0,0.58); lit=mix(lit,sceneReflection,reflectWeight); }\n"
        " float vehicleGlass=uVehicleMode*(1.0-step(0.995,vColor.a)); vec3 vehicleGlassTint=mix(vec3(0.012,0.025,0.038),vec3(0.09,0.17,0.22),pow(1.0-NoV,5.0)); lit=mix(lit,vehicleGlassTint,vehicleGlass*0.72);\n"
        " float isGlass=(1.0-step(0.01,abs(vMaterial-5.0)))*(1.0-uVehicleMode); float glassF=pow(1.0-NoV,5.0);\n"
        " vec3 glassColour=mix(vec3(0.018,0.035,0.052),vec3(0.10,0.19,0.25),glassF)+specular*1.35;\n"
        " lit=mix(lit,glassColour,isGlass*0.74);\n"
        " float isWater=step(1.5,vEmission)*(1.0-uVehicleMode); if(isWater>0.5){\n"
        " vec3 waterN=normalize(vec3(sin(vWorldPosition.x*0.045+uTime*1.25)*0.075,1.0,cos(vWorldPosition.z*0.052-uTime*1.05)*0.075));\n"
        " vec2 screenUV=(vClipPosition.xy/max(0.001,vClipPosition.w))*0.5+0.5; vec2 refractUV=clamp(screenUV+waterN.xz*0.014,vec2(0.002),vec2(0.998));\n"
        " vec3 refracted=texture2D(uSceneColor,refractUV).rgb*vec3(0.62,0.83,0.91); float waterF=pow(1.0-max(dot(waterN,V),0.0),5.0);\n"
        " float sunGlint=pow(max(dot(reflect(-L,waterN),V),0.0),96.0); vec3 waterReflection=mix(vec3(0.018,0.095,0.13),uSunColour*0.48,0.28+waterF*0.62);\n"
        " vec3 waterLit=mix(refracted,waterReflection,0.22+waterF*0.70)+vec3(sunGlint*0.75); lit=waterLit; }\n"
        " float rayLength=length(vViewPosition); float stepLength=rayLength*0.25; float opticalDepth=0.0;\n"
        " for(int i=0;i<4;i++){ float t=(float(i)+0.5)*0.25; float sampleHeight=mix(4.0,max(0.15,vWorldPosition.y),t);\n"
        " float density=0.0035+0.0115*exp(-sampleHeight*0.16); float n=0.90+0.10*sin((vWorldPosition.x+vWorldPosition.z)*0.13+uTime*0.22+float(i)); opticalDepth+=density*stepLength*n; }\n"
        " float fog=1.0-exp(-opticalDepth); float sunPhase=pow(max(dot(V,normalize(uSunDirection)),0.0),7.0);\n"
        " float shaftNoise=0.5+0.5*sin(vWorldPosition.x*0.035+vWorldPosition.z*0.021+sin(vWorldPosition.z*0.009+uTime*0.12));\n"
        " vec3 fogColour=vec3(0.61,0.72,0.77)+vec3(0.13,0.095,0.055)*sunPhase*(0.65+0.35*shaftNoise); lit=mix(lit,fogColour,clamp(fog,0.0,0.90));\n"
        " gl_FragColor=vec4(lit,mix(1.0,0.82,isWater)); }\n";

    const GLuint vert=compileShader(GL_VERTEX_SHADER,vs);
    const GLuint frag=compileShader(GL_FRAGMENT_SHADER,fs);
    if(!vert||!frag) { if(vert)glDeleteShader(vert);if(frag)glDeleteShader(frag);return 0; }
    const GLuint program=glCreateProgram();
    glAttachShader(program,vert); glAttachShader(program,frag);
    glBindAttribLocation(program,0,"aPosition");
    glBindAttribLocation(program,1,"aNormal");
    glBindAttribLocation(program,2,"aUV");
    glBindAttribLocation(program,3,"aMaterial");
    glBindAttribLocation(program,4,"aColor");
    glBindAttribLocation(program,5,"aEmission");
    glLinkProgram(program);
    glDeleteShader(vert); glDeleteShader(frag);
    GLint ok=GL_FALSE; glGetProgramiv(program,GL_LINK_STATUS,&ok);
    if(ok!=GL_TRUE) {
        GLint len=0;glGetProgramiv(program,GL_INFO_LOG_LENGTH,&len);
        std::vector<char> log(static_cast<size_t>(std::max(1,len)));
        glGetProgramInfoLog(program,len,nullptr,log.data());
        LOGE("Program link failed: %s",log.data());glDeleteProgram(program);return 0;
    }
    return program;
}

GLuint createPostProgram(const char* fragmentSource) {
    static const char* vertexSource =
        "attribute vec2 aPosition; attribute vec2 aUV; varying vec2 vUV;\n"
        "void main(){ vUV=aUV; gl_Position=vec4(aPosition,0.0,1.0); }\n";
    const GLuint vert=compileShader(GL_VERTEX_SHADER,vertexSource);
    const GLuint frag=compileShader(GL_FRAGMENT_SHADER,fragmentSource);
    if(!vert||!frag) { if(vert)glDeleteShader(vert);if(frag)glDeleteShader(frag);return 0; }
    const GLuint program=glCreateProgram();
    glAttachShader(program,vert); glAttachShader(program,frag);
    glBindAttribLocation(program,0,"aPosition");
    glBindAttribLocation(program,1,"aUV");
    glLinkProgram(program);
    glDeleteShader(vert);glDeleteShader(frag);
    GLint ok=GL_FALSE;glGetProgramiv(program,GL_LINK_STATUS,&ok);
    if(ok!=GL_TRUE) {
        GLint len=0;glGetProgramiv(program,GL_INFO_LOG_LENGTH,&len);
        std::vector<char> log(static_cast<size_t>(std::max(1,len)));
        glGetProgramInfoLog(program,len,nullptr,log.data());
        LOGE("Post shader link failed: %s",log.data());glDeleteProgram(program);return 0;
    }
    return program;
}

GLuint createRenderTexture(int width,int height) {
    GLuint texture=0;
    glGenTextures(1,&texture);
    glBindTexture(GL_TEXTURE_2D,texture);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    return texture;
}

void releasePostTargets(GameState& game) {
    if(game.sceneDepthBuffer) glDeleteRenderbuffers(1,&game.sceneDepthBuffer);
    if(game.sceneFramebuffer) glDeleteFramebuffers(1,&game.sceneFramebuffer);
    if(game.bloomFramebuffer) glDeleteFramebuffers(1,&game.bloomFramebuffer);
    if(game.blurFramebuffer) glDeleteFramebuffers(1,&game.blurFramebuffer);
    if(game.sceneColorTexture) glDeleteTextures(1,&game.sceneColorTexture);
    if(game.bloomTexture) glDeleteTextures(1,&game.bloomTexture);
    if(game.blurTexture) glDeleteTextures(1,&game.blurTexture);
    if(game.postVbo) glDeleteBuffers(1,&game.postVbo);
    if(game.postBrightProgram) glDeleteProgram(game.postBrightProgram);
    if(game.postBlurProgram) glDeleteProgram(game.postBlurProgram);
    if(game.postCompositeProgram) glDeleteProgram(game.postCompositeProgram);
    game.sceneDepthBuffer=game.sceneFramebuffer=game.bloomFramebuffer=game.blurFramebuffer=0;
    game.sceneColorTexture=game.bloomTexture=game.blurTexture=0;
    game.postVbo=game.postBrightProgram=game.postBlurProgram=game.postCompositeProgram=0;
    game.postReady=false;
}

bool createPostTargets(GameState& game) {
    static const char* brightSource =
        "precision mediump float; uniform sampler2D uInput; varying vec2 vUV;\n"
        "void main(){ vec3 c=texture2D(uInput,vUV).rgb; float peak=max(max(c.r,c.g),c.b);\n"
        " float mask=clamp((peak-0.62)/0.38,0.0,1.0); gl_FragColor=vec4(c*mask*1.45,1.0); }\n";
    static const char* blurSource =
        "precision mediump float; uniform sampler2D uInput; uniform vec2 uTexel; uniform vec2 uDirection; varying vec2 vUV;\n"
        "void main(){ vec3 c=texture2D(uInput,vUV).rgb*0.227027;\n"
        " c+=texture2D(uInput,vUV+uDirection*uTexel*1.384615).rgb*0.1945946;\n"
        " c+=texture2D(uInput,vUV-uDirection*uTexel*1.384615).rgb*0.1945946;\n"
        " c+=texture2D(uInput,vUV+uDirection*uTexel*3.230769).rgb*0.0702703;\n"
        " c+=texture2D(uInput,vUV-uDirection*uTexel*3.230769).rgb*0.0702703;\n"
        " c+=texture2D(uInput,vUV+uDirection*uTexel*2.4).rgb*0.086;\n"
        " c+=texture2D(uInput,vUV-uDirection*uTexel*2.4).rgb*0.086;\n"
        " gl_FragColor=vec4(c,1.0); }\n";
    static const char* compositeSource =
        "precision mediump float; uniform sampler2D uScene; uniform sampler2D uBloom; varying vec2 vUV;\n"
        "void main(){ vec3 base=texture2D(uScene,vUV).rgb; vec3 glow=texture2D(uBloom,vUV).rgb;\n"
        " vec3 colour=base+glow*0.82; colour=colour/(vec3(1.0)+colour*0.18);\n"
        " gl_FragColor=vec4(colour,1.0); }\n";

    game.postBrightProgram=createPostProgram(brightSource);
    game.postBlurProgram=createPostProgram(blurSource);
    game.postCompositeProgram=createPostProgram(compositeSource);
    if(!game.postBrightProgram||!game.postBlurProgram||!game.postCompositeProgram) {
        releasePostTargets(game);return false;
    }

    game.bloomWidth=std::max(1,game.width/2);
    game.bloomHeight=std::max(1,game.height/2);
    glGenFramebuffers(1,&game.sceneFramebuffer);
    game.sceneColorTexture=createRenderTexture(game.width,game.height);
    glBindFramebuffer(GL_FRAMEBUFFER,game.sceneFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,
                           game.sceneColorTexture,0);
    glGenRenderbuffers(1,&game.sceneDepthBuffer);
    glBindRenderbuffer(GL_RENDERBUFFER,game.sceneDepthBuffer);
    glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT16,game.width,game.height);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,
                               game.sceneDepthBuffer);
    const GLenum sceneStatus=glCheckFramebufferStatus(GL_FRAMEBUFFER);

    glGenFramebuffers(1,&game.bloomFramebuffer);
    game.bloomTexture=createRenderTexture(game.bloomWidth,game.bloomHeight);
    glBindFramebuffer(GL_FRAMEBUFFER,game.bloomFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,
                           game.bloomTexture,0);
    const GLenum bloomStatus=glCheckFramebufferStatus(GL_FRAMEBUFFER);

    glGenFramebuffers(1,&game.blurFramebuffer);
    game.blurTexture=createRenderTexture(game.bloomWidth,game.bloomHeight);
    glBindFramebuffer(GL_FRAMEBUFFER,game.blurFramebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,
                           game.blurTexture,0);
    const GLenum blurStatus=glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER,0);

    if(sceneStatus!=GL_FRAMEBUFFER_COMPLETE||bloomStatus!=GL_FRAMEBUFFER_COMPLETE||
       blurStatus!=GL_FRAMEBUFFER_COMPLETE) {
        LOGE("Post-process framebuffer unavailable: scene=0x%x bloom=0x%x blur=0x%x",
             sceneStatus,bloomStatus,blurStatus);
        releasePostTargets(game);return false;
    }

    glGenBuffers(1,&game.postVbo);
    game.postReady=true;
    LOGI("Half-resolution emission bloom pipeline ready: %dx%d",
         game.bloomWidth,game.bloomHeight);
    return true;
}

void drawPostQuad(GameState& game,GLuint program,GLuint inputTexture,
                  GLuint secondTexture=0,float directionX=0.0f,float directionY=0.0f) {
    static const GLfloat quadData[]={
        -1,-1,0,0,  1,-1,1,0,
        -1, 1,0,1,  1, 1,1,1
    };
    glUseProgram(program);
    glBindBuffer(GL_ARRAY_BUFFER,game.postVbo);
    glBufferData(GL_ARRAY_BUFFER,sizeof(quadData),quadData,GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);glEnableVertexAttribArray(1);
    glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,4*sizeof(GLfloat),reinterpret_cast<void*>(0));
    glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,4*sizeof(GLfloat),
                          reinterpret_cast<void*>(2*sizeof(GLfloat)));

    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,inputTexture);
    GLint loc=glGetUniformLocation(program,"uInput");
    if(loc>=0) glUniform1i(loc,0);
    loc=glGetUniformLocation(program,"uScene");
    if(loc>=0) glUniform1i(loc,0);

    if(secondTexture) {
        glActiveTexture(GL_TEXTURE1);glBindTexture(GL_TEXTURE_2D,secondTexture);
        loc=glGetUniformLocation(program,"uBloom");
        if(loc>=0) glUniform1i(loc,1);
        glActiveTexture(GL_TEXTURE0);
    }
    loc=glGetUniformLocation(program,"uTexel");
    if(loc>=0) glUniform2f(loc,1.0f/static_cast<float>(game.bloomWidth),
                           1.0f/static_cast<float>(game.bloomHeight));
    loc=glGetUniformLocation(program,"uDirection");
    if(loc>=0) glUniform2f(loc,directionX,directionY);

    glDrawArrays(GL_TRIANGLE_STRIP,0,4);
    glDisableVertexAttribArray(0);glDisableVertexAttribArray(1);
}

void runBloom(GameState& game) {
    if(!game.postReady) return;
    glDisable(GL_DEPTH_TEST);glDisable(GL_BLEND);
    glBindFramebuffer(GL_FRAMEBUFFER,game.bloomFramebuffer);
    glViewport(0,0,game.bloomWidth,game.bloomHeight);
    glClear(GL_COLOR_BUFFER_BIT);
    drawPostQuad(game,game.postBrightProgram,game.sceneColorTexture);

    glBindFramebuffer(GL_FRAMEBUFFER,game.blurFramebuffer);
    glClear(GL_COLOR_BUFFER_BIT);
    drawPostQuad(game,game.postBlurProgram,game.bloomTexture,0,1.0f,0.0f);

    glBindFramebuffer(GL_FRAMEBUFFER,game.bloomFramebuffer);
    glClear(GL_COLOR_BUFFER_BIT);
    drawPostQuad(game,game.postBlurProgram,game.blurTexture,0,0.0f,1.0f);

    glBindFramebuffer(GL_FRAMEBUFFER,0);
    glViewport(0,0,game.width,game.height);
    drawPostQuad(game,game.postCompositeProgram,game.sceneColorTexture,game.bloomTexture);
}

void bindVertexLayout(GameState& game) {
    glBindBuffer(GL_ARRAY_BUFFER,game.vbo);
    const GLsizei stride=static_cast<GLsizei>(sizeof(Vertex));
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glEnableVertexAttribArray(3);
    glEnableVertexAttribArray(4);
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,px)));
    glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,nx)));
    glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,u)));
    glVertexAttribPointer(3,1,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,material)));
    glVertexAttribPointer(4,4,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,cr)));
    glVertexAttribPointer(5,1,GL_FLOAT,GL_FALSE,stride,reinterpret_cast<void*>(offsetof(Vertex,emission)));
}

void drawVertices(GameState& game,const std::vector<Vertex>& vertices,
                  const Mat4& projection,const Mat4& view,bool depthTest) {
    if(vertices.empty()) return;
    glUseProgram(game.program);
    glUniformMatrix4fv(game.locProjection,1,GL_FALSE,projection.m);
    glUniformMatrix4fv(game.locView,1,GL_FALSE,view.m);
    // This path draws world-space fallback geometry and the screen-space HUD,
    // never a premium vehicle. Do not inherit the previous vehicle's matrix.
    const Mat4 identity=identityMatrix();
    if(game.locModel>=0)
        glUniformMatrix4fv(game.locModel,1,GL_FALSE,identity.m);
    if(game.locVehicleMode>=0)
        glUniform1f(game.locVehicleMode,0.0f);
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
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D,game.atlas);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D,game.normalAtlas?game.normalAtlas:game.atlas);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D,game.ormAtlas?game.ormAtlas:game.atlas);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D,game.heightAtlas?game.heightAtlas:game.atlas);
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D,game.waterSceneTexture?game.waterSceneTexture:game.atlas);
    glActiveTexture(GL_TEXTURE0);
    glBindBuffer(GL_ARRAY_BUFFER,game.vbo);
    glBufferData(GL_ARRAY_BUFFER,static_cast<GLsizeiptr>(vertices.size()*sizeof(Vertex)),
                 vertices.data(),GL_DYNAMIC_DRAW);
    bindVertexLayout(game);
    if(depthTest) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(vertices.size()));
    for(GLuint i=0;i<6;++i) glDisableVertexAttribArray(i);
}

void addOverlayRect(std::vector<Vertex>& v,float x0,float y0,float x1,float y1,
                    float r,float g,float b,float alpha,float emission=0) {
    quad(v,{x0,y0,0},{x1,y0,0},{x1,y1,0},{x0,y1,0},{0,0,1},6,1,1,
         emission,r,g,b);
    // alpha is carried in the vertex colour's alpha channel.
    for(size_t i=v.size()-6;i<v.size();++i) v[i].ca=alpha;
}

void drawOverlay(GameState& game) {
    std::vector<Vertex> ui;
    const float bar=-0.92f+0.62f*std::clamp(game.speed*3.6f/290.0f,0.0f,1.0f);
    addOverlayRect(ui,-0.95f,0.84f,0.70f,0.94f,0.025f,0.04f,0.055f,0.72f);
    // Four small selector tabs correspond to the original v12 car models.
    for(int i=0;i<6;++i) {
        const float x0=-0.245f+i*0.082f;
        const bool active=i==game.selectedVehicle;
        addOverlayRect(ui,x0,0.945f,x0+0.068f,0.978f,
                       active?0.10f:0.15f,active?0.82f:0.20f,active?0.96f:0.26f,
                       active?1.0f:0.60f,active?0.16f:0.0f);
    }
    addOverlayRect(ui,-0.93f,0.865f,bar,0.915f,0.11f,0.78f,0.95f,1.0f,0.18f);
    addOverlayRect(ui,-0.96f,-0.92f,-0.68f,-0.68f,0.15f,0.20f,0.25f,0.72f);
    addOverlayRect(ui,0.66f,-0.92f,0.96f,-0.68f,0.08f,0.48f,0.24f,
                   game.throttle?0.95f:0.65f,game.throttle?0.15f:0.0f);
    addOverlayRect(ui,0.66f,0.68f,0.96f,0.91f,0.54f,0.10f,0.10f,
                   game.brake?0.95f:0.62f,game.brake?0.1f:0.0f);
    drawVertices(game,ui,identityMatrix(),identityMatrix(),false);
}

bool initialiseDisplay(GameState& game,ANativeWindow* window,AAssetManager* assets) {
    game.display=eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if(game.display==EGL_NO_DISPLAY) { LOGE("eglGetDisplay failed");return false; }
    if(eglInitialize(game.display,nullptr,nullptr)!=EGL_TRUE) {
        LOGE("eglInitialize failed: 0x%x",eglGetError());game.display=EGL_NO_DISPLAY;return false;
    }
    const EGLint attrs[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,EGL_SURFACE_TYPE,EGL_WINDOW_BIT,
        EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_DEPTH_SIZE,16,EGL_NONE};
    EGLConfig config=nullptr;EGLint count=0;
    if(eglChooseConfig(game.display,attrs,&config,1,&count)!=EGL_TRUE||count==0) {
        LOGE("No EGL config with depth buffer");return false;
    }
    EGLint format=0;eglGetConfigAttrib(game.display,config,EGL_NATIVE_VISUAL_ID,&format);
    ANativeWindow_setBuffersGeometry(window,0,0,format);
    game.surface=eglCreateWindowSurface(game.display,config,window,nullptr);
    if(game.surface==EGL_NO_SURFACE) { LOGE("eglCreateWindowSurface failed: 0x%x",eglGetError());return false; }
    const EGLint ctxAttrs[]={EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE};
    game.context=eglCreateContext(game.display,config,EGL_NO_CONTEXT,ctxAttrs);
    if(game.context==EGL_NO_CONTEXT||
       eglMakeCurrent(game.display,game.surface,game.surface,game.context)!=EGL_TRUE) {
        LOGE("eglCreateContext/eglMakeCurrent failed: 0x%x",eglGetError());return false;
    }

    game.width=ANativeWindow_getWidth(window);
    game.height=ANativeWindow_getHeight(window);
    game.program=createProgram();
    if(!game.program) return false;
    game.locProjection=glGetUniformLocation(game.program,"uProjection");
    game.locView=glGetUniformLocation(game.program,"uView");
    game.locModel=glGetUniformLocation(game.program,"uModel");
    game.locVehicleMode=glGetUniformLocation(game.program,"uVehicleMode");
    game.locTime=glGetUniformLocation(game.program,"uTime");
    game.locTexture=glGetUniformLocation(game.program,"uAtlas");
    game.locNormalTexture=glGetUniformLocation(game.program,"uNormalAtlas");
    game.locOrmTexture=glGetUniformLocation(game.program,"uOrmAtlas");
    game.locHeightTexture=glGetUniformLocation(game.program,"uHeightAtlas");
    game.locSunDirection=glGetUniformLocation(game.program,"uSunDirection");
    game.locSunColour=glGetUniformLocation(game.program,"uSunColour");
    game.locSceneTexture=glGetUniformLocation(game.program,"uSceneColor");
    game.assetManager=assets;
    glGenBuffers(1,&game.vbo);
    buildTextureAtlas(game);
    loadPbrMaterialAtlases(game,assets);
    game.waterSceneTexture=createRenderTexture(game.width,game.height);
    if(!activatePremiumVehicle(game,game.selectedVehicle))
        LOGE("Premium vehicle could not be activated; procedural fallback remains available");
    if(!createPostTargets(game)) {
        LOGE("Bloom pipeline unavailable; continuing with the forward renderer");
    }
    glViewport(0,0,game.width,game.height);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    game.previousFrame=std::chrono::steady_clock::now();
    LOGI("Speedworld renderer ready: %dx%d | %s",game.width,game.height,
         reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    return true;
}

void shutdownDisplay(GameState& game) {
    if(game.display!=EGL_NO_DISPLAY) {
        if(game.context!=EGL_NO_CONTEXT)
            eglMakeCurrent(game.display,game.surface,game.surface,game.context);
        releasePostTargets(game);
        releasePremiumVehicleGpu(game);
        if(game.vbo) glDeleteBuffers(1,&game.vbo);
        if(game.worldVbo) glDeleteBuffers(1,&game.worldVbo);
        if(game.atlas) glDeleteTextures(1,&game.atlas);
        if(game.normalAtlas) glDeleteTextures(1,&game.normalAtlas);
        if(game.ormAtlas) glDeleteTextures(1,&game.ormAtlas);
        if(game.heightAtlas) glDeleteTextures(1,&game.heightAtlas);
        if(game.waterSceneTexture) glDeleteTextures(1,&game.waterSceneTexture);
        if(game.worldWaterVbo) glDeleteBuffers(1,&game.worldWaterVbo);
        if(game.program) glDeleteProgram(game.program);
        eglMakeCurrent(game.display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        if(game.context!=EGL_NO_CONTEXT) eglDestroyContext(game.display,game.context);
        if(game.surface!=EGL_NO_SURFACE) eglDestroySurface(game.display,game.surface);
        eglTerminate(game.display);
    }
    game.display=EGL_NO_DISPLAY;game.surface=EGL_NO_SURFACE;game.context=EGL_NO_CONTEXT;
    game.program=0;game.vbo=0;game.atlas=0;game.worldVbo=0;
}

void updateGame(GameState& game) {
    const auto now=std::chrono::steady_clock::now();
    float dt=std::chrono::duration<float>(now-game.previousFrame).count();
    game.previousFrame=now;
    dt=std::clamp(dt,0.0f,0.045f);
    sw::updateDriving(game,dt);
}

void render(GameState& game) {
    if(!game.program||game.display==EGL_NO_DISPLAY) return;
    if(game.postReady) glBindFramebuffer(GL_FRAMEBUFFER,game.sceneFramebuffer);
    else glBindFramebuffer(GL_FRAMEBUFFER,0);
    glViewport(0,0,game.width,game.height);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);

    const float daylight=0.48f+0.52f*std::max(0.0f,std::sin((game.timeOfDay-6.0f)*PI/12.0f));
    const float night=1.0f-daylight;
    const float skyR=0.18f+0.42f*daylight+0.025f*night;
    const float skyG=0.26f+0.47f*daylight+0.035f*night;
    const float skyB=0.38f+0.40f*daylight+0.07f*night;
    glClearColor(skyR,skyG,skyB,1.0f);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);

    const Vec3 forward=sw::cameraForward(game);
    const float ground=sw::height(game.worldX,game.worldZ);
    game.currentElevation=ground;
    const Vec3 eye={game.worldX-forward.x*13.0f,ground+6.2f,game.worldZ-forward.z*13.0f};
    const Vec3 target={game.worldX+forward.x*28.0f,ground+1.2f,game.worldZ+forward.z*28.0f};
    const Mat4 projection=perspective(68.0f,
        static_cast<float>(game.width)/static_cast<float>(std::max(1,game.height)),
        0.1f,2600.0f);
    const Mat4 view=lookAt(eye,target,{0,1,0});

    // World geometry is already in world space. Premium vehicle rendering
    // leaves uModel/uVehicleMode set to the last wheel's transform, so reset
    // both uniforms before drawing the world on every frame.
    glUseProgram(game.program);
    const Mat4 worldModel=identityMatrix();
    if(game.locModel>=0)
        glUniformMatrix4fv(game.locModel,1,GL_FALSE,worldModel.m);
    if(game.locVehicleMode>=0)
        glUniform1f(game.locVehicleMode,0.0f);

    sw::drawWorld(game,projection,view);
    if(game.waterSceneTexture) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,game.waterSceneTexture);
        glCopyTexSubImage2D(GL_TEXTURE_2D,0,0,0,0,0,game.width,game.height);
        glBindTexture(GL_TEXTURE_2D,0);
    }
    if(game.premiumBodyVbo) {
        drawPremiumVehicle(game,projection,view,ground);
    } else {
    std::vector<Vertex> player;
    player.reserve(5000);
    sw::buildPlayer(player,game);
    drawVertices(game,player,projection,view,true);
    }
    drawOverlay(game);
    if(game.postReady) {
        runBloom(game);
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        glViewport(0,0,game.width,game.height);
    }
    if(eglSwapBuffers(game.display,game.surface)!=EGL_TRUE) {
        LOGE("eglSwapBuffers failed: 0x%x",eglGetError());
        game.animating=false;
    }
}

void handleCommand(android_app* app,int32_t command) {
    auto* game=static_cast<GameState*>(app->userData);
    if(!game) return;
    switch(command) {
        case APP_CMD_INIT_WINDOW:
            if(app->window) {
                if(game->display!=EGL_NO_DISPLAY) shutdownDisplay(*game);
                if(initialiseDisplay(*game,app->window,app->activity?app->activity->assetManager:nullptr)) game->animating=true;
                else { LOGE("Renderer initialisation failed");shutdownDisplay(*game); }
            }
            break;
        case APP_CMD_TERM_WINDOW:
            game->animating=false;shutdownDisplay(*game);break;
        case APP_CMD_GAINED_FOCUS:
            game->animating=app->window!=nullptr&&game->display!=EGL_NO_DISPLAY;break;
        case APP_CMD_LOST_FOCUS:
            game->animating=false;break;
        default:break;
    }
}

int32_t handleInput(android_app* app,AInputEvent* event) {
    auto* game=static_cast<GameState*>(app->userData);
    if(!game||AInputEvent_getType(event)!=AINPUT_EVENT_TYPE_MOTION) return 0;
    const int32_t action=AMotionEvent_getAction(event)&AMOTION_EVENT_ACTION_MASK;
    if(action==AMOTION_EVENT_ACTION_UP||action==AMOTION_EVENT_ACTION_CANCEL||
       action==AMOTION_EVENT_ACTION_POINTER_UP) {
        if(action==AMOTION_EVENT_ACTION_UP||action==AMOTION_EVENT_ACTION_CANCEL) {
            game->steering=0;game->throttle=false;game->brake=false;
            game->vehicleSelectTouch=false;
        }
    }
    if(action==AMOTION_EVENT_ACTION_DOWN) {
        const float xr=AMotionEvent_getX(event,0)/static_cast<float>(std::max(1,game->width));
        const float yr=AMotionEvent_getY(event,0)/static_cast<float>(std::max(1,game->height));
        if(yr<0.18f&&xr>0.35f&&xr<0.65f) {
            for(int step=1;step<=6;++step) {
                const int candidate=(game->selectedVehicle+step)%6;
                if(activatePremiumVehicle(*game,candidate)) break;
            }
            game->vehicleSelectTouch=true;
            game->steering=0.0f;game->throttle=false;game->brake=false;
            LOGI("Selected vehicle index %d",game->selectedVehicle);
            return 1;
        }
    }
    if(game->vehicleSelectTouch&&action==AMOTION_EVENT_ACTION_MOVE) return 1;
    if(action==AMOTION_EVENT_ACTION_DOWN||action==AMOTION_EVENT_ACTION_MOVE||
       action==AMOTION_EVENT_ACTION_POINTER_DOWN) {
        game->steering=0;game->throttle=false;game->brake=false;
        const size_t count=static_cast<size_t>(AMotionEvent_getPointerCount(event));
        for(size_t i=0;i<count;++i) {
            const float x=AMotionEvent_getX(event,static_cast<size_t>(i));
            const float y=AMotionEvent_getY(event,static_cast<size_t>(i));
            const float xr=x/static_cast<float>(std::max(1,game->width));
            const float yr=y/static_cast<float>(std::max(1,game->height));
            if(xr<0.50f) game->steering=(xr<0.25f)?-1.0f:1.0f;
            else if(yr>0.50f) game->throttle=true;
            else game->brake=true;
        }
    }
    return 1;
}

} // namespace

void android_main(android_app* app) {
    GameState game;
    game.selectedVehicle=0;
    app->userData=&game;
    app->onAppCmd=handleCommand;
    app->onInputEvent=handleInput;
    LOGI("Speedworld native C++ application entry reached");

    while(!app->destroyRequested) {
        int events=0;
        android_poll_source* source=nullptr;
        const int timeout=game.animating?0:-1;
        const int result=ALooper_pollOnce(timeout,nullptr,&events,reinterpret_cast<void**>(&source));
        if(result>=0&&source) source->process(app,source);
        if(app->destroyRequested) break;
        if(game.animating) {
            updateGame(game);
            render(game);
        }
    }
    shutdownDisplay(game);
    LOGI("Speedworld native C++ application stopped");
}
