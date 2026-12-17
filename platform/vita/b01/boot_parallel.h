// SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#ifdef __vita__
#include <psp2/kernel/cpu.h>
#include <psp2/kernel/threadmgr.h>
#endif

namespace tcnyc::vita {
// Partition a single source into non-overlapping ranges. No worker may
// issue a GXM command, mutate guest state or retain the borrowed callback.
struct TextureRanges {
    static unsigned lanes(unsigned bytes,unsigned rows,unsigned helpers){
        if(bytes<65536||rows<2)return 1;
        unsigned n=bytes<131072?2:bytes<262144?3:4;
        if(n>helpers+1)n=helpers+1;
        return n>rows?rows:n;
    }
    static unsigned cut(unsigned rows,unsigned part,unsigned total){
        return unsigned(uint64_t(rows)*part/total);
    }
};
// Claim disjoint blocks; relaxed ordering is sufficient for the counter.
struct JoinBackoff {
    unsigned remaining=0,slow=0;
    uint64_t worst=0;
    bool available(){if(!remaining)return true;--remaining;return false;}
    void observe(uint64_t us){
        if(us>worst)worst=us;
        if(us>1500){++slow;remaining=16;}
    }
};
struct WorkClaims {
    std::atomic<unsigned> next{0};
    unsigned count,chunk;
    WorkClaims(unsigned n,unsigned c):count(n),chunk(c?c:1){}
    bool claim(unsigned& first,unsigned& last){
        first=next.fetch_add(chunk,std::memory_order_relaxed);
        if(first>=count)return false;
        last=first+(count-first<chunk?count-first:chunk);
        return true;
    }
};
#ifdef __vita__
class TexturePool {
    struct Worker {
        SceUID thread=-1,wake=-1,done=-1;
        int requested=-1;
        std::atomic<int> actual{-1};
        std::atomic<bool> ready{false};
        void (*call)(void*,unsigned,unsigned)=nullptr;
        void* context=nullptr;
        unsigned first=0,last=0,jobs=0;
        uint64_t active_us=0;
        static int run(SceSize size,void* arg){
            Worker* self=nullptr;
            if(size!=sizeof self)return -1;
            std::memcpy(&self,arg,size);
            Worker& w=*self;
            w.actual.store(sceKernelGetCpuId(),std::memory_order_release);
            sceKernelSignalSema(w.done,1);
            for(;;){
                if(sceKernelWaitSema(w.wake,1,nullptr)<0)return -1;
                if(!w.ready.load(std::memory_order_acquire))return -1;
                if(!w.call)return 0;
                const auto begin=std::chrono::steady_clock::now();
                w.call(w.context,w.first,w.last);
                w.active_us+=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-begin).count();
                w.ready.store(false,std::memory_order_release);
                sceKernelSignalSema(w.done,1);
            }
        }
        void close(){
            if(thread>=0){
                call=nullptr;ready.store(true,std::memory_order_release);
                sceKernelSignalSema(wake,1);
                sceKernelWaitThreadEnd(thread,nullptr,nullptr);
                sceKernelDeleteThread(thread);thread=-1;
            }
            if(done>=0){sceKernelDeleteSema(done);done=-1;}
            if(wake>=0){sceKernelDeleteSema(wake);wake=-1;}
        }
        bool start(int core){
            requested=core;
            wake=sceKernelCreateSema("tcnyc_tex_wake",0,0,1,nullptr);
            done=sceKernelCreateSema("tcnyc_tex_done",0,0,1,nullptr);
            if(wake<0||done<0){close();return false;}
            const int mask=core==3?SCE_KERNEL_CPU_MASK_SYSTEM:SCE_KERNEL_CPU_MASK_USER_0<<core;
            thread=sceKernelCreateThread("tcnyc_texture",run,0x10000100,64*1024,0,mask,nullptr);
            if(thread<0){close();return false;}
            Worker* self=this;
            if(sceKernelStartThread(thread,sizeof self,&self)<0){
                sceKernelDeleteThread(thread);thread=-1;close();return false;
            }
            if(sceKernelWaitSema(done,1,nullptr)<0||actual.load(std::memory_order_acquire)!=core){
                close();return false;
            }
            return true;
        }
    } workers_[3];
    unsigned count_=0;
    JoinBackoff backoff_[3];
    bool overlapping_=false;
public:
    int pin_rc=-1,main_core=-1;
    int render_tid=-1,render_pin_rc=-1;
    unsigned render_pins=0,serial_batches=0,slow_joins=0;
    uint64_t max_join_us=0;
    unsigned overlap_batches=0,overlap_fallbacks=0,nested_serial=0;
    uint64_t overlap_foreground_us=0,overlap_tail_us=0;
    unsigned mask=0,dispatches=0;
    uint64_t wait_us=0;
    unsigned jobs(int core)const{
        for(unsigned i=0;i<count_;++i)if(workers_[i].requested==core)return workers_[i].jobs;
        return 0;
    }
    uint64_t work_us(int core)const{
        for(unsigned i=0;i<count_;++i)if(workers_[i].requested==core)return workers_[i].active_us;
        return 0;
    }
    void start(){
        const int current=sceKernelGetCpuId();
        const int main_cpu=current>=0&&current<=2?current:0;
        main_core=main_cpu;
        pin_rc=sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(),SCE_KERNEL_CPU_MASK_USER_0<<main_cpu);
        // Test the actual scheduling capability, not a plugin file name.
        for(int core=0;core<4;++core){
            if(core==main_cpu)continue;
            if(workers_[count_].start(core)){mask|=1u<<core;++count_;}
        }
    }
    void bind_render_caller(){
        const auto tid=sceKernelGetThreadId();
        if(tid==render_tid||main_core<0)return;
        render_tid=tid;
        render_pin_rc=sceKernelChangeThreadCpuAffinityMask(tid,SCE_KERNEL_CPU_MASK_USER_0<<main_core);
        ++render_pins;
    }
    void stop(){
        while(count_)workers_[--count_].close();
        mask=0;
    }
    // Workers execute a shared, atomic-claim job while the caller submits
    // the previous immutable batch. The caller joins and steals unfinished
    // chunks before either borrowed buffer can be reused. No worker uses GXM.
    template<class Prepare,class Foreground>
    void overlap(unsigned bytes,unsigned tasks,Prepare& prepare,Foreground foreground){
        if(overlapping_||!tasks){++overlap_fallbacks;foreground();prepare();return;}
        unsigned selected[3],n=0,active=0;
        const int current=sceKernelGetCpuId();
        for(unsigned j=0;j<count_;++j){
            if(!backoff_[j].available()||workers_[j].requested==current)continue;
            if(n<3)selected[n++]=j;
        }
        // Unlike split(), all helpers may run while the caller does GXM.
        // The system core participates only in sufficiently large groups.
        overlapping_=true;
        for(unsigned i=0;i<n;++i){
            auto& w=workers_[selected[i]];
            if(w.requested==3&&bytes<262144)continue;
            w.first=0;w.last=tasks;w.context=&prepare;
            w.call=[](void* p,unsigned,unsigned){(*static_cast<Prepare*>(p))();};
            w.ready.store(true,std::memory_order_release);
            if(sceKernelSignalSema(w.wake,1)>=0)active|=1u<<i;
            else w.ready.store(false,std::memory_order_release);
        }
        if(active)++overlap_batches;else ++overlap_fallbacks;
        const auto start=std::chrono::steady_clock::now();
        auto finish=[&](){
            const auto tail=std::chrono::steady_clock::now();
            overlap_foreground_us+=std::chrono::duration_cast<std::chrono::microseconds>(tail-start).count();
            // Help with remaining chunks rather than just sleeping.
            prepare();
            for(unsigned i=0;i<n;++i)if(active&(1u<<i)){
                const auto j=selected[i];auto& w=workers_[j];
                const auto before=std::chrono::steady_clock::now();
                while(sceKernelWaitSema(w.done,1,nullptr)<0)sceKernelDelayThread(50);
                while(w.ready.load(std::memory_order_acquire))sceKernelDelayThread(1);
                const auto us=uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-before).count());
                backoff_[j].observe(us);if(us>1500)++slow_joins;
                if(us>max_join_us)max_join_us=us;
                ++w.jobs;
            }
            overlap_tail_us+=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-tail).count();
            overlapping_=false;
        };
        try{foreground();}catch(...){finish();throw;}
        finish();
    }
    template<class F> void split(unsigned bytes,unsigned rows,F f,unsigned helper_limit=3,bool user_only=false){
        // A foreground texture upload cannot overwrite a worker callback
        // while that worker is preparing the next geometry batch.
        if(overlapping_){++nested_serial;f(0,rows);return;}
        // Caller affinity can differ when the serialized guest switches threads.
        unsigned selected[3],available=0;
        const int current=sceKernelGetCpuId();
        for(unsigned j=0;j<count_;++j){
            if(!backoff_[j].available())continue;
            if(workers_[j].requested==current||(user_only&&workers_[j].requested==3))continue;
            if(available<helper_limit)selected[available++]=j;
        }
        const unsigned lanes=TextureRanges::lanes(bytes,rows,available);
        if(lanes==1){++serial_batches;f(0,rows);return;}
        ++dispatches;
        unsigned active=0;
        for(unsigned i=1;i<lanes;++i){
            auto& w=workers_[selected[i-1]];
            w.first=TextureRanges::cut(rows,i,lanes);
            w.last=TextureRanges::cut(rows,i+1,lanes);
            w.context=&f;
            w.call=[](void* p,unsigned a,unsigned b){(*static_cast<F*>(p))(a,b);};
            w.ready.store(true,std::memory_order_release);
            if(sceKernelSignalSema(w.wake,1)>=0)active|=1u<<(i-1);
            else{w.ready.store(false,std::memory_order_release);f(w.first,w.last);}
        }
        f(0,TextureRanges::cut(rows,1,lanes));
        const auto start=std::chrono::steady_clock::now();
        for(unsigned i=0;i<lanes-1;++i)if(active&(1u<<i)){
            const auto j=selected[i];
            auto& w=workers_[j];
            const auto before=std::chrono::steady_clock::now();
            while(sceKernelWaitSema(w.done,1,nullptr)<0)sceKernelDelayThread(50);
            while(w.ready.load(std::memory_order_acquire))sceKernelDelayThread(1);
            const auto us=uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-before).count());
            backoff_[j].observe(us);
            if(us>1500)++slow_joins;
            if(us>max_join_us)max_join_us=us;
            ++w.jobs;
        }
        wait_us+=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();
    }
};
#endif
}
