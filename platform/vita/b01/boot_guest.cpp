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
#endif
namespace {
FILE* out=stderr;
tcnyc::vita::BootThreads* threads=nullptr;
struct Stop {int status;};
[[noreturn]] void stop(const char* cause,uint32_t a,uint32_t detail){
    std::fprintf(out,"[bound=unknown] cause=%s guest=%08x detail=%u\n",cause,a,detail);
    std::fflush(out);throw Stop{2};
}
}
extern "C" [[noreturn]] void tcnyc_guest_fault(uint32_t addr,size_t bytes){
    stop("guest_memory_fault",addr,static_cast<uint32_t>(bytes));
}
void x86_kernel(X86Context& ctx,uint8_t* base,uint32_t ordinal){
    uint32_t ret=0;
    auto* t=reinterpret_cast<vita_guest::PageTable*>(base);
    if(auto* p=t->span(ctx.esp,4))std::memcpy(&ret,p,4);
    if(ordinal==301){std::fprintf(out,"[build=B14] dispatch ordinal=301 guest=%08x\n",ret);std::fflush(out);}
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
    out=std::fopen("ux0:data/TrueCrimeNYC/boot-b14.log","w");
    if(!out)return 1;
    const char* path="ux0:data/TrueCrimeNYC/default.xbe";
#else
    if(argc!=2){std::fprintf(stderr,"usage: boot_guest /path/to/default.xbe\n");return 1;}
    const char* path=argv[1];
#endif
    std::fprintf(out,"[build=B14] native_entry revision=b14-volume-memory-v1\n");
    std::fflush(out);
    int status=1;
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
            X86Context ctx{};auto* base=image.base();ctx.esp=image.stack_top;
            tcnyc::vita::BootThreads runtime;runtime.set_game_path(path);threads=&runtime;
            if(!runtime.init(base,out,ctx,image.stack_top,image.stack_top-0xd0001000u))throw Stop{2};
            bool abort=false;
            try{X86_PUSH32(0);x86_icall(ctx,base,image.entry);}
            catch(const tcnyc::vita::ThreadExit& e){std::fprintf(out,"[bound=unknown] initial_thread_exit status=%08x\n",e.status);}
            catch(...){abort=true;}
            status=runtime.finish(abort)?2:(abort?2:3);threads=nullptr;
            std::fprintf(out,"[bound=unknown] phase=bootstrap_end gameplay=not_validated status=%d\n",status);
        }
    }catch(const Stop& e){status=e.status;}
    catch(const std::bad_alloc&){std::fprintf(out,"[bound=unknown] cause=boot_allocation_failed\n");}
    if(out!=stderr)std::fclose(out);
    return status;
}
