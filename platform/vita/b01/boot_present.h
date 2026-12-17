// SPDX-License-Identifier: MIT
#pragma once
#include "boot_device.h"
#include "boot_effects.h"
#include "boot_hud_surface.h"
#include <cstdio>
#include "boot_scene.h"
#include <cmath>
#include <vector>
#ifdef TCNYC_USE_VITAGL
#include <vitaGL.h>
#include <psp2/io/stat.h>
#endif

namespace tcnyc::vita {
// The title emits NV097 immediate quads directly, bypassing DrawVerticesUP.
// This path only interprets the linear front end UI, without emulating the
// offscreen effects, vertex programs, or the indexed 3D scene.
struct BootTexture {
    const uint8_t* src=nullptr;
    uint32_t fmt=0,w=0,h=0,pitch=0;
    bool blocks=false,live_surface=false;
    const uint8_t* palette=nullptr;
    unsigned storage()const{return pitch*(blocks?(h+3)/4:h);}
    static unsigned morton(unsigned x,unsigned y,unsigned w,unsigned h){
        unsigned index=0,shift=0;
        for(unsigned bit=1;bit<w||bit<h;bit<<=1){
            if(bit<w)index|=unsigned((x&bit)!=0)<<shift++;
            if(bit<h)index|=unsigned((y&bit)!=0)<<shift++;
        }
        return index;
    }
    // Xbox and GXM Morton orders differ only within each square tile.
    // Swap adjacent bits locally and preserve the rectangular tile number.
    static unsigned palette_index(unsigned i,unsigned edge){
        const unsigned mask=edge*edge-1,lo=i&mask;
        return (i&~mask)|((lo&0x55555555u)<<1)|((lo&0xaaaaaaaau)>>1);
    }
    void expand_row(uint32_t* dst,unsigned y)const{
        const auto* row=src+y*pitch;
        if(fmt==0x12){std::memcpy(dst,row,w*4);return;}
        if(fmt==0x1f){
            for(unsigned i=0;i<w;++i)dst[i]=0xffffffu|(uint32_t(row[i])<<24);
        }else if(fmt==0x1d){
            for(unsigned i=0;i<w;++i){
                uint16_t v;std::memcpy(&v,row+2*i,2);
                const unsigned c=((v&0xff00u)<<8)|(v&255u);
                dst[i]=(((c&0x00f000f0u)<<4)|(c&0x000f000fu))*17u;
            }
        }else{
            for(unsigned i=0;i<w;++i){
                uint32_t c;std::memcpy(&c,row+4*i,4);dst[i]=c|0xff000000u;
            }
        }
    }
    bool world()const{return blocks||fmt==11;}

    bool bind(vita_guest::PageTable& pages,uint32_t offset,uint32_t format,uint32_t size,uint32_t stride,uint32_t pal=0){
        src=nullptr;palette=nullptr;live_surface=false;
        fmt=(format>>8)&255;
        blocks=fmt==12||fmt==14||fmt==15;
        if(world()){
            w=1u<<((format>>20)&15);h=1u<<((format>>24)&15);
            pitch=((w+3)/4)*(fmt==12?8:16);
            if(fmt==11){
                pitch=w;
                if(!pal||pal>=(192u<<20))return false;
                palette=pages.span(0x80000000u+pal,1024);
                if(!palette)return false;
            }
        }else{
            if(fmt!=0x1d&&fmt!=0x12&&fmt!=0x1e&&fmt!=0x1f)return false;
            w=size>>16;h=size&65535;pitch=stride>>16;
            if(pitch<w*(fmt==0x1d?2u:fmt==0x1f?1u:4u))return false;
        }
        if(!w||!h||w>2048||h>2048||pitch>8192||offset>=192u<<20)return false;
        src=pages.span(0x80000000u+offset,storage());
        return src!=nullptr;
    }
    static uint32_t rgb565(uint32_t c){
        return 0xff000000u|(((c>>11)*255/31)<<16)|((((c>>5)&63)*255/63)<<8)|((c&31)*255/31);
    }
    static uint32_t mix(uint32_t a,uint32_t b,unsigned weight,unsigned scale){
        uint32_t c=0;
        for(unsigned shift=0;shift<24;shift+=8)
            c|=((((a>>shift)&255)*weight+((b>>shift)&255)*(scale-weight))/scale)<<shift;
        return c;
    }
    // Little-endian BC1/2/3. The two alpha endpoints in BC3 choose
    // either an eight-entry interpolated ramp or a six-entry ramp plus 0/255.
    static uint32_t block(const uint8_t* p,uint32_t fmt,unsigned i){
        auto* colors=p+(fmt==12?0:8);
        uint16_t a,b;std::memcpy(&a,colors,2);std::memcpy(&b,colors+2,2);
        uint32_t c0=rgb565(a),c1=rgb565(b),alpha=255;
        unsigned k=(colors[4+i/4]>>((i%4)*2))&3;
        if(fmt==12&&a<=b&&k==3)return 0;
        uint32_t col=k==0?c0:k==1?c1:fmt==12&&a<=b?mix(c0,c1,1,2):mix(c0,c1,4-k,3);
        if(fmt==14)alpha=((p[i/2]>>((i%2)*4))&15)*17;
        if(fmt==15){
            uint64_t bits=0;std::memcpy(&bits,p,8);
            const unsigned j=(bits>>(16+i*3))&7;
            const unsigned n=p[0]>p[1]?7:5;
            alpha=j<2?p[j]:j>n?(j==7?255:0):((n+1-j)*p[0]+(j-1)*p[1])/n;
        }
        return (col&0xffffffu)|(alpha<<24);
    }
    uint32_t sample(float u,float v)const{
        if(world()){u*=w;v*=h;}
        const unsigned x=unsigned(std::clamp(u,0.f,float(w-1))),y=unsigned(std::clamp(v,0.f,float(h-1)));
        if(fmt==11){
            uint32_t color;
            std::memcpy(&color,palette+4*src[morton(x,y,w,h)],4);
            return color;
        }
        if(blocks)return block(src+(y/4)*pitch+(x/4)*(fmt==12?8:16),fmt,4*(y&3)+(x&3));
        auto* row=src+y*pitch;
        if(fmt==0x1f)return 0xffffffu|(uint32_t(row[x])<<24);
        if(fmt==0x1d){
            uint16_t c;std::memcpy(&c,row+2*x,2);
            return ((uint32_t(c&0xf000)<<12)|((c&0xf00)<<8)|((c&0xf0)<<4)|(c&15))*17u;
        }
        uint32_t value;std::memcpy(&value,row+4*x,4);
        return fmt==0x1e?value|0xff000000u:value;
    }
};

class BootPresenter {
    BootScene scene_;
    BootTexture world_binding_;
    bool world_binding_checked_=false;
    InlineFx fx_;
#ifdef TCNYC_USE_GXM
    SkyStrip dome_;
    bool scene_pass_=false;
#endif
    bool pending_=false,reuse_=false;
    bool blending_=false,alpha_test_=false;
    uint32_t blend_src_=1,blend_dst_=0;
    std::array<unsigned,16> targets_{};
    unsigned targets_used_=0;
    HudSurfaces hud_surfaces_;
    uint32_t clip_x_=0,clip_y_=0,surface_fmt_=0,surface_pitch_=0,clear_x_=0,clear_y_=0,clear_color_=0,color_mask_=0x01010101;
    bool depth_test_=true;
    unsigned age_=0;
    FILE* trace_file_=nullptr;
    struct HudTraceKey {uint32_t target=0,texture=0,format=0,primitive=0,kind=0;};
    std::array<HudTraceKey,128> trace_keys_{};
    unsigned trace_used_=0;
    bool trace_mission_=false;
    void trace_ui(unsigned kind,unsigned value=0){
        if(!trace_file_)return;
        if(trace_mission_==front_end){trace_used_=0;trace_mission_=!front_end;}
        if(trace_used_==trace_keys_.size())return;
        const auto target=kind==2?offset_:target_;
        // Deduplicate by target and state, not by frame or draw count.
        const uint32_t tex=kind==1?0:offset_;
        for(unsigned i=0;i<trace_used_;++i){
            const auto& k=trace_keys_[i];
            if(k.target==target&&k.texture==tex&&k.format==format_&&k.primitive==primitive_&&k.kind==kind)return;
        }
        trace_keys_[trace_used_++]={target,tex,format_,primitive_,kind};
        std::fprintf(trace_file_,"[build=B47] hud_trace kind=%u target=%08x back=%08x tex=%08x fmt=%08x size=%08x stride=%08x clip=%08x,%08x surface=%08x pitch=%08x clear=%08x,%08x prim=%u depth=%u write=%u blend=%u/%x/%x pos=%x uv=%x color=%x value=%08x xy0=%g,%g xy2=%g,%g\n",
            kind,target_,back_,offset_,format_,size_,stride_,clip_x_,clip_y_,surface_fmt_,surface_pitch_,clear_x_,clear_y_,primitive_,unsigned(depth_test_),unsigned(scene_.depth_write),unsigned(blending_),blend_src_,blend_dst_,fx_.format[0],fx_.format[2],fx_.format[3],value,double(verts_[0].x),double(verts_[0].y),double(verts_[2].x),double(verts_[2].y));
    }
    // Bounds of the NV097 registers used by method(). Keep packets that
    // start outside a range but increment into it.
    static bool relevant(unsigned first,unsigned last){
        return (first<=0x35c&&last>=0x200)||(first<=0x1524&&last>=0x1518)||
               (first<=0x179c&&last>=0x1720)||(first<=0x1818&&last>=0x17fc)||
               (first<=0x18cc&&last>=0x18c8)||(first<=0x194c&&last>=0x194c)||
               (first<=0x1b20&&last>=0x1b00)||(first<=0x1d9c&&last>=0x1d90)||(first<=0x1ea4&&last>=0x1e9c);
    }
    void resolve(){
        if(pending_&&scene_.triangles)scene_.resolve(pixels_.data(),width_,height_);
        pending_=false;
    }
    struct Vertex{float x,y,u,v;};
    std::array<Vertex,4> verts_{};
    uint32_t width_=0,height_=0;
    uint32_t color_=0xffffffff,offset_=0,format_=0,stride_=0,size_=0,palette_=0;
    uint32_t primitive_=0,target_=0,back_=0,vertices_=0;
    bool enabled_=false,texcoord_=false;
    float u_=0,v_=0,z_=0;
    bool immediate_screen_=true;
    std::vector<uint32_t> pixels_;
    static float real(uint32_t n){float v;std::memcpy(&v,&n,4);return v;}
    static uint32_t modulate(uint32_t sample,uint32_t color){
        if(color==0x80808080)return sample;
        uint32_t out=0;
        for(unsigned s=0;s<=24;s+=8)
            out|=std::min(255u,(((sample>>s)&255)*((color>>s)&255))>>7)<<s;
        return out;
    }
    bool bind_ui(vita_guest::PageTable& pages,BootTexture& t){
        if(auto* s=hud_surfaces_.find(offset_)){
            trace_ui(2);
            const unsigned fmt=(format_>>8)&255;
            ++s->samples;
            if(!s->valid||!s->quad_count||offset_==target_||
               (fmt!=0x12&&fmt!=0x1e)||(size_>>16)!=s->w||(size_&65535)!=s->h||
               (stride_>>16)!=s->pitch)return false;
            t.src=reinterpret_cast<const uint8_t*>(s->pixels.data());
            t.fmt=fmt;t.w=s->w;t.h=s->h;t.pitch=s->w*4;
            t.live_surface=true;
            return true;
        }
        return t.bind(pages,offset_,format_,size_,stride_,palette_);
    }
    void offscreen_quad(vita_guest::PageTable& pages,bool verified){
        auto* s=hud_surfaces_.track(target_);
        if(!s)return;
        const bool replace=!blending_||(blend_src_==1&&blend_dst_==0);
        const bool alpha=blending_&&blend_src_==0x302&&blend_dst_==0x303;
        auto v=verts_;
        for(const auto& p:v)for(float x:{p.x,p.y,p.u,p.v})
            if(!std::isfinite(x)||std::abs(x)>16384){hud_surfaces_.invalidate(target_);return;}
        if(!s->valid||!verified||depth_test_||scene_.depth_write||alpha_test_||
           color_mask_!=0x01010101||(!replace&&!alpha)||!normalize_rect(v)){
            hud_surfaces_.invalidate(target_);return;
        }
        BootTexture t;
        if(enabled_&&texcoord_&&!bind_ui(pages,t)){hud_surfaces_.invalidate(target_);return;}
        const auto& a=v[0];const auto& c=v[2];
        const int x0=std::max(0,int(std::round(a.x))),x1=std::min(int(s->w),int(std::round(c.x)));
        const int y0=std::max(0,int(std::round(a.y))),y1=std::min(int(s->h),int(std::round(c.y)));
        const float du=(c.u-a.u)/(c.x-a.x),dv=(c.v-a.v)/(c.y-a.y);
        // Restrict the software path to affine axis-aligned UV rectangles.
        if(t.src&&(v[1].u!=a.u||v[3].u!=c.u||v[3].v!=a.v||v[1].v!=c.v)){
            hud_surfaces_.invalidate(target_);return;
        }
        for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){
            auto& dst=s->pixels[y*s->w+x];
            const auto src=t.src?modulate(t.sample(a.u+(x-a.x)*du,a.v+(y-a.y)*dv),color_):color_;
            dst=replace?src:HudSurface::blend(src,dst);
        }
        ++s->quad_count;
    }
    void quad(vita_guest::PageTable& pages,bool verified_screen=false){
        if(target_!=back_){++ui_reject_target;offscreen_quad(pages,verified_screen);return;}
        const auto &a=verts_[0],&b=verts_[1],&c=verts_[2],&d=verts_[3];
        for(auto v:verts_)for(float f:{v.x,v.y,v.u,v.v})
            if(!std::isfinite(f)||std::abs(f)>16384){++skipped;return;}
        // The HUD may submit TL,TR,BR,BL instead of TL,BL,BR,TR.
        // Fix axis-aligned permutations without reopening arbitrary 3D quads.
        const bool rotated=a.x!=b.x||c.x!=d.x||a.y!=d.y||b.y!=c.y;
        if(rotated&&!front_end&&verified_screen&&!scene_.depth_write&&normalize_rect(verts_))++ui_rect_reordered;
        else if(rotated){
#ifdef TCNYC_USE_GXM
            // The textured GXM path uses all four corners. The software
            // sampler and solid fill only support axis-aligned rectangles.
            if(!front_end||!scene_.native.active()||!enabled_||!texcoord_)
#endif
            {++skipped;++ui_reject_rotated;return;}
        }
        const int x0=std::max(0,int(std::round(std::min({a.x,b.x,c.x,d.x}))));
        const int y0=std::max(0,int(std::round(std::min({a.y,b.y,c.y,d.y}))));
        const int x1=std::min(int(width_),int(std::round(std::max({a.x,b.x,c.x,d.x}))));
        const int y1=std::min(int(height_),int(std::round(std::max({a.y,b.y,c.y,d.y}))));
        if(x0>=x1||y0>=y1)return;
        BootTexture texture;
        if(enabled_&&texcoord_&&!bind_ui(pages,texture)){++skipped;++ui_reject_texture;last_ui_format=(format_>>8)&255;return;}
        // Secondary render targets do not contain a guest CPU image.
        if(texture.src&&!texture.live_surface&&std::find(targets_.begin(),targets_.begin()+targets_used_,offset_)!=
           targets_.begin()+targets_used_){++skipped;++ui_reject_surface;return;}
        ++quads;
        if(texture.live_surface)++hud_surfaces_.restored;
        if(texture.src)++textured;
#ifdef TCNYC_USE_GXM
        if(scene_.native.active()){
            // Early city quads belong to the offscreen pass. Composing here
            // would discard subsequent light packets and cache a partial city.
            const bool city=front_end&&scene_pass_&&!reuse_;
            scene_.native.overlay(texture,verts_,color_,width_,height_,city);return;
        }
#endif
        resolve();
        const float du=(c.u-a.u)/(c.x-a.x),dv=(c.v-a.v)/(c.y-a.y);
        for(int y=y0;y<y1;++y){
            auto* row=pixels_.data()+y*width_;
            if(!texture.src&&(color_>>24)==255){std::fill(row+x0,row+x1,color_);continue;}
            float v=a.v+(y-a.y)*dv;
            float u=a.u+(x0-a.x)*du;
            for(int x=x0;x<x1;++x,u+=du){
                uint32_t src=texture.src?modulate(texture.sample(u,v),color_):color_;
                auto alpha=src>>24;
                if(alpha)row[x]=alpha==255?src:0xff000000u|BootTexture::mix(src,row[x],alpha,255);
            }
        }
    }
    // Restore original screen-space inline quads (including gameplay HUD).
    // Reject unknown formats and all 3D/clip-space packets.
    bool inline_hud(vita_guest::PageTable& pages,const uint32_t* p,unsigned n){
        ++inline_packets;
        if(primitive_!=8&&(front_end||(primitive_!=6&&primitive_!=7))){++inline_reject_primitive;return false;}
        if(target_!=back_){++inline_reject_target;if(auto* s=hud_surfaces_.track(target_))++s->inline_count;}
        if(scene_.depth_write){++inline_reject_depth;return false;}
        const auto stride=fx_.screen_stride(enabled_);
        if(!stride||!n||n%(4*stride)||(primitive_!=8&&n!=4*stride)){
            ++inline_reject_format;
            last_inline_words=n;last_inline_pos=fx_.format[0];
            last_inline_uv=fx_.format[2];last_inline_color=fx_.format[3];
            return false;
        }
        const auto* surface=target_!=back_?hud_surfaces_.find(target_):nullptr;
        const unsigned w=surface?surface->w:width_,h=surface?surface->h:height_;
        if(!w||!h)return false;
        for(unsigned i=0;i<n;i+=4*stride)
            if(!fx_.screen_quad(p+i,stride,w,h)){++inline_reject_coords;return false;}
        if(primitive_!=8){
            std::array<Vertex,4> rect{};
            for(unsigned j=0;j<4;++j){
                const auto* q=p+j*stride;
                rect[j]={real(q[0]),real(q[1]),enabled_?real(q[4]):0.f,enabled_?real(q[5]):0.f};
            }
            if(!normalize_rect(rect)){++inline_reject_coords;return false;}
        }
        const auto saved=verts_;const auto saved_color=color_;const auto saved_uv=texcoord_;
        texcoord_=enabled_;
        for(unsigned i=0;i<n;i+=4*stride){
            color_=p[i+stride-1];
            for(unsigned j=0;j<4;++j){
                const auto* q=p+i+j*stride;
                verts_[j]={real(q[0]),real(q[1]),enabled_?real(q[4]):0.f,enabled_?real(q[5]):0.f};
            }
            if(primitive_!=8)normalize_rect(verts_);
            const auto before=quads;
            quad(pages,true);
            inline_quads+=quads-before;
        }
        verts_=saved;color_=saved_color;texcoord_=saved_uv;
        return true;
    }
    void world_arrays(vita_guest::PageTable& pages,const uint32_t* values,unsigned count){
        if(target_!=back_){trace_ui(1,values[0]);if(auto* s=hud_surfaces_.track(target_))s->world_count+=count;hud_surfaces_.invalidate(target_);return;}
            if(!reuse_&&target_==back_&&primitive_==6&&enabled_){
                // Do not replace additive lighting with its black RGB background.
                if(blending_&&blend_dst_==1){scene_.reset_strip();return;}
                if(!world_binding_checked_){
                    world_binding_checked_=true;
                    if(!world_binding_.bind(pages,offset_,format_,size_,stride_,palette_))world_binding_.src=nullptr;
                }
                const auto& tex=world_binding_;
                if(tex.src&&tex.world()){
                    // NV097 ONE,ZERO replaces the destination even with blend enabled.
                    // Preserve alpha for cutouts and source-alpha passes.
                    scene_.opaque=!alpha_test_&&(!blending_||(blend_src_==1&&blend_dst_==0));
                    scene_.arrays_group(pages,values,count,tex);pending_=true;
                }else{
                    scene_.reset_strip();
                }
            }
    }
    void method(vita_guest::PageTable& pages,uint32_t m,uint32_t val){
        if(m>=0x1760&&m<=0x179c)fx_.state(m,val);
        switch(m){
        case 0x1720:case 0x172c:case 0x1730:case 0x176c:case 0x1770:case 0x1760:case 0x1e9c:case 0x1ea4:scene_.state(m,val);break;
        case 0x1810:world_arrays(pages,&val,1);break;
        case 0x200:clip_x_=val;break;
        case 0x204:clip_y_=val;break;
        case 0x208:surface_fmt_=val;break;
        case 0x20c:surface_pitch_=val;break;
        case 0x30c:depth_test_=val!=0;break;
        case 0x358:color_mask_=val;break;
        case 0x1d90:clear_color_=val;break;
        case 0x1d98:clear_x_=val;break;
        case 0x1d9c:clear_y_=val;break;
        case 0x1d94:
            if(target_!=back_)trace_ui(3,val);
            if(target_!=back_&&(val&0xf0)){
                if(auto* s=hud_surfaces_.track(target_))
                    s->clear(clip_x_,clip_y_,surface_fmt_,surface_pitch_,clear_x_,clear_y_,val,clear_color_);
            }
            break;
        case 0x1800:case 0x1808:
            if(target_!=back_){if(auto* s=hud_surfaces_.track(target_))++s->world_count;hud_surfaces_.invalidate(target_);}
            break;
        case 0x1818:if(target_!=back_)hud_surfaces_.invalidate(target_);break;
        case 0x210:
            if(target_!=val)scene_.reset_strip();
            target_=val;
            if(val&&val!=back_)hud_surfaces_.track(val);
            if(val&&val!=back_&&targets_used_<targets_.size()&&
               std::find(targets_.begin(),targets_.begin()+targets_used_,val)==targets_.begin()+targets_used_)
                targets_[targets_used_++]=val;
            break;
        case 0x300:alpha_test_=val!=0;break;
        case 0x344:blend_src_=val;break;
        case 0x304:blending_=val!=0;break;
        case 0x35c:scene_.depth_write=val!=0;break;
        case 0x348:blend_dst_=val;break;
        case 0x1b00:if(offset_!=(val))world_binding_checked_=false;offset_=val;break;
        case 0x1b04:if(format_!=(val))world_binding_checked_=false;format_=val;break;
        case 0x1b0c:enabled_=(val&0x40000000u)!=0;break;
        case 0x1b10:if(stride_!=(val))world_binding_checked_=false;stride_=val;break;
        case 0x1b20:if(palette_!=(val&0xffffffc0u))world_binding_checked_=false;palette_=val&0xffffffc0u;break;
        case 0x1b1c:if(size_!=(val))world_binding_checked_=false;size_=val;break;
        case 0x17fc:
#ifdef TCNYC_USE_GXM
            if(!val&&primitive_==6&&dome_.count&&native().active())
                native().sky(dome_,scene_.transform());
            dome_.count=0;
#endif
            scene_.reset_strip();primitive_=val;vertices_=0;texcoord_=false;immediate_screen_=true;break;
        case 0x194c:color_=val;break;
        case 0x18c8:u_=real(val);texcoord_=true;break;
        case 0x18cc:v_=real(val);break;
        case 0x1518:verts_[vertices_].x=real(val);break;
        case 0x151c:verts_[vertices_].y=real(val);break;
        case 0x1520:
            z_=real(val);
#ifdef TCNYC_USE_GXM
            dome_.z=z_;
#endif
            break;
        case 0x1524:
            if(target_!=back_&&primitive_!=8)hud_surfaces_.invalidate(target_);
#ifdef TCNYC_USE_GXM
            if(primitive_==6&&front_end&&!reuse_&&target_==back_&&!enabled_&&
               blending_&&blend_src_==0x302&&blend_dst_==0x303&&!scene_.depth_write)
                dome_.add(verts_[0].x,verts_[0].y,real(val),color_);
#endif
            if(primitive_==8){
                auto& v=verts_[vertices_];v.u=u_;v.v=v_;
                immediate_screen_=immediate_screen_&&real(val)==1.f&&z_>=0.f&&z_<=1.f;
                if(++vertices_==4){quad(pages,immediate_screen_);vertices_=0;immediate_screen_=true;}
            }
            break;
        }
    }
#ifdef __vita__
    uint32_t* scanout_[2]={};
    unsigned next_=0;
#ifdef TCNYC_USE_VITAGL
    bool checked_=false;
    GLuint texture_=0;
    std::vector<uint32_t> upload_;
    bool present_gl(){
        if(!checked_){
            checked_=true;SceIoStat stat{};
            if(sceIoGetstat("ur0:data/libshacccg.suprx",&stat)<0&&
               sceIoGetstat("ur0:data/external/libshacccg.suprx",&stat)<0)return false;
            vglInit(1<<20);
            glGenTextures(1,&texture_);
            glBindTexture(GL_TEXTURE_2D,texture_);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,width_,height_,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
            glMatrixMode(GL_PROJECTION);glLoadIdentity();glOrtho(0,960,544,0,-1,1);
            glMatrixMode(GL_MODELVIEW);glLoadIdentity();glEnable(GL_TEXTURE_2D);
            upload_.resize(pixels_.size());
        }
        if(!texture_)return false;
        for(size_t i=0;i<pixels_.size();++i)upload_[i]=abgr(pixels_[i]);
        glClear(GL_COLOR_BUFFER_BIT);
        glBindTexture(GL_TEXTURE_2D,texture_);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,width_,height_,GL_RGBA,GL_UNSIGNED_BYTE,upload_.data());
        glBegin(GL_QUADS);
        glTexCoord2i(0,0);glVertex3f(117,0,0);
        glTexCoord2i(1,0);glVertex3f(843,0,0);
        glTexCoord2i(1,1);glVertex3f(843,544,0);
        glTexCoord2i(0,1);glVertex3f(117,544,0);
        glEnd();vglSwapBuffers(GL_FALSE);return true;
    }
#endif
#endif
public:
    uint32_t quads=0,textured=0,skipped=0,inline_quads=0;
    // Cumulative diagnostics; avoid logging every push-buffer packet.
    unsigned inline_packets=0,inline_reject_primitive=0,inline_reject_target=0,
             inline_reject_depth=0,inline_reject_format=0,inline_reject_coords=0;
    unsigned last_inline_words=0,last_inline_pos=0,last_inline_uv=0,last_inline_color=0;
    unsigned ui_rect_reordered=0,ui_reject_rotated=0,ui_reject_target=0,ui_reject_texture=0,ui_reject_surface=0,last_ui_format=0;
    bool front_end=true;
    void set_trace(FILE* f){trace_file_=f;}
    const HudSurfaces& hud_surfaces()const{return hud_surfaces_;}
    unsigned palette_rebuilds()const{return scene_.palette_rebuilds;}
    static uint32_t abgr(uint32_t c){return 0xff000000u|((c&255)<<16)|(c&0xff00)|((c>>16)&255);}
#ifdef TCNYC_USE_GXM
    NativeScene& native(){return scene_.native;}
    unsigned skin_batches()const{return scene_.skin_batches;}
    unsigned parallel_skin_vertices()const{return scene_.skin_vertices;}
    uint64_t grouped_prepare_us()const{return scene_.group_prepare_us;}
    unsigned grouped_serial()const{return scene_.group_serial;}
    unsigned grouped_skin_batches()const{return scene_.group_batches;}
    unsigned grouped_skin_packets()const{return scene_.group_packets;}
    unsigned grouped_skin_vertices()const{return scene_.group_vertices;}
#endif
    unsigned skinned()const{return reuse_?0:scene_.skinned;}
    unsigned triangles()const{return reuse_?0:scene_.triangles;}
    bool reuse_background(){
#ifdef TCNYC_USE_GXM
        if(native().active()&&!native().can_reuse())return false;
#endif
        if(!scene_.triangles||age_>=7)return false;
        reuse_=true;
        return true;
    }
    bool reused()const{return reuse_;}
    void end_frame(bool decoded){
#ifdef TCNYC_USE_GXM
        if(!decoded)native().finish(false);
#endif
        if(!decoded)age_=7;
        else if(reuse_)++age_;
        else age_=0;
        reuse_=false;
    }
    const auto& pixels(){resolve();return pixels_;}
    bool decode(vita_guest::PageTable& pages,uint32_t width,uint32_t height,uint32_t back,
                const uint32_t* words,size_t count,bool begin=true){
        if(!width||!height||width>960||height>544||!words)return false;
        // Never retain a borrowed guest mapping across submissions.
        world_binding_checked_=false;
        if(begin){
            if(!reuse_)scene_.begin();
            pending_=false;
            width_=width;height_=height;target_=back_=back;
            quads=textured=skipped=inline_quads=vertices_=primitive_=0;
            immediate_screen_=true;
            targets_used_=0;hud_surfaces_.begin();
#ifdef TCNYC_USE_GXM
            if(native().active())native().begin(reuse_,front_end);
            else
#endif
            if(reuse_){
                pixels_.resize(width*height);
                scene_.resolve(pixels_.data(),width,height);
            }else pixels_.assign(width*height,0xff000000);
        }else if(width_!=width||height_!=height)return false;
#ifdef TCNYC_USE_GXM
        size_t last_scene=0;
        if(front_end&&!reuse_&&native().active()){
            for(size_t k=0;k<count;){
                const auto header=words[k],n=(header>>18)&2047,m=header&0x1fff;
                if(n>count-k-1)return false;
                if(n&&(m==0x1810||m==0x1818))last_scene=k+1;
                k+=n+1;
            }
        }
#endif
        for(size_t i=0;i<count;){
            const uint32_t header=words[i++],n=(header>>18)&2047;
            if(n>count-i)return false;
            if(!n)continue;
            const uint32_t m=header&0x1fff,step=(header&0x40000000u)?0:4;
#ifdef TCNYC_USE_GXM
            scene_pass_=i<last_scene;
#endif
            if(m==0xb80)scene_.constants(words+i,n);
            else if(m==0xb00)scene_.program(words+i,n);
            else if(m==0x1810&&!step)world_arrays(pages,words+i,n);
            else if(m==0x1818&&inline_hud(pages,words+i,n)){}
            else if(m==0x1818&&target_!=back_)hud_surfaces_.invalidate(target_);
#ifdef TCNYC_USE_GXM
            else if(m==0x1818&&native().active()&&front_end&&!reuse_&&target_==back_&&
                    blending_&&blend_src_==0x302&&!scene_.depth_write){
                const auto* p=words+i;
                if(primitive_==6&&!enabled_&&blend_dst_==0x303&&fx_.wash(p,n,width,height)){
                    native().wash(p[4]);
                }else if(primitive_==8&&enabled_&&blend_dst_==1&&fx_.particles(p,n)){
                    BootTexture tex;
                    if(tex.bind(pages,offset_,format_,size_,stride_,palette_)&&tex.blocks&&tex.w<=128&&tex.h<=128)
                        native().particles(tex,scene_.transform(),p,n);
                }
            }
#endif
            else if(relevant(m,m+step*(n-1)))
                for(uint32_t j=0;j<n;++j)method(pages,m+step*j,words[i+j]);
            i+=n;
        }
        return true;
    }
#ifdef __vita__
    bool present(){
#ifdef TCNYC_USE_GXM
        if(native().active()){native().finish(true);return true;}
#endif
        resolve();
#ifdef TCNYC_USE_VITAGL
        if(present_gl())return true;
#endif
        auto*& dst=scanout_[next_];
        if(!dst){
            auto uid=sceKernelAllocMemBlock("tcnyc_fb",SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW,2<<20,nullptr);
            if(uid<0)return false;
            void* ptr=nullptr;
            if(sceKernelGetMemBlockBase(uid,&ptr)<0||!ptr){sceKernelFreeMemBlock(uid);return false;}
            dst=static_cast<uint32_t*>(ptr);std::fill_n(dst,960*544,0xff000000u);
        }
        const unsigned width=std::min(960u,width_*544/height_);
        std::array<uint16_t,960> columns;
        for(unsigned x=0;x<width;++x)columns[x]=uint16_t(x*width_/width);
        for(unsigned y=0;y<544;++y){
            auto* row=pixels_.data()+(y*height_/544)*width_;
            auto* out=dst+y*960+(960-width)/2;
            for(unsigned x=0;x<width;++x)out[x]=abgr(row[columns[x]]);
        }
        SceDisplayFrameBuf fb{};fb.size=sizeof(fb);fb.base=dst;fb.pitch=960;
        fb.pixelformat=SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;fb.width=960;fb.height=544;
        next_^=1;
        return sceDisplaySetFrameBuf(&fb,SCE_DISPLAY_SETBUF_NEXTFRAME)>=0;
    }
#endif
};
} // namespace tcnyc::vita
