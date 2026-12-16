// SPDX-License-Identifier: MIT
#include "core.h"
#include "residency.h"
#include <psp2/gxm.h>
#include <psp2/ctrl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <cstdio>
#include <cinttypes>
#include <arm_neon.h>
using namespace tcnyc::vita;
static void display_callback(const void*) {}
int main() {
    sceIoMkdir("ux0:data/TrueCrimeNYC",0777);
    FILE* log=std::fopen("ux0:data/TrueCrimeNYC/b01-probe.log","w");
    if(!log) return 1;
    std::fprintf(log,"[bound=unknown] build=B02 probe=platform gameplay=not_integrated\n");
    SceKernelFreeMemorySizeInfo info{};
    info.size=sizeof(info);
    int rc=sceKernelGetFreeMemorySize(&info);
    std::fprintf(log,"[bound=unknown] operation=free_memory_query rc=%d\n",rc);
    if(rc>=0) std::fprintf(log,"[bound=unknown] main_free=%u cdram_free=%u phycont_free=%u\n",
        static_cast<unsigned>(info.size_user),static_cast<unsigned>(info.size_cdram),static_cast<unsigned>(info.size_phycont));
    SceGxmInitializeParams params{};
    params.displayQueueMaxPendingCount=1;
    params.displayQueueCallback=display_callback;
    params.displayQueueCallbackDataSize=sizeof(void*);
    params.parameterBufferSize=SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
    const int gxm=sceGxmInitialize(&params);
    std::fprintf(log,"[bound=unknown] operation=gxm_initialize rc=%d gpu_timing=unavailable\n",gxm);
    int map_rc=-1;
    if(gxm>=0) {
        constexpr unsigned bytes=256*1024;
        const SceUID uid=sceKernelAllocMemBlock("tcnyc_b02_cdram",SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,bytes,nullptr);
        std::fprintf(log,"[bound=unknown] operation=cdram_alloc bytes=%u rc=%d\n",bytes,uid);
        if(uid>=0) {
            void* ptr=nullptr;
            const int base_rc=sceKernelGetMemBlockBase(uid,&ptr);
            std::fprintf(log,"[bound=unknown] operation=cdram_base rc=%d\n",base_rc);
            if(base_rc>=0 && ptr) {
                map_rc=sceGxmMapMemory(ptr,bytes,static_cast<SceGxmMemoryAttribFlags>(SCE_GXM_MEMORY_ATTRIB_READ|SCE_GXM_MEMORY_ATTRIB_WRITE));
                std::fprintf(log,"[bound=unknown] operation=gxm_map rc=%d bytes=%u\n",map_rc,bytes);
                if(map_rc>=0) {
                    const int unmap=sceGxmUnmapMemory(ptr);
                    std::fprintf(log,"[bound=unknown] operation=gxm_unmap rc=%d\n",unmap);
                    if(unmap<0)map_rc=unmap;
                }
            }
            std::fprintf(log,"[bound=unknown] operation=cdram_free rc=%d\n",sceKernelFreeMemBlock(uid));
        }
        std::fprintf(log,"[bound=unknown] operation=gxm_terminate rc=%d\n",sceGxmTerminate());
    }
    Sample sample{}; // no GPU or CPU critical-path timing is available yet
    log_sample(log,0,sample);
    SceCtrlData pad{};
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG);
    rc=sceCtrlPeekBufferPositive(0,&pad,1);
    std::fprintf(log,"[bound=unknown] operation=controller_probe rc=%d\n",rc);
    alignas(16) uint32_t in[4]={1,2,3,4},out[4]={};
    vst1q_u32(out,vaddq_u32(vld1q_u32(in),vdupq_n_u32(1)));
    const bool neon=out[0]==2 && out[3]==5;
    std::fprintf(log,"[bound=unknown] operation=neon_correctness result=%s performance=unmeasured\n",neon?"pass":"fail");
    FrameClock clock;clock.reset(static_cast<uint64_t>(sceKernelGetSystemTimeWide()));
    for(int i=0;i<30;++i){
        const uint64_t deadline=clock.advance();
        const uint64_t now=static_cast<uint64_t>(sceKernelGetSystemTimeWide());
        if(deadline>now) sceKernelDelayThread(static_cast<unsigned>(deadline-now));
    }
    const uint64_t finished=static_cast<uint64_t>(sceKernelGetSystemTimeWide());
    std::fprintf(log,"[bound=unknown] operation=frame_clock final_lateness_us=%" PRIu64 "\n",
        static_cast<uint64_t>(finished>clock.next_us?finished-clock.next_us:0));
    std::fclose(log);
    return gxm<0 || map_rc<0 || !neon ? 1:0;
}
