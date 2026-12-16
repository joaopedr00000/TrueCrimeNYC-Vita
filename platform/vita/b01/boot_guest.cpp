// SPDX-License-Identifier: MIT
// Experimental original-entry runner. No fabricated success for kernel calls.
#include "boot_image.h"
#include "boot_threads.h"
#include "cpu/x86_ops.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <new>
#ifdef __vita__
#include <psp2/io/stat.h>
#include <psp2/display.h>
#include <psp2/kernel/sysmem.h>
#endif
namespace {
FILE* out=stderr;
tcnyc::vita::BootThreads* threads=nullptr;
tcnyc::vita::BootImage* active_image=nullptr;
struct Stop {int status;};
#ifdef __vita__
// Optional original-asset preview, not an engine frame. The asset is prepared
// locally from the user's own Bink file and is not part of the public repo.
void preview_original_legal(){
    constexpr uint32_t w=960,h=544,bytes=w*h*4;
    FILE* f=std::fopen("app0:legal-preview.rgba","rb");
    if(!f){std::fprintf(out,"[build=B23] preview=absent\n");return;}
    const SceUID uid=sceKernelAllocMemBlock("tcnyc_legal",SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,2*1024*1024,nullptr);
    void* ptr=nullptr;
    if(uid<0||sceKernelGetMemBlockBase(uid,&ptr)<0||!ptr){
        if(uid>=0)sceKernelFreeMemBlock(uid);
        std::fclose(f);std::fprintf(out,"[build=B23] preview=alloc_failed\n");return;
    }
    const size_t n=std::fread(ptr,1,bytes,f);
    std::fclose(f);
    if(n!=bytes){sceKernelFreeMemBlock(uid);std::fprintf(out,"[build=B23] preview=invalid_size\n");return;}
    SceDisplayFrameBuf fb{};
    fb.size=sizeof(fb);fb.base=ptr;fb.pitch=w;fb.pixelformat=SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;fb.width=w;fb.height=h;
    // A successful SetFrameBuf alone is not evidence of visible scanout.
    // Record source content, elapsed wall time and actual current buffer.
    const auto* pixels=static_cast<const uint32_t*>(ptr);
    uint32_t nonblack=0,hash=2166136261u;
    for(uint32_t i=0;i<w*h;++i){
        nonblack+=((pixels[i]&0xffffffu)!=0);
        hash=(hash^pixels[i])*16777619u;
    }
    std::fprintf(out,"[build=B23] preview_pixels=%u nonblack=%u hash=%08x\n",w*h,nonblack,hash);
    std::fflush(out);
    // Allow the LiveArea transition to settle before repeatedly presenting.
    sceKernelDelayThread(1500000);
    const uint64_t start_us=sceKernelGetSystemTimeWide();
    unsigned submitted=0,matched=0;
    int last_set=0,last_wait=0,last_get=0;
    // A bounded independent delay prevents a failed vblank from closing the
    // program immediately. Do not busy-spin and do not fabricate a game frame.
    for(unsigned i=0;i<120;++i){
        last_set=sceDisplaySetFrameBuf(&fb,SCE_DISPLAY_SETBUF_NEXTFRAME);
        if(last_set==0)++submitted;
        sceKernelDelayThread(50000);
        last_wait=sceDisplayWaitVblankStart();
        SceDisplayFrameBuf observed{};observed.size=sizeof(observed);
        last_get=sceDisplayGetFrameBuf(&observed,SCE_DISPLAY_SETBUF_IMMEDIATE);
        if(last_get==0&&observed.base==ptr&&observed.pitch==w&&observed.width==w&&observed.height==h)++matched;
        if(i==0||i%20==19){
            std::fprintf(out,"[build=B23] display_probe sample=%u set=%08x wait=%08x get=%08x match=%u observed=%ux%u pitch=%u\n",i,unsigned(last_set),unsigned(last_wait),unsigned(last_get),matched,observed.width,observed.height,observed.pitch);
            std::fflush(out);
        }
        if(sceKernelGetSystemTimeWide()-start_us>=5000000u)break;
    }
    std::fprintf(out,"[build=B23] preview_complete submitted=%u matched=%u elapsed_us=%llu engine_frame=0\n",submitted,matched,static_cast<unsigned long long>(sceKernelGetSystemTimeWide()-start_us));
    std::fflush(out);
    // Keep this block alive until process exit; a pending scanout may use it.
}
#endif
[[noreturn]] void stop(const char* cause,uint32_t a,uint32_t detail){
    std::fprintf(out,"[bound=unknown] cause=%s guest=%08x detail=%u\n",cause,a,detail);
    std::fflush(out);throw Stop{2};
}
}
extern "C" [[noreturn]] void tcnyc_guest_fault(uint32_t addr,size_t bytes){
    if(addr>=0xfd000000u&&addr<0xfe000000u)stop("nv2a_mmio_unimplemented",addr,static_cast<uint32_t>(bytes));
    stop("guest_memory_fault",addr,static_cast<uint32_t>(bytes));
}
void x86_kernel(X86Context& ctx,uint8_t* base,uint32_t ordinal){
    uint32_t ret=0;
    auto* t=reinterpret_cast<vita_guest::PageTable*>(base);
    if(auto* p=t->span(ctx.esp,4))std::memcpy(&ret,p,4);
    if(ordinal==301){std::fprintf(out,"[build=B23] dispatch ordinal=301 guest=%08x\n",ret);std::fflush(out);}
    if(active_image&&(ordinal==327||ordinal==328)){
        uint32_t header=0;std::memcpy(&header,x86_guest_span(base,ctx.esp+4,4),4);
        ctx.eax=active_image->section_change(header,ordinal==327,out);ctx.esp+=8;return;
    }
    if(threads && threads->dispatch(ctx,ordinal))return;
    stop("kernel_export_unimplemented",ret,ordinal);
}
void x86_icall(X86Context& ctx,uint8_t* base,uint32_t target){
    ctx.last_icall=target;
    if(target>=0xfe000000u&&target<0xfe000000u+1600u){x86_kernel(ctx,base,(target-0xfe000000u)/4);return;}
    for(const auto* m=X86FuncMappings;m->host;++m)if(m->guest==target){m->host(ctx,base);return;}
    stop("unimplemented_indirect_call",target,ctx.esp);
}
void x86_resume(X86Context&,uint8_t*,const X86Resume& r){stop("resume_not_ported",r.target,r.esp);}
[[noreturn]] void x86_trap(X86Context&,uint32_t va,const char* why){
    std::fprintf(out,"[bound=unknown] trap=%s\n",why);stop("guest_trap",va,0);
}
void x86_priv(X86Context&,uint32_t va,const char*){stop("privileged_op_not_ported",va,0);}
uint32_t x86_trace(X86Context&,uint32_t va,uint32_t ret){stop("trace_not_ported",va,ret);}
uint64_t x86_rdtsc(){stop("guest_clock_not_ported",0,0);}
void x86_cpuid(X86Context& ctx){stop("cpuid_not_ported",ctx.eax,0);}
int main(int argc,char** argv){
#ifdef __vita__
    (void)argc; (void)argv;
    sceIoMkdir("ux0:data/TrueCrimeNYC",0777);
    out=std::fopen("ux0:data/TrueCrimeNYC/boot-b23.log","w");
    if(!out)return 1;
    const char* path="ux0:data/TrueCrimeNYC/default.xbe";
#else
    if(argc!=2){std::fprintf(stderr,"usage: boot_guest /path/to/default.xbe\n");return 1;}
    const char* path=argv[1];
#endif
    std::fprintf(out,"[build=B23] native_entry revision=b23-nv2a-interrupt-mask-shadow-v1\n");
    std::fflush(out);
    int status=1;
#ifdef __vita__
    preview_original_legal();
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
            tcnyc::vita::BootThreads runtime;runtime.set_game_path(path);threads=&runtime;active_image=&image;
            if(!runtime.init(base,out,ctx,image.stack_top,image.stack_top-0xd0001000u))throw Stop{2};
            bool abort=false;
            try{X86_PUSH32(0);x86_icall(ctx,base,image.entry);}
            catch(const tcnyc::vita::ThreadExit& e){std::fprintf(out,"[bound=unknown] initial_thread_exit status=%08x\n",e.status);}
            catch(...){abort=true;}
            status=runtime.finish(abort)?2:(abort?2:3);threads=nullptr;active_image=nullptr;
            std::fprintf(out,"[build=B23] pbus_shadow accesses=%u command_status=%08x engine_frame=0\n",image.table().pbus_accesses,image.table().pbus_command_status);
            std::fprintf(out,"[build=B23] interrupt_mask_shadow crtc_accesses=%u crtc=%08x timer_accesses=%u timer=%08x irq_delivery=0\n",image.table().crtc_accesses,image.table().crtc_interrupt_enable,image.table().timer_accesses,image.table().timer_interrupt_enable);
            std::fprintf(out,"[bound=unknown] phase=bootstrap_end gameplay=not_validated status=%d\n",status);
        }
    }catch(const Stop& e){status=e.status;}
    catch(const std::bad_alloc&){std::fprintf(out,"[bound=unknown] cause=boot_allocation_failed\n");}
    if(out!=stderr)std::fclose(out);
    return status;
}
