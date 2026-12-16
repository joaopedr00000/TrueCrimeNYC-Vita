// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
namespace tcnyc::vita {
// Fixed-capacity cache index. Caller owns resources and fences. A resource is
// not evictable until its last GPU/CPU use has completed; no implicit spill.
template<size_t N> class Residency {
    static_assert(N>0);
    struct Slot {uint64_t key=0, bytes=0, used_at=0, fence=0;bool live=false;};
    std::array<Slot,N> slots{};
    uint64_t limit,used_=0,peak_=0;
public:
    explicit Residency(uint64_t cap):limit(cap){}
    uint64_t used()const{return used_;} uint64_t peak()const{return peak_;}
    bool insert(uint64_t key,uint64_t bytes,uint64_t frame,uint64_t fence){
        if(!bytes||bytes>limit-used_)return false;
        for(const auto& s:slots)if(s.live&&s.key==key)return false;
        for(auto& s:slots)if(!s.live){s={key,bytes,frame,fence,true};used_+=bytes;if(used_>peak_)peak_=used_;return true;}
        return false;
    }
    bool touch(uint64_t key,uint64_t frame,uint64_t fence){
        for(auto& s:slots)if(s.live&&s.key==key){
            if(frame<s.used_at||fence<s.fence)return false;
            s.used_at=frame;s.fence=fence;return true;
        }
        return false;
    }
    bool oldest(uint64_t completed,uint64_t& key)const{
        const Slot* best=nullptr;
        for(const auto& s:slots)if(s.live&&s.fence<=completed&&(!best||s.used_at<best->used_at))best=&s;
        if(!best)return false;
        key=best->key;return true;
    }
    bool erase(uint64_t key,uint64_t completed){
        for(auto& s:slots)if(s.live&&s.key==key&&s.fence<=completed){used_-=s.bytes;s.live=false;return true;}
        return false;
    }
};
// Initial texture residency policy: 96 simultaneous entries, 32 MiB payload
// plus 4 MiB provisional overhead; actual allocation bytes must be charged.
inline constexpr size_t kTextureSlots=96;
inline constexpr uint64_t kTextureBudget=36ull*1024*1024;
using TextureResidency=Residency<kTextureSlots>;
// Classify only with evidence, not based on frame rate alone. CPU/GPU samples
// denote measured critical paths, not sums of overlapping worker durations.
enum class Bound {Unknown,CPU,GPU,RAM,VMEM,Bandwidth,Mixed,WithinBudget};
struct Sample {
    uint32_t cpu_us=0,gpu_us=0,io_wait_us=0,frame_us=0;
    bool cpu_valid=false,gpu_valid=false,io_valid=false;
    bool ram_rejected=false,vram_rejected=false;
};
inline Bound classify(const Sample& s){
    unsigned count=0;Bound last=Bound::Unknown;
    auto set=[&](bool yes,Bound b){if(yes){++count;last=b;}};
    set(s.ram_rejected,Bound::RAM);set(s.vram_rejected,Bound::VMEM);
    set(s.cpu_valid&&s.cpu_us>33333,Bound::CPU);
    set(s.gpu_valid&&s.gpu_us>33333,Bound::GPU);
    set(s.io_valid&&s.io_wait_us>33333,Bound::Bandwidth);
    if(count>1)return Bound::Mixed;
    if(count)return last;
    if(s.frame_us&&s.frame_us<=33333&&s.cpu_valid&&s.gpu_valid&&s.io_valid)return Bound::WithinBudget;
    return Bound::Unknown;
}
inline const char* label(Bound b){
    switch(b){case Bound::CPU:return "[CPU-bound]";case Bound::GPU:return "[GPU-bound]";
    case Bound::RAM:return "[RAM-bound]";case Bound::VMEM:return "[VMEM-bound]";
    case Bound::Bandwidth:return "[bandwidth-bound]";case Bound::Mixed:return "[bound=mixed]";
    case Bound::WithinBudget:return "[bound=none_observed]";default:return "[bound=unknown]";}
}
inline void log_sample(FILE* f,uint64_t frame,const Sample& s){
    if(!f)return;
    std::fprintf(f,"%s build=B02 frame=%llu frame_us=%u cpu_us=%u cpu_valid=%d gpu_us=%u gpu_valid=%d io_wait_us=%u io_valid=%d ram_rejected=%d vmem_rejected=%d\n",
        label(classify(s)),static_cast<unsigned long long>(frame),s.frame_us,s.cpu_us,s.cpu_valid,s.gpu_us,s.gpu_valid,s.io_wait_us,s.io_valid,s.ram_rejected,s.vram_rejected);
}
}
