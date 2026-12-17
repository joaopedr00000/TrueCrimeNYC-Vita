// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <cstring>
#include <cmath>
#include <algorithm>

namespace tcnyc::vita {
// Join two independent triangle strips. Repeated end points generate
// zero-area triangles. An extra duplicate restores winding after odd lengths.
struct StripJoin {
    static unsigned padding(unsigned count){return 2+(count&1);}
    template<class Vertex>
    static void connect(Vertex* gap,unsigned count,const Vertex& last,const Vertex& first){
        gap[0]=last;
        if(count&1)gap[1]=last;
        gap[padding(count)-1]=first;
    }
};

struct VitaViewport {
    float sx,sy,dx;
    // Preserve the aspect ratio of glyphs and sprites. Expand screen masks,
    // edge-to-edge bands and the two halves of split fullscreen passes.
    static VitaViewport overlay(float x0,float y0,float x1,float y1,unsigned w,unsigned h){
        const float sy=544.f/h;
        float l=std::min(x0,x1),r=std::max(x0,x1);
        const bool full=l<=1&&r>=w-1.f;
        const bool split=std::min(y0,y1)<=1&&std::max(y0,y1)>=h-1.f&&
            ((l<=1&&std::abs(r-w*.5f)<=1)||(r>=w-1.f&&std::abs(l-w*.5f)<=1));
        if(full||split)return {960.f/w,sy,0};
        return {sy,sy,(960.f-sy*w)*.5f};
    }
    static float projection(float guest_x){
        // The game already multiplies horizontal FOV scale by 0.75 in wide mode.
        return (guest_x==.75f?16.f/9.f:4.f/3.f)*(544.f/960.f);
    }
};

// NTSC front-end dome. Packed colors here are RGB, unlike the ARGB UI.
struct SkyStrip {
    struct Vertex {float x,y,z;uint32_t color;};
    Vertex vertices[544];
    unsigned count=0;
    float z=0;
    void add(float x,float y,float w,uint32_t rgb){
        const float length=x*x+y*y+z*z;
        if(count>=544||!(length>.999f&&length<1.001f)||w!=1.f||(rgb>>24)){
            count=545;return;
        }
        vertices[count++]={x,y,z,0xff000000u|((rgb&255)<<16)|(rgb&0xff00)|(rgb>>16)};
    }
    bool valid(const float* m)const{
        return count==544&&std::abs(m[15])<.01f&&m[11]>0.f;
    }
};

// Accept a different submission order only if the four corners form an
// exact rectangle. Preserve each vertex's UV; never reinterpret 3D quads.
template<class Vertices> bool normalize_rect(Vertices& v){
    const float l=std::min({v[0].x,v[1].x,v[2].x,v[3].x}),r=std::max({v[0].x,v[1].x,v[2].x,v[3].x});
    const float t=std::min({v[0].y,v[1].y,v[2].y,v[3].y}),b=std::max({v[0].y,v[1].y,v[2].y,v[3].y});
    if(!(r>l&&b>t))return false;
    Vertices ordered=v;
    unsigned seen=0;
    for(const auto& p:v){
        if((p.x!=l&&p.x!=r)||(p.y!=t&&p.y!=b))return false;
        const unsigned i=p.x==l?(p.y==t?0:1):(p.y==b?2:3);
        if(seen&(1u<<i))return false;
        seen|=1u<<i;ordered[i]=p;
    }
    if(seen!=15)return false;
    v=ordered;return true;
}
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
    // XYZRHW screen-space quads, with optional UV and packed diffuse.
    unsigned screen_stride(bool textured)const{
        for(unsigned i=0;i<16;++i){
            const unsigned expected=i==0?0x42:i==2&&textured?0x22:i==3?0x40:2;
            if(format[i]!=expected)return 0;
        }
        return textured?7:5;
    }
    bool screen_quad(const uint32_t* p,unsigned stride,unsigned w,unsigned h)const{
        if(stride!=5&&stride!=7)return false;
        for(unsigned i=0;i<4;++i){
            const auto* q=p+i*stride;
            for(unsigned j=0;j<stride-1;++j)if(!std::isfinite(real(q[j])))return false;
            if(real(q[0]) < -float(w)||real(q[0])>2.f*w||real(q[1]) < -float(h)||real(q[1])>2.f*h||
               real(q[2])<0.f||real(q[2])>1.f||real(q[3])!=1.f||q[stride-1]!=p[stride-1])return false;
            if(stride==7&&(std::abs(real(q[4]))>16384.f||std::abs(real(q[5]))>16384.f))return false;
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
