// SPDX-License-Identifier: MIT
#pragma once
#include "cpu/vita_guest_memory.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace tcnyc::vita {
// Low-resolution fallback for the NTSC packed world meshes. The static
// world pass supplies a row-major object-to-clip matrix in c188..c191.
// Other declarations, skinning, secondary passes and shaders are separate.
class BootScene {
    static constexpr int width=320,height=240;
    struct V {float x,y,q,u,v;};
    std::array<V,2> prev_{};
    unsigned run_=0;
    uint32_t vertex_=0,format_=0,constant_=0;
    std::array<float,16> matrix_{};
    std::vector<float> depth_;
    std::vector<uint32_t> color_;
    V project(const uint8_t* p)const{
        int16_t xyz[3],uv[2];
        std::memcpy(xyz,p,6);std::memcpy(uv,p+10,4);
        const float x=xyz[0]/32767.f,y=xyz[1]/32767.f,z=xyz[2]/32767.f;
        auto dot=[&](int i){return x*matrix_[i]+y*matrix_[i+1]+z*matrix_[i+2]+matrix_[i+3];};
        float w=dot(12);
        if(!(w>0.005f&&w<1e5f))return {};
        const float q=1/w;
        return {(1+dot(0)*q)*(width/2),(1-dot(4)*q)*(height/2),q,
                uv[0]*(q/32767.f),uv[1]*(q/32767.f)};
    }
    template<class Texture>
    void triangle(const V& a,const V& b,const V& c,const Texture& tex){
        if(!a.q||!b.q||!c.q)return;
        const float dx1=b.x-a.x,dy1=b.y-a.y,dx2=c.x-a.x,dy2=c.y-a.y;
        const float area=dx1*dy2-dy1*dx2;
        if(!(std::abs(area)>.1f&&std::abs(area)<1e10f))return;
        const auto x0=std::min({a.x,b.x,c.x}),x1=std::max({a.x,b.x,c.x});
        const auto y0=std::min({a.y,b.y,c.y}),y1=std::max({a.y,b.y,c.y});
        if(x0>=width||x1<0||y0>=height||y1<0)return;
        ++triangles;
        const int left=int(std::max(0.f,x0)),right=int(std::min(float(width-1),x1));
        const int top=int(std::max(0.f,y0)),bottom=int(std::min(float(height-1),y1));
        const float du=dy2/area,dv=-dy1/area;
        for(int y=top;y<=bottom;++y){
            const auto k=y*width;
            const float xoff=left+.5f-a.x,yoff=y+.5f-a.y;
            float u=(xoff*dy2-yoff*dx2)/area,v=(yoff*dx1-xoff*dy1)/area;
            for(int x=left;x<=right;++x,u+=du,v+=dv){
                if(u<0||v<0||u+v>1)continue;
                const float w=1-u-v;
                const float q=a.q*w+b.q*u+c.q*v;
                if(!(q>depth_[k+x]))continue;
                float s=(a.u*w+b.u*u+c.u*v)/q,t=(a.v*w+b.v*u+c.v*v)/q;
                if(!std::isfinite(s)||!std::isfinite(t))continue;
                const auto col=tex.sample(s-std::floor(s),t-std::floor(t));
                if((col>>24)<96)continue;
                color_[k+x]=col|0xff000000u;
                depth_[k+x]=q;
            }
        }
    }
public:
    unsigned triangles=0;
    void begin(){
        color_.assign(width*height,0xff000000u);
        depth_.assign(width*height,0);
        triangles=run_=0;
    }
    void reset_strip(){run_=0;}
    void state(uint32_t m,uint32_t value){
        if(m==0x1720)vertex_=value;
        if(m==0x1760)format_=value;
        if(m==0x1ea4)constant_=(value&255)*4;
    }
    void constants(const uint32_t* data,uint32_t count){
        for(unsigned i=0;i<count;++i,++constant_){
            if(constant_>=188*4&&constant_<192*4)
                std::memcpy(&matrix_[constant_-188*4],data+i,4);
        }
    }
    template<class Texture>
    void arrays(vita_guest::PageTable& pages,uint32_t value,const Texture& tex){
        if((format_&0xffff)!=0x0e31||!tex.src||!tex.blocks)return;
        const unsigned start=value&0xffffff,n=1+(value>>24);
        const auto address=uint64_t(vertex_)+14*start;
        if(address+14*n>192u<<20)return;
        auto* p=pages.span(0x80000000u+uint32_t(address),14*n);
        if(!p){run_=0;return;}
        for(unsigned i=0;i<n;++i){
            const auto v=project(p+i*14);
            if(run_>=2)triangle(prev_[0],prev_[1],v,tex);
            prev_[0]=prev_[1];prev_[1]=v;++run_;
        }
    }
    void resolve(uint32_t* dst,unsigned w,unsigned h)const{
        for(unsigned y=0;y<h;++y){
            const auto* src=color_.data()+(y*height/h)*width;
            for(unsigned x=0;x<w;++x)*dst++=src[x*width/w];
        }
    }
};
} // namespace tcnyc::vita
