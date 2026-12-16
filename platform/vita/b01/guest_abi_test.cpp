// SPDX-License-Identifier: MIT
#include "cpu/x86_ops.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>
static unsigned checks=0;
#define C(x) do{++checks;if(!(x)){std::fprintf(stderr,"FAIL %d %s\n",__LINE__,#x);return 1;}}while(0)
extern "C" [[noreturn]] void tcnyc_guest_fault(uint32_t,size_t){std::abort();}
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
    C(!m.pbus_span(0xfd001800u,4)); C(!m.pbus_span(0xfd001808u,4));
    C(!m.pbus_span(0xfd001804u,2)); C(!m.pbus_span(0xfd001805u,4));
    C(!m.pbus_span(0xfd001804u,8));
    X86_MEM32(0xfd600140u)=0;
    X86_MEM32(0xfd009140u)=0;
    C(X86_MEM32(0xfd600140u)==0u && X86_MEM32(0xfd009140u)==0u);
    C(m.crtc_accesses==2u && m.timer_accesses==2u);
    C(!m.span(0xfd600140u,4)); C(!m.pbus_span(0xfd600100u,4));
    C(!m.pbus_span(0xfd009100u,4)); C(!m.pbus_span(0xfd009140u,1));
    std::printf("B23 generated-memory ABI: %u checks passed\n",checks);
}
