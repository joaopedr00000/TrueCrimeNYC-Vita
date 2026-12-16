// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <cstring>
#include <cmath>
#include <algorithm>

namespace tcnyc::vita {
struct InlineFx {
    uint32_t format[16]{};
    void state(unsigned m,unsigned v){format[(m-0x1760)/4]=v&255;}
    static float real(uint32_t u){float f;std::memcpy(&f,&u,4);return f;}
    bool layout(bool textured)const{
        for(unsigned i=0;i<16;++i){
            const unsigned expected=i==0?(textured?0x32:0x42):i==2&&textured?0x22:i==3?0x40:2;
            if(format[i]!=expected)return false;
        }
        return true;
    }
    bool wash(const uint32_t* p,unsigned n,unsigned w,unsigned h)const{
        if(n!=20||!layout(false))return false;
        for(int i=0;i<4;++i){
            const auto* q=p+5*i;
            if(real(q[0])!=(i>=2?float(w):0.f)-.5f||real(q[1])!=(i%2?0.f:float(h))-.5f||
               real(q[2])!=0||real(q[3])!=1||q[4]!=p[4])return false;
        }
        return true;
    }
    bool particles(const uint32_t* p,unsigned n)const{
        if(!n||n%24||n>2047||!layout(true))return false;
        for(unsigned i=0;i<n;i+=6){
            if(p[i+5]!=p[i-i%24+5])return false;
            for(unsigned j=0;j<5;++j){
                const float f=real(p[i+j]);
                if(!std::isfinite(f)||std::abs(f)>100000.f)return false;
            }
        }
        return true;
    }
    // The pinned additive program uses ONE,ONE. Fold source alpha into
    // RGB for both the texture and the modulation color. GXM tint is ABGR.
    static unsigned premultiply(unsigned argb){
        const unsigned a=argb>>24;
        auto scale=[a](unsigned c){return ((c&255)*a+127)/255;};
        return scale(argb>>16)|(scale(argb>>8)<<8)|(scale(argb)<<16);
    }
};
}
