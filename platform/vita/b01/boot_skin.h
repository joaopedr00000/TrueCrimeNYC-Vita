// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <algorithm>
#if defined(__ARM_NEON) && defined(__vita__)
#include <arm_neon.h>
#endif
namespace tcnyc::vita {
using SkinVec=float __attribute__((vector_size(16)));
struct SkinPalette {
    struct Bone {SkinVec col[4]{};};
    std::array<Bone,190> bones{};
    void update(const float* constants,unsigned first,unsigned end){
        if(first>=end)return;
        const unsigned lo=first/4>=2?first/4-2:0;
        const unsigned hi=std::min(190u,(end+3)/4);
        for(unsigned row=lo;row<hi;++row){
            const float* b=constants+4*row;
#if defined(__ARM_NEON) && defined(__vita__)
            const auto a=vtrnq_f32(vld1q_f32(b),vld1q_f32(b+4));
            const auto c=vtrnq_f32(vld1q_f32(b+8),vdupq_n_f32(0.f));
            bones[row].col[0]=vcombine_f32(vget_low_f32(a.val[0]),vget_low_f32(c.val[0]));
            bones[row].col[1]=vcombine_f32(vget_low_f32(a.val[1]),vget_low_f32(c.val[1]));
            bones[row].col[2]=vcombine_f32(vget_high_f32(a.val[0]),vget_high_f32(c.val[0]));
            bones[row].col[3]=vcombine_f32(vget_high_f32(a.val[1]),vget_high_f32(c.val[1]));
#else
            for(unsigned j=0;j<4;++j)
                bones[row].col[j]=SkinVec{b[j],b[4+j],b[8+j],0.f};
#endif
        }
    }
    SkinVec transform(unsigned row,const float* xyz)const{
        const auto& c=bones[row].col;
#if defined(__ARM_NEON) && defined(__vita__)
        return vaddq_f32(vaddq_f32(vaddq_f32(vmulq_n_f32(c[0],xyz[0]),vmulq_n_f32(c[1],xyz[1])),vmulq_n_f32(c[2],xyz[2])),c[3]);
#else
        return ((xyz[0]*c[0]+xyz[1]*c[1])+xyz[2]*c[2])+c[3];
#endif
    }
};
}
