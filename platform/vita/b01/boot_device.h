// SPDX-License-Identifier: MIT
#pragma once
#include "cpu/x86_ops.h"
#include <array>
#include <algorithm>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#ifdef __vita__
#include <psp2/ctrl.h>
#include <psp2/touch.h>
#include <psp2/display.h>
#include <psp2/kernel/sysmem.h>
#endif

namespace tcnyc::vita {
// NTSC addresses from config/game.toml, fields from sdk/xdk/5849/layout.toml.
// Keep the four guest surface objects intact: the title owns their memory.
struct BootDevice {
    static constexpr uint32_t device=0x2c8f50, scratch_bytes=2u<<20;
    std::array<uint32_t,3> color{};
    std::array<std::array<uint32_t,6>,8> tiles{};
    uint32_t depth=0,scratch=0,width=0,height=0;
    bool wide=false;
    uint32_t create(uint8_t* base,uint32_t pp,uint32_t result,FILE* log){
        if(!pp||!scratch)return 0x8876086cu;
        x86_guest_span(base,pp,0x44);
        width=X86_MEM32(pp);height=X86_MEM32(pp+4);
        if(!width)width=640;
        if(!height)height=480;
        if(width>960||height>544)return 0x8876086cu;
        for(unsigned i=0;i<3;++i){
            color[i]=X86_MEM32(pp+0x34+4*i);
            if(color[i])x86_guest_span(base,color[i],20);
        }
        depth=X86_MEM32(pp+0x40);
        if(depth)x86_guest_span(base,depth,20);
        if(!color[0]||!color[1])return 0x8876086cu;
        std::memset(x86_guest_span(base,device,0x24a0),0,0x24a0);
        X86_MEM32(0x2cb3f8)=device;
        X86_MEM32(device)=scratch;
        X86_MEM32(device+4)=scratch+scratch_bytes-4096;
        X86_MEM32(device+0x794)=0x2cc2b0;
        X86_MEMF32(device+0x948)=16777215.0f;
        for(auto off:{0x95c,0x960,0x96c,0x970,0xef4})X86_MEMF32(device+off)=1.0f;
        X86_MEM32(device+0xee8)=width;
        X86_MEM32(device+0xeec)=height;
        for(auto off:{0x1a04,0x1a14,0x1a18})X86_MEM32(device+off)=color[1];
        X86_MEM32(device+0x1a08)=X86_MEM32(device+0x1a20)=depth;
        X86_MEM32(device+0x1ddc)=wide?0x410000:0x400000;
        X86_MEM32(device+0x1dbc)=0x40000;
        X86_MEM32(device+0x1dc0)=1;
        auto* ramp=x86_guest_span(base,device+0x1e04,768);
        for(unsigned i=0;i<768;++i)ramp[i]=uint8_t(i);
        if(result)X86_MEM32(result)=device;
        std::fprintf(log,"[build=B40] hle_create_device buffers=%08x,%08x,%08x depth=%08x scratch=%08x size=%ux%u renderer=partial\n",
                     color[0],color[1],color[2],depth,scratch,width,height);
        std::fflush(log);
        return 0;
    }
    uint32_t set_tile(uint8_t* base,uint32_t index,uint32_t desc){
        if(index>=tiles.size())return 0x8876086cu;
        auto& tile=tiles[index];
        if(desc)std::memcpy(tile.data(),x86_guest_span(base,desc,sizeof tile),sizeof tile);
        else tile.fill(0);
        return 0;
    }
};

class BootPad {
    static constexpr uint32_t type=0x2cc628,handle=0x80000a00;
    bool opened=false;
    uint32_t packet=0;
    std::array<uint8_t,18> last{};
#ifdef __vita__
    bool rear_=false;
#endif
    int left_=0,top_=108,width_=1920,height_=864;
public:
    static int16_t axis(int v){
        // Both 127 and 128 are neutral, including after Y inversion.
        constexpr int dead=10;
        const int d=v>=128?v-128:127-v;
        if(d<=dead)return 0;
        return int16_t((d-dead)*(v>=128?32767:-32768)/(127-dead));
    }
    void rear_contact(std::array<uint8_t,18>& s,int x,int y)const{
        x-=left_;y-=top_;
        if(x<0||x>=width_||y<0||y>=height_)return;
        // Neutral seams prevent a resting finger pressing neighboring buttons.
        if(std::abs(2*x-width_)<width_/12||std::abs(2*y-height_)<height_/12)return;
        const bool right=x>=width_/2;
        if(y<height_/2)s[right?6:7]=255; // Xbox Black / White
        else s[0]|=right?0x80:0x40; // right / left thumb click
    }
    void init(uint8_t* base){
#ifdef __vita__
        sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);
        rear_=sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK,SCE_TOUCH_SAMPLING_STATE_START)>=0;
        SceTouchPanelInfo info{};
        if(rear_&&sceTouchGetPanelInfo(SCE_TOUCH_PORT_BACK,&info)>=0&&
           info.maxAaX>info.minAaX&&info.maxAaY>info.minAaY){
            left_=info.minAaX;top_=info.minAaY;
            width_=info.maxAaX-left_+1;height_=info.maxAaY-top_+1;
        }
#endif
        X86_MEM32(type)=1;X86_MEM32(type+4)=1;X86_MEM32(type+8)=0;
    }
    uint32_t open(uint32_t dev,uint32_t port){
        if(dev!=type||port)return 0;
        opened=true;packet=0;last={};return handle;
    }
    void close(uint32_t h){if(h==handle)opened=false;}
    bool valid(uint32_t h)const{return h==handle&&opened;}
    uint32_t poll(uint8_t* base,uint32_t h,uint32_t dst){
        if(!valid(h))return 6;
        std::array<uint8_t,18> sample{};
#ifdef __vita__
        SceCtrlData pad{};
        if(sceCtrlPeekBufferPositive(0,&pad,1)<=0)return 1167;
        const uint32_t b=pad.buttons;
        const uint32_t digital[]={SCE_CTRL_UP,SCE_CTRL_DOWN,SCE_CTRL_LEFT,SCE_CTRL_RIGHT,SCE_CTRL_START,SCE_CTRL_SELECT};
        for(unsigned i=0;i<6;++i)if(b&digital[i])sample[0]|=uint8_t(1u<<i);
        const uint32_t analog[]={SCE_CTRL_CROSS,SCE_CTRL_CIRCLE,SCE_CTRL_SQUARE,SCE_CTRL_TRIANGLE,0,0,SCE_CTRL_LTRIGGER,SCE_CTRL_RTRIGGER};
        for(unsigned i=0;i<8;++i)sample[2+i]=(b&analog[i])?255:0;
        if(rear_){
            SceTouchData data{};
            if(sceTouchPeek(SCE_TOUCH_PORT_BACK,&data,1)>0)
                for(unsigned i=0;i<data.reportNum&&i<SCE_TOUCH_MAX_REPORT;++i)
                    rear_contact(sample,data.report[i].x,data.report[i].y);
        }
        const int16_t sticks[]={axis(pad.lx),axis(255-pad.ly),axis(pad.rx),axis(255-pad.ry)};
        std::memcpy(sample.data()+10,sticks,sizeof sticks);
#endif
        if(!packet||last!=sample){last=sample;++packet;}
        auto* p=x86_guest_span(base,dst,22);
        std::memcpy(p,&packet,4);std::memcpy(p+4,sample.data(),sample.size());
        return 0;
    }
};
} // namespace tcnyc::vita
