// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
namespace tcnyc::vita {
// Explicit linear Xbox A8R8G8B8/X8R8G8B8 conversion; not a swizzled or BC decoder.
// Callers must validate the guest texture descriptor before selecting this path.
inline bool linear_rgba(const uint32_t* src,size_t src_pixels,uint32_t* dst,size_t dst_pixels,
                        uint32_t width,uint32_t height,uint32_t src_pitch,uint32_t dst_pitch,bool opaque){
    if(!src||!dst||!width||!height||width>2048||height>2048||src_pitch<width||dst_pitch<width)return false;
    if(uint64_t(height-1)*src_pitch+width>src_pixels||uint64_t(height)*dst_pitch>dst_pixels)return false;
    for(uint32_t y=0;y<height;++y){
        for(uint32_t x=0;x<width;++x){
            const auto c=src[size_t(y)*src_pitch+x];
            dst[size_t(y)*dst_pitch+x]=(opaque?0xff000000u:(c&0xff000000u))|(c&0x0000ff00u)|((c&0x00ff0000u)>>16)|((c&0xffu)<<16);
        }
        for(uint32_t x=width;x<dst_pitch;++x)dst[size_t(y)*dst_pitch+x]=0;
    }
    return true;
}
// No eviction/reuse while commands may reference an allocation.
// Capacity is 96 resident resources, not 96 simultaneous texture samplers.
struct TextureArena {
    static constexpr uint32_t capacity=96,budget=16u*1024*1024;
    struct Slot {uint32_t offset=0,bytes=0;};
    std::array<Slot,capacity> slots{};
    uint32_t count=0,used=0;
    bool reserve(uint32_t bytes,Slot& out){
        if(!bytes||count==capacity||bytes>budget)return false;
        const uint32_t start=(used+63u)&~63u;
        if(start>budget||bytes>budget-start)return false;
        out={start,bytes};slots[count++]=out;used=start+bytes;return true;
    }
    // Only call after GPU completion.
    void reset(){count=used=0;}
};
} // namespace tcnyc::vita
#ifdef __vita__
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
namespace tcnyc::vita {
class GxmBootResources {
    struct Block {
        SceUID id=-1;void* ptr=nullptr;bool mapped=false,usse=false;
        bool init(uint32_t bytes,bool cdram,bool fragment_usse=false,unsigned* offset=nullptr){
            const uint32_t align=cdram?256u*1024:4096u;
            bytes=(bytes+align-1)&~(align-1);
            id=sceKernelAllocMemBlock("tcnyc_gxm",cdram?SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW:SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE,bytes,nullptr);
            if(id<0||sceKernelGetMemBlockBase(id,&ptr)<0||!ptr)return false;
            usse=fragment_usse;
            const int rc=usse?sceGxmMapFragmentUsseMemory(ptr,bytes,offset):
                sceGxmMapMemory(ptr,bytes,static_cast<SceGxmMemoryAttribFlags>(SCE_GXM_MEMORY_ATTRIB_READ|SCE_GXM_MEMORY_ATTRIB_WRITE));
            mapped=rc>=0;return mapped;
        }
        void release(){
            if(mapped){if(usse)sceGxmUnmapFragmentUsseMemory(ptr);else sceGxmUnmapMemory(ptr);}
            if(id>=0)sceKernelFreeMemBlock(id);
            id=-1;ptr=nullptr;mapped=false;
        }
    };
    bool initialized_=false;
    void* host_=nullptr;
    Block vdm_,vertex_,fragment_,usse_,texture_;
    std::array<Block,2> color_{};
    std::array<SceGxmColorSurface,2> surface_{};
    std::array<SceGxmSyncObject*,2> sync_{};
    SceGxmContext* context_=nullptr;
    SceGxmRenderTarget* target_=nullptr;
    TextureArena arena_{};
    std::array<SceGxmTexture,TextureArena::capacity> textures_{};
    static void callback(const void*){}
public:
    GxmBootResources()=default;
    GxmBootResources(const GxmBootResources&)=delete;
    ~GxmBootResources(){
        if(context_)sceGxmFinish(context_);
        for(auto* s:sync_)if(s)sceGxmSyncObjectDestroy(s);
        if(target_)sceGxmDestroyRenderTarget(target_);
        if(context_)sceGxmDestroyContext(context_);
        for(auto& c:color_)c.release();
        texture_.release();usse_.release();fragment_.release();vertex_.release();vdm_.release();
        std::free(host_);
        if(initialized_)sceGxmTerminate();
    }
    bool initialize(FILE* log){
        SceGxmInitializeParams p{};p.displayQueueMaxPendingCount=1;p.displayQueueCallback=callback;
        p.displayQueueCallbackDataSize=sizeof(void*);p.parameterBufferSize=SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
        int rc=sceGxmInitialize(&p);std::fprintf(log,"[build=B40] gxm_initialize rc=%d\n",rc);
        if(rc<0)return false;
        initialized_=true;
        unsigned offset=0;
        if(!vdm_.init(SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE,false)||
           !vertex_.init(SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE,false)||
           !fragment_.init(SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE,false)||
           !usse_.init(SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE,false,true,&offset))return false;
        host_=std::malloc(SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE);if(!host_)return false;
        SceGxmContextParams c{};c.hostMem=host_;c.hostMemSize=SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE;
        c.vdmRingBufferMem=vdm_.ptr;c.vdmRingBufferMemSize=SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
        c.vertexRingBufferMem=vertex_.ptr;c.vertexRingBufferMemSize=SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE;
        c.fragmentRingBufferMem=fragment_.ptr;c.fragmentRingBufferMemSize=SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE;
        c.fragmentUsseRingBufferMem=usse_.ptr;c.fragmentUsseRingBufferMemSize=SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE;c.fragmentUsseRingBufferOffset=offset;
        rc=sceGxmCreateContext(&c,&context_);std::fprintf(log,"[build=B40] gxm_context rc=%d\n",rc);
        if(rc<0)return false;
        SceGxmRenderTargetParams rt{};rt.width=960;rt.height=544;rt.scenesPerFrame=1;rt.multisampleMode=SCE_GXM_MULTISAMPLE_NONE;rt.driverMemBlock=-1;
        rc=sceGxmCreateRenderTarget(&rt,&target_);std::fprintf(log,"[build=B40] gxm_render_target rc=%d\n",rc);
        if(rc<0)return false;
        for(size_t i=0;i<color_.size();++i){
            if(!color_[i].init(960*544*4,true))return false;
            rc=sceGxmColorSurfaceInit(&surface_[i],SCE_GXM_COLOR_FORMAT_A8B8G8R8,SCE_GXM_COLOR_SURFACE_LINEAR,SCE_GXM_COLOR_SURFACE_SCALE_NONE,SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT,960,544,960,color_[i].ptr);
            if(rc<0||sceGxmSyncObjectCreate(&sync_[i])<0)return false;
        }
        if(!texture_.init(TextureArena::budget,true))return false;
        std::fprintf(log,"[build=B40] gxm_surfaces=2 size=960x544 texture_slots=%u texture_budget=%u\n",TextureArena::capacity,TextureArena::budget);
        return true;
    }
    bool upload_linear(const uint32_t* src,size_t pixels,uint32_t width,uint32_t height,uint32_t pitch,bool opaque){
        if(!width||!height||width>2048||height>2048)return false;
        const uint32_t dst_pitch=(width+7u)&~7u;
        TextureArena::Slot slot{};
        const auto old=arena_.used;
        if(!arena_.reserve(dst_pitch*height*4,slot))return false;
        auto* ptr=reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(texture_.ptr)+slot.offset);
        auto& desc=textures_[arena_.count-1];
        const bool ok=linear_rgba(src,pixels,ptr,slot.bytes/4,width,height,pitch,dst_pitch,opaque)
          &&sceGxmTextureInitLinearStrided(&desc,ptr,SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,width,height,dst_pitch*4)>=0
          &&sceGxmTextureValidate(&desc)>=0;
        if(!ok){--arena_.count;arena_.used=old;}return ok;
    }
    bool empty_scene(FILE* log){
        // Real command submission, but intentionally no draw or visible frame.
        int rc=sceGxmBeginScene(context_,0,target_,nullptr,nullptr,sync_[0],&surface_[0],nullptr);
        std::fprintf(log,"[build=B40] gxm_begin_empty_scene rc=%d\n",rc);
        if(rc<0)return false;
        rc=sceGxmEndScene(context_,nullptr,nullptr);sceGxmFinish(context_);
        std::fprintf(log,"[build=B40] gxm_end_empty_scene rc=%d engine_frame=0\n",rc);
        return rc>=0;
    }
};
inline void probe_gxm(FILE* log){
    // The resource path is tested before the guest; it is not an engine renderer yet.
    GxmBootResources gpu;
    const uint32_t pixels[4]={0xff112233u,0xff445566u,0xff778899u,0xffaabbccu};
    const bool initialized=gpu.initialize(log);
    const bool texture=initialized&&gpu.upload_linear(pixels,4,2,2,2,false);
    const bool scene=initialized&&gpu.empty_scene(log);
    std::fprintf(log,"[build=B40] gxm_probe initialized=%u texture=%u scene=%u engine_frame=0\n",unsigned(initialized),unsigned(texture),unsigned(scene));std::fflush(log);
}
} // namespace tcnyc::vita
#endif
