// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>
namespace tcnyc::vita {
// Bounded CPU backing for small, fully cleared, pitch-linear ARGB UI
// surfaces. No guest RAM writeback and no claim of general NV2A emulation.
struct HudSurface {
    uint32_t offset=0,format=0,pitch=0,w=0,h=0;
    unsigned clear_count=0,quad_count=0,world_count=0,inline_count=0,samples=0;
    bool valid=false;
    std::vector<uint32_t> pixels;
    bool clear(uint32_t hx,uint32_t hy,uint32_t fmt,uint32_t pitch_reg,
               uint32_t rx,uint32_t ry,uint32_t flags,uint32_t color){
        w=hx>>16;h=hy>>16;format=fmt;pitch=pitch_reg&65535;
        ++clear_count;quad_count=0;valid=false;
        if(!w||!h||w>256||h>256||(hx&65535)||(hy&65535)||
           (fmt&0xff0f)!=0x0108||pitch<w*4||
           rx!=((w-1)<<16)||ry!=((h-1)<<16)||(flags&0xf0)!=0xf0)
            return false;
        pixels.assign(w*h,color);valid=true;return true;
    }
    static uint32_t blend(uint32_t src,uint32_t dst){
        const unsigned a=src>>24;
        uint32_t v=0;
        for(unsigned s=0;s<32;s+=8)
            v|=((((src>>s)&255)*a+((dst>>s)&255)*(255-a)+127)/255)<<s;
        return v;
    }
};
struct HudSurfaces {
    std::array<HudSurface,8> surfaces{};
    unsigned used=0,restored=0,invalid=0,overflow=0;
    void begin(){used=0;restored=invalid=overflow=0;}
    HudSurface* find(uint32_t offset){
        for(unsigned i=0;i<used;++i)if(surfaces[i].offset==offset)return &surfaces[i];
        return nullptr;
    }
    HudSurface* track(uint32_t offset){
        if(!offset)return nullptr;
        if(auto* s=find(offset))return s;
        if(used==surfaces.size()){++overflow;return nullptr;}
        auto& s=surfaces[used++];
        s.offset=offset;s.format=s.pitch=s.w=s.h=0;
        s.clear_count=s.quad_count=s.world_count=s.inline_count=s.samples=0;
        s.valid=false;
        return &s;
    }
    void invalidate(uint32_t target){
        if(auto* s=track(target)){if(s->valid)++invalid;s->valid=false;}
    }
};
}
