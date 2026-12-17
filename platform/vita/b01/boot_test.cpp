#include "boot_texture_cache.h"
// SPDX-License-Identifier: MIT
// Synthetic test. Requires no guest executable or external data.
#include "boot_dispatch.h"
#include "boot_audio.h"
#include "boot_files.h"
#include <unistd.h>
#include "boot_present.h"
#include "boot_parallel.h"
#include "boot_matrix.h"
#include "kernel/crypto.h"
#include <cstdlib>
#include <cassert>
#include <cstring>
using namespace tcnyc::vita;

extern "C" [[noreturn]] void tcnyc_guest_fault(uint32_t,size_t){std::abort();}
uint8_t* x86_guest_span(uint8_t* base,uint32_t addr,size_t n){
    auto* p=reinterpret_cast<vita_guest::PageTable*>(base)->span(addr,n);
    assert(p);return p;
}
static uint32_t calls;
void x86_icall(X86Context& ctx,uint8_t* base,uint32_t fn){
    assert(fn==0x2000&&X86_MEM32(ctx.esp)==0);
    assert(X86_MEM32(ctx.esp+4)==calls+1);
    assert(X86_MEM32(ctx.esp+8)==0x3000);
    ++calls;ctx.eax=0;
}
int main(){
    {
        std::array<bool,TextureCachePolicy::sets> used{};
        unsigned distinct=0;
        for(unsigned i=0;i<4096;++i){
            const unsigned pos=TextureCachePolicy::set(i*64u);
            assert(pos%TextureCachePolicy::ways==0&&pos<TextureCachePolicy::entries);
            if(!used[pos/TextureCachePolicy::ways]){used[pos/TextureCachePolicy::ways]=true;++distinct;}
        }
        assert(distinct>450);
    }
    {
        SkinPalette palette;
        std::array<float,768> constants{};
        uint32_t rng=123;
        for(unsigned trial=0;trial<1000;++trial){
            for(auto& x:constants){rng=rng*1664525u+1013904223u;x=float(int(rng>>16)-32768)/4096.f;}
            palette.update(constants.data(),0,768);
            float xyz[3]={.3f,-.7f,1.2f};
            unsigned row=trial%190;
            auto result=palette.transform(row,xyz);
            for(unsigned j=0;j<3;++j){
                const auto* b=constants.data()+row*4+j*4;
                const float expected=((xyz[0]*b[0]+xyz[1]*b[1])+xyz[2]*b[2])+b[3];
                assert(std::abs(result[j]-expected)<.00002f);
            }
            constants[row*4+5]+=1.f;palette.update(constants.data(),row*4+5,row*4+6);
            auto changed=palette.transform(row,xyz);
            assert(std::abs(changed[1]-result[1]-xyz[1])<.00002f);
        }
    }
    {
        std::vector<uint8_t*> pages(1u<<20);
        std::array<uint8_t,4096> memory{};
        pages[1]=memory.data();
        vita_guest::PageTable table{pages.data()};
        X86Context ctx{};ctx.esp=0x1000;ctx.cf=1;
        const uint32_t args[4]={0,0x1300,0x1100,0x1200};
        std::memcpy(memory.data(),args,16);
        float lhs[16]={1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};
        float rhs[16]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
        std::memcpy(memory.data()+0x100,lhs,64);
        std::memcpy(memory.data()+0x200,rhs,64);
        assert(fast_matrix(ctx,reinterpret_cast<uint8_t*>(&table)));
        assert(!std::memcmp(memory.data()+0x300,lhs,64));
        assert(ctx.esp==0x1004&&ctx.eax==0x1300&&ctx.ecx==0x1100&&ctx.edx==0x1200&&ctx.cf==1);
        ctx.esp=0x1000;
        const uint32_t bad=0x1204;std::memcpy(memory.data()+4,&bad,4);
        assert(!fast_matrix(ctx,reinterpret_cast<uint8_t*>(&table)));
    }

    {
        SkyStrip sky;
        float m[16]{};m[11]=.1f;
        for(unsigned i=0;i<544;++i)sky.add(0,1,1,0x123456);
        assert(sky.valid(m)&&sky.vertices[0].color==0xff563412);
        sky.add(0,1,1,0);
        assert(!sky.valid(m));
        sky.count=0;sky.add(0,0,1,0);assert(sky.count>544);
    }
    {
        MeshCache mesh;
        uint8_t stream[14*256]{};
        auto decode=[](const uint8_t* p){return MeshPoint{float(p[0]),0,0,0,0};};
        assert(!mesh.get(stream,257,1,decode));
        assert(mesh.get(stream,256,1,decode)[255].x==0);
        assert(mesh.get(stream,256,1,decode)&&mesh.hits==1);
        stream[14*255]=7;
        assert(mesh.get(stream,256,1,decode)[255].x==7);
        assert(mesh.get(stream,256,2,decode)&&mesh.misses==3&&mesh.reused==256);
    }
    // Synthetic version 3 bank with one constant 16 kHz mono IMA block.
    BootAudio sfx;
    FILE* db=std::tmpfile();FILE* wb=std::tmpfile();
    assert(db&&wb);
    const uint32_t table[]={1,0,0x1234,4,0x00636261};
    uint32_t wave[35]={0x444e4257,3,40,40,80,24,0,0,104,36,0,1};
    wave[16]=24;wave[21]=(16000u<<5)|5;wave[23]=36;wave[26]=2000;
    assert(std::fwrite(table,sizeof table,1,db)==1&&std::fwrite(wave,sizeof wave,1,wb)==1);
    std::rewind(db);std::rewind(wb);
    assert(sfx.load(db,wb)&&sfx.count()==1);
    std::fclose(db);std::fclose(wb);
    int16_t samples[512]{};
    assert(!sfx.event(0x9876)&&!sfx.play(1)&&!sfx.mix(samples,256));
    assert(sfx.event(0x1234)&&sfx.mix(samples,256));
    for(unsigned i=0;i<512;++i)assert(samples[i]==(i<384?1000:0));
    assert(!sfx.mix(samples,256));
    for(unsigned i=0;i<32;++i)assert(sfx.play(0));
    assert(!sfx.play(0)&&sfx.mix(samples,256)&&samples[0]==6000);
    assert(BootPad::axis(0)==-32768&&BootPad::axis(255)==32767);
    for(int i=117;i<=138;++i)assert(BootPad::axis(i)==0);
    {
        JoinBackoff b;assert(b.available());b.observe(100);assert(b.available());
        b.observe(2000);assert(b.slow==1&&b.worst==2000);
        for(unsigned i=0;i<16;++i)assert(!b.available());
        assert(b.available());
        struct V {float x,y,u,v;};
        std::array<V,4> q{{{0,0,0,0},{10,0,1,0},{10,10,1,1},{0,10,0,1}}};
        assert(normalize_rect(q)&&q[1].x==0&&q[1].y==10&&q[1].v==1&&q[3].u==1);
        q[2].x=9;assert(!normalize_rect(q));
    }
    for(unsigned n:{1u,31u,32u,33u,128u,255u,256u}){
        WorkClaims claims(n,32);
        unsigned first,last,covered=0;
        while(claims.claim(first,last)){
            assert(first==covered&&last>first&&last<=n);
            covered=last;
        }
        assert(covered==n&&!claims.claim(first,last));
    }
    assert(TextureRanges::lanes(4096,64,3)==1);
    assert(TextureRanges::lanes(262144,256,3)==4);
    for(unsigned helpers=0;helpers<=3;++helpers)for(unsigned rows=1;rows<302;++rows){
        const auto lanes=TextureRanges::lanes(300000,rows,helpers);
        assert(lanes>=1&&lanes<=helpers+1&&lanes<=rows);
        unsigned done=0;
        for(unsigned i=0;i<lanes;++i){
            const auto begin=TextureRanges::cut(rows,i,lanes);
            const auto end=TextureRanges::cut(rows,i+1,lanes);
            assert(begin==done&&end>begin);
            done=end;
        }
        assert(done==rows);
    }
    for(unsigned n=3;n<=12;++n){
        unsigned v[24]{};
        for(unsigned i=0;i<n;++i)v[i]=i+1;
        unsigned next=n+StripJoin::padding(n);
        assert(next%2==0);
        for(unsigned i=0;i<4;++i)v[next+i]=100+i;
        StripJoin::connect(v+n,n,v[n-1],v[next]);
        for(unsigned i=n;i<next+2;++i)
            assert(v[i]==v[i-1]||v[i-1]==v[i-2]||v[i]==v[i-2]);
        assert(v[n-1]==n&&v[next]==100&&v[next+1]==101&&v[next+2]==102);
    }
    auto full=VitaViewport::overlay(0,480,640,0,640,480);
    auto bar=VitaViewport::overlay(640,68,0,0,640,480);
    auto half=VitaViewport::overlay(320,0,640,480,640,480);
    auto label=VitaViewport::overlay(100,100,500,150,640,480);
    assert(full.dx==0&&full.sx*640==960&&full.sy*480==544);
    assert(bar.dx==0&&bar.sx==full.sx&&bar.sy==full.sy);
    assert(half.dx==0&&half.sx*320==480);
    assert(label.dx>100&&label.sx==label.sy);
    assert(std::abs(VitaViewport::projection(.75f)*.75f-VitaViewport::projection(1))<.00001f);
    InlineFx fx;
    for(unsigned i=0;i<16;++i)fx.state(0x1760+4*i,2);
    fx.state(0x1760,0x32);fx.state(0x1768,0x22);fx.state(0x176c,0x40);
    {
        InlineFx hud;
        for(unsigned i=0;i<16;++i)hud.state(0x1760+4*i,2);
        hud.state(0x1760,0x42);hud.state(0x1768,0x22);hud.state(0x176c,0x40);
        assert(hud.screen_stride(true)==7&&hud.screen_stride(false)==0);
        uint32_t q[28]{};
        for(unsigned i=0;i<4;++i){q[i*7+3]=0x3f800000;q[i*7+6]=0xffffffff;}
        assert(hud.screen_quad(q,7,640,480));
        q[3]=0;assert(!hud.screen_quad(q,7,640,480));q[3]=0x3f800000;
        q[13]=0;assert(!hud.screen_quad(q,7,640,480));
        q[13]=0xffffffff;q[4]=0x7fc00000;assert(!hud.screen_quad(q,7,640,480));
    }
    uint32_t lights[24]{};
    assert(fx.particles(lights,24)&&!fx.particles(lights,23));
    lights[0]=0x7fc00000;
    assert(!fx.particles(lights,24));
    lights[0]=0;lights[11]=0xff;
    assert(!fx.particles(lights,24));
    assert(InlineFx::premultiply(0x80ff0000u)==128);
    assert(InlineFx::premultiply(0x0000ffffu)==0);
    fx.state(0x1760,0x42);fx.state(0x1768,2);
    uint32_t wash[20]{};
    for(unsigned i=0;i<4;++i){
        float xyzw[]={i<2?-.5f:639.5f,i%2?-.5f:479.5f,0,1};
        std::memcpy(wash+5*i,xyzw,16);
    }
    assert(fx.wash(wash,20,640,480)&&!fx.wash(wash,19,640,480));
    assert(!fx.wash(wash,20,640,481));
    BootPad controller;
    std::array<uint8_t,18> input{};
    controller.rear_contact(input,960,220);
    controller.rear_contact(input,400,540);
    controller.rear_contact(input,300,0);
    assert(!input[0]&&!input[6]&&!input[7]);
    input[0]=0x10;
    controller.rear_contact(input,300,220);
    assert(input[7]==255&&!input[6]);
    controller.rear_contact(input,1500,220);
    controller.rear_contact(input,300,850);
    assert(input[6]==255&&input[0]==0x50);
    controller.rear_contact(input,1500,850);
    assert(input[0]==0xd0);
    std::vector<uint8_t*> pages(vita_guest::PageTable::page_count);
    vita_guest::PageTable ram{pages.data()};
    auto* base=reinterpret_cast<uint8_t*>(&ram);
    alignas(4096) std::array<uint8_t,0x10000> memory{};
    assert(ram.map(0x80000000,memory.data(),memory.size()));
    BootObjects objects;
    uint32_t body=0;
    assert(objects.add(base,0x4000,BootObjects::file_type)==0x4000);
    assert(objects.reference(0x4000,BootObjects::thread_type,0,body)==BootObjects::mismatch);
    assert(objects.reference(0x4000,BootObjects::file_type,0,body)==0);
    objects.close(0x4000);
    assert(!objects.find(0x4000)&&objects.find(body,true));
    assert(objects.add(base,0x4000,BootObjects::file_type)==0x4000);
    assert(objects.find(0x4000)->body!=body);
    assert(objects.drop(body)&&!objects.drop(body));
    X86Context ctx{};ctx.esp=0x8000fff0;ctx.eax=77;
    BootApcs queue;
    for(unsigned i=1;i<=64;++i)assert(queue.queue(0x2000,i,0x3000));
    assert(queue.full()&&!queue.queue(1,2,3));
    assert(queue.drain(ctx,base)==64&&calls==64&&ctx.eax==77&&ctx.esp==0x8000fff0);
    assert(!queue.drain(ctx,base));
    BootTexture tex;
    for(unsigned w:{1u,2u,8u,32u})for(unsigned h:{1u,4u,16u,64u})
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
            unsigned vita=BootTexture::morton(y,x,h,w);
            assert(BootTexture::palette_index(vita,std::min(w,h))==BootTexture::morton(x,y,w,h));
        }
    for(unsigned fmt:{0x12u,0x1du,0x1eu,0x1fu}){
        for(unsigned j=0;j<80;++j)memory[0x6000+j]=uint8_t(17*j+33);
        assert(tex.bind(ram,0x6000,fmt<<8,(9u<<16)|2,40<<16));
        uint32_t row[10]={};
        tex.expand_row(row,1);
        for(unsigned j=0;j<9;++j)assert(row[j]==tex.sample(j,1));
        assert(row[9]==0);
    }
    memory[1]=0xf8;
    assert(tex.bind(ram,0,0x02210c29,0,0)&&tex.sample(0,0)==0xffff0000);
    assert(!tex.bind(ram,0x10000,0x02210c29,0,0));
    assert(BootPresenter::abgr(0x80112233)==0xff332211);
    BootScene world;
    const uint32_t uv_mul[]={0,0x0056641b,0x29427800,0x2f000000};
    const uint32_t uv_constants[]={0,0x3f800000,0x41c00000,0x3f000000};
    world.state(0x1ea4,179);world.constants(uv_constants,4);
    assert(world.uv_scale()==1);
    world.state(0x1e9c,0);world.program(uv_mul,2);world.program(uv_mul+2,2);
    assert(world.uv_scale()==24);
    world.state(0x1e9c,0);
    assert(world.uv_scale()==1);
    const uint32_t uv_dual[]={0,0x0656641b,0x29427bff,0x1f280000};
    world.program(uv_dual,4);
    assert(world.uv_scale()==24);
    world.state(0x1ea4,179);
    const uint32_t invalid_uv[]={0,0,0x7fc00000,0};
    world.constants(invalid_uv,4);
    assert(world.uv_scale()==1);
    {
        BootPresenter hud;
        std::vector<uint32_t> packet={0x401760};
        for(unsigned i=0;i<16;++i)packet.push_back(i==0?0x42:i==3?0x40:2);
        for(uint32_t v:{0x4035cu,0u,0x417fcu,8u,0x40501818u})packet.push_back(v);
        for(unsigned i=0;i<4;++i){
            const float xyzw[]={i<2?0.f:2.f,i==1||i==2?2.f:0.f,0.f,1.f};
            uint32_t bits[4];std::memcpy(bits,xyzw,sizeof bits);
            packet.insert(packet.end(),bits,bits+4);packet.push_back(0xff123456);
        }
        assert(hud.decode(ram,2,2,0,packet.data(),packet.size()));
        assert(hud.inline_quads==1&&hud.pixels()[3]==0xff123456);
        assert(hud.inline_packets==1&&!hud.inline_reject_format&&!hud.inline_reject_coords);
    }
    {
        BootPresenter hud;hud.front_end=false;
        // Horizontal-first vertex submission with verified XYZRHW.
        const uint32_t p[]={0x4035c,0,0x417fc,8,0x4194c,0xff123456,
            0x101518,0,0,0,0x3f800000,
            0x101518,0x40000000,0,0,0x3f800000,
            0x101518,0x40000000,0x40000000,0,0x3f800000,
            0x101518,0,0x40000000,0,0x3f800000};
        assert(hud.decode(ram,2,2,0,p,sizeof p/4));
        assert(hud.ui_rect_reordered==1&&hud.quads==1&&hud.pixels()[3]==0xff123456);
        auto invalid=std::array<uint32_t,sizeof p/4>{};
        std::copy(std::begin(p),std::end(p),invalid.begin());
        invalid[10]=0; // W=0, not a verified screen-space quad
        BootPresenter unsafe;unsafe.front_end=false;
        assert(unsafe.decode(ram,2,2,0,invalid.data(),invalid.size()));
        assert(unsafe.ui_rect_reordered==0&&unsafe.quads==0);
    }
    {
        HudSurface s;
        assert(!s.clear(4u<<16,4u<<16,0x208,16,3u<<16,3u<<16,0xf0,0));
        assert(s.clear(4u<<16,4u<<16,0x108,16,3u<<16,3u<<16,0xf0,0xff123456));
        assert(s.valid&&s.pixels.size()==16&&s.pixels[15]==0xff123456);
        assert(!s.clear(4u<<16,4u<<16,0x108,16,2u<<16,3u<<16,0xf0,0));
        assert(!s.valid);
        BootPresenter hud;hud.front_end=false;
        const uint32_t commands[]={
            0x140200,4u<<16,4u<<16,0x108,16,0x8000,
            0x81d98,3u<<16,3u<<16,0x81d90,0,0xf0,
            0x4030c,0,0x4035c,0,0x40304,0,0x41b0c,0,
            0x417fc,8,0x4194c,0xff123456,
            0x101518,0,0,0,0x3f800000,0x101518,0,0x40800000,0,0x3f800000,
            0x101518,0x40800000,0x40800000,0,0x3f800000,0x101518,0x40800000,0,0,0x3f800000};
        assert(hud.decode(ram,4,4,0,commands,std::size(commands)));
        const auto& surfaces=hud.hud_surfaces();
        assert(surfaces.used==1&&surfaces.surfaces[0].valid&&surfaces.surfaces[0].quad_count==1);
        assert(surfaces.surfaces[0].pixels[15]==0xff123456);
        const uint32_t compose[]={0x40210,0,0x81b00,0x8000,0x1229,0x41b0c,0x40000000,
            0x41b10,16u<<16,0x41b1c,(4u<<16)|4,0x417fc,8,0x4194c,0x80808080,
            0x818c8,0,0,0x101518,0,0,0,0x3f800000,
            0x818c8,0,0x40800000,0x101518,0,0x40800000,0,0x3f800000,
            0x818c8,0x40800000,0x40800000,0x101518,0x40800000,0x40800000,0,0x3f800000,
            0x818c8,0x40800000,0,0x101518,0x40800000,0,0,0x3f800000};
        assert(hud.decode(ram,4,4,0,compose,std::size(compose),false));
        assert(surfaces.restored==1&&hud.pixels()[15]==0xff123456);
        const uint32_t unknown[]={0x40210,0x8000,0x417fc,6,0x41810,0x02000000};
        assert(hud.decode(ram,4,4,0,unknown,std::size(unknown),false));
        assert(!surfaces.surfaces[0].valid);
    }
    BootPresenter renderer;
    const uint32_t p[]={0x417fc,8,0x4194c,0xff123456,
        0x101518,0,0,0,0,0x101518,0,0x40000000,0,0,
        0x101518,0x40000000,0x40000000,0,0,0x101518,0x40000000,0,0,0};
    assert(!renderer.decode(ram,2,2,0,p,1));
    assert(renderer.decode(ram,2,2,0,p,14));
    assert(renderer.decode(ram,2,2,0,p+14,10,false));
    assert(renderer.quads==1&&renderer.pixels()[3]==0xff123456);
    // One BC1 triangle with a split constant upload crossing the c188 boundary.
    int16_t pos[3][7]={{-32767,32767},{32767,32767},{-32767,-32767}};
    std::memcpy(memory.data()+0x1000,pos,sizeof pos);
    constexpr unsigned one=0x3f800000;
    const uint32_t packet[]={
        0x41720,0x1000,0x41760,0xe31,0x41ea4,187,
        0x200b80,0,0,0,0,one,0,0,0,0x300b80,0,one,0,0,0,0,one,0,0,0,0,one,
        0x81b00,0,0x02210c29,0x41b0c,0x40000000,
        0x417fc,6,0x41810,0x02000000};
    assert(!renderer.reuse_background());
    assert(renderer.decode(ram,4,4,0,packet,std::size(packet)));
    assert(renderer.triangles()==1&&renderer.pixels()[0]==0xffff0000);
    renderer.end_frame(true);
    for(int i=0;i<7;++i){
        assert(renderer.reuse_background());
        // Draw the overlay only on the first reuse. Its pixels must not stick.
        assert(renderer.decode(ram,4,4,0,p,i?0:std::size(p)));
        assert(renderer.pixels()[0]==(i?0xffff0000:0xff123456));
        assert(!renderer.triangles());
        renderer.end_frame(true);
    }
    assert(!renderer.reuse_background());
    assert(renderer.decode(ram,4,4,0,p,0)&&renderer.pixels()[0]==0xff000000);
    // BC3 opaque RGB with zero alpha. A ONE/ZERO pass must keep the red
    // surface. An alpha-tested pass with identical texture must reject it.
    memory[9]=0xf8;
    auto pass=[&](unsigned test,unsigned src,unsigned dst){
        const uint32_t state[]={0x80300,test,1,0x80344,src,dst,
            0x41b04,0x02210f29,0x417fc,6,0x41810,0x02000000};
        assert(renderer.decode(ram,4,4,0,state,std::size(state)));
        return renderer.pixels()[0];
    };
    assert(pass(0,1,0)==0xffff0000);
    assert(pass(1,1,0)==0xff000000);
    assert(pass(0,0x302,0x303)==0xff000000);
    assert(pass(0,1,0)==0xffff0000);
    memory[9]=0;
    // P8 uses x-first Morton addressing, including non-square textures.
    assert(BootTexture::morton(3,1,8,4)==7);
    assert(BootTexture::morton(7,3,8,4)==31);
    const uint32_t green=0xff00ff00;
    memory[0x2000]=42;
    std::memcpy(memory.data()+0x3000+42*4,&green,4);
    assert(!tex.bind(ram,0x2000,0x02210b29,0,0,0));
    assert(!tex.bind(ram,0x2000,0x02210b29,0,0,0xff00));
    assert(tex.bind(ram,0x2000,0x02210b29,0,0,0x3000)&&tex.sample(0,0)==green);
    // Two equal transforms with different weights. Neither contributes
    // enough on its own to cover the upper-left sample.
    float points[3][5]={{-1,1},{1,1},{-1,-1}};
    std::memcpy(memory.data()+0x4000,points,sizeof points);
    for(int j=0;j<3;++j){
        const int16_t rows[4]={-96,-93,-96,-96};
        auto* data=memory.data()+0x5000+12*j;
        std::memcpy(data,rows,8);data[8]=128;data[9]=127;
    }
    const uint32_t actor[]={
        0x41720,0x4000,0x8172c,0x5000,0x5008,0x41760,0x1432,0x8176c,0xc45,0xc44,
        0x41ea4,0,0x600b80,one,0,0,0,0,one,0,0,0,0,one,0,one,0,0,0,0,one,0,0,0,0,one,0,
        0x81b00,0x2000,0x02210b29,0x41b20,0x3000,0x417fc,6,0x41810,0x02000000};
    assert(renderer.decode(ram,4,4,0,actor,std::size(actor)));
    assert(renderer.skinned()==3&&renderer.pixels()[0]==green);
    const uint32_t grouped[]={0x417fc,6,0x40081810,0x02000000,0x02000000};
    assert(renderer.decode(ram,4,4,0,grouped,std::size(grouped)));
    assert(renderer.skinned()==6&&renderer.pixels()[0]==green);
    const uint32_t additive[]={0x40304,1,0x40348,1,0x417fc,6,0x41810,0x02000000};
    assert(renderer.decode(ram,4,4,0,additive,std::size(additive)));
    assert(renderer.skinned()==0&&renderer.pixels()[0]==0xff000000);
    assert(BootFiles::is_mission("D:/Data/Missions/INTRO.exm"));
    assert(BootFiles::is_mission("D:\\DATA\\MISSIONS\\B.EXM"));
    assert(!BootFiles::is_mission("ux0:data/TrueCrimeNYC/Data/Missions/gLObaL.EXM"));
    assert(!BootFiles::is_mission("D:/Data/Missions/Mision0.exm"));
    assert(!BootFiles::is_mission("D:/Data/City/Brick_NYC.exm"));
    uint8_t sha[116]{},digest[20]{};
    crypto::ShaInit(sha);crypto::ShaUpdate(sha,reinterpret_cast<const uint8_t*>("abc"),3);
    crypto::ShaFinal(sha,digest);
    assert(digest[0]==0xa9&&digest[19]==0x9d);
    // Match the sector-rounded request and short EOF of the first wave bank.
    char temp[]="/tmp/tcnyc-XXXXXX";
    assert(mkdtemp(temp));
    std::string path=std::string(temp)+"/bank.bin";
    std::vector<uint8_t> expected(2023196),output(1986560+2,0xee);
    for(size_t i=0;i<expected.size();++i)expected[i]=uint8_t(i*37+13);
    FILE* fp=std::fopen(path.c_str(),"wb");assert(fp);
    assert(std::fwrite(expected.data(),1,expected.size(),fp)==expected.size());std::fclose(fp);
    BootFiles files;files.root_from_xbe(path.c_str());
    uint32_t h=0,done=0;bool created=false;std::string resolved;
    assert(!files.open("D:/BANK.BIN",0,0x80000000,0x48,1,h,resolved,created));
    assert(!files.read(h,output.data()+1,1986560,true,36864,done));
    assert(done==1986332&&output[0]==0xee&&output[done+1]==0xee);
    assert(!std::memcmp(output.data()+1,expected.data()+36864,done));
    assert(!files.read(h,output.data(),32768,true,2048,done)&&done==32768);
    assert(files.cached_bytes()==65536&&files.hits()==0&&files.misses()==1);
    assert(!files.read(h,output.data(),2048,true,2048,done)&&done==2048);
    assert(files.hits()==1&&!std::memcmp(output.data(),expected.data()+2048,done));
    assert(!files.read(h,output.data(),4096,false,0,done)&&done==4096);
    assert(!std::memcmp(output.data(),expected.data()+4096,done));
    files.trim_cache(1);
    assert(files.cached_bytes()<=65536u);
    files.release_cache();
    assert(!files.cached_bytes());
    assert(files.close(h));std::remove(path.c_str());rmdir(temp);
    std::puts("B40 scene cache, streaming, object lifetime, APC queue, texture, split batch and SHA tests passed");
}
