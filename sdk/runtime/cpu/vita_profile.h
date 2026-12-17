// SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/cpu.h>
#endif
namespace tcnyc::profile {
enum Stage : unsigned { guest,scene,decode,present,kernel,io,wait,stages };
#ifdef TCNYC_PROFILE_GUEST
// All guest writers hold BootThreads' execution gate. The independent
// sampler only observes the current guest leaf and stage; it never touches
// guest memory or the renderer. Guest yields save/restore the shadow state.
inline std::atomic<uint32_t> active{0},stage{guest},phase{0};
struct Scope {
    uint32_t previous;
    explicit Scope(uint32_t va):previous(active.load(std::memory_order_relaxed)){
        active.store(va,std::memory_order_relaxed);
    }
    ~Scope(){active.store(previous,std::memory_order_relaxed);}
    Scope(const Scope&)=delete;
    Scope& operator=(const Scope&)=delete;
};
struct StageScope {
    uint32_t previous;
    explicit StageScope(Stage value):previous(stage.load(std::memory_order_relaxed)){
        stage.store(value,std::memory_order_relaxed);
    }
    ~StageScope(){stage.store(previous,std::memory_order_relaxed);}
};
struct State {uint32_t va,stage;};
inline State suspend(){
    State old{active.load(std::memory_order_relaxed),stage.load(std::memory_order_relaxed)};
    active.store(0,std::memory_order_release);stage.store(guest,std::memory_order_relaxed);
    return old;
}
inline void resume(State old){
    stage.store(old.stage,std::memory_order_relaxed);active.store(old.va,std::memory_order_release);
}
inline void set_phase(unsigned p){phase.store(p,std::memory_order_relaxed);}
struct Slot {
    std::atomic<uint32_t> va{0};
    std::atomic<uint32_t> samples[3]{};
    std::atomic<uint32_t> us[3]{};
};
inline std::array<Slot,8192> table{};
inline std::atomic<uint32_t> ticks[3]{},observed_us[3]{},lost[3]{},idle_us[3]{};
inline std::atomic<uint32_t> stage_us[3][stages]{};
// A weighted periodic observation is a wall-residence estimate, not a
// hardware cycle counter. Cap scheduler gaps rather than attributing them
// to whichever leaf happened to be visible when the sampler woke.
inline void sample(uint32_t va,unsigned st,unsigned ph,uint32_t dt){
    if(ph>2||st>=stages)return;
    ++ticks[ph];
    const uint32_t weight=std::min(dt,5000u);
    observed_us[ph].fetch_add(weight,std::memory_order_relaxed);
    if(!va){idle_us[ph].fetch_add(weight,std::memory_order_relaxed);return;}
    stage_us[ph][st].fetch_add(weight,std::memory_order_relaxed);
    if(st!=guest&&st!=scene)return;
    unsigned idx=((va*2654435761u)>>19)&8191u;
    for(unsigned probe=0;probe<8192;++probe,idx=(idx+1)&8191u){
        auto& slot=table[idx];
        const auto key=slot.va.load(std::memory_order_relaxed);
        if(key&&key!=va)continue;
        if(!key)slot.va.store(va,std::memory_order_release);
        slot.samples[ph].fetch_add(1,std::memory_order_relaxed);
        slot.us[ph].fetch_add(weight,std::memory_order_relaxed);
        return;
    }
    ++lost[ph];
}
inline void report(FILE* f,unsigned ph,unsigned swap){
    if(ph>2)return;
    struct Rank {uint32_t va=0,us=0,n=0;};
    std::array<Rank,20> top{};
    uint64_t total=0;
    for(const auto& e:table){
        Rank v{e.va.load(std::memory_order_acquire),e.us[ph].load(std::memory_order_relaxed),e.samples[ph].load(std::memory_order_relaxed)};
        total+=v.us;
        if(!v.va||!v.us||v.us<=top.back().us)continue;
        unsigned i=19;
        while(i&&v.us>top[i-1].us){top[i]=top[i-1];--i;}
        top[i]=v;
    }
    std::fprintf(f,"[bound=unknown] [profile=B48] phase=%u swap=%u samples=%u observed_us=%u guest_leaf_us=%llu no_guest_us=%u lost=%u method=weighted_wall_sampling\n",
        ph,swap,ticks[ph].load(),observed_us[ph].load(),(unsigned long long)total,idle_us[ph].load(),lost[ph].load());
    std::fprintf(f,"[bound=unknown] [profile=B48] stage_us guest=%u scene=%u decode=%u present=%u kernel=%u io=%u wait=%u\n",
        stage_us[ph][guest].load(),stage_us[ph][scene].load(),stage_us[ph][decode].load(),stage_us[ph][present].load(),stage_us[ph][kernel].load(),stage_us[ph][io].load(),stage_us[ph][wait].load());
    for(unsigned i=0;i<top.size()&&top[i].va;++i)
        std::fprintf(f,"[bound=unknown] [profile=B48] rank=%u va=%08x samples=%u estimated_leaf_us=%u share_guest_x100=%u\n",
            i+1,top[i].va,top[i].n,top[i].us,total?unsigned(uint64_t(top[i].us)*10000/total):0);
}
#ifdef __vita__
inline SceUID sampler_tid=-1;
inline std::atomic<bool> quit{false};
inline int sampler(SceSize,void*){
    uint64_t last=sceKernelGetSystemTimeWide();
    uint32_t rng=1;
    while(!quit.load(std::memory_order_relaxed)){
        rng=rng*1664525u+1013904223u;
        sceKernelDelayThread(1100u+(rng>>23));
        const uint64_t now=sceKernelGetSystemTimeWide();
        const auto va=active.load(std::memory_order_acquire);
        const auto st=stage.load(std::memory_order_relaxed),ph=phase.load(std::memory_order_relaxed);
        sample(va,st,ph,unsigned(std::min<uint64_t>(now-last,5000)));
        last=now;
    }
    return 0;
}
inline void start(FILE* f){
    const int current=sceKernelGetCpuId();
    const int core=current==0?2:0;
    sampler_tid=sceKernelCreateThread("tcnyc_profile",sampler,0x10000100,32*1024,0,SCE_KERNEL_CPU_MASK_USER_0<<core,nullptr);
    int rc=sampler_tid;
    if(sampler_tid>=0){
        rc=sceKernelStartThread(sampler_tid,0,nullptr);
        if(rc<0){sceKernelDeleteThread(sampler_tid);sampler_tid=-1;}
    }
    std::fprintf(f,"[bound=unknown] [profile=B48] sampler_tid=%d start_rc=%08x interval_us=1100..1611 core=%d\n",sampler_tid,unsigned(rc),core);
}
inline void stop(){
    if(sampler_tid<0)return;
    quit.store(true);sceKernelWaitThreadEnd(sampler_tid,nullptr,nullptr);
    sceKernelDeleteThread(sampler_tid);sampler_tid=-1;
}
#else
inline void start(FILE*){}
inline void stop(){}
#endif
#else
struct Scope {explicit Scope(uint32_t){}};
struct StageScope {explicit StageScope(Stage){}};
struct State {};
inline State suspend(){return {};}
inline void resume(State){}
inline void set_phase(unsigned){}
inline void start(FILE*){}
inline void stop(){}
inline void report(FILE*,unsigned,unsigned){}
#endif
}
