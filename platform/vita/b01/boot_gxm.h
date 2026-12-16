// SPDX-License-Identifier: MIT
#pragma once
#ifdef TCNYC_USE_GXM
#include <vita2d.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

// libvita2d a8f15ab. Its texture vertex program takes xyz, uv and a
// column-major 4x4 transform. No runtime shader compiler is required.
extern "C" float _vita2d_ortho_matrix[16];

namespace tcnyc::vita {
class NativeScene {
    using Vertex=vita2d_texture_vertex;
    static constexpr unsigned geometry=12<<20,ui=8<<20;
    unsigned textures=0;
    uint8_t* arena_=nullptr;
    unsigned vb_=0,linear_=0,resident_=0,frame_=0;
    SceGxmContext* ctx_=nullptr;
    struct Entry {
        const uint8_t* src=nullptr;
        const uint8_t* palette=nullptr;
        unsigned fmt=0,width=0,height=0,pitch=0,frame=0;
        uint32_t tag=0;
        SceGxmTexture image{};
    };
    std::array<Entry,2048> cache_{};
    struct Batch {
        Vertex* vertices;
        unsigned n;
        float transform[16];
        SceGxmTexture image;
    };
    vita2d_texture* city_=nullptr;
    bool cached_=false,world_=false;
    bool drawing_=false,record_=false,pressure_=false;
    static unsigned spread(unsigned x){
        x=(x|(x<<8))&0x00ff00ff;
        x=(x|(x<<4))&0x0f0f0f0f;
        x=(x|(x<<2))&0x33333333;
        return (x|(x<<1))&0x55555555;
    }
    // Vita Morton order has y in the least significant bit. Xbox P8
    // interleaves x first. DXT blocks on the disc are linear rows.
    static unsigned tile(unsigned x,unsigned y,unsigned edge){
        return ((x/edge+y/edge)*edge*edge)+(spread(x&(edge-1))<<1)+spread(y&(edge-1));
    }
    template<class Texture>
    bool upload(const Texture& t,SceGxmTexture& dst){
        if(!t.src||!t.w||!t.h)return false;
        const auto bytes=t.storage();
        auto key=unsigned(reinterpret_cast<uintptr_t>(t.src)>>6);
        auto& e=cache_[(key^(key>>10)^t.fmt)&(cache_.size()-1)];
        const bool same=e.src==t.src&&e.palette==t.palette&&e.fmt==t.fmt&&
            e.width==t.w&&e.height==t.h&&e.pitch==t.pitch;
        if(same&&e.frame==frame_){dst=e.image;return true;}
        uint32_t tag=0;
        if(t.world()){
            // Revalidate streamed texture storage after guest address reuse.
            if(bytes<4)return false;
            for(unsigned k=0;k<16;++k){
                uint32_t word;std::memcpy(&word,t.src+(bytes-4)*k/15,4);
                tag=(tag^word)*16777619u;
            }
            if(t.palette){
                for(int k=0;k<256;++k){
                    uint32_t word;std::memcpy(&word,t.palette+4*k,4);
                    tag=(tag^word)*16777619u;
                }
            }
            if(same&&e.tag==tag){dst=e.image;e.frame=frame_;return true;}
            const unsigned size=t.palette?bytes*4:bytes;
            const unsigned aligned=(size+63u)&~63u;
            if(aligned<size||resident_>textures||aligned>textures-resident_){pressure_=true;return false;}
            auto* data=arena_+geometry+ui+resident_;
            SceGxmTextureFormat fmt=SCE_GXM_TEXTURE_FORMAT_A8R8G8B8;
            if(t.blocks){
                const unsigned w=(t.w+3)/4,h=(t.h+3)/4,edge=std::min(w,h);
                const unsigned step=t.fmt==12?8:16;
                fmt=t.fmt==12?SCE_GXM_TEXTURE_FORMAT_UBC1_ABGR:
                    t.fmt==14?SCE_GXM_TEXTURE_FORMAT_UBC2_ABGR:SCE_GXM_TEXTURE_FORMAT_UBC3_ABGR;
                for(unsigned y=0;y<h;++y){
                  const unsigned ypart=(y/edge)*edge*edge+spread(y&(edge-1));
                  for(unsigned x=0;x<w;++x){
                    auto* p=data+(ypart+(x/edge)*edge*edge+(spread(x&(edge-1))<<1))*step;
                    const auto* q=t.src+(y*w+x)*step;
                    if(step==8)std::memcpy(p,q,8);else std::memcpy(p,q,16);
                  }
                }
            }else{
                const auto edge=std::min(t.w,t.h);
                for(unsigned y=0;y<t.h;++y){
                    const unsigned ys=spread(y&(edge-1)),yb=(y/edge)*edge*edge;
                    for(unsigned x=0;x<t.w;++x){
                        const unsigned xs=spread(x&(edge-1)),b=yb+(x/edge)*edge*edge;
                        const unsigned src=b+(ys<<1)+xs,dst=b+(xs<<1)+ys;
                        std::memcpy(data+dst*4,t.palette+4*t.src[src],4);
                    }
                }
            }
            if(sceGxmTextureInitSwizzled(&dst,data,fmt,t.w,t.h,1)<0)return false;
            resident_+=aligned; // charge only a successfully initialized texture
            sceGxmTextureSetUAddrMode(&dst,SCE_GXM_TEXTURE_ADDR_REPEAT);
            sceGxmTextureSetVAddrMode(&dst,SCE_GXM_TEXTURE_ADDR_REPEAT);
        }else{
            // Use a regular aligned texture. Strided textures cannot set
            // independent minification filtering on GXM. Expand font alpha
            // explicitly so the A4R4G4B4 and A8 paths agree with the host.
            const unsigned stride=(t.w+7)&~7u,size=stride*t.h*4;
            const unsigned aligned=(size+63u)&~63u;
            if(aligned<size||linear_>ui||aligned>ui-linear_)return false;
            auto* data=arena_+geometry+linear_;
            for(unsigned y=0;y<t.h;++y){
                auto* row=reinterpret_cast<uint32_t*>(data)+stride*y;
                const auto* src=t.src+y*t.pitch;
                if(t.fmt==0x12)std::memcpy(row,src,t.w*4);
                else for(unsigned x=0;x<t.w;++x)row[x]=t.sample(float(x),float(y));
                std::fill(row+t.w,row+stride,row[t.w-1]);
            }
            if(sceGxmTextureInitLinear(&dst,data,SCE_GXM_TEXTURE_FORMAT_A8R8G8B8,t.w,t.h,1)<0)return false;
            linear_+=aligned;
            sceGxmTextureSetUAddrMode(&dst,SCE_GXM_TEXTURE_ADDR_CLAMP);
            sceGxmTextureSetVAddrMode(&dst,SCE_GXM_TEXTURE_ADDR_CLAMP);
        }
        sceGxmTextureSetMagFilter(&dst,SCE_GXM_TEXTURE_FILTER_LINEAR);
        sceGxmTextureSetMinFilter(&dst,SCE_GXM_TEXTURE_FILTER_LINEAR);
        e={t.src,t.palette,t.fmt,t.w,t.h,t.pitch,frame_,tag,dst};
        return true;
    }
    void depth(SceGxmDepthFunc fn,SceGxmDepthWriteMode mode){
        sceGxmSetFrontDepthFunc(ctx_,fn);sceGxmSetBackDepthFunc(ctx_,fn);
        sceGxmSetFrontDepthWriteEnable(ctx_,mode);sceGxmSetBackDepthWriteEnable(ctx_,mode);
    }
    void screen(){
        depth(SCE_GXM_DEPTH_FUNC_ALWAYS,SCE_GXM_DEPTH_WRITE_DISABLED);
        const float transform[16]={2.f/960,0,0,0,0,-2.f/544,0,0,0,0,1,0,-1,1,0,1};
        std::memcpy(_vita2d_ortho_matrix,transform,sizeof transform);
    }
    void background(){
        screen();
        if(vita2d_pool_free_space()<256){++dropped;return;}
        vita2d_draw_texture(city_,0,0);++calls;
    }
    void compose(){
        if(!record_)return;
        vita2d_end_drawing();
        vita2d_wait_rendering_done();
        vita2d_start_drawing();
        depth(SCE_GXM_DEPTH_FUNC_ALWAYS,SCE_GXM_DEPTH_WRITE_ENABLED);
        vita2d_clear_screen();
        record_=false;cached_=world_;
        background();
    }
    void issue(const Batch& b,bool write){
        if(vita2d_pool_free_space()<64){++dropped;return;}
        depth(SCE_GXM_DEPTH_FUNC_LESS_EQUAL,write?SCE_GXM_DEPTH_WRITE_ENABLED:SCE_GXM_DEPTH_WRITE_DISABLED);
        std::memcpy(_vita2d_ortho_matrix,b.transform,64);
        vita2d_texture tex{};tex.gxm_tex=b.image;
        vita2d_draw_array_textured(&tex,SCE_GXM_PRIMITIVE_TRIANGLE_STRIP,b.vertices,b.n,0xffffffff);
        ++calls;
    }
public:
    unsigned calls=0,dropped=0;
    bool can_reuse()const{return cached_;}
    unsigned capacity()const{return active()?geometry+ui+textures:0;}
    unsigned used()const{return vb_+linear_+resident_;}
    unsigned resident_bytes()const{return resident_;}
    unsigned geometry_bytes()const{return vb_;}
    unsigned ui_bytes()const{return linear_;}
    bool active()const{return ctx_!=nullptr;}
    bool start(){
        // Leave room for libvita2d color/depth surfaces, status screen
        // and system allocations. Retry smaller arenas if CDRAM is fragmented.
        SceKernelFreeMemorySizeInfo info{};info.size=sizeof info;
        if(sceKernelGetFreeMemorySize(&info)<0)return false;
        SceUID block=-1;
        for(unsigned mib:{88u,72u,56u,40u,28u}){
            if(info.size_cdram<=0||((mib+20u)<<20)>unsigned(info.size_cdram))continue;
            block=sceKernelAllocMemBlock("tcnyc_gpu",SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,mib<<20,nullptr);
            if(block>=0){textures=(mib<<20)-geometry-ui;break;}
        }
        if(block<0)return false;
        void* p=nullptr;
        if(sceKernelGetMemBlockBase(block,&p)<0||!p){sceKernelFreeMemBlock(block);return false;}
        if(vita2d_init_advanced(512<<10)<=0||!vita2d_get_context()||
           sceGxmMapMemory(p,geometry+ui+textures,SCE_GXM_MEMORY_ATTRIB_READ)<0){
            sceKernelFreeMemBlock(block);return false;
        }
        arena_=static_cast<uint8_t*>(p);ctx_=vita2d_get_context();
        city_=vita2d_create_empty_texture_rendertarget(960,544,SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
        vita2d_set_vblank_wait(0);vita2d_set_clear_color(0xff000000);
        return true;
    }
    void begin(bool reuse,bool record){
        if(!active())return;
        // Never overwrite vertices or images referenced by a pending draw.
        vita2d_wait_rendering_done();
        ++frame_;calls=dropped=linear_=vb_=0;
        record_=city_&&record&&!reuse;
        world_=false;
        if(!reuse){
            cached_=false;
            if(pressure_||resident_>textures-textures/4){
                pressure_=false;
                resident_=0;
                for(auto& e:cache_)e.src=nullptr;
            }
        }
        if(record_){vita2d_pool_reset();vita2d_start_drawing_advanced(city_,0);}
        else vita2d_start_drawing();
        drawing_=true;
        depth(SCE_GXM_DEPTH_FUNC_ALWAYS,SCE_GXM_DEPTH_WRITE_ENABLED);
        vita2d_clear_screen();
        if(reuse&&cached_)background();
    }
    template<class Texture,class PointAt>
    void strip(const Texture& t,const float* m,unsigned n,PointAt point,bool write,bool opaque){
        if(n<3)return;
        if(n>(geometry-vb_)/sizeof(Vertex)){++dropped;return;}
        Batch b{};b.n=n;
        if(!upload(t,b.image)){++dropped;return;}
        // Override only this draw's descriptor. The same image can appear
        // again with alpha testing or blending enabled later in the frame.
        if(opaque){
            const auto format=t.fmt==12?SCE_GXM_TEXTURE_FORMAT_UBC1_1BGR:
                              t.fmt==14?SCE_GXM_TEXTURE_FORMAT_UBC2_1BGR:
                              t.fmt==15?SCE_GXM_TEXTURE_FORMAT_UBC3_1BGR:
                                        SCE_GXM_TEXTURE_FORMAT_X8U8U8U8_1RGB;
            sceGxmTextureSetFormat(&b.image,format);
        }
        b.vertices=reinterpret_cast<Vertex*>(arena_+vb_);vb_+=n*sizeof(Vertex);
        for(unsigned i=0;i<n;++i){
            const auto p=point(i);
            b.vertices[i]={p.x,p.y,p.z,p.u,p.v};
        }
        // Preserve vertical FOV and extend horizontal FOV. Xbox uses
        // reverse depth, while this target clears to 1 and tests LESS_EQUAL.
        for(unsigned i=0;i<4;++i){
            b.transform[i*4]=m[i]*(4.f*544/(3*960));
            b.transform[i*4+1]=m[i+4];
            b.transform[i*4+2]=m[i+12]-m[i+8];
            b.transform[i*4+3]=m[i+12];
        }
        issue(b,write);world_=true;
    }
    template<class Texture,class Vertices>
    void overlay(const Texture& t,const Vertices& v,unsigned color,unsigned w,unsigned h){
        if(!(color>>24))return;
        if(vita2d_pool_free_space()<256){++dropped;return;}
        if(world_)compose();
        screen();
        const float sx=544.f/h,dx=(960-sx*w)*.5f;
        auto snap=[](float x){return float(int(x+(x<0?-.5f:.5f)));};
        auto scale=[](unsigned c){return std::min(255u,2*(c&255));};
        if(!t.src){
            const uint32_t rgba=(color&0xff00ff00u)|((color&255u)<<16)|((color>>16)&255u);
            vita2d_draw_rectangle(dx+v[0].x*sx,v[0].y*sx,(v[2].x-v[0].x)*sx,(v[2].y-v[0].y)*sx,rgba);
            return;
        }
        vita2d_texture image{};
        if(!upload(t,image.gxm_tex)){++dropped;return;}
        auto* quad=static_cast<Vertex*>(vita2d_pool_memalign(sizeof(Vertex)*4,4));
        if(!quad){++dropped;return;}
        for(unsigned i=0;i<4;++i){
            const auto& a=v[i<2?i:5-i];
            quad[i]={snap(dx+a.x*sx),snap(a.y*sx),0,t.world()?a.u:a.u/t.w,t.world()?a.v:a.v/t.h};
        }
        const uint32_t tint=scale(color>>16)|(scale(color>>8)<<8)|(scale(color)<<16)|(scale(color>>24)<<24);
        vita2d_draw_array_textured(&image,SCE_GXM_PRIMITIVE_TRIANGLE_STRIP,quad,4,tint);
        ++calls;
    }
    void finish(bool display){
        if(!drawing_)return;
        if(display)compose();
        vita2d_end_drawing();drawing_=false;
        if(display)vita2d_swap_buffers();
    }
};
} // namespace tcnyc::vita
#endif
