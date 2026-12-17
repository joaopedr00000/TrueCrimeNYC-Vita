// SPDX-License-Identifier: MIT
// Experimental original-entry runner. No fabricated success for kernel calls.
#include "boot_image.h"
#include "boot_audio.h"
#include "boot_threads.h"
#include "boot_graphics.h"
#include "boot_status.h"
#include "boot_present.h"
#include "boot_matrix.h"
#ifdef TCNYC_NATIVE_PGO_GENERATE
extern "C" void __gcov_dump();
#endif
#include "boot_exact_math.h"
#include "cpu/x86_ops.h"
#include "cpu/vita_profile.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <new>
#ifdef __vita__
#include <psp2/io/stat.h>
#include <psp2/power.h>
extern "C" int sceAppMgrGrowMemory(SceSize,int);
static bool enabled(const char* path){
    SceIoStat stat{};
    return sceIoGetstat(path,&stat)>=0;
}
#include <psp2/display.h>
#include <psp2/kernel/sysmem.h>
#endif
extern "C" {
extern float xbe_draw_radius_scale,xbe_ring_instance_scale,xbe_inner_instance_scale;
}
namespace {
FILE* out=stderr;
tcnyc::vita::BootDevice gpu;
tcnyc::vita::BootPad pad;
#ifdef __vita__
tcnyc::vita::BootAudio audio;
bool global_event=false;
#endif
tcnyc::vita::BootPresenter presenter;
tcnyc::vita::BootThreads* threads=nullptr;
tcnyc::vita::BootImage* active_image=nullptr;
struct Stop {int status;};
#ifdef __vita__
const char* last_reason="bootstrap_incomplete";
uint32_t last_address=0;
#endif
[[noreturn]] void stop(const char* cause,uint32_t a,uint32_t detail){
#ifdef __vita__
    last_reason=cause;last_address=a;
#endif
    std::fprintf(out,"[bound=unknown] cause=%s guest=%08x detail=%u\n",cause,a,detail);
    std::fflush(out);throw Stop{2};
}
}
extern "C" [[noreturn]] void tcnyc_guest_fault(uint32_t addr,size_t bytes){
    if(addr>=0xfd000000u&&addr<0xfe000000u)stop("nv2a_mmio_unimplemented",addr,static_cast<uint32_t>(bytes));
    stop("guest_memory_fault",addr,static_cast<uint32_t>(bytes));
}
// Keep MMIO dispatch, large range validation and faults out of the hot
// leaf. The translated code calls this function for each scalar access.
[[gnu::noinline]] static uint8_t* slow_span(vita_guest::PageTable* t,uint32_t addr,size_t bytes){
    if(t){
        if(auto* p=t->span(addr,bytes))return p;
        if(auto* p=t->pbus_span(addr,bytes))return p;
    }
    tcnyc_guest_fault(addr,bytes);
}
uint8_t* x86_guest_span(uint8_t* base,uint32_t addr,size_t bytes) {
    auto* t=reinterpret_cast<vita_guest::PageTable*>(base);
    const unsigned off=addr&4095u;
    if(bytes-1u<4096u-off&&t&&t->pages){
        if(auto* p=t->pages[addr>>12])return p+off;
    }
    return slow_span(t,addr,bytes);
}
namespace {void vertical_blank(X86Context&,uint8_t*,bool,bool=false);}
void x86_kernel(X86Context& ctx,uint8_t* base,uint32_t ordinal){
    tcnyc::profile::StageScope sample_stage((ordinal==219||ordinal==236)?tcnyc::profile::io:tcnyc::profile::kernel);
    uint32_t ret=0;
    auto* t=reinterpret_cast<vita_guest::PageTable*>(base);
    if(auto* p=t->span(ctx.esp,4))std::memcpy(&ret,p,4);

    if(active_image&&(ordinal==327||ordinal==328)){
        uint32_t header=0;std::memcpy(&header,x86_guest_span(base,ctx.esp+4,4),4);
        ctx.eax=active_image->section_change(header,ordinal==327,out);ctx.esp+=8;return;
    }
    if(ordinal==99)vertical_blank(ctx,base,false);
    if(threads && threads->dispatch(ctx,ordinal))return;
    stop("kernel_export_unimplemented",ret,ordinal);
}
static unsigned matrix_fast_calls=0,matrix_fallback_calls=0,matrix_samples=0;
static uint64_t matrix_sample_us=0,matrix_fast_sample_us=0;
static unsigned matrix_fast_samples=0,matrix_attempts=0;
static bool matrix_fast_enabled=false,menu_cache_enabled=false;
X86_EXTERN_FUNC(__imp__sub_0024C6E0);
X86_FUNC(sub_0024C6E0){
    tcnyc::profile::Scope profile_matrix(0x0024c6e0);
    if(matrix_fast_enabled){
        const bool sample=(++matrix_attempts&255u)==1;
        const auto begin=sample?std::chrono::steady_clock::now():std::chrono::steady_clock::time_point{};
        if(tcnyc::vita::fast_matrix(ctx,base)){
            ++matrix_fast_calls;
            if(sample){++matrix_fast_samples;matrix_fast_sample_us+=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-begin).count();}
            return;
        }
    }
    if((++matrix_fallback_calls&255u)!=1){__imp__sub_0024C6E0(ctx,base);return;}
    const auto begin=std::chrono::steady_clock::now();
    __imp__sub_0024C6E0(ctx,base);
    matrix_sample_us+=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-begin).count();
    ++matrix_samples;
}
void x86_icall(X86Context& ctx,uint8_t* base,uint32_t target){
    ctx.last_icall=target;
    if(target>=0xfe000000u&&target<0xfe000000u+1600u){x86_kernel(ctx,base,(target-0xfe000000u)/4);return;}
    // Only one worker holds the guest execution gate at a time.
    static const X86FuncMapping* cache[4096]{};
    auto& slot=cache[((target>>2)^(target>>14))&4095];
    if(slot&&slot->guest==target){slot->host(ctx,base);return;}
    // Generated mappings are sorted by guest VA and end with a sentinel.
    static const auto* end=[](){
        const auto* p=X86FuncMappings;
        while(p->host)++p;
        return p;
    }();
    const auto* m=std::lower_bound(X86FuncMappings,end,target,
        [](const auto& entry,uint32_t va){return entry.guest<va;});
    if(m!=end&&m->guest==target){slot=m;m->host(ctx,base);return;}
    stop("unimplemented_indirect_call",target,ctx.esp);
}
void x86_resume(X86Context&,uint8_t*,const X86Resume& r){stop("resume_not_ported",r.target,r.esp);}
[[noreturn]] void x86_trap(X86Context&,uint32_t va,const char* why){
    std::fprintf(out,"[bound=unknown] trap=%s\n",why);stop("guest_trap",va,0);
}
void x86_priv(X86Context&,uint32_t va,const char*){stop("privileged_op_not_ported",va,0);}
uint32_t x86_trace(X86Context&,uint32_t va,uint32_t ret){stop("trace_not_ported",va,ret);}
uint64_t x86_rdtsc() {
    using namespace std::chrono;
    static const auto start = steady_clock::now();
    auto ns = duration_cast<nanoseconds>(steady_clock::now() - start).count();
    return tcnyc::vita::xbox_ticks(uint64_t(ns));
}

void x86_cpuid(X86Context& ctx) {
    switch (ctx.eax) {
        case 0:
            ctx.eax = 2;
            ctx.ebx = 0x756E6547;  // GenuineIntel
            ctx.edx = 0x49656E69;
            ctx.ecx = 0x6C65746E;
            break;
        case 1:
            ctx.eax = 0x0000068A;  // family 6 model 8, Pentium III Coppermine
            ctx.ebx = 0;
            ctx.ecx = 0;
            ctx.edx = 0x0383F9FF;  // fpu tsc cx8 cmov mmx fxsr sse
            break;
        default:
            ctx.eax = ctx.ebx = ctx.ecx = ctx.edx = 0;
            break;
    }
}
// Strong overrides for the NTSC XDK entry points generated as weak symbols.
namespace {
uint32_t arg(X86Context& ctx,uint8_t* base,unsigned i){return X86_MEM32(ctx.esp+4+4*i);}
void done(X86Context& ctx,uint32_t value,unsigned args){ctx.eax=value;ctx.esp+=4+4*args;}
struct GuestCallSample {
    unsigned calls=0,samples=0;
    uint64_t us=0;
    void run(void (*fn)(X86Context&,uint8_t*),X86Context& ctx,uint8_t* base){
        if((++calls&63u)!=1){fn(ctx,base);return;}
        const auto start=std::chrono::steady_clock::now();
        fn(ctx,base);
        us+=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();
        ++samples;
    }
};
GuestCallSample indexed_sample,up_sample,texture_sample;
void d3d_checkpoint(const char* name,unsigned& count,X86Context& ctx,uint8_t* base){
    if(++count>4)return;
    auto* table=reinterpret_cast<vita_guest::PageTable*>(base);
    uint32_t caller=0;
    if(auto* p=table->span(ctx.esp,4))std::memcpy(&caller,p,4);
    std::fprintf(out,"[build=B51] d3d_hook name=%s call=%u caller=%08x mode=original\n",name,count,caller);
    std::fflush(out);
}
}
X86_FUNC(sub_002BEFB0) {
    if(!gpu.scratch)gpu.scratch=threads->allocate_contiguous(gpu.scratch_bytes);
    if(!gpu.scratch)stop("push_buffer_allocation",0,gpu.scratch_bytes);
    done(ctx,gpu.create(base,arg(ctx,base,4),arg(ctx,base,5),out),6);
}
namespace {
void vertical_blank(X86Context& ctx,uint8_t* base,bool wait,bool native_swap){
#ifndef __vita__
    (void)native_swap;
#endif
    using namespace std::chrono;
    static steady_clock::time_point next{};
    static uint32_t shown=0;
    static bool in_callback=false;
    if(!gpu.width||in_callback)return;
    if(!wait && steady_clock::now()<next)return;
    if(wait){
        tcnyc::profile::StageScope sample_stage(tcnyc::profile::wait);
#ifdef __vita__
        // A queued GXM swap already targets the next display refresh.
        // Throttle fast frames, but do not add another interval to a late one.
        // Explicit Xbox waits and the CPU scanout path stay synchronous.
        static int last_swap=-1;
        const int current=native_swap?sceDisplayGetVcount():-1;
        if(!native_swap||current<0||last_swap<0||current==last_swap){
            if(sceDisplayWaitVblankStart()<0)stop("display_wait",gpu.device,0);
            if(native_swap)last_swap=sceDisplayGetVcount();
        }else last_swap=current;
#else
        std::this_thread::sleep_until(next);
#endif
    }
    next=steady_clock::now()+microseconds(16667);
    in_callback=true;
    struct Reset{bool& active;~Reset(){active=false;}} reset{in_callback};
    const uint32_t count=++X86_MEM32(gpu.device+0x1de8);
    X86_MEM32(gpu.device+0x1dc0)=1;
    if(auto cb=X86_MEM32(gpu.device+0x1db8)){
        constexpr uint32_t info=0x80000b00;
        X86_MEM32(info)=count;
        X86_MEM32(info+4)=X86_MEM32(gpu.device+0x2478);
        X86_MEM32(info+8)=shown!=X86_MEM32(info+4);
        shown=X86_MEM32(info+4);
        const auto saved=ctx;
        X86_PUSH32(info);X86_PUSH32(0);x86_icall(ctx,base,cb);
        ctx=saved;
    }
}
}
X86_FUNC(sub_002B8D70) {
    vertical_blank(ctx,base,true);
    done(ctx,0,0);
}
// BlockOnTime has no outstanding DMA in the synchronous framebuffer path.
X86_FUNC(sub_002BCE00) {(void)base;done(ctx,0,2);}
X86_FUNC(sub_002B8E70) {done(ctx,gpu.set_tile(base,arg(ctx,base,0),arg(ctx,base,1)),2);}
// Segmented counterpart of the stream completion fix in src/game/hooks.cpp.
// Extend the circular list only at an empty producer/consumer rendezvous.
X86_EXTERN_FUNC(__imp__sub_0024C020);
X86_FUNC(sub_0024C020) {
    static bool extended=false;
    const uint32_t slot=X86_MEM32(0x4d48a8);
    if(!extended&&slot&&slot==X86_MEM32(0x4d48a4)&&!X86_MEM32(slot+8)){
        constexpr uint32_t extra=1024,nodes=0x80010000;
        const uint32_t next=X86_MEM32(slot);
        if(next){
            auto* data=x86_guest_span(base,nodes,12*extra);
            std::memset(data,0,12*extra);
            for(unsigned i=0;i<extra;++i)X86_MEM32(nodes+i*12)=i+1==extra?next:nodes+(i+1)*12;
            X86_MEM32(slot)=nodes;
            extended=true;
            std::fprintf(out,"[build=B51] stream_ring extra=%u\n",extra);
        }
    }
    const uint32_t request=arg(ctx,base,0);
    if(slot&&request&&X86_MEM32(request+0x44)&&X86_MEM32(slot+8))stop("stream_ring_full",slot,request);
    __imp__sub_0024C020(ctx,base);
}
// NTSC sound event dispatcher. Keep the original bookkeeping and
// calling convention even when the native output port is unavailable.
X86_EXTERN_FUNC(__imp__sub_001A4C60);
X86_FUNC(sub_001A4C60) {
#ifdef __vita__
    const bool previous=global_event;
    struct ResetEvent {bool old;~ResetEvent(){global_event=old;}} reset{previous};
    global_event=arg(ctx,base,0)==0x05454fce&&audio.event(arg(ctx,base,1));
#endif
    __imp__sub_001A4C60(ctx,base);
}
// Gameplay may submit an already resolved {bank, index} pair directly.
// Ignore other banks, invalid handles and requests queued by the dispatcher.
X86_EXTERN_FUNC(__imp__sub_002299A0);
X86_FUNC(sub_002299A0) {
#ifdef __vita__
    if(!global_event&&audio.count()&&X86_MEM32(0x3a7b34)==0x05454fce){
        const auto handle=X86_MEM32(0x3a7b30);
        const auto va=arg(ctx,base,0);
        auto* pages=reinterpret_cast<vita_guest::PageTable*>(base);
        if(handle&&va){
            if(auto* pair=pages->span(va,8)){
                uint32_t fields[2];std::memcpy(fields,pair,sizeof fields);
                if(fields[0]==handle)audio.play(fields[1]);
            }
        }
    }
#endif
    __imp__sub_002299A0(ctx,base);
}
X86_EXTERN_FUNC(sub_00228CD0);
X86_FUNC(sub_00294AC2) {
    // The NTSC loader still needs the wave bank allocator when DirectSound
    // fails. Run its original free-list constructor without creating voices.
    if(X86_MEM32(ctx.esp)==0x249c61 && !X86_MEM32(0x4d370c)){
        constexpr uint32_t bytes=3u<<20;
        const uint32_t pool=threads->allocate_contiguous(bytes+0x24);
        if(!pool)stop("wave_bank_allocation",0,bytes);
        X86_MEM32(0x4d3708)=bytes;
        X86_MEM32(0x4d370c)=(pool+0x23)&0xffffffdcu;
        const auto saved=ctx;
        X86_PUSH32(bytes);X86_PUSH32(0);X86_PUSH32(0);
        sub_00228CD0(ctx,base);
        ctx=saved;
    }
    // DSERR_NODRIVER is handled by the game. No simulated audio device.
    if(auto dst=arg(ctx,base,1))X86_MEM32(dst)=0;
    std::fprintf(out,"[build=B51] xbox_dsound_unavailable DirectSoundCreate status=88780078\n");
    done(ctx,0x88780078,3);
}
// Listener updates are issued every frame even after a failed open.
// Preserve each XDK stdcall ABI and report the same missing device.
X86_FUNC(sub_00294892) {(void)base;done(ctx,0x88780078,5);} // SetPosition
X86_FUNC(sub_00294848) {(void)base;done(ctx,0x88780078,8);} // SetOrientation
X86_FUNC(sub_002948C7) {(void)base;done(ctx,0x88780078,5);} // SetVelocity
X86_FUNC(sub_002943C6) {(void)base;done(ctx,0x88780078,1);} // CommitDeferredSettings
X86_FUNC(sub_00292780) {(void)base;done(ctx,0x88780078,1);} // SynchPlayback
X86_FUNC(sub_002CC943) {pad.init(base);done(ctx,0,2);}
X86_FUNC(sub_002CD3E2) {done(ctx,pad.open(arg(ctx,base,0),arg(ctx,base,1)),4);}
X86_FUNC(sub_002CD438) {pad.close(arg(ctx,base,0));done(ctx,0,1);}
X86_FUNC(sub_002CD61C) {done(ctx,pad.poll(base,arg(ctx,base,0),arg(ctx,base,1)),2);}
X86_FUNC(sub_002CD68F) {
    // No rumble motor. Complete the feedback request with ERROR_NOT_SUPPORTED.
    const uint32_t status=pad.valid(arg(ctx,base,0))?50:6;
    if(auto dst=arg(ctx,base,1))X86_MEM32(dst)=status;
    done(ctx,status,2);
}
X86_EXTERN_FUNC(__imp__sub_00241020);
X86_FUNC(sub_00241020) {
    const auto caller=X86_MEM32(ctx.esp);
    if(caller==0xa9a58||caller==0xa9a66||caller==0xa9a74||caller==0xa9a80){
        std::fprintf(out,"[build=B51] startup_movie_skipped caller=%08x\n",caller);
        done(ctx,0,0);return; // cdecl, caller pops the three arguments
    }
    __imp__sub_00241020(ctx,base);
}

X86_EXTERN_FUNC(__imp__sub_002BD740);
X86_FUNC(sub_002BD740) {
    static unsigned count=0;
    d3d_checkpoint("D3DDevice_Clear",count,ctx,base);
    __imp__sub_002BD740(ctx,base);
}

X86_EXTERN_FUNC(__imp__sub_002BC300);
X86_FUNC(sub_002BC300) {
    static unsigned count=0;
    d3d_checkpoint("D3DDevice_DrawVerticesUP",count,ctx,base);
    up_sample.run(__imp__sub_002BC300,ctx,base);
}

X86_EXTERN_FUNC(__imp__sub_002BC580);
X86_FUNC(sub_002BC580) {
    static unsigned count=0;
    d3d_checkpoint("D3DDevice_DrawIndexedVertices",count,ctx,base);
    indexed_sample.run(__imp__sub_002BC580,ctx,base);
}

X86_EXTERN_FUNC(__imp__sub_002B8A40);
X86_FUNC(sub_002B8A40) {
    static unsigned count=0;
    d3d_checkpoint("D3DDevice_SetTexture",count,ctx,base);
    texture_sample.run(__imp__sub_002B8A40,ctx,base);
}

X86_EXTERN_FUNC(__imp__sub_002BB730);
X86_FUNC(sub_002BB730) {
    static unsigned count=0;
    d3d_checkpoint("D3DDevice_CreateVertexShader",count,ctx,base);
    __imp__sub_002BB730(ctx,base);
}

X86_EXTERN_FUNC(__imp__sub_002BBC40);
X86_FUNC(sub_002BBC40) {
    static unsigned count=0;
    d3d_checkpoint("D3DDevice_CreatePixelShader",count,ctx,base);
    __imp__sub_002BBC40(ctx,base);
}

namespace {
uint32_t frame_bytes=0;
using Clock=std::chrono::steady_clock;
#ifdef __vita__
void report_cpu_window(unsigned frames,uint64_t wall){
    static SceKernelSystemInfo previous{};
    static uint64_t last=0;
    static unsigned previous_audio=0,previous_calls=0,previous_gate_us=0,previous_gate_waits=0;
    SceKernelSystemInfo info{};info.size=sizeof info;
    const auto now=uint64_t(sceKernelGetSystemTimeWide());
    const auto rc=sceKernelGetSystemInfo(&info);
    int busy[4]={-1,-1,-1,-1};
    if(rc>=0){
        if(last&&now>last){
            const auto dt=now-last;
            for(unsigned i=0;i<4;++i){
                if(info.cpuInfo[i].idleClock<previous.cpuInfo[i].idleClock)continue;
                const auto idle=info.cpuInfo[i].idleClock-previous.cpuInfo[i].idleClock;
                // A missing/invalid idle counter is reported as unavailable.
                if(idle<=dt+dt/20)busy[i]=int((dt-std::min(dt,idle))*1000/dt);
            }
        }
        previous=info;last=now;
    }else last=0;
    const unsigned au=audio.mix_us(),ac=audio.mix_calls(),gu=threads->gate_wait_us(),gw=threads->gate_waits();
    std::fprintf(out,"[bound=unknown] [profile=B51] cpu_system_busy_permille=%d,%d,%d,%d active_mask=%08x rc=%08x audio_mix_avg_us=%u audio_mix_calls=%u gate_waits=%u gate_wait_us=%u wall_us=%llu gpu_mhz=%d\n",
        busy[0],busy[1],busy[2],busy[3],info.activeCpuMask,unsigned(rc),(au-previous_audio)/frames,ac-previous_calls,gw-previous_gate_waits,gu-previous_gate_us,(unsigned long long)wall,scePowerGetGpuClockFrequency());
    previous_audio=au;previous_calls=ac;previous_gate_us=gu;previous_gate_waits=gw;
}
#endif
struct FrameStats {
    Clock::time_point start{};
    uint64_t draw=0,display=0,wait=0,submission=0,bytes=0,fence=0;
    unsigned count=0,cached=0;
    static void matrix_window(unsigned frames){
        static unsigned calls0=0,samples0=0,fast0=0,fs0=0;static uint64_t us0=0,fu0=0;
        const unsigned calls=matrix_fallback_calls-calls0,n=matrix_samples-samples0;
        const auto us=matrix_sample_us-us0;
        if(frames)std::fprintf(out,"[bound=unknown] [profile=B51] matrix_window calls=%u samples=%u sampled_us=%llu estimated_original_us_per_frame=%llu method=systematic_call_sample\n",calls,n,(unsigned long long)us,(unsigned long long)(n&&frames?us*calls/n/frames:0));
        const unsigned fast=matrix_fast_calls-fast0,fn=matrix_fast_samples-fs0;
        const uint64_t fu=matrix_fast_sample_us-fu0;
        if(frames)std::fprintf(out,"[bound=unknown] [profile=B51] matrix_native_window calls=%u samples=%u sampled_us=%llu estimated_native_us_per_frame=%llu\n",fast,fn,(unsigned long long)fu,(unsigned long long)(fn?fu*fast/fn/frames:0));
        fast0=matrix_fast_calls;fs0=matrix_fast_samples;fu0=matrix_fast_sample_us;
        calls0=matrix_fallback_calls;samples0=matrix_samples;us0=matrix_sample_us;
    }
    static uint64_t elapsed(Clock::time_point from){
        return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-from).count();
    }
    void record(uint32_t swap,unsigned used,bool reused){
        if(!count&&start==Clock::time_point{}){
            matrix_window(0);
            *this=FrameStats{};start=Clock::now();return; // exclude the loader
        }
        ++count;cached+=reused;bytes+=used;
        const auto us=elapsed(start);
        if(!us||(count<60&&us<3000000))return;
        auto avg=[this](uint64_t v){return unsigned(v/count);};
        std::fprintf(out,"[build=B51] perf swap=%u frames=%u fps_x10=%u frame_us=%u scene_submit_us=%u draw_us=%u display_us=%u wait_us=%u push_bytes=%u cached=%u\n",
            swap,count,unsigned(count*10000000ull/us),avg(us),avg(submission),avg(draw),avg(display),avg(wait),avg(bytes),cached);
        // CPU-side wall times are not GPU utilization. Report the measured
        // dominant CPU submission stage only, without claiming a GPU bound.
        if(submission>=draw&&submission>=us/3)
            std::fprintf(out,"[CPU-bound] cause=guest_scene_submission_dominant scene_us=%u draw_us=%u frame_us=%u gpu_utilization=unmeasured\n",avg(submission),avg(draw),avg(us));
        else
            std::fprintf(out,"[bound=unknown] cause=needs_cpu_gpu_profile scene_us=%u draw_us=%u frame_us=%u\n",avg(submission),avg(draw),avg(us));
        std::fprintf(out,"[bound=unknown] [profile=B51] frame_window swap=%u frames=%u wall_us=%llu gxm_fence_avg_us=%u draw_display_excluding_fence_avg_us=%u other_avg_us=%u\n",
            swap,count,(unsigned long long)us,avg(fence),avg(draw+display>fence?draw+display-fence:0),avg(us>submission+draw+display+wait?us-submission-draw-display-wait:0));
#ifdef __vita__
        report_cpu_window(count,us);
#endif
        matrix_window(count);
        static uint64_t io0=0;static unsigned ic0=0;
        if(threads){
            const auto now=threads->io_us();const auto calls=threads->io_calls();
            std::fprintf(out,"[bound=unknown] [profile=B51] io_window calls=%u io_avg_us=%llu\n",calls-ic0,(unsigned long long)((now-io0)/count));
            io0=now;ic0=calls;
        }
        std::fflush(out);
        *this=FrameStats{};start=Clock::now();
    }
} stats;
bool flush_commands(uint8_t* base){
    const uint32_t push=X86_MEM32(gpu.device);
    auto& pages=*reinterpret_cast<vita_guest::PageTable*>(base);
    const auto used=push-gpu.scratch;
    if(used>gpu.scratch_bytes||used%4)stop("invalid_push_span",push,used);
    auto* words=reinterpret_cast<const uint32_t*>(x86_guest_span(base,gpu.scratch,used?used:4));
    const auto back=X86_MEM32(gpu.color[1]+4);
    presenter.front_end=!threads->mission_started;
    tcnyc::profile::set_phase(presenter.front_end?1:2);
    tcnyc::profile::StageScope sample_stage(tcnyc::profile::decode);
    presenter.set_trace(out);
#ifdef TCNYC_USE_GXM
    // NTSC renderer + kScaleX, same field as src/game/camera.cpp.
    if(auto* field=pages.span(0x36fe88,4)){
        float x;std::memcpy(&x,field,4);
        presenter.native().projection_x=tcnyc::vita::VitaViewport::projection(x);
    }
#endif
    const auto begin=Clock::now();
    bool decoded=presenter.decode(pages,gpu.width,gpu.height,back,words,used/4,frame_bytes==0);
    stats.draw+=FrameStats::elapsed(begin);
    frame_bytes+=used;
    X86_MEM32(gpu.device)=gpu.scratch;
    return decoded;
}
}
// NTSC city submission, thiscall with three stack arguments. Cache only
// the uncomposited 3D background. The guest still polls input and draws
// its UI every frame. Never skip a partially consumed frame or a mission.
X86_EXTERN_FUNC(__imp__sub_0014B390);
X86_FUNC(sub_0014B390) {
#ifdef TCNYC_USE_GXM
    if(presenter.native().active())presenter.native().pool.bind_render_caller();
#endif
    if(menu_cache_enabled&&!frame_bytes&&threads&&!threads->mission_started&&X86_MEM32(ctx.esp)==0xa76c2&&
       presenter.reuse_background()){
        done(ctx,0,3);return;
    }
    const auto start=Clock::now();
    const auto previous_draw=stats.draw;
    tcnyc::profile::StageScope sample_stage(tcnyc::profile::scene);
    __imp__sub_0014B390(ctx,base);
    const auto elapsed=FrameStats::elapsed(start);
    const auto nested=stats.draw>=previous_draw?stats.draw-previous_draw:0;
    if(elapsed>nested)stats.submission+=elapsed-nested;
}
// D3D_MakeRequestedSpace (LTCG, EAX and one stack argument). The Xbox
// DMA consumer has no host counterpart. Consume a batch before reusing it.
X86_FUNC(sub_002BCFB0) {
    if(ctx.eax>gpu.scratch_bytes-4096)stop("oversize_push",gpu.scratch,ctx.eax);
    if(!flush_commands(base))stop("incomplete_batch",gpu.scratch,frame_bytes);
    done(ctx,gpu.scratch,1);
}
X86_FUNC(sub_002BECC0) {
    const auto swap=++X86_MEM32(gpu.device+0x2478);

    const bool decoded=flush_commands(base);
    const auto used=frame_bytes;frame_bytes=0;
#ifdef __vita__
    threads->progress=nullptr;
    const auto start=Clock::now();
    {
        tcnyc::profile::StageScope sample_stage(tcnyc::profile::present);
        if(decoded&&!presenter.present())stop("scanout_failed",gpu.color[1],swap);
    }
#ifdef TCNYC_USE_GXM
    if(presenter.native().active())stats.fence+=presenter.native().fence_us;
#endif
    stats.display+=FrameStats::elapsed(start);
#else
    if(auto* name=std::getenv("TCNYC_FRAME")){
        if(swap==30||swap==120||swap==250||swap==400||swap==600||swap==800||swap==1050||swap==1200||swap==1500||swap==1800){
            if(auto* fp=std::fopen((std::string(name)+std::to_string(swap)+".ppm").c_str(),"wb")){
                std::fprintf(fp,"P6\n%u %u\n255\n",gpu.width,gpu.height);
                for(auto v:presenter.pixels()){
                    std::fputc((v>>16)&255,fp);std::fputc((v>>8)&255,fp);std::fputc(v&255,fp);
                }
                std::fclose(fp);
            }
        }
    }
#endif
    if(swap<5||swap%60==0||!decoded){
        threads->cache_report();
#ifdef __vita__
        audio.report(out);
#endif
        std::fprintf(out,"[build=B51] guest_d3d_samples indexed_calls=%u indexed_samples=%u indexed_us=%llu up_calls=%u up_samples=%u up_us=%llu texture_calls=%u texture_samples=%u texture_us=%llu\n",
            indexed_sample.calls,indexed_sample.samples,(unsigned long long)indexed_sample.us,up_sample.calls,up_sample.samples,(unsigned long long)up_sample.us,texture_sample.calls,texture_sample.samples,(unsigned long long)texture_sample.us);
        std::fprintf(out,"[build=B51] engine_swap=%u bytes=%u decoded=%u ui_quads=%u textured=%u skipped=%u triangles=%u skin_vertices=%u\n",
            swap,used,unsigned(decoded),presenter.quads,presenter.textured,presenter.skipped,presenter.triangles(),presenter.skinned());
#ifdef TCNYC_USE_GXM
        const auto& engine=presenter.native();
        const auto& pool=engine.pool;
        std::fprintf(out,"[build=B51] texture_worker_mask=%x jobs_cpu0=%u jobs_cpu1=%u jobs_cpu2=%u jobs_cpu3=%u batches=%u join_total_us=%llu\n",
            pool.mask,pool.jobs(0),pool.jobs(1),pool.jobs(2),pool.jobs(3),pool.dispatches,static_cast<unsigned long long>(pool.wait_us));
        std::fprintf(out,"[build=B51] worker_active_us cpu0=%llu cpu1=%llu cpu2=%llu cpu3=%llu grouped_batches=%u grouped_packets=%u grouped_vertices=%u\n",
            (unsigned long long)pool.work_us(0),(unsigned long long)pool.work_us(1),(unsigned long long)pool.work_us(2),(unsigned long long)pool.work_us(3),presenter.grouped_skin_batches(),presenter.grouped_skin_packets(),presenter.grouped_skin_vertices());
        std::fprintf(out,"[build=B51] pipeline overlap_batches=%u overlap_fallbacks=%u foreground_us=%llu tail_us=%llu nested_serial=%u\n",pool.overlap_batches,pool.overlap_fallbacks,(unsigned long long)pool.overlap_foreground_us,(unsigned long long)pool.overlap_tail_us,pool.nested_serial);
        std::fprintf(out,"[build=B51] group_prepare_us=%llu group_serial=%u\n",(unsigned long long)presenter.grouped_prepare_us(),presenter.grouped_serial());
        std::fprintf(out,"[build=B51] cpu_schedule pin_core=%d pin_rc=%08x serial_batches=%u slow_joins=%u max_join_us=%llu rect_reordered=%u\n",pool.main_core,unsigned(pool.pin_rc),pool.serial_batches,pool.slow_joins,static_cast<unsigned long long>(pool.max_join_us),presenter.ui_rect_reordered);
        std::fprintf(out,"[build=B51] palette_rebuilds=%u matrix_samples=%u matrix_sample_us=%llu\n",presenter.palette_rebuilds(),matrix_samples,(unsigned long long)matrix_sample_us);
        std::fprintf(out,"[build=B51] matrix_fast=%u matrix_fallback=%u render_pins=%u render_pin_rc=%08x render_tid=%d\n",matrix_fast_calls,matrix_fallback_calls,pool.render_pins,unsigned(pool.render_pin_rc),pool.render_tid);
        std::fprintf(out,"[build=B51] cpu_hud skin_batches=%u parallel_skin_vertices=%u inline_hud_quads=%u main_cpu=%d main_affinity=%08x\n",presenter.skin_batches(),presenter.parallel_skin_vertices(),presenter.inline_quads,sceKernelGetCpuId(),unsigned(sceKernelGetThreadCpuAffinityMask(sceKernelGetThreadId())));
        const auto& hs=presenter.hud_surfaces();
        std::fprintf(out,"[build=B51] hud_targets=%u restored=%u invalidated=%u overflow=%u\n",hs.used,hs.restored,hs.invalid,hs.overflow);
        for(unsigned i=0;i<hs.used;++i){const auto& s=hs.surfaces[i];
            std::fprintf(out,"[build=B51] hud_surface offset=%08x size=%ux%u format=%08x pitch=%u clears=%u quads=%u world=%u inline=%u samples=%u valid=%u\n",
                s.offset,s.w,s.h,s.format,s.pitch,s.clear_count,s.quad_count,s.world_count,s.inline_count,s.samples,unsigned(s.valid));}
        std::fprintf(out,"[build=B51] ui_reject rotated=%u target=%u texture=%u surface=%u last_texture_fmt=%02x inline_packets=%u primitive=%u inline_target=%u depth=%u layout=%u coords=%u last_words=%u pos=%02x uv=%02x color=%02x\n",
            presenter.ui_reject_rotated,presenter.ui_reject_target,presenter.ui_reject_texture,presenter.ui_reject_surface,presenter.last_ui_format,presenter.inline_packets,presenter.inline_reject_primitive,presenter.inline_reject_target,presenter.inline_reject_depth,presenter.inline_reject_format,presenter.inline_reject_coords,presenter.last_inline_words,presenter.last_inline_pos,presenter.last_inline_uv,presenter.last_inline_color);
        std::fprintf(out,"[build=B51] mesh_bytes=%u mesh_hits=%u mesh_misses=%u reused_vertices=%u\n",
                     engine.mesh.bytes,engine.mesh.hits,engine.mesh.misses,engine.mesh.reused);
        std::fprintf(out,"[build=B51] render_state descriptor_reuses=%u transform_reuses=%u menu_cache=%u matrix_fast=%u\n",engine.descriptor_reuses,engine.transform_reuses,unsigned(menu_cache_enabled),unsigned(matrix_fast_enabled));
        std::fprintf(out,"[build=B51] texture_cache ways=8 entries=4096 probes=%u evictions=%u\n",engine.cache_probes,engine.cache_evictions);
        std::fprintf(out,"[build=B51] gpu_draws=%u gpu_dropped=%u arena_bytes=%u resident_bytes=%u geometry_bytes=%u ui_bytes=%u fx=%u texture_hits=%u texture_uploads=%u fence_us=%llu merged_strips=%u projection_x1000=%u\n",engine.calls,engine.dropped,engine.used(),engine.resident_bytes(),engine.geometry_bytes(),engine.ui_bytes(),engine.effects,engine.hits,engine.uploads,static_cast<unsigned long long>(engine.fence_us),engine.merged,unsigned(engine.projection_x*1000.f));
#endif
        std::fflush(out);
    }
    for(auto off:{4,8}){
        uint32_t prev=0;
        // Segmented guest words can be byte aligned. Never bind them to a
        // native uint32_t reference (Clang -Walign-mismatch, ARMv7).
        for(auto va:gpu.color)if(va){
            const uint32_t current=X86_MEM32(va+off);
            X86_MEM32(va+off)=prev;
            prev=current;
        }
        X86_MEM32(gpu.color[0]+off)=prev;
    }
    X86_MEM32(gpu.device)=gpu.scratch;
    const auto waiting=Clock::now();
#ifdef TCNYC_USE_GXM
    vertical_blank(ctx,base,true,decoded&&presenter.native().active());
#else
    vertical_blank(ctx,base,true);
#endif
    stats.wait+=FrameStats::elapsed(waiting);
    stats.record(swap,used,presenter.reused());
#ifdef TCNYC_NATIVE_PGO_GENERATE
    static unsigned mission_swaps=0;
    if(threads->mission_started&&++mission_swaps==600){
        ::__gcov_dump();
        std::fprintf(out,"[build=B51] native_pgo_dump_requested=1 swap=%u\n",swap);
        std::fflush(out);
    }
#endif
    if(swap%60==0){
        const auto saved=tcnyc::profile::suspend();
        tcnyc::profile::report(out,threads->mission_started?2:1,swap);
        tcnyc::profile::resume(saved);
        std::fflush(out);
    }
    presenter.end_frame(decoded);
    threads->run_apcs(ctx);
    done(ctx,swap,1);
}
int main(int argc,char** argv){
#ifdef __vita__
    (void)argc; (void)argv;
    sceIoMkdir("ux0:data/TrueCrimeNYC",0777);
    out=std::fopen("ux0:data/TrueCrimeNYC/boot-b51.log","w");
    if(!out)return 1;
    const char* path="ux0:data/TrueCrimeNYC/default.xbe";
#else
    if(argc!=2){std::fprintf(stderr,"usage: boot_guest /path/to/default.xbe\n");return 1;}
    const char* path=argv[1];
#endif
    static char log_buffer[16384];
    if(out!=stderr)std::setvbuf(out,log_buffer,_IOFBF,sizeof log_buffer);
#ifdef __vita__
    matrix_fast_enabled=enabled("ux0:data/TrueCrimeNYC/matrix-fast.enable")&&!enabled("ux0:data/TrueCrimeNYC/matrix-fast.disable");
    menu_cache_enabled=enabled("ux0:data/TrueCrimeNYC/menu-cache.enable");
#else
    matrix_fast_enabled=std::getenv("TCNYC_MATRIX_FAST")!=nullptr&&std::getenv("TCNYC_MATRIX_DISABLE")==nullptr;
    menu_cache_enabled=std::getenv("TCNYC_MENU_CACHE")!=nullptr;
#endif
    std::fprintf(out,"[build=B51] native_entry revision=b51-o3-native-lto matrix_fast=%u menu_cache=%u\n",unsigned(matrix_fast_enabled),unsigned(menu_cache_enabled));
#ifdef TCNYC_NATIVE_LTO
    std::fprintf(out,"[build=B51] native_lto=1\n");
#else
    std::fprintf(out,"[build=B51] native_lto=0\n");
#endif
    std::fflush(out);
    int status=1;
    xbe_draw_radius_scale=.7f;
    xbe_inner_instance_scale=.8f;
    xbe_ring_instance_scale=1.f;
#ifdef __vita__
    const int before=scePowerGetArmClockFrequency();
    const int rc=before>0&&before<444?scePowerSetArmClockFrequency(444):0;
    std::fprintf(out,"[build=B51] cpu_before_mhz=%d cpu_mhz=%d clock_rc=%08x\n",
                 before,scePowerGetArmClockFrequency(),unsigned(rc));
    if(enabled("ux0:data/TrueCrimeNYC/dmr.enable")){
        const int rc=sceAppMgrGrowMemory(125u<<20,0);
        std::fprintf(out,"[build=B51] optional_dmr rc=%08x\n",unsigned(rc));
    }
    SceKernelFreeMemorySizeInfo info{};info.size=sizeof info;
    if(sceKernelGetFreeMemorySize(&info)>=0)
        std::fprintf(out,"[build=B51] free_user=%d free_cdram=%d\n",info.size_user,info.size_cdram);
#ifdef TCNYC_USE_GXM
    const bool native=!enabled("ux0:data/TrueCrimeNYC/cpu.enable")&&presenter.native().start();
    gpu.wide=native;
    sceKernelGetFreeMemorySize(&info);
    std::fprintf(out,"[build=B51] renderer=%s free_cdram=%d free_user=%d arena_capacity=%u\n",
        native?"gxm_960x544":"cpu_fallback",info.size_cdram,info.size_user,presenter.native().capacity());
#else
    if(enabled("ux0:data/TrueCrimeNYC/gxm-probe.enable"))tcnyc::vita::probe_gxm(out);
#endif
    if(!enabled("ux0:data/TrueCrimeNYC/audio.disable"))audio.start(out);
    tcnyc::vita::BootStatus status_screen;
    status_screen.show(out,"Abrindo default.xbe",0,false);
#endif
    try{
        tcnyc::vita::BootImage image;std::string error;
        if(!image.load(path,error)){
            std::fprintf(out,"[bound=unknown] cause=image_load error=%s\n",error.c_str());
        }else if(image.entry!=X86EntryPoint){
            std::fprintf(out,"[bound=unknown] cause=entry_mismatch\n");
        }else{
            std::fprintf(out,"[bound=unknown] phase=original_entry title=%08x entry=%08x preloads=%u imports=%u\n",
                image.title,image.entry,image.preload_count,image.import_count);
            std::fflush(out);
            image.table().pbus_enabled=true;
            X86Context ctx{};auto* base=image.base();ctx.esp=image.stack_top;
            auto runtime_ptr=std::make_unique<tcnyc::vita::BootThreads>();
            auto& runtime=*runtime_ptr;
#ifdef __vita__
            runtime.progress=&status_screen;
#endif
            runtime.set_game_path(path);threads=&runtime;runtime.wide=gpu.wide;active_image=&image;
            if(!runtime.init(base,out,ctx,image.stack_top,image.stack_top-0xd0001000u))throw Stop{2};
            tcnyc::profile::start(out);
            bool abort=false;
            try{X86_PUSH32(0);x86_icall(ctx,base,image.entry);}
            catch(const tcnyc::vita::ThreadExit& e){std::fprintf(out,"[bound=unknown] initial_thread_exit status=%08x\n",e.status);}
            catch(const std::bad_alloc&){std::fprintf(out,"[build=B51] cause=initial_memory_exhausted\n");abort=true;}
            catch(...){abort=true;}
            status=runtime.finish(abort)?2:(abort?2:3);tcnyc::profile::stop();threads=nullptr;active_image=nullptr;
            std::fprintf(out,"[build=B51] pbus_shadow accesses=%u command_status=%08x\n",image.table().pbus_accesses,image.table().pbus_command_status);
            std::fprintf(out,"[build=B51] interrupt_mask_shadow crtc_accesses=%u crtc=%08x timer_accesses=%u timer=%08x irq_delivery=0\n",image.table().crtc_accesses,image.table().crtc_interrupt_enable,image.table().timer_accesses,image.table().timer_interrupt_enable);
            std::fprintf(out,"[build=B51] pci_identity_accesses=%u pci_config_accesses=%u\n",image.table().identity_accesses,image.table().pci_config_accesses);
            std::fprintf(out,"[build=B51] pmc_accesses=%u enable=%08x irq_mask=%08x\n",image.table().pmc_accesses,image.table().pmc_enable,image.table().pmc_intr_en);
            std::fprintf(out,"[build=B51] pll=%u timer_config=%u pfb=%u\n",image.table().pll_accesses,image.table().timer_config_accesses,image.table().pfb_accesses);
            std::fprintf(out,"[bound=unknown] phase=bootstrap_end gameplay=not_validated status=%d\n",status);
        }
    }catch(const Stop& e){status=e.status;}
    catch(const std::bad_alloc&){std::fprintf(out,"[bound=unknown] cause=boot_allocation_failed\n");}
#ifdef __vita__
    audio.stop();
#ifdef TCNYC_USE_GXM
    presenter.native().pool.stop();
#endif
    if(status!=0 && status_screen.show(out,last_reason,last_address,true))status_screen.hold();
#endif
    if(out!=stderr)std::fclose(out);
    return status;
}
