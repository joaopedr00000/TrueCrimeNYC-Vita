// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include "cpu/x86_ops.h"

namespace tcnyc::vita {
// Guest-visible identities live in the already reserved 1 MiB kernel arena.
// A handle and a pointer reference have independent lifetimes. File descriptors
// may be recycled as soon as NtClose runs, never reuse a referenced body.
class BootObjects {
public:
    static constexpr uint32_t event_type=0x80000400,file_type=0x80000420,thread_type=0x80000440;
    static constexpr uint32_t invalid=0xc0000008u,mismatch=0xc0000024u,full=0xc0000017u;
    struct Record {uint32_t handle=0,body=0,type=0,refs=0;};
private:
    std::array<Record,192> records_{};
public:
    Record* find(uint32_t key,bool pointer=false){
        if(!key)return nullptr;
        for(auto& r:records_)if((pointer?r.body:r.handle)==key)return &r;
        return nullptr;
    }
    uint32_t add(uint8_t* base,uint32_t h,uint32_t type,uint32_t body=0,bool automatic=false,bool set=false){
        for(uint32_t i=0;i<records_.size();++i){
            auto& r=records_[i];if(r.body)continue;
            if(!body){
                body=0x80001000u+128*i;
                std::memset(x86_guest_span(base,body,128),0,128);
                X86_MEM32(body)=0x40000u+unsigned(automatic);
                X86_MEM32(body+4)=set;
                X86_MEM32(body+8)=X86_MEM32(body+12)=body+8;
            }
            if(!h)h=0x6000+4*i;
            r={h,body,type,0};
            return h;
        }
        return 0;
    }
    void close(uint32_t h){
        if(auto* r=find(h)){
            r->handle=0;
            if(!r->refs&&r->type!=thread_type)*r={};
        }
    }
    uint32_t reference(uint32_t h,uint32_t requested,uint32_t current,uint32_t& body){
        auto* r=h==0xfffffffeu?find(current,true):find(h);
        if(!r)return invalid;
        if(requested&&requested!=r->type)return mismatch;
        if(r->refs==UINT32_MAX)return full;
        ++r->refs;body=r->body;return 0;
    }
    bool drop(uint32_t body){
        auto* r=find(body,true);
        if(!r||!r->refs)return false;
        if(!--r->refs&&!r->handle&&r->type!=thread_type)*r={};
        return true;
    }
};

// A synchronous backing read schedules the guest's notification for an
// alertable point on the requesting thread. Never run it inside NtReadFile.
class BootApcs {
    struct Request {uint32_t routine,context,iosb;};
    std::array<Request,64> requests_{};
    unsigned first_=0,count_=0;
    bool delivering_=false;
public:
    bool full()const{return count_==requests_.size();}
    bool queue(uint32_t fn,uint32_t context,uint32_t iosb){
        if(!fn||full())return false;
        requests_[(first_+count_)%requests_.size()]={fn,context,iosb};
        ++count_;return true;
    }
    static void invoke(const X86Context& interrupted,uint8_t* base,uint32_t fn,uint32_t a,uint32_t b,uint32_t c){
        auto ctx=interrupted;
        X86_PUSH32(c);X86_PUSH32(b);X86_PUSH32(a);X86_PUSH32(0);
        x86_icall(ctx,base,fn);
    }
    unsigned drain(X86Context& ctx,uint8_t* base){
        if(delivering_)return 0;
        delivering_=true;
        struct Guard{bool& flag;~Guard(){flag=false;}} guard{delivering_};
        const unsigned n=count_; // new requests wait for the next safe point
        for(unsigned i=0;i<n;++i){
            const auto r=requests_[first_];
            first_=(first_+1)%requests_.size();--count_;
            invoke(ctx,base,r.routine,r.context,r.iosb,0);
        }
        return n;
    }
};
} // namespace tcnyc::vita
