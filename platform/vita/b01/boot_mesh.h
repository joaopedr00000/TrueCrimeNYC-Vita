// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#ifdef __vita__
#include <psp2/kernel/sysmem.h>
#endif

namespace tcnyc::vita {
struct MeshPoint {float x,y,z,u,v;};
class MeshCache {
    struct Entry {
        const uint8_t* src=nullptr;
        float scale=0;
        unsigned count=0,stamp=0;
        MeshPoint decoded[256];
        uint8_t snapshot[256*14];
    };
    // Four ways per set, allocated only as needed, at most 17.1 MiB.
    Entry* slots_[2048]{};
#ifdef __vita__
    // Keep streaming and thread stacks independent of the mesh budget.
    SceUID blocks_[16]{};
    unsigned allocated_=0;
    uint8_t* page_=nullptr;
    bool limited_=false;
    Entry* allocate(){
        if(limited_||allocated_>=2048)return nullptr;
        if(!(allocated_%128)){
            constexpr unsigned size=(128*sizeof(Entry)+4095u)&~4095u;
            SceKernelFreeMemorySizeInfo info{};info.size=sizeof info;
            limited_=true;
            if(sceKernelGetFreeMemorySize(&info)<0||info.size_user<int((32u<<20)+size))return nullptr;
            const auto id=sceKernelAllocMemBlock("tcnyc_mesh",SCE_KERNEL_MEMBLOCK_TYPE_USER_RW,size,nullptr);
            if(id<0)return nullptr;
            void* p=nullptr;
            if(sceKernelGetMemBlockBase(id,&p)<0){sceKernelFreeMemBlock(id);return nullptr;}
            blocks_[allocated_/128]=id;page_=static_cast<uint8_t*>(p);limited_=false;
            bytes+=size;
        }
        return new(page_+(allocated_++%128)*sizeof(Entry)) Entry;
    }
#else
    Entry* allocate(){
        auto* p=new(std::nothrow) Entry;
        if(p)bytes+=sizeof(Entry);
        return p;
    }
#endif
    unsigned clock_=0;
public:
    MeshCache()=default;
    MeshCache(const MeshCache&)=delete;
    MeshCache& operator=(const MeshCache&)=delete;
    ~MeshCache(){
#ifdef __vita__
        for(unsigned i=0;i<(allocated_+127)/128;++i)sceKernelFreeMemBlock(blocks_[i]);
#else
        for(auto* p:slots_)delete p;
#endif
    }
    unsigned hits=0,misses=0,bytes=0,reused=0;
    template<class Decode>
    const MeshPoint* get(const uint8_t* p,unsigned n,float scale,Decode decode){
        if(!p||n<8||n>256)return nullptr;
        const uint32_t key=uint32_t(uintptr_t(p)>>1)^n;
        auto* set=slots_+((key*2654435761u)>>23)*4;
        auto* slot=set;
        for(unsigned i=0;i<4;++i){
            if(!set[i]){slot=set+i;break;}
            auto& e=*set[i];
            if(e.src==p&&e.count==n){
                // Streaming can replace the contents without changing the address.
                if(e.scale==scale&&!std::memcmp(p,e.snapshot,n*14)){
                    e.stamp=++clock_;++hits;reused+=n;return e.decoded;
                }
                slot=set+i;break;
            }
            if(e.stamp<(*slot)->stamp)slot=set+i;
        }
        ++misses;
        if(!*slot){
            *slot=allocate();
            if(!*slot)return nullptr;

        }
        auto& e=**slot;
        e.src=p;e.count=n;e.scale=scale;e.stamp=++clock_;
        std::memcpy(e.snapshot,p,14*n);
        for(unsigned i=0;i<n;++i)e.decoded[i]=decode(e.snapshot+14*i);
        return e.decoded;
    }
};
}
