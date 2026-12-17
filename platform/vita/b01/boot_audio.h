// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include "boot_exact_math.h"
#ifdef __vita__
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>
#endif

namespace tcnyc::vita {
// NTSC Globals is a version 3 XACT wave bank with mono Xbox IMA blocks.
// Keep the compressed bank immutable. Only the output thread owns voices.
class BootAudio {
    static constexpr unsigned limit=512,rate=48000;
#ifdef __vita__
    static constexpr unsigned frames=512;
#endif
    struct Clip {uint32_t key=0,offset=0,bytes=0,hz=0;};
    std::array<Clip,limit> clips_{};
    std::unique_ptr<uint8_t[]> bank_;
    unsigned count_=0;
    struct Voice {
        const Clip* clip=nullptr;
        unsigned block=0;
        AudioPhase phase{};
        int16_t pcm[65]{};
    };
    std::array<Voice,6> voices_{};
    unsigned replace_=0;
    std::array<unsigned,32> queue_{};
    std::atomic<unsigned> head_{0},tail_{0},played_{0};
    unsigned rejected_=0;
    static uint32_t word(const uint8_t* p){
        uint32_t v;std::memcpy(&v,p,4);return v;
    }
    // Same 64-of-65 sample convention as sdk/runtime/xdk/dsound.cpp.
    static void decode(const uint8_t* b,int16_t* out){
        static constexpr int delta[]={-1,-1,-1,-1,2,4,6,8};
        static constexpr int step[]={
            7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,
            55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,
            279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,
            1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,
            3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,
            11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
        int x=int16_t(word(b)&65535),index=std::min(88,int(b[2]));
        out[0]=int16_t(x);
        for(unsigned i=0;i<64;++i){
            const unsigned v=(b[4+i/2]>>(4*(i&1)))&15;
            int s=step[index],d=(s>>3)+(v&1?s>>2:0)+(v&2?s>>1:0)+(v&4?s:0);
            x=std::clamp(x+(v&8?-d:d),-32768,32767);
            index=std::clamp(index+delta[v&7],0,88);
            out[i+1]=int16_t(x);
        }
    }
    void begin(unsigned id){
        Voice* v=nullptr;
        for(auto& candidate:voices_)if(!candidate.clip){v=&candidate;break;}
        if(!v)v=&voices_[replace_++%voices_.size()];
        v->clip=&clips_[id];v->block=0;v->phase={};
        decode(bank_.get()+v->clip->offset,v->pcm);
        ++played_;
    }
#ifdef __vita__
    SceUID thread_=-1;
    int port_=-1;
    std::atomic<bool> quit_{false};
    std::atomic<int> output_error_{0};
    std::atomic<unsigned> buffers_{0},mix_us_{0},mix_calls_{0};
    static int output(SceSize n,void* arg){
        BootAudio* self=nullptr;
        if(n!=sizeof self)return -1;
        std::memcpy(&self,arg,sizeof self);
        alignas(64) int16_t stereo[2][frames*2]{};
        unsigned slot=0;
        bool active=false;
        while(!self->quit_.load()){
            auto* dst=stereo[slot];
            const auto begin=std::chrono::steady_clock::now();
            const bool mixed=self->mix(dst,frames);
            self->mix_us_.fetch_add(unsigned(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-begin).count()),std::memory_order_relaxed);
            ++self->mix_calls_;
            if(!mixed){
                if(active)sceAudioOutOutput(self->port_,nullptr);
                active=false;sceKernelDelayThread(5000);continue;
            }
            const int rc=sceAudioOutOutput(self->port_,dst);
            if(rc<0){self->output_error_.store(rc);break;}
            ++self->buffers_;slot^=1;active=true;
        }
        if(active)sceAudioOutOutput(self->port_,nullptr);
        return 0;
    }
#endif
public:
    bool load(FILE* sdb,FILE* xwb){
        if(!sdb||!xwb||count_)return false;
        uint8_t h[80];
        if(std::fread(h,1,80,xwb)!=80||word(h)!=0x444e4257||word(h+4)!=3||
           word(h+8)!=40||word(h+12)!=40||word(h+16)!=80||word(h+64)!=24)return false;
        const auto n=word(h+44),start=word(h+32),size=word(h+36);
        if(!n||n>limit||word(h+20)!=n*24||start<80+n*24||start>65536||!size||size>(3u<<20))return false;
        for(unsigned i=0;i<n;++i){
            uint8_t desc[24];
            if(std::fread(desc,1,24,xwb)!=24)return false;
            const auto fmt=word(desc+4),hz=fmt>>5,off=word(desc+8),bytes=word(desc+12);
            if((fmt&31)!=5||hz<4000||hz>rate||!bytes||bytes%36||off>size||bytes>size-off)return false;
            clips_[i]={0,off,bytes,hz};
        }
        uint8_t row[12];
        if(std::fread(row,1,4,sdb)!=4||word(row)!=n)return false;
        for(unsigned i=0;i<n;++i){
            if(std::fread(row,1,12,sdb)!=12)return false;
            const auto id=word(row),key=word(row+4),length=word(row+8);
            if(id>=n||!key||clips_[id].key||!length||length>512)return false;
            uint8_t name[512];
            if(std::fread(name,1,length,sdb)!=length||!std::memchr(name,0,length))return false;
            clips_[id].key=key;
        }
        auto data=std::unique_ptr<uint8_t[]>(new(std::nothrow) uint8_t[size]);
        if(!data||std::fseek(xwb,long(start),SEEK_SET)||std::fread(data.get(),1,size,xwb)!=size)return false;
        bank_=std::move(data);count_=n;return true;
    }
    unsigned count()const{return count_;}
    bool play(unsigned id){
        if(id>=count_)return false;
        const auto h=head_.load(std::memory_order_relaxed);
        if(h-tail_.load(std::memory_order_acquire)>=queue_.size()){++rejected_;return false;}
        queue_[h%queue_.size()]=id;
        head_.store(h+1,std::memory_order_release);return true;
    }
    bool event(uint32_t key){
        for(unsigned i=0;i<count_;++i)if(clips_[i].key==key)return play(i);
        return false;
    }
    bool mix(int16_t* dst,unsigned length){
        auto tail=tail_.load(std::memory_order_relaxed);
        const auto end=head_.load(std::memory_order_acquire);
        while(tail!=end){begin(queue_[tail%queue_.size()]);++tail;}
        tail_.store(tail,std::memory_order_release);
        bool active=false;
        for(auto& v:voices_)if(v.clip)active=true;
        if(!active)return false;
        for(unsigned i=0;i<length;++i){
            int sum=0;
            for(auto& v:voices_)if(v.clip){
                const auto index=v.phase.index,frac=v.phase.frac;
                const int a=v.pcm[index],b=v.pcm[index+1];
                sum+=interpolate_pcm(a,b,frac);
                if(v.phase.advance(v.clip->hz)){
                    v.block+=36;
                    if(v.block>=v.clip->bytes)v.clip=nullptr;
                    else decode(bank_.get()+v.clip->offset+v.block,v.pcm);
                }
            }
            dst[2*i]=dst[2*i+1]=int16_t(std::clamp(sum/2,-32768,32767));
        }
        return true;
    }
#ifdef __vita__
    void start(FILE* log){
        FILE* db=std::fopen("ux0:data/TrueCrimeNYC/Data/Sounds/Globals.sdb","rb");
        FILE* wb=std::fopen("ux0:data/TrueCrimeNYC/Data/Sounds/Globals.xwb","rb");
        const bool ok=load(db,wb);
        if(db)std::fclose(db);
        if(wb)std::fclose(wb);
        int create_rc=-1,start_rc=-1;
        const unsigned loaded=count_;
        if(ok){
            port_=sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_MAIN,frames,rate,SCE_AUDIO_OUT_MODE_STEREO);
            if(port_>=0){
                // Match the user priority accepted for the texture workers.
                create_rc=thread_=sceKernelCreateThread("tcnyc_audio",output,0x10000100,64*1024,0,0,nullptr);
                BootAudio* self=this;
                if(thread_>=0)start_rc=sceKernelStartThread(thread_,sizeof self,&self);
                if(thread_>=0&&start_rc<0){
                    sceKernelDeleteThread(thread_);thread_=-1;
                }
                if(thread_<0){sceAudioOutReleasePort(port_);port_=-1;}
            }
        }
        if(thread_<0){count_=0;bank_.reset();}
        std::fprintf(log,"[build=B40] audio_bank=%u audio_port=%d audio_thread=%d audio_loaded=%u audio_create=%08x audio_start=%08x\n",
                     count_,port_,thread_,loaded,unsigned(create_rc),unsigned(start_rc));
    }
    unsigned mix_us()const{return mix_us_.load();}
    unsigned mix_calls()const{return mix_calls_.load();}
    void report(FILE* log)const{
        std::fprintf(log,"[build=B40] audio_events=%u audio_played=%u audio_buffers=%u audio_dropped=%u audio_error=%08x\n",
           head_.load(),played_.load(),buffers_.load(),rejected_,unsigned(output_error_.load()));
    }
    void stop(){
        if(thread_<0)return;
        quit_.store(true);sceKernelWaitThreadEnd(thread_,nullptr,nullptr);
        sceKernelDeleteThread(thread_);sceAudioOutReleasePort(port_);thread_=port_=-1;
    }
#endif
};
}
