// SPDX-License-Identifier: MIT
#pragma once
#include "cpu/x86_ops.h"
#include "cpu/vita_profile.h"
#include "boot_files.h"
#include "boot_status.h"
#include "boot_dispatch.h"
#include "kernel/crypto.h"
#include <array>
#include <atomic>
#include <vector>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <chrono>
#include <limits>
#include <memory>
#include <new>
#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/cpu.h>
#else
#include <thread>
#include <chrono>
#endif
namespace tcnyc::vita {
struct ThreadExit {uint32_t status;};
// Bounded bootstrap. Serialize guest execution until wait/dispatcher and
// dynamic mapping lifetimes are ported. Native worker creation is real.
class BootThreads {
    static constexpr uint32_t slots=8, stack_size=2*1024*1024;
    static constexpr uint32_t stack_base=0xd1000000, sys_base=0xb0000000;
    struct Worker {
        BootThreads* owner=nullptr;
        uint32_t index=0, start=0, system=0, arg=0, stack=0, tls=0;
        bool used=false, handle_open=false;
        std::unique_ptr<uint8_t[]> guest_stack;
        std::atomic<bool> suspended{false};
        int result=0;
#ifdef __vita__
        SceUID native=-1;
#else
        std::thread native;
#endif
    };
    std::array<Worker,slots> workers_{};
    BootFiles files_;
    BootObjects objects_;
    std::array<BootApcs,slots> apcs_{};
    std::array<uint32_t,slots> priorities_{};
    uint64_t started_=0;
    uint32_t references_=0,reads_=0,opens_=0,vm_calls_=0,alloc_calls_=0;
    uint64_t read_bytes_=0,last_flush_=0,io_us_=0;
    unsigned io_calls_=0;
    bool logged_profile_=false;
    void checkpoint(bool force=false){
        const auto now=now_us();
        if(force||now-last_flush_>=500000){std::fflush(log_);last_flush_=now;}
    }
    BootApcs& pending(const X86Context& ctx){return apcs_.at((ctx.fs_base-sys_base)/4096);}
    std::vector<uint8_t> backing_;
    uint8_t* base_=nullptr; FILE* log_=nullptr;
    std::atomic_flag gate_=ATOMIC_FLAG_INIT;
    std::atomic<uint32_t> gate_waits_{0},gate_wait_us_{0};
    std::atomic<bool> stopping_{false};
    struct Timer {uint32_t address=0,dpc=0,period_ms=0;uint64_t due_us=0;bool armed=false;};
    std::array<Timer,64> timers_{};
    bool pumping_=false;
    struct Irq {uint32_t object=0,routine=0,context=0,irq=0;bool connected=false;};
    std::array<Irq,16> irq_{};
    struct Contiguous {uint32_t offset=0,size=0;std::unique_ptr<uint8_t[]> storage;std::vector<uint8_t> persistent;};
    std::vector<Contiguous> contiguous_;
    static constexpr uint32_t physical_size=192u<<20,physical_budget=96u<<20;
    uint32_t physical_used_=0,cache_pages_=16;
    uint32_t alloc_contiguous(uint32_t len,uint32_t lo,uint32_t hi,uint32_t alignment){
        if(len>physical_budget)return 0;
        len=std::max(4096u,(len+4095u)&~4095u);
        alignment=std::max(alignment,4096u);
        if(alignment&(alignment-1))return 0;
        lo=std::max(lo,0x100000u);hi=std::min(hi,physical_size-1);
        if(lo>hi||uint64_t(lo)+len>uint64_t(hi)+1||len>physical_budget-physical_used_)return 0;
        // Records stay sorted by descending physical offset. Walk the
        // occupied ranges once, including holes left by streaming frees.
        uint32_t offset=(hi+1-len)&~(alignment-1);
        auto where=contiguous_.begin();
        for(;where!=contiguous_.end();++where){
            const auto& r=*where;
            if(uint64_t(r.offset)+r.size<=offset)break;
            if(uint64_t(offset)+len<=r.offset)continue;
            if(r.offset<len)return 0;
            offset=(r.offset-len)&~(alignment-1);
        }
        if(offset<lo)return 0;
        std::unique_ptr<uint8_t[]> mem(new(std::nothrow) uint8_t[len+4095u]);
        if(!mem&&files_.cached_bytes()){
            files_.release_cache();mem.reset(new(std::nothrow) uint8_t[len+4095u]);
        }
        if(!mem)return 0;
        auto* p=reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(mem.get())+4095u)&~uintptr_t(4095u));
        // Guest-contiguous aliases; host memory is NOT yet a GXM DMA allocation.
        if(!pages().map(0x80000000u+offset,p,len))return 0;
        if(!pages().map(0xf0000000u+offset,p,len)){pages().unmap(0x80000000u+offset,len);return 0;}
        std::memset(p,0,len);
        Contiguous slot;slot.offset=offset;slot.size=len;slot.storage=std::move(mem);
        try{
            slot.persistent.assign(len/4096,0);
            contiguous_.insert(where,std::move(slot));
        }catch(const std::bad_alloc&){
            pages().unmap(0x80000000u+offset,len);
            pages().unmap(0xf0000000u+offset,len);
            return 0;
        }
        physical_used_+=len;
        return 0x80000000u+offset;
    }
    static uint32_t physical_offset(uint32_t va){
        if(va>=0x80000000u&&va<0x80000000u+physical_size)return va-0x80000000u;
        if(va>=0xf0000000u&&va<0xf0000000u+physical_size)return va-0xf0000000u;
        return 0xffffffffu;
    }
    bool free_contiguous(uint32_t va){
        const auto off=physical_offset(va);
        for(auto& r:contiguous_)if(r.size&&r.offset==off){
            pages().unmap(0x80000000u+r.offset,r.size);pages().unmap(0xf0000000u+r.offset,r.size);
            physical_used_-=r.size;contiguous_.erase(contiguous_.begin()+(&r-contiguous_.data()));return true;
        }
        return false;
    }
    struct Reserve {
        uint32_t va=0,size=0,protect=0;
        std::unique_ptr<uint8_t[]> storage;
        uint8_t* aligned=nullptr;
        std::vector<uint8_t> committed;
    };
    std::array<Reserve,128> reservations_{};
    uint32_t allocated_bytes_=0;
    static constexpr uint32_t virtual_budget=96u<<20;
    vita_guest::PageTable& pages(){return *reinterpret_cast<vita_guest::PageTable*>(base_);}
    Reserve* reservation(uint32_t va){
        for(auto& r:reservations_)if(r.size&&va>=r.va&&uint64_t(va)<uint64_t(r.va)+r.size)return &r;
        return nullptr;
    }
    bool range_free(uint32_t va,uint32_t len){
        if(va<0x10000u||uint64_t(va)+len>0x7ffe0000ull)return false;
        for(auto& r:reservations_)if(r.size&&uint64_t(va)<uint64_t(r.va)+r.size&&uint64_t(r.va)<uint64_t(va)+len)return false;
        for(uint64_t p=va;p<uint64_t(va)+len;p+=4096)if(pages().pages[p>>12])return false;
        return true;
    }
    void release(Reserve& r){
        for(uint32_t i=0;i<r.committed.size();++i)if(r.committed[i])pages().unmap(r.va+i*4096,4096);
        if(r.storage)allocated_bytes_-=r.size;
        r=Reserve{};
    }
    uint32_t allocate_virtual(uint32_t& va,uint32_t& len,uint32_t flags,uint32_t protection){
        constexpr uint32_t invalid=0xc000000d,conflict=0xc0000018,no_memory=0xc0000017;
        if(!len||uint64_t(va)+len>0x7ffe0000ull||!(flags&0x3000u)||flags&~0x103000u)return invalid;
        // Only RW/read-only metadata is represented; no guest code executes
        // from these pages. Other protection types must be ported explicitly.
        if(protection!=4&&protection!=2)return 0xc0000045;
        const bool commit=(flags&0x1000)!=0,reserve=(flags&0x2000)!=0||(!va&&commit);
        Reserve* slot=nullptr;bool created=false;
        if(reserve){
            uint32_t first=va&~0xffffu;
            const uint64_t n=va?((uint64_t(va)+len+65535)&~65535ull)-first:(uint64_t(len)+65535)&~65535ull;
            if(!n||n>0x7ffd0000u)return invalid;
            const auto bytes=static_cast<uint32_t>(n);
            if(!first){
                if(flags&0x100000u){for(uint32_t p=(0x7ffe0000u-bytes)&~65535u;p>=0x10000u;p-=65536){if(range_free(p,bytes)){first=p;break;}}}
                else{for(uint32_t p=0x10000u;uint64_t(p)+bytes<=0x7ffe0000ull;p+=65536){if(range_free(p,bytes)){first=p;break;}}}
                if(!first)return no_memory;
            }else if(!range_free(first,bytes))return conflict;
            for(auto& r:reservations_)if(!r.size){slot=&r;break;}
            if(!slot)return no_memory;
            try{slot->committed.assign(bytes/4096,0);}catch(const std::bad_alloc&){return no_memory;}
            slot->va=first;slot->size=bytes;slot->protect=protection;created=true;va=first;len=bytes;
        }
        if(!commit)return 0;
        if(!slot)slot=reservation(va);
        if(!slot)return 0xc0000045;
        const uint32_t first=va&~4095u;
        const uint64_t end=(uint64_t(va)+len+4095)&~4095ull;
        if(end>uint64_t(slot->va)+slot->size){if(created)release(*slot);return conflict;}
        // One backing allocation per reservation preserves contiguous raw spans.
        // Reserve alone allocates only metadata; first commit pays full backing.
        if(!slot->storage){
            if(slot->size>virtual_budget-allocated_bytes_){if(created)release(*slot);return no_memory;}
            slot->storage.reset(new(std::nothrow) uint8_t[slot->size+4095u]);
            if(!slot->storage&&files_.cached_bytes()){
                files_.release_cache();slot->storage.reset(new(std::nothrow) uint8_t[slot->size+4095u]);
            }
            if(!slot->storage){if(created)release(*slot);return no_memory;}
            slot->aligned=reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(slot->storage.get())+4095u)&~uintptr_t(4095u));
            allocated_bytes_+=slot->size;
        }
        for(uint32_t p=first;p<end;p+=4096){
            auto idx=(p-slot->va)/4096;if(slot->committed[idx])continue;
            auto* ptr=slot->aligned+idx*4096;
            if(!pages().map(p,ptr,4096))return conflict; // invariant: reservation is exclusive
            std::memset(ptr,0,4096);slot->committed[idx]=1;
        }
        va=first;len=static_cast<uint32_t>(end-first);return 0;
    }
    uint32_t free_virtual(uint32_t& va,uint32_t& len,uint32_t flags){
        auto* r=reservation(va);if(!r)return 0xc000009f;
        if(flags==0x8000){
            if(va!=r->va||(len&&len!=r->size))return 0xc000000d;
            len=r->size;release(*r);return 0;
        }
        if(flags!=0x4000)return 0xc000000d;
        const uint32_t first=va&~4095u;const uint64_t end=len?(uint64_t(va)+len+4095)&~4095ull:uint64_t(r->va)+r->size;
        if(end>uint64_t(r->va)+r->size)return 0xc000000d;
        for(uint32_t p=first;p<end;p+=4096){
            auto i=(p-r->va)/4096;if(r->committed[i]){pages().unmap(p,4096);r->committed[i]=0;}
        }
        va=first;len=static_cast<uint32_t>(end-first);return 0;
    }
    static uint64_t now_us(){
#ifdef __vita__
        return static_cast<uint64_t>(sceKernelGetSystemTimeWide());
#else
        return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
    }
    Timer* timer(uint32_t addr,bool create){
        Timer* empty=nullptr;
        for(auto& t:timers_){if(t.address==addr)return &t;if(!t.address&&!empty)empty=&t;}
        if(create&&empty){empty->address=addr;return empty;}return nullptr;
    }
    // Cooperative delivery at kernel safe points: no asynchronous guest writes.
    // The existing bootstrap serializes guest execution. A timer cannot fire
    // while guest code never yields; full dispatcher integration is still needed.
    bool pump(X86Context& ctx){
        if(pumping_)return true;
        pumping_=true;
        struct Reset{bool& v;~Reset(){v=false;}} reset{pumping_};
        const auto now=now_us();
        for(auto& t:timers_){
            if(!t.armed||t.due_us>now)continue;
            if(t.period_ms)t.due_us=now+uint64_t(t.period_ms)*1000;
            else{t.armed=false;auto* p=x86_guest_span(base_,t.address,0x28);p[3]=0;}
            write(t.address+4,1);
            if(t.dpc){
                const uint32_t d=t.dpc,fn=read(d+0xc),arg=read(d+0x10);
                if(!fn)return false;
                X86Context call=ctx;auto* base=base_;
                // Preserve caller registers; callback arguments are stdcall.
                // Reuse the guest stack below the current frame.
                auto push=[&](uint32_t v){call.esp-=4;write(call.esp,v);};
                push(0);push(0);push(arg);push(d);push(0);
                x86_icall(call,base,fn);
            }
        }
        return true;
    }
    // Guest shutdown notification list, ordered by signed priority.
    static constexpr uint32_t shutdown_head=0x80000300u;
    static uint32_t handle(uint32_t i){return 0x100u+4*i;}
    static uint32_t id(uint32_t i){return 0x10u+4*i;}
    static uint32_t kpcr(uint32_t i){return sys_base+4096*i;}
    static uint32_t ethread(uint32_t i){return kpcr(i)+0x400;}
    static void sleep_tick(){
#ifdef __vita__
        sceKernelDelayThread(1000);
#else
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
#endif
    }
    void lock(){
        if(!gate_.test_and_set(std::memory_order_acquire))return;
        const auto begin=now_us();
        ++gate_waits_;
        do{sleep_tick();}while(gate_.test_and_set(std::memory_order_acquire));
        gate_wait_us_.fetch_add(uint32_t(now_us()-begin),std::memory_order_relaxed);
    }
    void unlock(){gate_.clear(std::memory_order_release);}
    void write(uint32_t a,uint32_t v){std::memcpy(x86_guest_span(base_,a,4),&v,4);}
    uint32_t read(uint32_t a){uint32_t v;std::memcpy(&v,x86_guest_span(base_,a,4),4);return v;}
    Worker* lookup(uint32_t h){if(h<handle(1)||(h-handle(0))%4)return nullptr;uint32_t i=(h-handle(0))/4;return i<slots&&workers_[i].used&&workers_[i].handle_open?&workers_[i]:nullptr;}
    void setup(X86Context& ctx,uint32_t i,uint32_t top,uint32_t stack,uint32_t tls){
        const auto k=kpcr(i),e=ethread(i),tls_va=top-tls;
        write(k,0xffffffffu);write(k+4,top);write(k+8,top-stack);
        write(k+0x18,k);write(k+0x1c,k);write(k+0x20,k+0x28);write(k+0x28,e);
        write(e,0x00800006);write(e+0x1c,top);write(e+0x20,top-stack);write(e+0x28,tls_va);write(e+0x12c,id(i));
        ctx={};ctx.esp=(tls_va&~15u)-16;ctx.fs_base=k;ctx.fcw=0x27f;ctx.mxcsr=0x1f80;ctx.thread_handle=handle(i);
    }
    void run(Worker& w){
        while(w.suspended.load(std::memory_order_acquire)&&!stopping_.load(std::memory_order_acquire))sleep_tick();
        lock();
        if(!stopping_.load(std::memory_order_acquire)){
            try{
                X86Context ctx{};auto* base=base_;
                const uint32_t top=stack_base+(w.index+1)*stack_size;
                setup(ctx,w.index,top,w.stack+w.tls+0x1000,w.tls);
                std::fprintf(log_,"[bound=unknown] thread_start id=%x system=%08x start=%08x context=%08x\n",id(w.index),w.system,w.start,w.arg);checkpoint();
                X86_PUSH32(w.arg);if(w.system)X86_PUSH32(w.start);X86_PUSH32(0);
                x86_icall(ctx,base,w.system?w.system:w.start);
            }catch(const ThreadExit& e){std::fprintf(log_,"[bound=unknown] thread_exit id=%x status=%08x\n",id(w.index),e.status);}
            catch(const std::bad_alloc&){
                std::fprintf(log_,"[build=B40] cause=worker_memory_exhausted backing=%u\n",physical_used_);
                checkpoint(true);w.result=2;stopping_.store(true,std::memory_order_release);
            }
            catch(...){w.result=2;stopping_.store(true,std::memory_order_release);}
        }
        write(ethread(w.index)+4,1);
        unlock();
    }
#ifdef __vita__
    static int native_entry(SceSize n,void* p){if(n!=sizeof(Worker*))return -1;Worker* w=nullptr;std::memcpy(&w,p,sizeof(w));w->owner->run(*w);return w->result;}
#endif
    bool launch(Worker& w){
#ifdef __vita__
        SceIoStat stat{};
        const bool extended=sceIoGetstat("ux0:data/TrueCrimeNYC/core4.enable",&stat)>=0;
        const int mask=extended?(SCE_KERNEL_CPU_MASK_USER_ALL|SCE_KERNEL_CPU_MASK_SYSTEM):0;
        w.native=sceKernelCreateThread("tcnyc_guest",native_entry,0x10000100,1024*1024,0,mask,nullptr);
        if(extended){
            std::fprintf(log_,"[build=B40] optional_core4 create=%08x\n",unsigned(w.native));
            if(w.native<0)w.native=sceKernelCreateThread("tcnyc_guest",native_entry,0x10000100,1024*1024,0,0,nullptr);
        }
        if(w.native<0)return false;
        Worker* ptr=&w;const int rc=sceKernelStartThread(w.native,sizeof(ptr),&ptr);
        if(rc<0){sceKernelDeleteThread(w.native);w.native=-1;return false;}return true;
#else
        try{w.native=std::thread([&w]{w.owner->run(w);});return true;}catch(...){return false;}
#endif
    }
    static uint32_t dos_error(uint32_t status){
            uint32_t dos=0;
            switch(status){
                case 0:break;case 0x103:dos=997;break;case 0x102:dos=1460;break;
                case 0xc000000f:case 0xc0000034:dos=2;break;
                case 0xc000003a:dos=3;break;
                case 0xc0000022:case 0xc0000121:case 0xc00000ba:dos=5;break;
                case 0xc0000008:dos=6;break;case 0xc0000017:dos=8;break;
                case 0x80000006:dos=18;break;case 0xc0000011:dos=38;break;
                case 0xc00000bb:dos=50;break;case 0xc000000d:dos=87;break;
                case 0xc0000002:dos=120;break;case 0xc0000023:dos=122;break;
                case 0xc0000033:dos=123;break;case 0xc0000035:dos=183;break;
                case 0xc0000103:dos=267;break;case 0xc000007f:dos=112;break;
                case 0xc000009d:dos=1167;break;
                default:dos=(status&0xc0000000u)?317:0;break;
            }
            return dos;
    }
    void yield_guest(){
        const auto saved=tcnyc::profile::suspend();
        unlock();sleep_tick();lock();
        tcnyc::profile::resume(saved);
        if(stopping_.load())throw ThreadExit{0xc0000120u};
    }
    uint64_t deadline(uint32_t addr){
        if(!addr)return UINT64_MAX;
        int64_t interval=0;std::memcpy(&interval,x86_guest_span(base_,addr,8),8);
        if(interval<=0)return now_us()+(uint64_t(0)-uint64_t(interval))/10;
        const auto epoch=std::chrono::system_clock::now().time_since_epoch();
        const auto wall=std::chrono::duration_cast<std::chrono::microseconds>(epoch).count()+11644473600000000ll;
        return now_us()+uint64_t(std::max<int64_t>(0,interval/10-wall));
    }
public:
    bool mission_started=false,wide=false;
    void cache_report(){
#ifdef __vita__
        SceKernelFreeMemorySizeInfo info{};info.size=sizeof info;
        if(sceKernelGetFreeMemorySize(&info)>=0){
            if(info.size_user<8*1024*1024)files_.trim_cache(0);
            else if(info.size_user<24*1024*1024)files_.trim_cache(64);
            std::fprintf(log_,"[build=B40] memory free_user=%d free_cdram=%d physical_backing=%u virtual_backing=%u\n",info.size_user,info.size_cdram,physical_used_,allocated_bytes_);
        }
#endif
        std::fprintf(log_,"[build=B40] ram_cache_bytes=%u hits=%u misses=%u\n",
                     files_.cached_bytes(),files_.hits(),files_.misses());
    }
#ifdef __vita__
    BootStatus* progress=nullptr;
#endif
    unsigned run_apcs(X86Context& ctx){
        if(*x86_guest_span(base_,ctx.fs_base+0x24,1))return 0;
        const unsigned n=pending(ctx).drain(ctx,base_);
        if(n&&reads_<=48){std::fprintf(log_,"[build=B40] apc_delivered count=%u owner=%08x\n",n,ctx.fs_base);checkpoint();}
        return n;
    }
    uint64_t io_us()const{return io_us_;}
    unsigned io_calls()const{return io_calls_;}
    unsigned gate_waits()const{return gate_waits_.load();}
    unsigned gate_wait_us()const{return gate_wait_us_.load();}
    uint32_t allocate_contiguous(uint32_t n){return alloc_contiguous(n,0,0xffffffffu,4096);}
    void set_game_path(const char* path){files_.root_from_xbe(path);files_.mount_partitions();}
    bool init(uint8_t* base,FILE* log,X86Context& ctx,uint32_t initial_top,uint32_t initial_stack){
        base_=base;log_=log;auto* t=reinterpret_cast<vita_guest::PageTable*>(base);
        constexpr uint32_t sys_bytes=slots*4096;
        backing_.resize(sys_bytes+4095u);
        auto* p=reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(backing_.data())+4095u)&~uintptr_t(4095u));
        if(!t->map(sys_base,p,sys_bytes))return false;
        started_=now_us();
        setup(ctx,0,initial_top,initial_stack,0);
        objects_.add(base_,handle(0),BootObjects::thread_type,ethread(0));
        write(shutdown_head,shutdown_head);write(shutdown_head+4,shutdown_head);
        lock();return true;
    }
    int finish(bool abort){
        if(abort)stopping_.store(true,std::memory_order_release);
        unlock();int result=0;
        for(auto& w:workers_){
            lock();const bool used=w.used;
            if(used&&w.suspended.load()){stopping_.store(true);w.suspended.store(false);result=2;}
            unlock();if(!used)continue;
#ifdef __vita__
            if(w.native>=0){int status=0;int rc=sceKernelWaitThreadEnd(w.native,&status,nullptr);if(rc<0||status)result=2;sceKernelDeleteThread(w.native);w.native=-1;}
#else
            if(w.native.joinable())w.native.join();
#endif
            if(w.result)result=2;
        }
        return result;
    }
    bool dispatch(X86Context& ctx,uint32_t ord){
        write(0x80000380u,uint32_t((now_us()-started_)/1000));
        if(!pump(ctx))return false;
        auto a=[&](uint32_t i){return read(ctx.esp+4+4*i);};
        auto ret=[&](uint32_t value,uint32_t count){ctx.eax=value;ctx.esp+=4+4*count;};
        if(ord>=335&&ord<=337){
            // Use the same SHA context as the desktop save writer.
            auto* state=x86_guest_span(base_,a(0),116);
            if(ord==335)crypto::ShaInit(state);
            if(ord==336)crypto::ShaUpdate(state,a(2)?x86_guest_span(base_,a(1),a(2)):nullptr,a(2));
            if(ord==337)crypto::ShaFinal(state,x86_guest_span(base_,a(1),20));
            ret(0,ord==335?1:ord==336?3:2);return true;
        }
        if(ord==246){
            const uint32_t h=a(0),type=a(1),dest=a(2);
            uint32_t body=0;
            const auto status=pages().span(dest,4)?objects_.reference(h,type,read(ctx.fs_base+0x28),body):0xc0000005u;
            if(!status)write(dest,body);
            if(status||++references_<=8)std::fprintf(log_,"[build=B40] object_reference handle=%08x type=%08x body=%08x status=%08x\n",h,type,body,status);
            checkpoint();ret(status,3);return true;
        }
        if(ord==250){
            if(!objects_.drop(ctx.ecx))return false;
            ret(0,0);return true; // fastcall
        }
        if(ord==76){
            auto* r=objects_.find(a(0),true);
            uint32_t n=0;
            const auto st=r&&r->type==BootObjects::file_type?
                files_.volume(r->handle,a(1),x86_guest_span(base_,a(3),a(2)),a(2),n):BootObjects::invalid;
            if(a(4))write(a(4),n);
            ret(st,5);return true;
        }
        if(ord==143){
            auto* r=objects_.find(a(0),true);
            if(!r||r->type!=BootObjects::thread_type)return false;
            auto& priority=priorities_[(r->body-ethread(0))/4096];
            const auto old=priority;priority=a(1);ret(old,2);return true;
        }
        if(ord==232){
            const uint32_t routine=a(0),iosb=a(1),st=read(iosb);
            if(routine)BootApcs::invoke(ctx,base_,routine,dos_error(st),read(iosb+4),iosb);
            ret(0,3);return true;
        }
        if(ord==99){
            const bool alert=(a(1)&255)!=0;
            const auto until=deadline(a(2));
            for(;;){
                if(alert&&run_apcs(ctx)){ret(0xc0,3);return true;}
                if(now_us()>=until)break;
                yield_guest();if(!pump(ctx))return false;
            }
            ret(0,3);return true;
        }
        if(ord==35){ret(cache_pages_,0);return true;}
        if(ord==37){cache_pages_=a(0);ret(0,1);return true;}
        if(ord==129||ord==130||ord==160||ord==161||ord==103){
            auto* level=x86_guest_span(base_,ctx.fs_base+0x24,1);
            const uint32_t prev=*level;
            if(ord!=103)*level=uint8_t(ord==129||ord==130?2:ctx.ecx);
            ret(ord==161?0:prev,0);return true;
        }
        if(ord==44){
            const uint32_t line=a(0),out_irql=a(1);
            if(line>27){ret(0,2);return true;}
            if(out_irql)*x86_guest_span(base_,out_irql,1)=static_cast<uint8_t>(27-line);
            std::fprintf(log_,"[build=B24] irq_vector line=%u vector=%u irql=%u\n",line,0x30u+line,27-line);checkpoint();
            ret(0x30u+line,2);return true;
        }
        if(ord==109){
            const uint32_t object=a(0),routine=a(1),context=a(2),vector=a(3),irql=a(4)&0xffu,mode=a(5),share=a(6)&0xffu;
            if(!object||!routine||vector<0x30||vector>0x4b||irql>31||mode>1||share>1)return false;
            auto* mem=x86_guest_span(base_,object,112);
            Irq* slot=nullptr;
            for(auto& r:irq_)if(r.object==object){slot=&r;break;}
            if(!slot)for(auto& r:irq_)if(!r.object){slot=&r;break;}
            if(!slot||slot->connected)return false;
            *slot={object,routine,context,vector-0x30u,false};
            std::memset(mem,0,112);write(object,routine);write(object+4,context);write(object+8,slot->irq);write(object+12,irql);
            mem[17]=static_cast<uint8_t>(share);mem[18]=static_cast<uint8_t>(mode);
            std::fprintf(log_,"[build=B24] irq_initialized object=%08x line=%u routine=%08x delivery=not_ported\n",object,slot->irq,routine);checkpoint();
            ret(0,7);return true;
        }
        if(ord==98||ord==100){
            const uint32_t object=a(0);Irq* slot=nullptr;
            for(auto& r:irq_)if(r.object==object&&object){slot=&r;break;}
            if(!slot){ret(0,1);return true;}
            if(ord==98){
                if(slot->connected){ret(0,1);return true;}
                for(auto& r:irq_)if(r.connected&&r.irq==slot->irq){ret(0,1);return true;}
                slot->connected=true;
            }else{if(!slot->connected){ret(0,1);return true;}slot->connected=false;}
            *x86_guest_span(base_,object+16,1)=slot->connected?1:0;
            std::fprintf(log_,"[build=B24] irq_registration line=%u connected=%u delivery=not_ported\n",slot->irq,unsigned(slot->connected));checkpoint();
            ret(1,1);return true;
        }
        if(ord==255||ord==254){
            const uint32_t h=a(0),out_id=a(ord==255?4:1),start=a(ord==255?5:2),arg=a(ord==255?6:3);
            const uint32_t stack=ord==255?std::max(a(2),0x10000u):0x10000u;
            const uint32_t raw_tls=ord==255?a(3):0,system=ord==255?a(9):0;
            const bool suspended=ord==255&&(a(7)&0xffu);
            if(raw_tls>stack_size||uint64_t(stack)+raw_tls+0x1004>stack_size){ret(0xc0000017u,ord==255?10:5);return true;}
            const uint32_t tls=(raw_tls+3)&~3u;
            if(h)x86_guest_span(base_,h,4);
            if(out_id)x86_guest_span(base_,out_id,4);
            Worker* w=nullptr;for(uint32_t i=1;i<slots;++i)if(!workers_[i].used){w=&workers_[i];w->index=i;break;}
            if(!w||stopping_.load()){ret(0xc0000017u,ord==255?10:5);return true;}
            w->owner=this;w->start=start;w->system=system;w->arg=arg;w->stack=stack;w->tls=tls;w->used=true;w->handle_open=h!=0;w->suspended.store(suspended);
            // Allocate a thread stack on demand, retaining the same guest VA.
            const auto va=stack_base+w->index*stack_size;
            w->guest_stack.reset(new(std::nothrow) uint8_t[stack_size+4095]());
            auto* p=reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(w->guest_stack.get())+4095)&~uintptr_t(4095));
            const bool mapped=p&&pages().map(va,p,stack_size);
            if(!mapped||!launch(*w)){
                if(mapped)pages().unmap(va,stack_size);
                w->guest_stack.reset();w->used=false;ret(0xc0000017u,ord==255?10:5);return true;
            }
            objects_.add(base_,handle(w->index),BootObjects::thread_type,ethread(w->index));
            if(!h)objects_.close(handle(w->index));
            if(h)write(h,handle(w->index));
            if(out_id)write(out_id,id(w->index));
            std::fprintf(log_,"[bound=unknown] native_thread_created ordinal=%u id=%x stack=%u tls=%u suspended=%d\n",ord,id(w->index),stack,tls,int(suspended));checkpoint();
            ret(0,ord==255?10:5);return true;
        }
        if(ord==203||ord==215){
            if(ord==203){
                const auto attrs=a(1);x86_guest_span(base_,attrs,12);
                if(read(attrs)){ret(0xc0000008u,2);return true;}
                const uint32_t str=read(attrs+4);auto* p=x86_guest_span(base_,str,8);
                uint16_t n=0,m=0;std::memcpy(&n,p,2);std::memcpy(&m,p+2,2);
                if(n>m||n>1024)return false;
                std::string name;if(n)name.assign(reinterpret_cast<const char*>(x86_guest_span(base_,read(str+4),n)),n);
                uint32_t h=0;const auto status=files_.open_link(name,h);
                if(!status)write(a(0),h);
                std::fprintf(log_,"[bound=unknown] open_link name=%s status=%08x\n",name.c_str(),status);checkpoint();
                ret(status,2);return true;
            }
            const auto* target=files_.link_target(a(0));
            if(!target){ret(0xc0000008u,3);return true;}
            const auto str=a(1);auto* p=x86_guest_span(base_,str,8);
            uint16_t cap=0;std::memcpy(&cap,p+2,2);
            const uint16_t n=static_cast<uint16_t>(target->size());
            if(a(2))write(a(2),n);
            if(n>cap){ret(0xc0000023u,3);return true;}
            if(n)std::memcpy(x86_guest_span(base_,read(str+4),n),target->data(),n);
            std::memcpy(p,&n,2);ret(0,3);return true;
        }
        if(ord==67||ord==69){
            auto str=[&](uint32_t addr,std::string& out){
                auto* s=x86_guest_span(base_,addr,8);uint16_t n=0,cap=0;
                std::memcpy(&n,s,2);std::memcpy(&cap,s+2,2);
                if(n>cap||n>1024)return false;
                if(n)out.assign(reinterpret_cast<const char*>(x86_guest_span(base_,read(addr+4),n)),n);
                return out.find('\0')==std::string::npos;
            };
            std::string name,target;
            if(!str(a(0),name)||(ord==67&&!str(a(1),target)))return false;
            const uint32_t st=ord==67?files_.create_link(name,target):files_.delete_link(name);
            std::fprintf(log_,"[bound=unknown] symbolic_link ordinal=%u name=%s target=%s status=%08x\n",ord,name.c_str(),target.c_str(),st);checkpoint();
            ret(st,ord==67?2:1);return true;
        }
        if(ord==279){
            const auto first=a(0),second=a(1);const bool fold=(a(2)&0xffu)!=0;
            const auto* s1=x86_guest_span(base_,first,8);const auto* s2=x86_guest_span(base_,second,8);
            uint16_t n1=0,n2=0,m1=0,m2=0;
            std::memcpy(&n1,s1,2);std::memcpy(&n2,s2,2);
            std::memcpy(&m1,s1+2,2);std::memcpy(&m2,s2+2,2);
            if(n1>m1||n2>m2)return false;
            bool equal=n1==n2;
            const uint32_t p1=read(first+4),p2=read(second+4);
            auto up=[fold](uint8_t b){return fold&&b>='a'&&b<='z'?uint8_t(b-32):b;};
            if(equal)for(uint32_t i=0;i<n1;++i){
                if(up(*x86_guest_span(base_,p1+i,1))!=up(*x86_guest_span(base_,p2+i,1))){equal=false;break;}
            }
            ret(equal?1:0,3);return true;
        }
        if(ord==269){
            const uint32_t src=a(0),len=a(1)&~3u,pattern=a(2);uint32_t n=0;
            if(uint64_t(src)+len>0x100000000ull)return false;
            while(n<len&&read(src+n)==pattern)n+=4;
            ret(n,3);return true;
        }
        if(ord==289){
            const uint32_t dst=a(0),src=a(1);uint16_t n=0,cap=0;
            if(src){
                for(uint32_t i=0;i<65534;++i){if(!*x86_guest_span(base_,src+i,1)){n=static_cast<uint16_t>(i);cap=n+1;break;}if(i==65533)return false;}
            }
            auto* p=x86_guest_span(base_,dst,8);std::memcpy(p,&n,2);std::memcpy(p+2,&cap,2);write(dst+4,src);ret(0,2);return true;
        }
        if(ord==202||ord==190||ord==210){
            const bool query=ord==210;
            const uint32_t hp=a(0),attrs=query?hp:a(2),iosb=query?0:a(3),options=query?0:a(ord==202?5:8);
            x86_guest_span(base_,hp,4);if(iosb)x86_guest_span(base_,iosb,8);
            x86_guest_span(base_,attrs,12);
            const uint32_t root=read(attrs),str=read(attrs+4);
            auto* s=x86_guest_span(base_,str,8);uint16_t n=0,cap=0;
            std::memcpy(&n,s,2);std::memcpy(&cap,s+2,2);
            if(n>cap||n>1024)return false;
            std::string name;if(n)name.assign(reinterpret_cast<const char*>(x86_guest_span(base_,read(str+4),n)),n);
            if(name.find('\0')!=std::string::npos)return false;
            uint32_t handle=0;std::string resolved;bool created=false;
            auto status=files_.open(name,root,query?0x80:a(1),options,ord==190?a(7):1,handle,resolved,created);
            if(query){
                if(!status){
                    uint32_t count=0;
                    status=files_.info(handle,34,x86_guest_span(base_,a(1),56),56,count);
                    files_.close(handle);
                }
                std::fprintf(log_,"[build=B40] query_attributes path=%s root=%08x status=%08x\n",name.c_str(),root,status);
                ret(status,2);return true;
            }
            if(!status&&!objects_.add(base_,handle,BootObjects::file_type)){
                files_.close(handle);status=BootObjects::full;
            }
            if(!status)write(hp,handle);
            if(iosb){write(iosb,status);write(iosb+4,status?0:(created?2:1));}
            if(!status&&!mission_started&&BootFiles::is_mission(resolved)){
                mission_started=true;
                unsigned keep=64;
#ifdef __vita__
                SceKernelFreeMemorySizeInfo info{};info.size=sizeof info;
                if(sceKernelGetFreeMemorySize(&info)>=0&&info.size_user>=48*1024*1024)keep=128;
#endif
                files_.trim_cache(keep); // bounded 4 or 8 MiB; low-RAM trim still applies
                std::fprintf(log_,"[build=B40] mission_open file=%s background_cache=off\n",files_.basename_for(handle));
                checkpoint(true);
            }
            if(++opens_<=48||opens_%128==0||(status&&status!=0xc0000034u)){
                std::fprintf(log_,"[build=B40] open=%u path=%s status=%08x\n",opens_,name.c_str(),status);
                checkpoint();
            }
            ret(status,ord==202?6:9);return true;
        }
        if(ord==207){
            const uint32_t h=a(0),iosb=a(4),out=a(5),len=a(6),mask=a(8);
            if(a(1)||a(2)||a(7)!=1)return false;
            std::string pattern="*";
            if(mask){
                const auto n=read(mask)&65535;
                if(n>255||n>(read(mask)>>16)){ret(0xc000000du,10);return true;}
                if(n)pattern.assign(reinterpret_cast<char*>(x86_guest_span(base_,read(mask+4),n)),n);
            }
            uint32_t bytes=0;
            const auto st=files_.directory(h,pattern,(a(9)&255)!=0,len?x86_guest_span(base_,out,len):nullptr,len,bytes);
            if(iosb){write(iosb,st);write(iosb+4,bytes);}
            ret(st,10);return true;
        }
        if(ord==219||ord==236){
            const uint32_t h=a(0),event=a(1),apc=a(2),context=a(3);
            auto* f=objects_.find(h);
            auto* ev=objects_.find(event);
            if(!f||f->type!=BootObjects::file_type||(event&&(!ev||ev->type!=BootObjects::event_type))){
                ret(BootObjects::invalid,8);return true;
            }
            if(apc&&(!a(4)||pending(ctx).full())){ret(a(4)?BootObjects::full:0xc000000du,8);return true;}
            const uint32_t iosb=a(4),n=a(6),off=a(7);
            if(iosb)x86_guest_span(base_,iosb,8);
            uint64_t offset=0;if(off)std::memcpy(&offset,x86_guest_span(base_,off,8),8);
            uint32_t done=0;auto* buffer=n?x86_guest_span(base_,a(5),n):nullptr;
            const bool large=ord==219&&n>=1024*1024;
            if(ord==219){
                ++reads_;
#ifdef __vita__
                if(progress)progress->progress(files_.basename_for(h),reads_,read_bytes_,now_us()-started_);
#endif
                if(large){
                    std::fprintf(log_,"[build=B40] read_begin file=%s dst=%08x offset=%u bytes=%u elapsed_ms=%u\n",
                                 files_.basename_for(h),a(5),unsigned(offset),n,unsigned((now_us()-started_)/1000));
                    checkpoint(true);
                }
            }
            const auto io_start=now_us();
            const auto status=ord==236?files_.write_file(a(0),buffer,n,off!=0,offset,done):files_.read(a(0),buffer,n,off!=0,offset,done);
            io_us_+=now_us()-io_start;++io_calls_;
            if(ord==219)read_bytes_+=done;
            if(iosb){write(iosb,status);write(iosb+4,done);}
            write(f->body+4,1);
            if(ev)write(ev->body+4,1);
            if(apc&&!status){
                pending(ctx).queue(apc,context,iosb);
                if(reads_<=48)std::fprintf(log_,"[build=B40] io_apc_queued bytes=%u routine=%08x context=%08x owner=%08x\n",done,apc,context,ctx.fs_base);
            }
            if(large||status||ord==236||reads_<=48||reads_%64==0)std::fprintf(log_,"[bound=unknown] file_%s bytes=%u done=%u status=%08x\n",ord==236?"write":"read",n,done,status);
            checkpoint(large||status);
            ret(status,8);return true;
        }
        if(ord==200&&a(5)==0x90020u&&files_.format_handle(a(0))&&!a(1)&&!a(2)){
            const auto st=files_.flush(a(0));
            if(a(4)){write(a(4),st);write(a(4)+4,0);}
            ret(st,10);return true;
        }
        if(ord==196){
            // Synchronous device controls only; unsupported controls are
            // rejected, not acknowledged as if they were executed.
            const uint32_t iosb=a(4),code=a(5),len=a(9);
            if(a(1)||a(2)||a(3))return false;
            if(iosb)x86_guest_span(base_,iosb,8);
            uint32_t done=0;
            const auto status=files_.device_control(a(0),code,len?x86_guest_span(base_,a(8),len):nullptr,len,done);
            if(iosb){write(iosb,status);write(iosb+4,done);}
            std::fprintf(log_,"[bound=unknown] device_control code=%08x bytes=%u status=%08x\n",code,done,status);checkpoint();
            ret(status,10);return true;
        }
        if(ord==198||ord==226){
            const uint32_t iosb=a(1);if(iosb)x86_guest_span(base_,iosb,8);
            uint32_t status=0xc00000bbu;
            if(ord==198)status=files_.flush(a(0));
            else if(a(4)==14){
                if(a(3)<8)status=0xc0000023u;
                else {uint64_t pos=0;std::memcpy(&pos,x86_guest_span(base_,a(2),8),8);status=files_.set_position(a(0),pos);}
            }
            if(iosb){write(iosb,status);write(iosb+4,0);}
            std::fprintf(log_,"[bound=unknown] file_control ordinal=%u status=%08x\n",ord,status);checkpoint();
            ret(status,ord==198?2:5);return true;
        }
        if(ord==218){
            const auto iosb=a(1),len=a(3),cls=a(4);if(iosb)x86_guest_span(base_,iosb,8);
            uint32_t done=0;const auto status=files_.volume(a(0),cls,len?x86_guest_span(base_,a(2),len):nullptr,len,done);
            if(iosb){write(iosb,status);write(iosb+4,done);}
            std::fprintf(log_,"[bound=unknown] volume_query class=%u bytes=%u status=%08x\n",cls,done,status);checkpoint();
            ret(status,5);return true;
        }
        if(ord==211){
            const auto iosb=a(1),len=a(3);if(iosb)x86_guest_span(base_,iosb,8);
            uint32_t done=0;const auto status=files_.info(a(0),a(4),len?x86_guest_span(base_,a(2),len):nullptr,len,done);
            if(iosb){write(iosb,status);write(iosb+4,done);}
            if(status)std::fprintf(log_,"[bound=unknown] file_info class=%u bytes=%u status=%08x\n",a(4),done,status);
            ret(status,5);return true;
        }
        if(ord==184||ord==199){
            const uint32_t bp=a(0),sp=a(ord==184?2:1),flags=a(ord==184?3:2);
            uint32_t va=read(bp),len=read(sp);
            const uint32_t status=ord==184?allocate_virtual(va,len,flags,a(4)):free_virtual(va,len,flags);
            if(!status){write(bp,va);write(sp,len);}
            if(++vm_calls_<=12||status||vm_calls_%1024==0){
                std::fprintf(log_,"[bound=unknown] virtual_memory ordinal=%u va=%08x bytes=%u flags=%x status=%08x backing=%u\n",ord,va,len,flags,status,allocated_bytes_);checkpoint();
            }
            ret(status,ord==184?5:3);return true;
        }
        if(ord==165||ord==166){
            const uint32_t n=a(0);
            const uint32_t va=alloc_contiguous(n,ord==165?0:a(1),ord==165?0xffffffffu:a(2),ord==165?4096:a(3));
            if(++alloc_calls_<=12||!va||alloc_calls_%1024==0){
                std::fprintf(log_,"[bound=unknown] contiguous_alloc bytes=%u va=%08x backing=%u\n",n,va,physical_used_);checkpoint();
            }
            ret(va,ord==165?1:5);return true;
        }
        if(ord==178){
            const auto va=a(0),len=a(1),off=physical_offset(va);
            const bool persist=(a(2)&0xffu)!=0;
            if(off==0xffffffffu||!len)return false;
            for(auto& r:contiguous_){
                if(!r.size||off<r.offset||uint64_t(off)+len>uint64_t(r.offset)+r.size)continue;
                const uint32_t first=(off-r.offset)/4096,last=(off-r.offset+len-1)/4096;
                for(uint32_t i=first;i<=last;++i)r.persistent[i]=persist?1:0;
                // Preserve the per-page intent for a future quick-reboot
                // implementation. The current runtime has no reboot handler.
                std::fprintf(log_,"[bound=unknown] persist_memory va=%08x bytes=%u persist=%u reboot=not_ported\n",va,len,unsigned(persist));checkpoint();
                ret(0,3);return true;
            }
            return false;
        }
        if(ord==171){if(!free_contiguous(a(0)))return false;ret(0,1);return true;}
        if(ord==173){
            const auto va=a(0),off=physical_offset(va);if(!pages().span(va,1))return false;
            ret(off==0xffffffffu?va:off,1);return true;
        }
        if(ord==181){
            const auto dst=a(0);
            if(read(dst)!=36){ret(0xc000000du,1);return true;}
            uint32_t reserved=0,committed=0;
            for(const auto& r:reservations_){
                reserved+=r.size;
                committed+=uint32_t(std::count(r.committed.begin(),r.committed.end(),uint8_t(1)));
            }
            const uint32_t total=physical_size/4096,used=committed+physical_used_/4096;
            const uint32_t stats[]={36,total,total-std::min(total,used),committed*4096,reserved,0,0,0,0};
            std::memcpy(x86_guest_span(base_,dst,sizeof stats),stats,sizeof stats);
            ret(0,1);return true;
        }
        if(ord==180){
            const auto va=a(0),off=physical_offset(va);uint32_t size=0;
            for(auto& r:contiguous_)if(r.size&&r.offset==off){size=r.size;break;}
            if(!size){if(auto* r=reservation(va);r&&va==r->va)size=r->size;}
            ret(size,1);return true;
        }
        if(ord==174){ret(pages().span(a(0),1)?1:0,1);return true;}
        if(ord==305||ord==304){
            if(ord==305){
                int64_t t=0;std::memcpy(&t,x86_guest_span(base_,a(0),8),8);
                if(t<0)return false;
                const int64_t seconds=t/10000000-11644473600ll;
                const int64_t days=(seconds>=0?seconds:seconds-86399)/86400;
                const int64_t rem=seconds-days*86400;
                const int64_t z=days+719468,era=(z>=0?z:z-146096)/146097;
                const unsigned doe=unsigned(z-era*146097),yoe=(doe-doe/1460+doe/36524-doe/146096)/365;
                int64_t y=yoe+era*400;
                const unsigned doy=doe-(365*yoe+yoe/4-yoe/100),mp=(5*doy+2)/153;
                const unsigned day=doy-(153*mp+2)/5+1,m=mp<10?mp+3:mp-9;
                y+=m<=2;if(y<1601||y>32767)return false;
                const uint16_t f[8]={uint16_t(y),uint16_t(m),uint16_t(day),uint16_t(rem/3600),uint16_t(rem/60%60),uint16_t(rem%60),uint16_t(t/10000%1000),uint16_t(((days+4)%7+7)%7)};
                std::memcpy(x86_guest_span(base_,a(1),sizeof f),f,sizeof f);ret(0,2);return true;
            }
            uint16_t f[8];std::memcpy(f,x86_guest_span(base_,a(0),sizeof f),sizeof f);
            const int64_t y=f[0],m=f[1],d=f[2];
            const bool leap=y%4==0&&(y%100!=0||y%400==0);
            const unsigned md[12]={31,leap?29u:28u,31,30,31,30,31,31,30,31,30,31};
            if(y<1601||y>9999||m<1||m>12||d<1||d>md[m-1]||f[3]>23||f[4]>59||f[5]>59||f[6]>999){ret(0,2);return true;}
            const int64_t yr=y-(m<=2),era=yr/400,yoe=yr-era*400,mp=m+(m>2?-3:9);
            const int64_t days=era*146097+yoe*365+yoe/4-yoe/100+(153*mp+2)/5+d-1-719468;
            const int64_t t=(days*86400+f[3]*3600+f[4]*60+f[5]+11644473600ll)*10000000ll+f[6]*10000ll;
            std::memcpy(x86_guest_span(base_,a(1),8),&t,8);ret(1,2);return true;
        }
        if(ord==128){
            const auto epoch=std::chrono::system_clock::now().time_since_epoch();
            const auto ticks=std::chrono::duration_cast<std::chrono::microseconds>(epoch).count();
            const uint64_t time=116444736000000000ull+static_cast<uint64_t>(ticks)*10;
            std::memcpy(x86_guest_span(base_,a(0),8),&time,8);ret(0,1);return true;
        }
        if(ord==301){
            const uint32_t status=a(0);
            const auto dos=dos_error(status);
            if(status){std::fprintf(log_,"[bound=unknown] ntstatus=%08x dos_error=%u\n",status,dos);checkpoint();}
            ret(dos,1);return true;
        }
        if(ord==107){
            const uint32_t d=a(0), routine=a(1), context=a(2);
            auto* p=x86_guest_span(base_,d,0x1c);
            std::memset(p,0,0x1c);p[0]=19;
            write(d+0xc,routine);write(d+0x10,context);
            std::fprintf(log_,"[bound=unknown] dpc_initialized addr=%08x routine=%08x context=%08x\n",d,routine,context);checkpoint();
            ret(0,3);return true;
        }
        if(ord==149||ord==150||ord==97){
            const uint32_t address=a(0);
            auto* p=x86_guest_span(base_,address,0x28);
            if(!address||(p[0]!=8&&p[0]!=9))return false;
            Timer* t=timer(address,ord!=97);
            if(ord==97){
                const bool was=t&&t->armed;
                if(t)t->armed=false;
                p[3]=0;ret(was?1:0,1);return true;
            }
            if(!t)return false;
            const uint64_t raw=uint64_t(a(1))|(uint64_t(a(2))<<32);
            const int64_t interval=static_cast<int64_t>(raw);
            // Relative NT time is in 100 ns units. Positive absolute
            // FILETIME requires wall-clock translation; do not fake it.
            if(interval>0)return false;
            const uint64_t delta=(uint64_t(0)-raw)/10;
            const uint64_t now=now_us();
            if(delta>std::numeric_limits<uint64_t>::max()-now)return false;
            const uint32_t period=ord==150?a(3):0,dpc=a(ord==150?4:3);
            if(period>0x7fffffffu)return false;
            if(dpc){auto* d=x86_guest_span(base_,dpc,0x1c);if(d[0]!=19)return false;}
            const bool was=t->armed;t->armed=true;t->due_us=now+delta;t->period_ms=period;t->dpc=dpc;
            p[3]=1;write(address+4,0);write(address+0x20,dpc);write(address+0x24,period);
            std::fprintf(log_,"[bound=unknown] timer_armed addr=%08x delay_us=%llu period_ms=%u dpc=%08x\n",address,static_cast<unsigned long long>(delta),period,dpc);checkpoint();
            ret(was?1:0,ord==150?5:4);return true;
        }
        if(ord==113){
            const uint32_t t=a(0),kind=a(1);
            if(kind>1)return false;
            auto* p=x86_guest_span(base_,t,0x28);
            if(auto* old=timer(t,false)){old->armed=false;old->address=0;}
            std::memset(p,0,0x28);p[0]=uint8_t(8+kind);p[2]=10;
            write(t+8,t+8);write(t+12,t+8);
            std::fprintf(log_,"[bound=unknown] timer_initialized addr=%08x kind=%u\n",t,kind);checkpoint();
            ret(0,2);return true;
        }
        if(ord==108||ord==112){
            const uint32_t d=a(0),kind=a(1),value=a(2);
            if(ord==108&&kind>1)return false;
            if(ord==112&&(value==0||value>0x7fffffffu||kind>value))return false;
            auto* p=x86_guest_span(base_,d,ord==108?16:20);
            std::memset(p,0,ord==108?16:20);p[0]=uint8_t(ord==108?kind:5);p[2]=uint8_t(ord==108?4:5);
            write(d+4,ord==108?uint32_t((value&0xff)!=0):kind);write(d+8,d+8);write(d+12,d+8);
            if(ord==112)write(d+16,value);
            ret(0,3);return true;
        }
        if(ord==24){
            const uint32_t index=a(0),type=a(1),value=a(2),len=a(3),result=a(4);
            if(index==0xff){
                // XC_MAX_OS is the user settings block, not the whole EEPROM.
                // Virtual console: UTC, English, selected video mode, stereo, M rating.
                std::array<uint8_t,0x60> data{};
                auto set=[&](size_t off,uint32_t v){std::memcpy(data.data()+off,&v,4);};
                std::memcpy(data.data()+8,"UTC",3);std::memcpy(data.data()+12,"UTC",3);
                set(0x30,1);set(0x34,wide?0x10000:0);set(0x3c,2);set(0x58,2);set(0x5c,1);
                uint64_t sum=0;for(size_t i=4;i<data.size();i+=4){uint32_t w=0;std::memcpy(&w,data.data()+i,4);sum+=w;sum=(sum&0xffffffffu)+(sum>>32);}
                set(0,~static_cast<uint32_t>(sum));
                if(result)write(result,data.size());
                if(type)write(type,3);
                if(len<data.size()||!value){ret(0xc0000023u,5);return true;}
                auto* p=x86_guest_span(base_,value,data.size());
                std::memcpy(p,data.data(),data.size());
                if(!logged_profile_){
                    logged_profile_=true;
                    std::fprintf(log_,"[build=B40] guest_setting index=ff bytes=%u wide=%u\n",unsigned(data.size()),unsigned(wide));
                    checkpoint();
                }
                ret(0,5);return true;
            }
            uint32_t v=0;
            switch(index){
                case 7:v=1;break; // guest default English
                case 0x0a:v=2;break; // virtual guest profile: Mature game rating
                case 0x11:v=2;break;
                case 8:v=wide?0x10000:0;break; // XC_VIDEO_FLAGS
                case 9:break; // stereo
                case 0x12:case 0x104:v=1;break;
                case 0x103:v=0x00400100;break;
                default:std::fprintf(log_,"[bound=unknown] guest_setting_unimplemented index=%x bytes=%u\n",index,len);checkpoint();return false; // unknown EEPROM contents
            }
            if(result)write(result,4);
            if(len<4||!value){ret(0xc0000023u,5);return true;}
            if(type)write(type,4);
            write(value,v);
            std::fprintf(log_,"[bound=unknown] guest_setting index=%x value=%x\n",index,v);checkpoint();
            ret(0,5);return true;
        }
        if(ord==47){
            // HAL_SHUTDOWN_REGISTRATION: routine, signed priority, LIST_ENTRY.
            const uint32_t reg=a(0);const bool add=(a(1)&0xffu)!=0;
            if(reg>0xfffffff0u)return false;
            x86_guest_span(base_,reg,16);
            const uint32_t node=reg+8;
            if(node==shutdown_head)return false;
            uint32_t cur=read(shutdown_head),prev=shutdown_head;
            uint32_t found=0,after=0,before=0;
            // Bound traversal and validate links before modifying any pointers.
            for(unsigned n=0;cur!=shutdown_head;++n){
                if(n==128 || cur<8 || read(cur+4)!=prev)return false;
                x86_guest_span(base_,cur-8,16);
                if(cur==node){found=cur;after=read(cur);before=prev;}
                prev=cur;cur=read(cur);
            }
            if(read(shutdown_head+4)!=prev)return false;
            if(found){write(before,after);write(after+4,before);write(node,node);write(node+4,node);}
            if(add){
                const uint32_t routine=read(reg);
                if(!routine)return false;
                const auto priority=static_cast<int32_t>(read(reg+4));
                cur=read(shutdown_head);prev=shutdown_head;
                while(cur!=shutdown_head&&static_cast<int32_t>(read(cur-4))>=priority){prev=cur;cur=read(cur);}
                write(node,cur);write(node+4,prev);write(prev,node);write(cur+4,node);
            }
            std::fprintf(log_,"[bound=unknown] shutdown_notification registration=%08x add=%d\n",reg,int(add));checkpoint();
            // Registration is real; actual dispatch on guest firmware shutdown
            // requires the separate lifecycle service, which is not ported yet.
            ret(0,2);return true;
        }
        if(ord==187){const auto h=a(0);auto* r=objects_.find(h);
            if(files_.close(h)||(r&&r->type==BootObjects::event_type)){objects_.close(h);ret(0,1);return true;}
            auto* w=lookup(h);if(w){w->handle_open=false;objects_.close(h);}ret(w?0:0xc0000008u,1);return true;}
        if(ord==224){auto* w=lookup(a(0));if(!w){ret(0xc0000008u,2);return true;}const uint32_t prev=w->suspended.load()?1:0;if(a(1))write(a(1),prev);w->suspended.store(false);ret(0,2);return true;}
        if(ord==104){ret(read(ctx.fs_base+0x28),0);return true;}
        if(ord==291){
            const uint32_t cs=a(0);x86_guest_span(base_,cs,28);
            write(cs,0x00040001u);write(cs+4,0);write(cs+8,cs+8);write(cs+12,cs+8);
            write(cs+16,0xffffffffu);write(cs+20,0);write(cs+24,0);ret(0,1);return true;
        }
        if(ord==277||ord==306||ord==294){
            const uint32_t cs=a(0),me=read(ctx.fs_base+0x28);x86_guest_span(base_,cs,28);
            const uint32_t owner=read(cs+24),rec=read(cs+20),count=read(cs+16);
            // No simulated successful blocking wait.
            if(ord==294){
                if(owner!=me||!rec||count!=rec-1)return false;
                write(cs+20,rec-1);write(cs+16,count-1);if(rec==1)write(cs+24,0);ret(0,1);return true;
            }
            if(owner==0&&count==0xffffffffu&&rec==0){write(cs+16,0);write(cs+20,1);write(cs+24,me);ret(ord==306?1:0,1);return true;}
            if(owner==me&&rec&&count==rec-1&&rec<0x7fffffffu){write(cs+16,count+1);write(cs+20,rec+1);ret(ord==306?1:0,1);return true;}
            if(ord==306){ret(0,1);return true;}
            return false;
        }
        if(ord==258)throw ThreadExit{a(0)};
        return false;
    }
};
} // namespace tcnyc::vita
