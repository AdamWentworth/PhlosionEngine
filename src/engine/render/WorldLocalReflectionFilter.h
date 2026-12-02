#pragma once
#include "engine/render/IWorldLocalReflection.h"
#include "engine/render/IRenderBackend.h"
#include "engine/render/RenderPhaseProfile.h"

namespace engine::render {

struct WorldReflectionFilterRegion {
    int width, height;
    int face, level, base;
    bool clearScene, batchFaces;
    int x = 0, y = 0;
};

// Build a face-isolated box pyramid in unused rows of the same frame-owned
// atlas. Sampling and copying are separate draws/barriers, never feedback.
template<class Copy>
bool filterWorldLocalReflectionStep(IRenderBackend& renderer,WorldLocalReflectionUniforms& state,
    unsigned step,Copy copy,int scratchWidth,int scratchHeight,bool clear=true) {
    RenderPhaseScope phase(renderer,"local-reflection-filter");
    const auto original=state;const int base=int(original[2][3]);
    const int levels=std::min(5,int(std::log2(base)));
    if(step>=unsigned(levels*2) || scratchWidth<=0 || scratchHeight<=0)
        throw std::invalid_argument("Invalid reflection filter step or scratch extent");
    const int pass=step/levels,level=step%levels+1,size=base>>level;
    std::array<IRenderBackend::WorldMeshVertex,4> vertices{};
    for(int i=0;i<4;++i){vertices[i].x=i==0||i==3?-1.f:1.f;vertices[i].y=i<2?-1.f:1.f;vertices[i].a=1;}
    constexpr std::array<std::uint32_t,6> indices{0,1,2,0,2,3};
    const auto identity=glm::mat4(1);
    IRenderBackend::WorldTextureData texture;texture.materialMode=2;texture.depthTestEnabled=0;
    const auto filter=[&](int targetLevel,int extent,int faceOffset,float mode,bool prepared) {
        const bool packed=3*extent<=scratchWidth && 2*extent<=scratchHeight;
        const int tileWidth=std::min(extent,scratchWidth);
        const int tileHeight=std::min(extent,scratchHeight);
        for(int face=0;face<6;face+=packed?6:1) {
            for(int y=0;y<extent;y+=tileHeight) {
                const int height=std::min(tileHeight,extent-y);
                for(int x=0;x<extent;x+=tileWidth) {
                    const int width=std::min(tileWidth,extent-x);
                    state=original;
                    state[0][3]=mode;
                    state[3][3]=float(targetLevel);
                    state[4][2]=prepared?1.f:0.f;
                    // Tile coordinates live with the quad so all faces at this
                    // level can share their view constants.
                    for(auto& vertex:vertices) {
                        vertex.u=float(x);
                        vertex.v=float(y);
                        vertex.sourceUv1U=packed?-1.f:float(face);
                    }
                    renderer.drawWorldIndexedMeshTextured(vertices.data(),vertices.size(),indices.data(),indices.size(),
                        &texture,glm::value_ptr(identity),packed?3*extent:width,packed?2*extent:height);
                    const bool last=packed || (face==5 && x+width==extent && y+height==extent);
                    if(!copy(WorldReflectionFilterRegion{width,height,face+faceOffset,targetLevel,base,
                        clear && last,packed,x,y}))return false;
                }
            }
        }
        return true;
    };
    const auto pad=[&](int targetLevel,bool prepared) {
        return original[4][3]<.5f ||
            filter(targetLevel,(base>>targetLevel)+2,24+(prepared?12:0),-6.f,prepared);
    };
    try {
        if(step==0 && !pad(0,false)){state=original;return false;}
        if(!filter(level,size,pass?12:0,pass?-4.f:-2.f,pass!=0)){state=original;return false;}
        if(!pad(level,pass!=0)){state=original;return false;}
    } catch(...) {state=original;throw;}
    state=original;return true;
}
template<class Copy>
bool filterWorldLocalReflection(IRenderBackend& renderer,WorldLocalReflectionUniforms& state,bool prepared,Copy copy,int scratchWidth,int scratchHeight) {
    const unsigned count=(prepared?2:1)*std::min(5,int(std::log2(state[2][3])));
    for(unsigned step=0;step<count;++step)
        if(!filterWorldLocalReflectionStep(renderer,state,step,copy,scratchWidth,scratchHeight,step+1==count))return false;
    state[0][3]=prepared?2.f:1.f;return true;
}
}
