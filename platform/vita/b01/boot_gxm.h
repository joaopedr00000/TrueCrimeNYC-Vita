// SPDX-License-Identifier: MIT
#pragma once
#ifdef TCNYC_USE_GXM
#include <vita2d.h>
#include "boot_mesh.h"
#include "boot_effects.h"
#include "boot_parallel.h"
#include "boot_texture_cache.h"
#include <chrono>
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
    std::array<Entry,TextureCachePolicy::entries> cache_{};
    struct Batch {
        Vertex* vertices;
        unsigned n;
        float transform[16];
        SceGxmTexture image;
    };
    Batch pending_{};
    struct LastWorld {const uint8_t* src=nullptr;const uint8_t* palette=nullptr;unsigned fmt=0,w=0,h=0,pitch=0;bool opaque=false;SceGxmTexture image{};} last_world_;
    float last_matrix_[16]{},last_transform_[16]{},last_projection_=0;
    bool transform_valid_=false;
    bool pending_write_=false;
    void submit(){
        if(!pending_.n)return;
        issue(pending_,pending_write_);
        pending_.n=0;
    }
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
    template<class Texture>
    bool upload(const Texture& t,SceGxmTexture& dst){
        if(!t.src||!t.w||!t.h)return false;
        const auto bytes=t.storage();
        // Guest allocations are often page aligned. Mix high bits before
        // selecting a set so neighbouring pages do not evict one another.
        const uint32_t key=uint32_t(uintptr_t(t.src)>>6)^uint32_t(uintptr_t(t.palette)>>6)^t.fmt;
        Entry* set=&cache_[TextureCachePolicy::set(key)];
        Entry* slot=set;
        bool same=false;
        for(unsigned i=0;i<TextureCachePolicy::ways;++i){
            ++cache_probes;
            auto& candidate=set[i];
            if(!candidate.src){slot=&candidate;break;}
            if(candidate.src==t.src&&candidate.palette==t.palette&&candidate.fmt==t.fmt&&
               candidate.width==t.w&&candidate.height==t.h&&candidate.pitch==t.pitch){
                slot=&candidate;same=true;break;
            }
            if(candidate.frame<slot->frame)slot=&candidate;
        }
        auto& e=*slot;
        if(same&&e.frame==frame_&&!t.live_surface){++hits;dst=e.image;return true;}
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
            if(same&&e.tag==tag){++hits;dst=e.image;e.frame=frame_;return true;}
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
                pool.split(size,h,[&](unsigned begin,unsigned end){
                    for(unsigned y=begin;y<end;++y){
                      const unsigned ypart=(y&~(edge-1))*edge+spread(y&(edge-1));
                      for(unsigned x=0;x<w;++x){
                        auto* p=data+(ypart+(x&~(edge-1))*edge+(spread(x&(edge-1))<<1))*step;
                        const auto* q=t.src+(y*w+x)*step;
                        if(step==8)std::memcpy(p,q,8);else std::memcpy(p,q,16);
                      }
                    }
                });
            }else{
                const auto edge=std::min(t.w,t.h);
                // Write in increasing CDRAM order without per-pixel division.
                pool.split(size,bytes,[&](unsigned begin,unsigned end){
                    for(unsigned i=begin;i<end;++i){
                        const unsigned src=Texture::palette_index(i,edge);
                        std::memcpy(data+i*4,t.palette+4*t.src[src],4);
                    }
                });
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
            pool.split(size,t.h,[&](unsigned begin,unsigned end){
                for(unsigned y=begin;y<end;++y){
                    auto* row=reinterpret_cast<uint32_t*>(data)+stride*y;
                    t.expand_row(row,y);
                    std::fill(row+t.w,row+stride,row[t.w-1]);
                }
            });
            if(sceGxmTextureInitLinear(&dst,data,SCE_GXM_TEXTURE_FORMAT_A8R8G8B8,t.w,t.h,1)<0)return false;
            linear_+=aligned;
            sceGxmTextureSetUAddrMode(&dst,SCE_GXM_TEXTURE_ADDR_CLAMP);
            sceGxmTextureSetVAddrMode(&dst,SCE_GXM_TEXTURE_ADDR_CLAMP);
        }
        sceGxmTextureSetMagFilter(&dst,SCE_GXM_TEXTURE_FILTER_LINEAR);
        sceGxmTextureSetMinFilter(&dst,SCE_GXM_TEXTURE_FILTER_LINEAR);
        ++uploads;
        if(!same&&e.src)++cache_evictions;
        e={t.src,t.palette,t.fmt,t.w,t.h,t.pitch,frame_,tag,dst};
        return true;
    }
    bool depth_known_=false;
    SceGxmDepthFunc test_{};
    SceGxmDepthWriteMode write_{};
    void depth(SceGxmDepthFunc fn,SceGxmDepthWriteMode mode){
        if(depth_known_&&test_==fn&&write_==mode)return;
        depth_known_=true;test_=fn;write_=mode;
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
    void fence(){
        const auto start=std::chrono::steady_clock::now();
        vita2d_wait_rendering_done();
        fence_us+=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();
        depth_known_=false;
    }
    void compose(){
        if(!record_)return;
        vita2d_end_drawing();
        fence();
        vita2d_start_drawing();
        depth(SCE_GXM_DEPTH_FUNC_ALWAYS,SCE_GXM_DEPTH_WRITE_ENABLED);
        vita2d_clear_screen();
        record_=false;cached_=world_;
        background();
    }
    const uint8_t* fx_src_=nullptr;
    unsigned fx_fmt_=0,fx_w_=0,fx_h_=0;
    vita2d_texture fx_tex_{};
    void issue(const Batch& b,bool write){
        if(vita2d_pool_free_space()<64){++dropped;return;}
        depth(SCE_GXM_DEPTH_FUNC_LESS_EQUAL,write?SCE_GXM_DEPTH_WRITE_ENABLED:SCE_GXM_DEPTH_WRITE_DISABLED);
        std::memcpy(_vita2d_ortho_matrix,b.transform,64);
        vita2d_texture tex{};tex.gxm_tex=b.image;
        vita2d_draw_array_textured(&tex,SCE_GXM_PRIMITIVE_TRIANGLE_STRIP,b.vertices,b.n,0xffffffff);
        ++calls;
    }
public:
    MeshCache mesh;
    TexturePool pool;
    float projection_x=VitaViewport::projection(1.f);
    unsigned calls=0,dropped=0,hits=0,uploads=0,effects=0,merged=0;
    unsigned descriptor_reuses=0,transform_reuses=0,cache_probes=0,cache_evictions=0;
    uint64_t fence_us=0;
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
        for(unsigned mib:{80u,72u,56u,40u,28u}){
            if(info.size_cdram<=0||((mib+32u)<<20)>unsigned(info.size_cdram))continue;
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
        pool.start();
        vita2d_set_vblank_wait(0);vita2d_set_clear_color(0xff000000);
        return true;
    }
    void begin(bool reuse,bool record){
        if(!active())return;
        // Never overwrite vertices or images referenced by a pending draw.
        fence_us=hits=uploads=effects=0;fx_src_=nullptr;
        fence();
        ++frame_;calls=dropped=linear_=vb_=merged=0;
        last_world_.src=nullptr;transform_valid_=false;descriptor_reuses=transform_reuses=0;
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
    void strip(const Texture& t,const float* m,unsigned n,PointAt point,bool write,bool opaque,const MeshPoint* cached,unsigned prefix){
        if(n<3)return;
        if(n>(geometry-vb_)/sizeof(Vertex)){++dropped;return;}
        Batch b{};b.n=n;
        const bool identical=last_world_.src==t.src&&last_world_.palette==t.palette&&
            last_world_.fmt==t.fmt&&last_world_.w==t.w&&last_world_.h==t.h&&
            last_world_.pitch==t.pitch&&last_world_.opaque==opaque;
        if(identical){b.image=last_world_.image;++hits;++descriptor_reuses;}
        else {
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
        last_world_={t.src,t.palette,t.fmt,t.w,t.h,t.pitch,opaque,b.image};
        }
        // Preserve vertical FOV and extend horizontal FOV. Xbox uses
        // reverse depth, while this target clears to 1 and tests LESS_EQUAL.
        if(transform_valid_&&last_projection_==projection_x&&!std::memcmp(last_matrix_,m,64)){
            std::memcpy(b.transform,last_transform_,64);++transform_reuses;
        }else{
            for(unsigned i=0;i<4;++i){
                b.transform[i*4]=m[i]*projection_x;
                b.transform[i*4+1]=m[i+4];
                b.transform[i*4+2]=m[i+12]-m[i+8];
                b.transform[i*4+3]=m[i+12];
            }
            std::memcpy(last_matrix_,m,64);std::memcpy(last_transform_,b.transform,64);
            last_projection_=projection_x;transform_valid_=true;
        }
        const unsigned gap=StripJoin::padding(pending_.n);
        const bool join=pending_.n&&pending_write_==write&&pending_.n+n+gap<=8192&&
            n+gap<=(geometry-vb_)/sizeof(Vertex)&&
            !std::memcmp(&pending_.image,&b.image,sizeof b.image)&&
            !std::memcmp(pending_.transform,b.transform,sizeof b.transform);
        if(!join)submit();
        const unsigned padding=join?gap:0;
        b.vertices=reinterpret_cast<Vertex*>(arena_+vb_)+padding;vb_+=(n+padding)*sizeof(Vertex);
        static_assert(sizeof(Vertex)==sizeof(MeshPoint));
        if(cached)std::memcpy(b.vertices+prefix,cached,(n-prefix)*sizeof(Vertex));
        for(unsigned i=0;i<(cached?prefix:n);++i){
            const auto p=point(i);
            b.vertices[i]={p.x,p.y,p.z,p.u,p.v};
        }
        if(join){
            auto* end=pending_.vertices+pending_.n;
            StripJoin::connect(end,pending_.n,end[-1],b.vertices[0]);
            pending_.n+=padding+n;++merged;
        }else{
            pending_=b;pending_write_=write;
        }
        world_=true;
    }
    void sky(const SkyStrip& dome,const float* m){
        last_world_.src=nullptr;
        if(!record_||!dome.valid(m))return;
        submit();
        static_assert(sizeof(SkyStrip::Vertex)==sizeof(vita2d_color_vertex));
        if(sizeof dome.vertices>geometry-vb_||vita2d_pool_free_space()<256){++dropped;return;}
        auto* v=reinterpret_cast<vita2d_color_vertex*>(arena_+vb_);
        std::memcpy(v,dome.vertices,sizeof dome.vertices);
        vb_+=sizeof dome.vertices;
        for(unsigned i=0;i<4;++i){
            _vita2d_ortho_matrix[4*i]=m[i]*projection_x;
            _vita2d_ortho_matrix[4*i+1]=m[i+4];
            _vita2d_ortho_matrix[4*i+2]=m[i+12]-m[i+8];
            _vita2d_ortho_matrix[4*i+3]=m[i+12];
        }
        depth(SCE_GXM_DEPTH_FUNC_LESS_EQUAL,SCE_GXM_DEPTH_WRITE_DISABLED);
        vita2d_draw_array(SCE_GXM_PRIMITIVE_TRIANGLE_STRIP,v,dome.count);
        ++calls;++effects;
    }
    void wash(unsigned c){
        last_world_.src=nullptr;
        submit();
        if(vita2d_pool_free_space()<256){++dropped;return;}
        // Draw into the city target, before the HUD. Keep the world depth.
        screen();
        const unsigned color=(c&0xff00ff00u)|((c&255u)<<16)|((c>>16)&255);
        vita2d_draw_rectangle(0,0,960,544,color);
        ++calls;++effects;
    }
    template<class Texture>
    void particles(const Texture& t,const float* m,const uint32_t* words,unsigned count){
        last_world_.src=nullptr;
        submit();
        if(!record_||!t.blocks||!count||count%24||count>2047)return;
        if(t.src!=fx_src_||t.w!=fx_w_||t.h!=fx_h_||t.fmt!=fx_fmt_){
            const unsigned stride=(t.w+7)&~7u,size=(stride*t.h*4+63)&~63u;
            if(size>ui-linear_){++dropped;return;}
            auto* data=reinterpret_cast<uint32_t*>(arena_+geometry+linear_);
            const unsigned step=t.fmt==12?8:16;
            pool.split(size,t.h,[&](unsigned begin,unsigned end){
                for(unsigned y=begin;y<end;++y)for(unsigned x=0;x<t.w;++x){
                    const auto* block=t.src+(y/4)*t.pitch+(x/4)*step;
                    data[y*stride+x]=InlineFx::premultiply(Texture::block(block,t.fmt,4*(y&3)+(x&3)));
                }
            });
            fx_src_=nullptr;
            if(sceGxmTextureInitLinear(&fx_tex_.gxm_tex,data,SCE_GXM_TEXTURE_FORMAT_A8B8G8R8,t.w,t.h,1)<0){++dropped;return;}
            sceGxmTextureSetMagFilter(&fx_tex_.gxm_tex,SCE_GXM_TEXTURE_FILTER_LINEAR);
            sceGxmTextureSetMinFilter(&fx_tex_.gxm_tex,SCE_GXM_TEXTURE_FILTER_LINEAR);
            linear_+=size;fx_src_=t.src;fx_fmt_=t.fmt;fx_w_=t.w;fx_h_=t.h;++uploads;
        }else ++hits;
        if(count/4>(geometry-vb_)/sizeof(Vertex)){++dropped;return;}
        for(unsigned i=0;i<4;++i){
            _vita2d_ortho_matrix[4*i]=m[i]*projection_x;
            _vita2d_ortho_matrix[4*i+1]=m[i+4];
            _vita2d_ortho_matrix[4*i+2]=m[i+12]-m[i+8];
            _vita2d_ortho_matrix[4*i+3]=m[i+12];
        }
        depth(SCE_GXM_DEPTH_FUNC_LESS_EQUAL,SCE_GXM_DEPTH_WRITE_DISABLED);
        // With additive blending and no depth writes, same-tint quads in
        // this packet commute. One draw per tint instead of one per quad.
        unsigned order[85],n=0;
        for(unsigned i=0;i<count;i+=24)if(words[i+5]>>24)order[n++]=i;
        std::sort(order,order+n,[&](unsigned a,unsigned b){return words[a+5]<words[b+5];});
        vita2d_set_blend_mode_add(1);
        for(unsigned i=0;i<n;){
            if(vita2d_pool_free_space()<256){++dropped;break;}
            const auto tint=words[order[i]+5];
            auto* v=reinterpret_cast<Vertex*>(arena_+vb_);
            unsigned used=0;
            do{
                const auto* q=words+order[i++];
                for(unsigned j:{0u,1u,2u,0u,2u,3u}){
                    const auto* p=q+j*6;
                    v[used++]={InlineFx::real(p[0]),InlineFx::real(p[1]),InlineFx::real(p[2]),InlineFx::real(p[3]),InlineFx::real(p[4])};
                }
            }while(i<n&&words[order[i]+5]==tint);
            vb_+=used*sizeof(Vertex);
            vita2d_draw_array_textured(&fx_tex_,SCE_GXM_PRIMITIVE_TRIANGLES,v,used,InlineFx::premultiply(tint));
            ++calls;effects+=used/6;
        }
        vita2d_set_blend_mode_add(0);
    }
    template<class Texture,class Vertices>
    void overlay(const Texture& t,const Vertices& v,unsigned color,unsigned w,unsigned h,bool city){
        last_world_.src=nullptr;
        submit();
        if(!(color>>24))return;
        if(vita2d_pool_free_space()<256){++dropped;return;}
        if(record_&&!city)compose();
        screen();
        const auto layout=VitaViewport::overlay(v[0].x,v[0].y,v[2].x,v[2].y,w,h);
        const float sx=layout.sx,sy=layout.sy,dx=layout.dx;
        auto snap=[](float x){return float(int(x+(x<0?-.5f:.5f)));};
        auto scale=[](unsigned c){return std::min(255u,2*(c&255));};
        if(!t.src){
            const uint32_t rgba=(color&0xff00ff00u)|((color&255u)<<16)|((color>>16)&255u);
            // Restore B39's conservative solid overlay path: the guest
            // immediate stream also contains non-UI geometry.
            vita2d_draw_rectangle(dx+v[0].x*sx,v[0].y*sy,(v[2].x-v[0].x)*sx,(v[2].y-v[0].y)*sy,rgba);
            return;
        }
        vita2d_texture image{};
        if(!upload(t,image.gxm_tex)){++dropped;return;}
        auto* quad=static_cast<Vertex*>(vita2d_pool_memalign(sizeof(Vertex)*4,4));
        if(!quad){++dropped;return;}
        for(unsigned i=0;i<4;++i){
            const auto& a=v[i<2?i:5-i];
            quad[i]={snap(dx+a.x*sx),snap(a.y*sy),0,t.world()?a.u:a.u/t.w,t.world()?a.v:a.v/t.h};
        }
        const uint32_t tint=scale(color>>16)|(scale(color>>8)<<8)|(scale(color)<<16)|(scale(color>>24)<<24);
        vita2d_draw_array_textured(&image,SCE_GXM_PRIMITIVE_TRIANGLE_STRIP,quad,4,tint);
        ++calls;
    }
    void finish(bool display){
        if(!drawing_)return;
        if(display){submit();compose();}
        else pending_.n=0;
        vita2d_end_drawing();drawing_=false;
        if(display)vita2d_swap_buffers();
    }
};
} // namespace tcnyc::vita
#endif
