// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>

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
    std::unique_ptr<Entry> slots_[2048];
    unsigned clock_=0;
public:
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
            slot->reset(new(std::nothrow) Entry);
            if(!*slot)return nullptr;
            bytes+=sizeof(Entry);
        }
        auto& e=**slot;
        e.src=p;e.count=n;e.scale=scale;e.stamp=++clock_;
        std::memcpy(e.snapshot,p,14*n);
        for(unsigned i=0;i<n;++i)e.decoded[i]=decode(e.snapshot+14*i);
        return e.decoded;
    }
};
}
