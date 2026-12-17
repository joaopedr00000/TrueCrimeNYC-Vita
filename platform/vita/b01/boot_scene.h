// SPDX-License-Identifier: MIT
#pragma once
#include "cpu/vita_guest_memory.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>
#include "boot_mesh.h"
#include "boot_skin.h"
#include "boot_gxm.h"

namespace tcnyc::vita {
// Low-resolution fallback for the NTSC packed world meshes. The static
// world pass supplies a row-major object-to-clip matrix in c188..c191.
// The second stream of 0x1432 contains four relative palette rows and weights.
class BootScene {
    static constexpr int width=192,height=144;
    struct V {float x,y,q,u,v;};
    std::array<V,2> prev_{};
    unsigned run_=0;
    uint32_t vertex_=0,format_=0,constant_=0;
    std::array<float,192*4> constants_{};
    SkinPalette skin_palette_;
    unsigned skin_dirty_first_=768,skin_dirty_end_=0;
    void prepare_skin_palette(){
        if(skin_dirty_first_>=skin_dirty_end_)return;
        skin_palette_.update(constants_.data(),skin_dirty_first_,skin_dirty_end_);
        skin_dirty_first_=768;skin_dirty_end_=0;
        ++palette_rebuilds;
    }
    uint32_t indices_=0,weights_=0,index_fmt_=0,weight_fmt_=0;
    const float* matrix()const{return constants_.data()+188*4;}
    bool scale_uv_=false;
    unsigned instruction_word_=0;
    uint32_t instruction_[4]{};
    using Point=MeshPoint;
    Point unpack(const uint8_t* p,const uint8_t* skin)const{
        int16_t uv[2];
        std::memcpy(uv,p+(skin?16:10),4);
        constexpr float snorm=1.f/32767.f;
        Point v{0,0,0,uv[0]*snorm,uv[1]*snorm};
        if(!skin){
            const float scale=uv_scale();
            v.u*=scale;v.v*=scale;
            int16_t xyz[3];std::memcpy(xyz,p,6);
            v.x=xyz[0]*snorm;v.y=xyz[1]*snorm;v.z=xyz[2]*snorm;
            return v;
        }
        float xyz[3];std::memcpy(xyz,p,12);
        int16_t rows[4];std::memcpy(rows,skin,8);
        // ARL v3 indexes c[a0+96..98]. v4 is a normalized byte vector.
        SkinVec accum{};
        for(int k=0;k<4;++k){
            if(!skin[8+k])continue;
            int row=96+rows[k];
            if(row<0||row>189)continue;
            const float w=skin[8+k]*(1.f/255.f);
            accum=accum+w*skin_palette_.transform(unsigned(row),xyz);
        }
        v.x=accum[0];v.y=accum[1];v.z=accum[2];
        return v;
    }
#ifdef TCNYC_USE_GXM
    std::array<Point,2> tail_{};
#endif
    std::vector<float> depth_;
    std::vector<uint32_t> color_;
    V project(const Point& v)const{
        const float x=v.x,y=v.y,z=v.z;
        const auto* matrix_=matrix();
        auto dot=[&](int i){return x*matrix_[i]+y*matrix_[i+1]+z*matrix_[i+2]+matrix_[i+3];};
        float w=dot(12);
        if(!(w>0.005f&&w<1e5f))return {};
        const float q=1/w;
        return {(1+dot(0)*q)*(width/2),(1-dot(4)*q)*(height/2),q,
                v.u*q,v.v*q};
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
        const float inv_area=1.f/area;
        const float du=dy2*inv_area,dv=-dy1*inv_area;
        for(int y=top;y<=bottom;++y){
            const auto k=y*width;
            const float xoff=left+.5f-a.x,yoff=y+.5f-a.y;
            float u=(xoff*dy2-yoff*dx2)*inv_area,v=(yoff*dx1-xoff*dy1)*inv_area;
            for(int x=left;x<=right;++x,u+=du,v+=dv){
                if(u<0||v<0||u+v>1)continue;
                const float w=1-u-v;
                const float q=a.q*w+b.q*u+c.q*v;
                if(!(q>depth_[k+x]))continue;
                const float inv_q=1.f/q;
                float s=(a.u*w+b.u*u+c.u*v)*inv_q,t=(a.v*w+b.v*u+c.v*v)*inv_q;
                // Wrap after interpolation, including negative tiled coordinates.
                if(!(s>=-65536&&s<=65536&&t>=-65536&&t<=65536))continue;
                s-=float(int(s));t-=float(int(t));
                const auto col=tex.sample(s<0?s+1:s,t<0?t+1:t);
                if(!opaque&&(col>>24)<96)continue;
                color_[k+x]=col|0xff000000u;
                if(depth_write)depth_[k+x]=q;
            }
        }
    }
public:
#ifdef TCNYC_USE_GXM
    NativeScene native;
    const float* transform()const{return matrix();}
#endif
    unsigned triangles=0,skinned=0,palette_rebuilds=0;
#ifdef TCNYC_USE_GXM
    unsigned skin_batches=0,skin_vertices=0,group_batches=0,group_packets=0,group_vertices=0;
    uint64_t group_prepare_us=0;
    unsigned group_serial=0;
#endif
    bool depth_write=true,opaque=false;
    void begin(){
        triangles=skinned=run_=0;
#ifdef TCNYC_USE_GXM
        if(native.active())return;
#endif
        color_.assign(width*height,0xff000000u);
        depth_.assign(width*height,0);
    }
    void reset_strip(){run_=0;}
    // NTSC world programs multiply v2.xy by c179.zz. Other variants
    // use v2 as unscaled data. Recognize the multiply, including dual issue.
    void program(const uint32_t* data,unsigned n){
        if(scale_uv_)return; // Only this flag survives until the next program.
        auto scaled=[](uint32_t a,uint32_t b,uint32_t d){
            return (a&0x1ffffffu)==0x56641bu&&(b&0x0ff81800u)==0x09401800u&&
                   !(d&2u)&&((d>>24)&12)==12;
        };
        if(instruction_word_){
            while(n&&instruction_word_<4){instruction_[instruction_word_++]=*data++;--n;}
            if(instruction_word_<4)return;
            instruction_word_=0;
            if(scaled(instruction_[1],instruction_[2],instruction_[3])){scale_uv_=true;return;}
        }
        // Inspect whole instructions in the push buffer without copying each word.
        while(n>=4){
            if(scaled(data[1],data[2],data[3])){scale_uv_=true;return;}
            data+=4;n-=4;
        }
        while(n){instruction_[instruction_word_++]=*data++;--n;}
    }
    float uv_scale()const{
        const float factor=constants_[179*4+2];
        return scale_uv_&&factor>0.f&&factor<=32768.f?factor:1.f;
    }
    void state(uint32_t m,uint32_t value){
        if(m==0x1e9c){scale_uv_=false;instruction_word_=0;}
        if(m==0x1720)vertex_=value;
        if(m==0x172c)indices_=value;
        if(m==0x1730)weights_=value;
        if(m==0x176c)index_fmt_=value;
        if(m==0x1770)weight_fmt_=value;
        if(m==0x1760)format_=value;
        if(m==0x1ea4)constant_=(value&255)*4;
    }
    void constants(const uint32_t* data,uint32_t count){
        const auto first=constant_;
        const auto end=std::min(192u*4,constant_+count);
        if(first<end){
            std::memcpy(constants_.data()+first,data,4*(end-first));
            skin_dirty_first_=std::min(skin_dirty_first_,first);
            skin_dirty_end_=std::max(skin_dirty_end_,end);
        }
        constant_+=count;
    }
    struct VertexSource {const uint8_t* p=nullptr;const uint8_t* skin=nullptr;unsigned n=0,stride=0;bool animated=false;};
    VertexSource source(vita_guest::PageTable& pages,uint32_t value)const{
        VertexSource s;
        const bool animated=(format_&0xffff)==0x1432;
        if(!animated&&(format_&0xffff)!=0xe31)return s;
        const unsigned start=value&0xffffff,n=1+(value>>24),stride=animated?20:14;
        auto stream=[&](uint32_t va,unsigned step)->const uint8_t*{
            const uint64_t address=uint64_t(va)+step*start;
            if(address+step*n>(192u<<20))return nullptr;
            return pages.span(0x80000000u+uint32_t(address),step*n);
        };
        auto* p=stream(vertex_,stride);
        const auto* skin=animated?stream(indices_,12):nullptr;
        if(!p||(animated&&(!skin||weights_!=indices_+8||(index_fmt_&65535)!=0xc45||
                          (weight_fmt_&65535)!=0xc44)))return s;
        return {p,skin,n,stride,animated};
    }
    template<class Texture>
    void arrays(vita_guest::PageTable& pages,uint32_t value,const Texture& tex,[[maybe_unused]] const Point* prepared=nullptr){
        const auto s=source(pages,value);
        if(!s.p||!tex.src||!tex.world()){run_=0;return;}
        const auto* p=s.p;const auto* skin=s.skin;
        const auto n=s.n,stride=s.stride;const bool animated=s.animated;
        if(animated){prepare_skin_palette();skinned+=n;}
#ifdef TCNYC_USE_GXM
        if(native.active()){
            const auto prefix=std::min(run_,2u);
            // Immutable guest vertex streams and palette during this synchronous draw.
            // Decode into ordinary RAM; only the render thread writes the GPU arena.
            std::array<Point,256> skin_points;
            const Point* cached=animated?prepared:native.mesh.get(p,n,uv_scale(),
                [this](const uint8_t* src){return unpack(src,nullptr);});
            if(animated&&!prepared&&n>=224){
                // Skin weights vary widely; use a shared claim queue rather than
                // letting the slowest equal-size slice dictate the join time.
                WorkClaims claims(n,64);
                native.pool.split(n*1024u,n,[&](unsigned,unsigned){
                    unsigned first,last;
                    while(claims.claim(first,last))
                        for(unsigned j=first;j<last;++j)skin_points[j]=unpack(p+j*stride,skin+12*j);
                },1,true);
                cached=skin_points.data();++skin_batches;skin_vertices+=n;
            }
            auto decode_point=[&](unsigned i){
                if(i<prefix)return tail_[2-prefix+i];
                const auto j=i-prefix;
                if(cached)return cached[j];
                return unpack(p+j*stride,skin?skin+12*j:nullptr);
            };
            const unsigned total=prefix+n;
            const auto last=decode_point(total-1);
            const auto previous=total>=2?decode_point(total-2):Point{};
            // Avoid recalculating skinning for the two strip carry vertices.
            auto point=[&](unsigned i){
                if(i==total-1)return last;
                if(total>=2&&i==total-2)return previous;
                return decode_point(i);
            };
            native.strip(tex,matrix(),total,point,depth_write,opaque,cached,prefix);
            if(total>2)triangles+=total-2;
            if(total>=2)tail_[0]=previous;
            tail_[1]=last;run_+=n;
            return;
        }
#endif
        for(unsigned i=0;i<n;++i){
            const auto v=project(unpack(p+i*stride,skin?skin+12*i:nullptr));
            if(run_>=2)triangle(prev_[0],prev_[1],v,tex);
            prev_[0]=prev_[1];prev_[1]=v;++run_;
        }
    }
    // NV097 DRAW_ARRAYS non-incrementing packets share the same vertex
    // streams, matrix palette, texture and render state. Decode multiple
    // packets concurrently, then submit in original order (including tails).
#ifdef TCNYC_USE_GXM
    // Two persistent CPU-side buffers, not guest stack or CDRAM.
    // Both are read-only to submission once their preparation joins.
    struct PreparedGroup {
        static constexpr unsigned capacity=4;
        struct Chunk {unsigned packet,offset;};
        std::array<VertexSource,capacity> streams{};
        std::array<std::array<Point,256>,capacity> points{};
        std::array<Chunk,capacity*8> chunks{};
        unsigned base=0,count=0,vertices=0,tasks=0;
        bool prepared=false;
    };
    std::array<PreparedGroup,2> prepared_groups_{};
#endif
    template<class Texture>
    void arrays_group(vita_guest::PageTable& pages,const uint32_t* values,unsigned count,const Texture& tex){
#ifdef TCNYC_USE_GXM
        if(native.active()&&(format_&0xffff)==0x1432&&count>=2){
            prepare_skin_palette();
            auto load=[&](PreparedGroup& g,unsigned base,unsigned k){
                g.base=base;g.count=k;g.vertices=g.tasks=0;g.prepared=false;
                for(unsigned j=0;j<k;++j){
                    auto& s=g.streams[j];s=source(pages,values[base+j]);
                    g.vertices+=s.n;
                    for(unsigned v=0;v<s.n;v+=32)g.chunks[g.tasks++]={j,v};
                }
            };
            auto decode=[&](PreparedGroup& g,WorkClaims& claims){
                unsigned first,last;
                while(claims.claim(first,last))for(unsigned i=first;i<last;++i){
                    const auto c=g.chunks[i];const auto& s=g.streams[c.packet];
                    for(unsigned v=c.offset;v<std::min(s.n,c.offset+32);++v)
                        g.points[c.packet][v]=unpack(s.p+v*s.stride,s.skin+12*v);
                }
            };
            auto mark=[&](PreparedGroup& g){
                g.prepared=true;++group_batches;group_packets+=g.count;group_vertices+=g.vertices;
            };
            auto submit_group=[&](PreparedGroup& g){
                if(!g.prepared)++group_serial;
                for(unsigned j=0;j<g.count;++j)
                    arrays(pages,values[g.base+j],tex,g.prepared&&g.streams[j].p?g.points[j].data():nullptr);
            };
            auto& first=prepared_groups_[0];
            unsigned k=count<=4?count:std::min(4u,count/2);
            load(first,0,k);
            if(first.vertices>=256){
                const auto begin=std::chrono::steady_clock::now();
                WorkClaims claims(first.tasks,1);
                native.pool.split(first.vertices*1024u,first.tasks,[&](unsigned,unsigned){decode(first,claims);});
                group_prepare_us+=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-begin).count();
                mark(first);
            }
            unsigned slot=0,base=k;
            while(base<count){
                auto& current=prepared_groups_[slot];
                auto& next=prepared_groups_[slot^1];
                k=std::min(4u,count-base);load(next,base,k);
                if(next.vertices>=128&&next.tasks){
                    WorkClaims claims(next.tasks,1);
                    auto prep=[&](){decode(next,claims);};
                    native.pool.overlap(next.vertices*1024u,next.tasks,prep,[&](){submit_group(current);});
                    mark(next);
                }else submit_group(current);
                slot^=1;base+=k;
            }
            submit_group(prepared_groups_[slot]);
            return;
        }
#endif
        for(unsigned j=0;j<count;++j)arrays(pages,values[j],tex);
    }
    void resolve(uint32_t* dst,unsigned w,unsigned h)const{
        if(!w||w>960||!h||color_.empty())return;
        std::array<uint16_t,960> columns;
        for(unsigned x=0;x<w;++x)columns[x]=uint16_t(x*width/w);
        unsigned last=height;
        for(unsigned y=0;y<h;++y,dst+=w){
            const unsigned sy=y*height/h;
            if(sy==last){std::memcpy(dst,dst-w,w*4);continue;}
            const auto* src=color_.data()+sy*width;
            for(unsigned x=0;x<w;++x)dst[x]=src[columns[x]];
            last=sy;
        }
    }
};
} // namespace tcnyc::vita
