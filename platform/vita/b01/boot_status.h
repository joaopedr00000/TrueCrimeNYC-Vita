// SPDX-License-Identifier: MIT
#pragma once
#ifdef __vita__
#include <psp2/display.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <cstdint>
#include <cstdio>
namespace tcnyc::vita {
static constexpr uint8_t glyphs[95][12]={
    {0,0,0,0,0,0,0,0,0,0,0,0},
    {0,0,2,2,2,2,2,0,0,2,0,0},
    {0,0,6,6,6,0,0,0,0,0,0,0},
    {0,0,20,12,12,30,10,30,10,6,0,0},
    {0,8,28,42,42,14,24,40,42,28,8,0},
    {0,0,78,42,42,30,240,168,164,228,0,0},
    {0,0,28,2,34,124,34,34,34,60,0,0},
    {0,0,2,2,2,0,0,0,0,0,0,0},
    {0,0,4,2,2,2,2,2,2,4,4,0},
    {0,0,0,1,1,1,1,1,1,0,0,0},
    {0,0,0,0,0,8,42,28,20,0,0,0},
    {0,0,0,0,8,8,62,8,8,0,0,0},
    {0,0,0,0,0,0,0,0,0,1,0,0},
    {0,0,0,0,0,0,3,0,0,0,0,0},
    {0,0,0,0,0,0,0,0,0,2,0,0},
    {0,0,2,2,1,1,1,0,0,0,0,0},
    {0,0,28,54,34,34,34,34,54,28,0,0},
    {0,0,12,10,8,8,8,8,8,8,0,0},
    {0,0,12,18,16,16,8,4,2,31,0,0},
    {0,0,14,17,16,12,16,17,17,14,0,0},
    {0,0,16,24,20,20,18,63,16,16,0,0},
    {0,0,30,1,1,13,19,16,17,14,0,0},
    {0,0,28,36,34,30,34,34,34,28,0,0},
    {0,0,31,16,8,8,4,4,2,2,0,0},
    {0,0,28,34,34,28,34,34,34,28,0,0},
    {0,0,28,34,34,34,60,34,18,28,0,0},
    {0,0,0,0,2,0,0,0,0,2,0,0},
    {0,0,0,0,2,0,0,0,0,2,1,0},
    {0,0,0,0,0,24,6,2,12,16,0,0},
    {0,0,0,0,0,30,0,30,0,0,0,0},
    {0,0,0,0,0,6,24,16,12,2,0,0},
    {0,0,12,18,18,16,8,8,0,8,0,0},
    {0,0,112,140,116,74,74,42,218,4,120,0},
    {0,0,8,12,20,18,30,34,34,33,0,0},
    {0,0,30,34,34,18,62,34,34,30,0,0},
    {0,0,56,68,66,2,2,66,68,60,0,0},
    {0,0,30,34,66,66,66,66,34,30,0,0},
    {0,0,62,2,2,2,30,2,2,62,0,0},
    {0,0,62,2,2,2,30,2,2,2,0,0},
    {0,0,56,100,66,2,114,66,100,92,0,0},
    {0,0,66,66,66,66,126,66,66,66,0,0},
    {0,0,2,2,2,2,2,2,2,2,0,0},
    {0,0,16,16,16,16,16,18,18,12,0,0},
    {0,0,34,18,10,10,14,10,18,34,0,0},
    {0,0,2,2,2,2,2,2,2,62,0,0},
    {0,0,198,198,198,170,170,170,154,146,0,0},
    {0,0,38,38,38,42,42,42,50,50,0,0},
    {0,0,56,68,130,130,130,130,68,56,0,0},
    {0,0,30,34,34,34,30,2,2,2,0,0},
    {0,0,56,68,130,130,130,130,68,248,0,0},
    {0,0,30,34,34,34,30,50,34,34,0,0},
    {0,0,28,34,2,4,56,32,34,28,0,0},
    {0,0,62,8,8,8,8,8,8,8,0,0},
    {0,0,34,34,34,34,34,34,34,28,0,0},
    {0,0,33,34,34,18,20,20,12,8,0,0},
    {0,0,49,50,50,42,170,202,204,196,0,0},
    {0,0,34,18,20,12,12,20,18,34,0,0},
    {0,0,34,34,20,20,8,8,8,8,0,0},
    {0,0,62,32,16,8,8,4,2,62,0,0},
    {0,6,2,2,2,2,2,2,2,2,6,0},
    {0,0,0,0,0,1,1,1,1,2,2,0},
    {0,1,1,1,1,1,1,1,1,1,1,0},
    {0,0,0,0,12,10,10,18,0,0,0,0},
    {0,0,0,0,0,0,0,0,0,0,31,0},
    {0,0,0,2,0,0,0,0,0,0,0,0},
    {0,0,0,0,28,18,24,22,18,30,0,0},
    {0,0,2,2,30,34,34,34,34,30,0,0},
    {0,0,0,0,28,34,2,2,34,28,0,0},
    {0,0,32,32,60,34,34,34,34,60,0,0},
    {0,0,0,0,28,34,62,2,34,28,0,0},
    {0,4,2,2,7,2,2,2,2,2,0,0},
    {0,0,0,0,60,34,34,34,34,60,34,28},
    {0,0,2,2,30,38,34,34,34,34,0,0},
    {0,0,2,0,2,2,2,2,2,2,0,0},
    {0,0,2,0,2,2,2,2,2,2,2,3},
    {0,0,2,2,18,10,6,10,10,18,0,0},
    {0,0,2,2,2,2,2,2,2,6,0,0},
    {0,0,0,0,238,146,146,146,146,146,0,0},
    {0,0,0,0,30,38,34,34,34,34,0,0},
    {0,0,0,0,28,34,34,34,34,28,0,0},
    {0,0,0,0,30,34,34,34,34,30,2,2},
    {0,0,0,0,60,34,34,34,34,60,32,32},
    {0,0,0,0,14,2,2,2,2,2,0,0},
    {0,0,0,0,14,18,6,24,18,30,0,0},
    {0,0,2,2,7,2,2,2,2,6,0,0},
    {0,0,0,0,34,34,34,34,50,60,0,0},
    {0,0,0,0,17,17,10,10,10,4,0,0},
    {0,0,0,0,153,89,90,86,102,36,0,0},
    {0,0,0,0,4,5,2,3,5,4,0,0},
    {0,0,0,0,17,17,10,10,10,4,4,2},
    {0,0,0,0,30,16,8,4,2,30,0,0},
    {0,6,2,2,2,2,2,2,2,2,6,0},
    {0,2,2,2,2,2,2,2,2,2,2,2},
    {0,3,2,2,2,2,2,2,2,2,3,0},
    {0,0,0,0,0,0,22,26,0,0,0,0},
};
class BootStatus {
    SceUID uid_=-1;
    uint64_t last_update_=0;
    uint32_t* pixels_=nullptr;
    void text(unsigned x,unsigned y,const char* s,uint32_t color,unsigned scale=3){
        for(;*s && x+8*scale<=960;++s,x+=8*scale){
            const auto ch=static_cast<unsigned char>(*s);
            if(ch<32||ch>126)continue;
            for(unsigned row=0;row<12;++row)
                for(unsigned col=0;col<8;++col)
                    if(glyphs[ch-32][row]&(1u<<col))
                        for(unsigned dy=0;dy<scale;++dy)for(unsigned dx=0;dx<scale;++dx)
                            if(y+row*scale+dy<544)pixels_[(y+row*scale+dy)*960+x+col*scale+dx]=color;
        }
    }
public:
    void progress(const char* file,uint32_t count,uint64_t bytes,uint64_t elapsed){
        if(!pixels_||elapsed<last_update_+250000)return;
        last_update_=elapsed;
        for(unsigned i=960*156;i<960*314;++i)pixels_[i]=0xff17120e;
        char line[80];
        std::snprintf(line,sizeof line,"%u leituras   %u MiB   %us",count,
                      unsigned(bytes>>20),unsigned(elapsed/1000000));
        text(48,174,line,0xffeeeeee,3);
        text(48,234,file,0xffabcfe1,2);
    }
    bool show(FILE* log,const char* reason,uint32_t address,bool blocked){
        if(!pixels_){
            uid_=sceKernelAllocMemBlock("tcnyc_boot_status",SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,2*1024*1024,nullptr);
            void* p=nullptr;
            if(uid_<0||sceKernelGetMemBlockBase(uid_,&p)<0||!p){
                if(uid_>=0)sceKernelFreeMemBlock(uid_);
                uid_=-1;return false;
            }
            pixels_=static_cast<uint32_t*>(p);
        }
        for(unsigned i=0;i<960*544;++i)pixels_[i]=0xff17120e;
        text(48,40,"TRUE CRIME NYC  |  B32",0xfff2f2f2,4);
        text(48,110,blocked?"FALHA AO CARREGAR":"CARREGANDO DADOS DO JOGO",0xff70bdf0);
        text(48,180,reason,0xffeeeeee,2);
        char address_line[64];std::snprintf(address_line,sizeof address_line,"GUEST ADDRESS: %08X",address);
        if(blocked)text(48,225,address_line,0xffeeeeee);
        text(48,320,"ux0:data/TrueCrimeNYC/boot-b32.log",0xffeeeeee,2);
        if(blocked)text(48,400,"X PARA SAIR / 30 SEGUNDOS",0xffeeeeee,2);
        SceDisplayFrameBuf fb{};fb.size=sizeof(fb);fb.base=pixels_;fb.pitch=960;
        fb.pixelformat=SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;fb.width=960;fb.height=544;
        const int rc=sceDisplaySetFrameBuf(&fb,SCE_DISPLAY_SETBUF_NEXTFRAME);
        std::fprintf(log,"[build=B32] status_screen rc=%d blocked=%u engine_frame=0\n",rc,unsigned(blocked));
        std::fflush(log);return rc>=0;
    }
    void hold(){
        bool released=false;
        for(unsigned i=0;i<300;++i){
            SceCtrlData pad{};
            if(sceCtrlPeekBufferPositive(0,&pad,1)>0){
                if(!(pad.buttons&SCE_CTRL_CROSS))released=true;
                else if(released)break;
            }
            sceKernelDelayThread(100000);
        }
        // Keep scanout memory live until process exit.
    }
};
}
#endif
