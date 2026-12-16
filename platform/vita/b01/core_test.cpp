// SPDX-License-Identifier: MIT
#include "core.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
using namespace tcnyc::vita;
static unsigned checks=0;
#define CHECK(x) do { ++checks; if(!(x)){std::fprintf(stderr,"FAIL line=%d %s\n",__LINE__,#x);return 1;} } while(0)
int main(){
    std::array<uint8_t,4096> a{},b{},c{}; FastMemory m;
    CHECK(m.map(0x80000000,a.data(),a.size())); CHECK(m.map(0xf0000000,a.data(),a.size()));
    CHECK(m.map(0x80002000,b.data(),b.size())); CHECK(m.map(0xfffff000,c.data(),c.size()));
    CHECK(m.translate(0x80000003,4)==m.translate(0xf0000003,4));
    uint32_t x=0x12345678,y=0; std::memcpy(m.translate(0x80000003,4),&x,4);std::memcpy(&y,m.translate(0xf0000003,4),4);CHECK(x==y);
    CHECK(m.translate(0x80002000,4)==b.data()); CHECK(!m.translate(0x80001000,1));
    CHECK(!m.translate(0x80000fff,2)); CHECK(!m.translate(0xffffffff,2)); CHECK(m.translate(0xffffffff,1)==c.data()+4095);
    CHECK(!m.map(0x80000001,b.data(),10));CHECK(!m.map(0xffffffff,b.data(),2)); CHECK(!m.translate(0,0));
    FastMemory edge; CHECK(edge.map(0x00fffff0,a.data(),32));CHECK(edge.translate(0x01000000,16)==a.data()+16);
    Budget ram{381*MiB},vram{112*MiB};CHECK(ram.acquire(192*MiB));CHECK(!ram.acquire(190*MiB));CHECK(ram.peak==192*MiB);CHECK(ram.release(192*MiB));CHECK(!ram.release(1));CHECK(vram.acquire(112*MiB));CHECK(!vram.acquire(1));
    FrameClock clock;clock.reset(123);for(int i=0;i<30;++i)clock.advance();CHECK(clock.next_us==1000123);for(int i=0;i<30*3599;++i)clock.advance();CHECK(clock.next_us==3600000123ull);
    Resolution r;for(int i=0;i<8;++i)r.sample(32000,true,true);CHECK(r.level==1);for(int i=0;i<8;++i)r.sample(32000,true,false);CHECK(r.level==0);for(int i=0;i<120;++i)r.sample(21000,true,false);CHECK(r.level==1);for(int i=0;i<120;++i)r.sample(0,false,false);CHECK(r.level==1);
    std::printf("B01 core: %u checks passed\n",checks);return 0;
}
