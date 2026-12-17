// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace tcnyc::vita {
// Exact floor(ns * 733333333 / 1000000000) over all uint64 inputs.
// The downward-rounded Q64 multiplier underestimates by at most one;
// the low 64-bit residual is exact modulo 2^64, and less than 2e9.
inline uint64_t xbox_ticks(uint64_t ns){
    constexpr uint64_t k=0xbbbbbbba4d3abdb8ull;
    const uint32_t a=uint32_t(ns), b=uint32_t(ns>>32);
    constexpr uint32_t c=uint32_t(k),d=uint32_t(k>>32);
    const uint64_t t=uint64_t(b)*c+(uint64_t(a)*c>>32);
    const uint64_t u=uint64_t(a)*d+uint32_t(t);
    uint64_t q=uint64_t(b)*d+(t>>32)+(u>>32);
    const uint64_t rem=ns*733333333ull-q*1000000000ull;
    return q+unsigned(rem>=1000000000ull);
}
// PCM delta is in [-65535,65535], frac in [0,47999].
// Magnitude fits uint32_t. Preserve signed truncation toward zero.
inline int interpolate_pcm(int a,int b,unsigned frac){
    const int delta=b-a;
    const uint32_t product=uint32_t(delta<0?-delta:delta)*frac;
    const int offset=int(product/48000u);
    return a+(delta<0?-offset:offset);
}
struct AudioPhase {
    unsigned index=0,frac=0;
    bool advance(unsigned hz){
        frac+=hz;
        if(frac<48000u)return false;
        frac-=48000u;
        if(++index<64)return false;
        index=0;
        return true;
    }
};
}
