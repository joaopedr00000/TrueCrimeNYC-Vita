// SPDX-License-Identifier: MIT
// Experimental original-entry runner. No fabricated success for kernel calls.
#include "boot_image.h"
#include "boot_threads.h"
#include "boot_graphics.h"
#include "boot_status.h"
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
uint8_t* x86_guest_span(uint8_t* base,uint32_t addr,size_t bytes) {
    auto* t=reinterpret_cast<vita_guest::PageTable*>(base);
    if(t){
        if(auto* p=t->span(addr,bytes))return p;
        if(auto* p=t->pbus_span(addr,bytes))return p;
    }
    tcnyc_guest_fault(addr,bytes);
}
void x86_kernel(X86Context& ctx,uint8_t* base,uint32_t ordinal){
    uint32_t ret=0;
    auto* t=reinterpret_cast<vita_guest::PageTable*>(base);
    if(auto* p=t->span(ctx.esp,4))std::memcpy(&ret,p,4);
    if(ordinal==301){std::fprintf(out,"[build=B25] dispatch ordinal=301 guest=%08x\n",ret);std::fflush(out);}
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
// The local NTSC recompiler defines these weak guest functions. Trace the
// high-level boundary before invoking its original implementation; do not
// fabricate D3D success or skip state construction. Later native draw hooks
// can replace the audited ABI independently.
namespace {
void d3d_checkpoint(const char* name,unsigned& count,X86Context& ctx,uint8_t* base){
    if(++count>4)return;
    auto* table=reinterpret_cast<vita_guest::PageTable*>(base);
    uint32_t caller=0;
    if(auto* p=table->span(ctx.esp,4))std::memcpy(&caller,p,4);
    std::fprintf(out,"[build=B25] d3d_hook name=%s call=%u caller=%08x mode=original engine_frame=0\n",name,count,caller);
    std::fflush(out);
}
}
X86_EXTERN_FUNC(__imp__sub_002BEFB0);
X86_FUNC(sub_002BEFB0) {
    static unsigned count=0;
    d3d_checkpoint("Direct3D_CreateDevice",count,ctx,base);
    __imp__sub_002BEFB0(ctx,base);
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
    __imp__sub_002BC300(ctx,base);
}

X86_EXTERN_FUNC(__imp__sub_002BC580);
X86_FUNC(sub_002BC580) {
    static unsigned count=0;
    d3d_checkpoint("D3DDevice_DrawIndexedVertices",count,ctx,base);
    __imp__sub_002BC580(ctx,base);
}

X86_EXTERN_FUNC(__imp__sub_002B8A40);
X86_FUNC(sub_002B8A40) {
    static unsigned count=0;
    d3d_checkpoint("D3DDevice_SetTexture",count,ctx,base);
    __imp__sub_002B8A40(ctx,base);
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

X86_EXTERN_FUNC(__imp__sub_002BECC0);
X86_FUNC(sub_002BECC0) {
    static unsigned count=0;
    d3d_checkpoint("D3DDevice_Swap",count,ctx,base);
    __imp__sub_002BECC0(ctx,base);
}
int main(int argc,char** argv){
#ifdef __vita__
    (void)argc; (void)argv;
    sceIoMkdir("ux0:data/TrueCrimeNYC",0777);
    out=std::fopen("ux0:data/TrueCrimeNYC/boot-b25.log","w");
    if(!out)return 1;
    const char* path="ux0:data/TrueCrimeNYC/default.xbe";
#else
    if(argc!=2){std::fprintf(stderr,"usage: boot_guest /path/to/default.xbe\n");return 1;}
    const char* path=argv[1];
#endif
    std::fprintf(out,"[build=B25] native_entry revision=b25-pmc-checkpoint-v1\n");
    std::fflush(out);
    int status=1;
#ifdef __vita__
    tcnyc::vita::probe_gxm(out);
    tcnyc::vita::BootStatus status_screen;
    status_screen.show(out,"Bootstrap diagnostic",0,false);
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
            std::fprintf(out,"[build=B25] pbus_shadow accesses=%u command_status=%08x engine_frame=0\n",image.table().pbus_accesses,image.table().pbus_command_status);
            std::fprintf(out,"[build=B25] interrupt_mask_shadow crtc_accesses=%u crtc=%08x timer_accesses=%u timer=%08x irq_delivery=0\n",image.table().crtc_accesses,image.table().crtc_interrupt_enable,image.table().timer_accesses,image.table().timer_interrupt_enable);
            std::fprintf(out,"[build=B25] pci_identity_accesses=%u pci_config_accesses=%u\n",image.table().identity_accesses,image.table().pci_config_accesses);
            std::fprintf(out,"[build=B25] pmc_accesses=%u enable=%08x irq_mask=%08x engine_frame=0\n",image.table().pmc_accesses,image.table().pmc_enable,image.table().pmc_intr_en);
            std::fprintf(out,"[build=B25] pll=%u timer_config=%u pfb=%u\n",image.table().pll_accesses,image.table().timer_config_accesses,image.table().pfb_accesses);
            std::fprintf(out,"[bound=unknown] phase=bootstrap_end gameplay=not_validated status=%d\n",status);
        }
    }catch(const Stop& e){status=e.status;}
    catch(const std::bad_alloc&){std::fprintf(out,"[bound=unknown] cause=boot_allocation_failed\n");}
#ifdef __vita__
    if(status!=0 && status_screen.show(out,last_reason,last_address,true))status_screen.hold();
#endif
    if(out!=stderr)std::fclose(out);
    return status;
}
