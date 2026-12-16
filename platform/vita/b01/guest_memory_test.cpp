// SPDX-License-Identifier: MIT
#include "guest_memory.h"
#include <array>
#include <cstdio>
#include <cstring>
using tcnyc::vita::GuestMemory;
static int failures = 0;
static int checks = 0;
static void check(bool ok, const char* label) {
    ++checks;
    if (!ok) ++failures;
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
}
int main() {
    std::array<uint8_t,4096> physical{}, image{}, stack{}, last{};
    GuestMemory m;
    check(m.map(0x80000000u,physical.data(),physical.size()),"physical");
    check(m.map(0xF0000000u,physical.data(),physical.size()),"write-combine alias");
    check(m.map(0x10000u,image.data(),image.size()),"image");
    check(m.map(0xD0000000u,stack.data(),stack.size()),"stack");
    check(m.map(0xFFFFF000u,last.data(),last.size()),"last page");
    check(m.translate(0x10000u,1)==image.data(),"image lookup");
    check(m.translate(0xD0000004u,4)==stack.data()+4,"stack lookup");
    auto* p=m.translate(0x80000003u,4);
    auto* q=m.translate(0xF0000003u,4);
    check(p && q && p==q,"aliases share backing");
    uint32_t value=0x12345678u, result=0;
    if (p && q) { std::memcpy(p,&value,4); std::memcpy(&result,q,4); }
    check(result==value,"unaligned alias read/write");
    check(m.translate(0x80000FFFu,1)==physical.data()+4095,"last byte");
    check(!m.translate(0x80000FFFu,2),"reject crossing span");
    check(!m.translate(0x80001000u,1),"reject unmapped");
    check(!m.translate(0x80000000u,0),"reject zero access");
    check(!m.map(0x80000800u,image.data(),image.size()),"reject overlap");
    check(!m.map(0xFFFFFFFEu,last.data(),4),"reject address wrap");
    check(!m.translate(0xFFFFFFFFu,2),"reject access wrap");
    check(m.translate(0xFFFFFFFFu,1)==last.data()+4095,"top byte");
    check(!m.map(0x20000u,nullptr,4),"reject null storage");
    check(!m.map(0x20000u,image.data(),0),"reject zero map");
    GuestMemory full;
    bool filled=true;
    for (unsigned i=0;i<32;++i) filled &= full.map(0x1000u*i,image.data(),1);
    check(filled,"region capacity");
    check(!full.map(0x20000u,image.data(),1),"reject capacity overflow");
    std::printf("B01: %d/%d checks passed\n",checks-failures,checks);
    return failures ? 1 : 0;
}
