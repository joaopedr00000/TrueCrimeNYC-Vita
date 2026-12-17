// SPDX-License-Identifier: MIT
#pragma once
#include "cpu/x86_ops.h"
#include <cstring>

namespace tcnyc::vita {
// Exact operation grouping of the NTSC matrix multiply at 0024C6E0.
// Vector operations lower to NEON on Cortex-A9; no fast-math or FMA.
using MatrixVec = float __attribute__((vector_size(16)));
inline MatrixVec matrix_load(const void* p){MatrixVec v;std::memcpy(&v,p,16);return v;}
inline void matrix_store(void* p,MatrixVec v){std::memcpy(p,&v,16);}
inline bool matrix_overlap(uint32_t a,uint32_t b){
    return uint64_t(a)<uint64_t(b)+64 && uint64_t(b)<uint64_t(a)+64;
}
inline bool fast_matrix(X86Context& ctx,uint8_t* base){
    auto* table=reinterpret_cast<vita_guest::PageTable*>(base);
    auto* args=table->span(ctx.esp+4,12);
    if(!args)return false;
    uint32_t a[3];std::memcpy(a,args,12);
    // The original reads the next RHS row before writing the current one.
    // Only disjoint matrices or exact in-place RHS are accelerated.
    if(a[0]!=a[2]&&matrix_overlap(a[0],a[2]))return false;
    auto* dst=table->span(a[0],64);auto* left=table->span(a[1],64);auto* right=table->span(a[2],64);
    if(!dst||!left||!right)return false;
    // Guest aliases may map the same physical backing at different VAs.
    const auto d=uintptr_t(dst),q=uintptr_t(right);
    if(d!=q&&(d<q?q-d:d-q)<64)return false;
    // NEON can flush tiny results and canonicalize NaNs. Keep unusual
    // operands on the original implementation; bounded normal operands
    // also keep intermediates away from overflow/subnormal products.
    auto ordinary=[](const uint8_t* p){
        for(unsigned i=0;i<16;++i){
            uint32_t bits;std::memcpy(&bits,p+4*i,4);
            const unsigned magnitude=bits&0x7fffffffu;
            if(magnitude&&(magnitude<0x2b800000u||magnitude>0x53800000u))return false;
        }
        return true;
    };
    if(!ordinary(left)||!ordinary(right))return false;
    MatrixVec l[4];for(unsigned i=0;i<4;++i)l[i]=matrix_load(left+16*i);
    MatrixVec p0{},p1{},p2{},p3{},hi{},result{};
    for(unsigned i=0;i<4;++i){
        const auto v=matrix_load(right+16*i);
        p0=v[0]*l[0];p1=v[1]*l[1];p2=v[2]*l[2];p3=v[3]*l[3];
        if(i==2)result=(p3+(p1+p0))+p2;
        else if(i==3){hi=p3+p2;result=(p1+p0)+hi;}
        else result=(p0+p1)+(p2+p3);
        matrix_store(dst+16*i,result);
    }
    // Preserve the guest-observable clobbered registers as well as memory.
    matrix_store(&ctx.xmm[0],p2);matrix_store(&ctx.xmm[1],p0);
    matrix_store(&ctx.xmm[2],hi);matrix_store(&ctx.xmm[3],result);
    for(unsigned i=0;i<4;++i)matrix_store(&ctx.xmm[4+i],l[i]);
    ctx.eax=a[0];ctx.ecx=a[1];ctx.edx=a[2];ctx.esp+=4;
    return true;
}
}
