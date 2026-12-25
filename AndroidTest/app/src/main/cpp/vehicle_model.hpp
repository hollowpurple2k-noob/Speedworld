// Native loader for the original SPEEDWORLD v12 vehicle geometry.
#include <android/asset_manager.h>
#include <cstring>
#include <cstdio>

namespace sw {
inline bool readVehicleAsset(AAssetManager* manager,const char* assetName,NativeVehicleMesh& target) {
    AAsset* asset=AAssetManager_open(manager,assetName,AASSET_MODE_BUFFER);
    if(!asset) {
        LOGE("Vehicle mesh asset missing: %s",assetName);
        return false;
    }
    const off_t length=AAsset_getLength(asset);
    if(length<12||length>96*1024*1024) {
        AAsset_close(asset);
        LOGE("Vehicle mesh asset has invalid length: %s",assetName);
        return false;
    }
    std::vector<uint8_t> bytes(static_cast<size_t>(length));
    const int read=AAsset_read(asset,bytes.data(),bytes.size());
    AAsset_close(asset);
    if(read!=static_cast<int>(bytes.size())) {
        LOGE("Could not read complete vehicle mesh asset: %s",assetName);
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
       bodyCount==0||bodyCount>1000000||wheelCount!=4) {
        LOGE("Vehicle mesh header is invalid: %s",assetName);
        return false;
    }
    static_assert(sizeof(Vertex)==14*sizeof(float),"Vertex layout must match native mesh file");
    target.body.resize(bodyCount);
    if(!take(target.body.data(),bodyCount*sizeof(Vertex))) {
        target.body.clear();
        LOGE("Vehicle body mesh is truncated: %s",assetName);
        return false;
    }
    for(uint32_t i=0;i<wheelCount;++i) {
        float centre[4]{};
        uint32_t vertexCount=0;
        if(!take(centre,sizeof(centre))||!take(&vertexCount,sizeof(vertexCount))||
           vertexCount==0||vertexCount>100000) {
            LOGE("Vehicle wheel mesh header is invalid: %s",assetName);
            return false;
        }
        target.wheelCentres[i]={centre[0],centre[1],centre[2]};
        target.wheelRadii[i]=centre[3];
        target.wheels[i].resize(vertexCount);
        if(!take(target.wheels[i].data(),vertexCount*sizeof(Vertex))) {
            LOGE("Vehicle wheel mesh is truncated: %s",assetName);
            return false;
        }
    }
    target.loaded=true;
    LOGI("Loaded original v12 mesh %s: %u body vertices, four wheels",assetName,bodyCount);
    return true;
}

inline const char* premiumVehicleSlug(int index) {
    static const char* names[6]={
        "flagship-luxury-saloon","v12-grand-tourer","mid-engine-supercar",
        "electric-luxury-fastback","luxury-suv","luxury-crew-cab-pickup"
    };
    return index>=0&&index<6?names[index]:names[0];
}

inline bool loadPremiumVehicle(GameState& game,AAssetManager* manager,int index) {
    if(!manager||index<0||index>=6) return false;
    game.premiumVehicle=NativeVehicleMesh{};
    char path[96]{};
    std::snprintf(path,sizeof(path),"models/premium_%s.swm",
                  index==0?"flagship_luxury_saloon":
                  index==1?"v12_grand_tourer":
                  index==2?"mid_engine_supercar":
                  index==3?"electric_luxury_fastback":
                  index==4?"luxury_suv":"luxury_crew_cab_pickup");
    const bool ok=readVehicleAsset(manager,path,game.premiumVehicle);
    if(ok) LOGI("Loaded premium vehicle %s",premiumVehicleSlug(index));
    return ok;
}

inline bool loadOriginalVehicles(GameState& game,AAssetManager* manager) {
    if(!manager) return false;
    const char* names[5]={"beatall","landy","toyo","tristar","modern_sedan"};
    bool allLoaded=true;
    for(int i=0;i<5;++i) {
        char path[64]{};
        std::snprintf(path,sizeof(path),"models/vehicle_%s.swm",names[i]);
        if(!readVehicleAsset(manager,path,game.originalVehicles[static_cast<size_t>(i)]))
            allLoaded=false;
    }
    game.selectedVehicle=game.originalVehicles[4].loaded?4:0;
    if(!game.originalVehicles[0].loaded) {
        LOGE("Original SPEEDWORLD GT model unavailable; procedural fallback remains active");
        return false;
    }
    LOGI("Vehicle roster: %s",allLoaded?"4 original + CC0 modern sedan loaded":"partial mesh roster loaded");
    return allLoaded;
}
} // namespace sw
