// Native loader for the original SPEEDWORLD v12 car geometry.
#include <android/asset_manager.h>
#include <cstring>

namespace sw {
inline bool loadOriginalVehicle(GameState& game,AAssetManager* manager) {
    if(!manager) return false;
    AAsset* asset=AAssetManager_open(manager,"models/vehicle_beatall.swm",AASSET_MODE_BUFFER);
    if(!asset) {
        LOGE("Original v12 vehicle model asset was not packaged");
        return false;
    }
    const off_t length=AAsset_getLength(asset);
    if(length<12||length>16*1024*1024) {
        AAsset_close(asset);
        LOGE("Original vehicle mesh asset has an invalid length");
        return false;
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(length));
    const int read=AAsset_read(asset,bytes.data(),bytes.size());
    AAsset_close(asset);
    if(read!=static_cast<int>(bytes.size())) {
        LOGE("Could not read the complete original vehicle mesh asset");
        return false;
    }

    size_t offset=0;
    auto take=[&](void* destination,size_t count)->bool {
        if(offset+count>bytes.size()) return false;
        std::memcpy(destination,bytes.data()+offset,count);
        offset+=count;
        return true;
    };
    char magic[4]{};
    uint32_t bodyCount=0,wheelCount=0;
    if(!take(magic,sizeof(magic))||std::memcmp(magic,"SWM1",4)!=0||
       !take(&bodyCount,sizeof(bodyCount))||!take(&wheelCount,sizeof(wheelCount))||
       bodyCount==0||bodyCount>100000||wheelCount!=4) {
        LOGE("Original vehicle mesh header is invalid");
        return false;
    }
    static_assert(sizeof(Vertex)==14*sizeof(float),"Vertex layout must match the native mesh file");
    game.originalBodyVertices.resize(bodyCount);
    if(!take(game.originalBodyVertices.data(),bodyCount*sizeof(Vertex))) {
        game.originalBodyVertices.clear();
        LOGE("Original vehicle body mesh is truncated");
        return false;
    }
    for(uint32_t i=0;i<wheelCount;++i) {
        float centre[4]{};
        uint32_t vertexCount=0;
        if(!take(centre,sizeof(centre))||!take(&vertexCount,sizeof(vertexCount))||
           vertexCount==0||vertexCount>20000) {
            LOGE("Original vehicle wheel mesh header is invalid");
            return false;
        }
        game.originalWheelCenters[i]={centre[0],centre[1],centre[2]};
        game.originalWheelRadii[i]=centre[3];
        game.originalWheelVertices[i].resize(vertexCount);
        if(!take(game.originalWheelVertices[i].data(),vertexCount*sizeof(Vertex))) {
            LOGE("Original vehicle wheel mesh is truncated");
            return false;
        }
    }
    game.originalVehicleLoaded=true;
    LOGI("Loaded original v12 GT mesh: %u body vertices and 4 wheel meshes",bodyCount);
    return true;
}
} // namespace sw
