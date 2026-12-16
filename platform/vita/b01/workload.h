// SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
namespace tcnyc::vita {
// One immutable batch of independent jobs; construct before workers start.
// Each worker claims unique indices; caller must join before reusing inputs.
class JobBatch {
    const uint32_t count;
    std::atomic<uint32_t> next{0};
public:
    explicit JobBatch(uint32_t n):count(n){}
    bool claim(uint32_t& job) noexcept {
        auto i=next.load(std::memory_order_relaxed);
        while(i<count){if(next.compare_exchange_weak(i,i+1,std::memory_order_relaxed)){job=i;return true;}}
        return false;
    }
};
// Sum two already-decoded PCM16 streams. Reference for future NEON path.
inline void mix_pcm16(const int16_t* a,const int16_t* b,int16_t* out,size_t n) noexcept {
    for(size_t i=0;i<n;++i){int32_t s=int32_t(a[i])+b[i];out[i]=static_cast<int16_t>(s>32767?32767:s<-32768?-32768:s);}
}
// Offline BC1/BC3 size planning, all mip levels; excludes alignment and metadata.
inline uint64_t bc_bytes(unsigned w,unsigned h,bool bc3,bool mipmaps) noexcept {
    if(!w || !h || w>4096 || h>4096) return 0;
    uint64_t total=0;
    for(;;){total+=uint64_t((w+3)/4)*((h+3)/4)*(bc3?16:8);if(!mipmaps||(w==1&&h==1))return total;w=w>1?w/2:1;h=h>1?h/2:1;}
}
}
