// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
namespace tcnyc::vita {
// Immutable after setup; backing storage is owned by caller.
class FastMemory {
    struct Region { uint32_t start; uint8_t* data; size_t size; };
    std::array<Region,32> regions{};
    std::array<uint8_t,256> index{}; // 0=empty, 255=ambiguous, otherwise region+1
    size_t count=0;
    static constexpr uint64_t limit=uint64_t{1}<<32;
    static uint8_t* span(const Region& r,uint32_t a,size_t n) noexcept {
        if(a<r.start) return nullptr;
        const size_t off=a-r.start;
        return off<r.size && n<=r.size-off ? r.data+off : nullptr;
    }
public:
    bool map(uint32_t a,uint8_t* p,size_t n) noexcept {
        if(!p || !n || count==regions.size() || uint64_t(n)>limit-a) return false;
        const uint64_t end=uint64_t(a)+n;
        for(size_t i=0;i<count;++i)
            if(uint64_t(a)<uint64_t(regions[i].start)+regions[i].size && regions[i].start<end) return false;
        regions[count]={a,p,n};
        for(unsigned b=a>>24;b<=((end-1)>>24);++b) index[b]=index[b]?255:static_cast<uint8_t>(count+1);
        ++count; return true;
    }
    uint8_t* translate(uint32_t a,size_t n) const noexcept {
        if(!n || uint64_t(n)>limit-a) return nullptr;
        const auto k=index[a>>24];
        if(!k) return nullptr;
        if(k!=255) return span(regions[k-1],a,n);
        for(size_t i=0;i<count;++i) if(auto* p=span(regions[i],a,n)) return p;
        return nullptr;
    }
};
struct Budget {
    size_t limit,used=0,peak=0;
    bool acquire(size_t bytes) noexcept {
        if(bytes>limit-used) return false;
        used+=bytes; if(used>peak) peak=used; return true;
    }
    bool release(size_t bytes) noexcept { if(bytes>used) return false; used-=bytes; return true; }
};
constexpr size_t MiB=1024u*1024u;
// Deadline sequence: exactly 30 ticks per second, no cumulative rounding drift.
struct FrameClock {
    uint64_t next_us=0; unsigned remainder=0;
    void reset(uint64_t now) noexcept { next_us=now; remainder=0; }
    uint64_t advance() noexcept {
        next_us+=33333; if(++remainder==3){++next_us; remainder=0;} return next_us;
    }
};
// Offscreen resolution selector. GPU timings only; CPU stalls never trigger downscale.
struct Resolution {
    struct Size { unsigned width,height; };
    static constexpr Size sizes[]={{640,368},{720,408},{800,448},{960,544}};
    unsigned level=1,slow=0,fast=0;
    void sample(unsigned gpu_us,bool valid,bool cpu_limited) noexcept {
        if(!valid || cpu_limited){slow=fast=0;return;}
        if(gpu_us>30000){fast=0;if(++slow>=8){if(level) --level;slow=0;}}
        else if(gpu_us<22000){slow=0;if(++fast>=120){if(level<3) ++level;fast=0;}}
        else slow=fast=0;
    }
};
}
