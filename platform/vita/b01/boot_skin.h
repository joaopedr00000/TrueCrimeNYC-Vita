// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <algorithm>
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
            for(unsigned j=0;j<4;++j)
                bones[row].col[j]=SkinVec{b[j],b[4+j],b[8+j],0.f};
        }
    }
    SkinVec transform(unsigned row,const float* xyz)const{
        const auto& c=bones[row].col;
        return ((xyz[0]*c[0]+xyz[1]*c[1])+xyz[2]*c[2])+c[3];
    }
};
}
