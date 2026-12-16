// SPDX-License-Identifier: MIT
#include "cpu/x86_ops.h"
#include "boot_graphics.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>
static unsigned checks=0;
#define C(x) do{++checks;if(!(x)){std::fprintf(stderr,"FAIL %d %s\n",__LINE__,#x);return 1;}}while(0)
extern "C" [[noreturn]] void tcnyc_guest_fault(uint32_t,size_t){std::abort();}
uint8_t* x86_guest_span(uint8_t* base,uint32_t addr,size_t bytes) {
    auto* t=reinterpret_cast<vita_guest::PageTable*>(base);
    if(t){
        if(auto* p=t->span(addr,bytes))return p;
        if(auto* p=t->pbus_span(addr,bytes))return p;
    }
    tcnyc_guest_fault(addr,bytes);
}
int main(){
    std::vector<uint8_t*> pages(vita_guest::PageTable::page_count,nullptr);
    vita_guest::PageTable m{pages.data()};
    alignas(4096) std::array<uint8_t,8192> ram{};
    alignas(4096) std::array<uint8_t,4096> other{};
    auto* base=reinterpret_cast<uint8_t*>(&m);
    C(m.map(0x80000000,ram.data(),8192)); C(m.map(0xf0000000,ram.data(),8192));
    C(!m.map(0x80001000,other.data(),4096)); C(m.map(0x80002000,other.data(),4096));
    C(m.span(0x80000000,8192)==ram.data()); C(!m.span(0x80001fff,2));
    C(!m.span(0xffffffff,2)); C(!m.span(0,1));C(!m.span(0x80000000,0));
    C(x86_scalar_ptr<8>(base,0x80000ff8)==ram.data()+4088);
    C(x86_scalar_ptr<16>(base,0x80000ff9)==ram.data()+4089);
    X86_MEM32(0x80000fff)=0x12345678;C(X86_MEM32(0xf0000fff)==0x12345678);
    X86_MEMF32(0x80000004)=3.25f; C(X86_MEMF32(0xf0000004)==3.25f);
    X86Context ctx{};ctx.esi=0x80000000;ctx.edi=0xf0000001;ctx.ecx=4;
    ram[0]=9;ram[1]=1;ram[2]=2;ram[3]=3;ram[4]=4;x86_rep_movs(ctx,base,1);
    C(ram[1]==9&&ram[2]==9&&ram[3]==9&&ram[4]==9&&ctx.ecx==0);
    ctx.edi=0x80001000;ctx.eax=0x11223344;ctx.ecx=2;x86_rep_stos(ctx,base,4);
    C(X86_MEM32(0xf0001000)==0x11223344&&X86_MEM32(0xf0001004)==0x11223344);
    C(m.unmap(0x80000000,4096));C(!m.span(0x80000000,1));C(m.span(0xf0000000,1)==ram.data());
    C(!m.unmap(0x80000000,8192));C(m.span(0x80001000,1)==ram.data()+4096);
    C(m.map(0xfffff000,other.data(),4096));C(m.span(0xffffffff,1)==other.data()+4095);
    C(!m.pbus_span(0xfd001804u,4));
    m.pbus_enabled=true;
    C(!m.span(0xfd001804u,4));
    C(X86_MEM32(0xfd001804u)==0u);
    X86_MEM32(0xfd001804u)=0x00000007u;
    C(X86_MEM32(0xfd001804u)==7u);
    C(m.pbus_accesses==3u);
    C(X86_MEM32(0xfd001800u)==0x02a010deu); C(X86_MEM32(0xfd001808u)==0x030000a1u);
    C(X86_MEM32(0xfd10020cu)==64u*1024u*1024u); C(m.identity_accesses==3u);
    X86_MEM32(0xfd001800u)=0; C(X86_MEM32(0xfd001800u)==0x02a010deu);
    X86_MEM32(0xfd001830u)=0; X86_MEM32(0xfd00180cu)=0xf800u;
    C(X86_MEM32(0xfd00180cu)==0xf800u); C(m.pci_config_accesses==3u);
    C(!m.pbus_span(0xfd001804u,2)); C(!m.pbus_span(0xfd001805u,4));
    C(!m.pbus_span(0xfd001804u,8));
    X86_MEM32(0xfd600140u)=0;
    X86_MEM32(0xfd009140u)=0;
    C(X86_MEM32(0xfd600140u)==0u && X86_MEM32(0xfd009140u)==0u);
    C(m.crtc_accesses==2u && m.timer_accesses==2u);
    C(!m.span(0xfd600140u,4)); C(!m.pbus_span(0xfd600100u,4));
    C(!m.pbus_span(0xfd009100u,4)); C(!m.pbus_span(0xfd009140u,1));
    using tcnyc::vita::TextureArena;
    TextureArena arena; TextureArena::Slot slot;
    for(unsigned i=0;i<TextureArena::capacity;++i){C(arena.reserve(4,slot));C(slot.offset%64u==0);}
    C(!arena.reserve(4,slot));arena.reset();C(arena.reserve(TextureArena::budget,slot));C(!arena.reserve(4,slot));
    uint32_t src[4]={0xff112233u,0x80445566u,0x00123456u,0xffabcdefu},dst[16]{};
    C(tcnyc::vita::linear_rgba(src,4,dst,16,2,2,2,8,false));C(dst[0]==0xff332211u&&dst[1]==0x80665544u&&dst[8]==0x00563412u&&dst[2]==0);
    C(tcnyc::vita::linear_rgba(src,4,dst,16,2,2,2,8,true));C(dst[8]==0xff563412u);
    C(!tcnyc::vita::linear_rgba(src,3,dst,16,2,2,2,8,false));
    X86_MEM32(0xfd000200u)=0xffffffffu; C(X86_MEM32(0xfd000200u)==0xffffffffu);
    C(X86_MEM32(0xfd000000u)==0x02a000a2u);
    C(X86_MEM32(0xfd680504u)==0x00000c01u); C(X86_MEM8(0xfd680505u)==12u);
    X86_MEM8(0xfd680505u)=13; C(X86_MEM32(0xfd680504u)==0x00000d01u);
    C(!m.pbus_span(0xfd680507u,2));C(!m.pbus_span(0xfd001218u,4));
    X86_MEM32(0xfd009200u)=3;X86_MEM32(0xfd009210u)=2;
    C(X86_MEM32(0xfd009200u)==3u&&X86_MEM32(0xfd009210u)==2u);
    C(X86_MEM32(0xfd100200u)==3u);X86_MEM32(0xfd100204u)=7;C(X86_MEM32(0xfd100204u)==7u);
    std::printf("B25 generated-memory ABI: %u checks passed\n",checks);
}
