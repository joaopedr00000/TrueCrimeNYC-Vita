// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <cstring>
#include <chrono>

namespace vita_guest {
// 4 KiB guest pages, 4 MiB pointer table on ARMv7. Mapped storage is owned
// by the runtime. Map/unmap only at a safe point; translated raw spans must
// not outlive their mappings. Aliases intentionally map the same backing.
struct PageTable {
    static constexpr uint32_t page_size=4096;
    static constexpr uint32_t page_count=1u<<20;
    uint8_t** pages;
    // B24: bounded virtual NV2A PCI identification and boot registers.
    // These are guest data, never mapped to host hardware. No IRQ delivery.
    bool pbus_enabled=false;
    uint32_t pbus_command_status=0;
    uint32_t pbus_accesses=0;
    uint32_t crtc_interrupt_enable=0,timer_interrupt_enable=0;
    uint32_t crtc_accesses=0,timer_accesses=0;
    uint32_t pci_id=0,pci_class=0,pfb_capacity=0,identity_accesses=0;
    uint32_t pci_rom=0,pci_header=0,pci_config_accesses=0;
    uint32_t pmc_enable=0,pmc_boot=0,pmc_intr=0,pmc_intr_en=0,pmc_accesses=0;
    uint32_t core_pll=0x00011c01u,memory_pll=0x00000c01u,video_pll=0x0003c20du,pll_lock=0,pll_accesses=0;
    uint32_t timer_num=1,timer_den=1,timer_lo=0,timer_hi=0,timer_alarm=0,timer_config_accesses=0;
    uint32_t pfb_cfg=3,pfb_cfg1=0,pfb_accesses=0;
    uint8_t* pbus_span(uint32_t addr,size_t bytes) noexcept {
        if(!pbus_enabled)return nullptr;
        // PLL coefficients support byte/halfword lanes, unlike other shadows.
        if(addr>=0xfd680500u&&addr<0xfd68050cu && bytes &&
           bytes<=4-(addr&3u) && (bytes==1||bytes==2||bytes==4)){
            ++pll_accesses;
            uint32_t* reg=addr<0xfd680504u?&core_pll:addr<0xfd680508u?&memory_pll:&video_pll;
            return reinterpret_cast<uint8_t*>(reg)+(addr&3u);
        }
        if(bytes!=4)return nullptr;
        switch(addr){
            case 0xfd001804u: ++pbus_accesses;return reinterpret_cast<uint8_t*>(&pbus_command_status);
            case 0xfd600140u: ++crtc_accesses;return reinterpret_cast<uint8_t*>(&crtc_interrupt_enable);
            case 0xfd009140u: ++timer_accesses;return reinterpret_cast<uint8_t*>(&timer_interrupt_enable);
            case 0xfd001800u: ++identity_accesses;pci_id=0x02a010deu;return reinterpret_cast<uint8_t*>(&pci_id);
            case 0xfd001808u: ++identity_accesses;pci_class=0x030000a1u;return reinterpret_cast<uint8_t*>(&pci_class);
            case 0xfd10020cu: ++identity_accesses;pfb_capacity=64u*1024u*1024u;return reinterpret_cast<uint8_t*>(&pfb_capacity);
            case 0xfd001830u: ++pci_config_accesses;return reinterpret_cast<uint8_t*>(&pci_rom);
            case 0xfd00180cu: ++pci_config_accesses;return reinterpret_cast<uint8_t*>(&pci_header);
            case 0xfd000200u: ++pmc_accesses;return reinterpret_cast<uint8_t*>(&pmc_enable);
            case 0xfd000000u: ++pmc_accesses;pmc_boot=0x02a000a2u;return reinterpret_cast<uint8_t*>(&pmc_boot);
            case 0xfd000140u: ++pmc_accesses;return reinterpret_cast<uint8_t*>(&pmc_intr_en);
            case 0xfd680514u: ++pll_accesses;pll_lock=0xe8000000u;return reinterpret_cast<uint8_t*>(&pll_lock);
            case 0xfd009200u: ++timer_config_accesses;return reinterpret_cast<uint8_t*>(&timer_num);
            case 0xfd009210u: ++timer_config_accesses;return reinterpret_cast<uint8_t*>(&timer_den);
            case 0xfd009420u: ++timer_config_accesses;return reinterpret_cast<uint8_t*>(&timer_alarm);
            case 0xfd009400u: case 0xfd009410u:{
                ++timer_config_accesses;
                const auto us=std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now().time_since_epoch()).count();
                // A bounded monotonic virtual counter, not a measured Vita GPU clock.
                const uint64_t ticks=(uint64_t(us)&0xfffffffffull)*189u*
                    (timer_den&0xffffu)/((timer_num&0xffffu)?(timer_num&0xffffu):1u);
                timer_lo=uint32_t(ticks&0x7ffffffu)<<5;
                timer_hi=uint32_t((ticks>>27)&0x1fffffffu);
                return reinterpret_cast<uint8_t*>(addr==0xfd009400u?&timer_lo:&timer_hi);
            }
            case 0xfd100200u: ++pfb_accesses;pfb_cfg=3;return reinterpret_cast<uint8_t*>(&pfb_cfg);
            case 0xfd100204u: ++pfb_accesses;return reinterpret_cast<uint8_t*>(&pfb_cfg1);
            default:return nullptr;
        }
    }
    bool map(uint32_t guest,uint8_t* host,uint32_t bytes) noexcept {
        if(!pages || !host || !bytes || (guest&4095u) || (bytes&4095u) ||
            uint64_t(guest)+bytes>(uint64_t{1}<<32) ||
            (reinterpret_cast<uintptr_t>(host)&4095u)) return false;
        const uint32_t start=guest>>12, n=bytes>>12;
        for(uint32_t i=0;i<n;++i) if(pages[start+i]) return false;
        for(uint32_t i=0;i<n;++i) pages[start+i]=host+i*page_size;
        return true;
    }
    bool unmap(uint32_t guest,uint32_t bytes) noexcept {
        if(!pages || !bytes || (guest&4095u) || (bytes&4095u) ||
            uint64_t(guest)+bytes>(uint64_t{1}<<32)) return false;
        const uint32_t start=guest>>12,n=bytes>>12;
        for(uint32_t i=0;i<n;++i) if(!pages[start+i])return false;
        for(uint32_t i=0;i<n;++i) pages[start+i]=nullptr;
        return true;
    }
    uint8_t* span(uint32_t addr,size_t bytes) const noexcept {
        if(!pages||!bytes||bytes-1>uint32_t(0xffffffffu-addr))return nullptr;
        const uint32_t first=addr>>12,off=addr&4095u;
        auto* p=pages[first]; if(!p)return nullptr;
        // Frequent scalar access: one table read, one bounds check.
        if(bytes<=page_size-off)return p+off;
        const uint32_t last=(addr+uint32_t(bytes-1))>>12;
        const uintptr_t start=reinterpret_cast<uintptr_t>(p);
        for(uint32_t i=first+1;i<=last;++i){
            const uintptr_t delta=uintptr_t(i-first)*page_size;
            if(!pages[i] || delta>~uintptr_t(0)-start ||
               reinterpret_cast<uintptr_t>(pages[i])!=start+delta)return nullptr;
        }
        return p+off;
    }
};
} // namespace vita_guest

// base is an opaque PageTable pointer ONLY for TCNYC_VITA_SEGMENTED code.
// Do not call unported desktop runtime services with this value.
extern "C" [[noreturn]] void tcnyc_guest_fault(uint32_t addr,size_t bytes);
uint8_t* x86_guest_span(uint8_t* base,uint32_t addr,size_t bytes);
template<typename T> inline T* x86_guest_typed_ptr(uint8_t* base,uint32_t addr) {
    auto* p=x86_guest_span(base,addr,sizeof(T));
    // X86_PTR(uint32_t) is used by atomic RMW in this NTSC image. ARM
    // exclusives require natural alignment; fail explicitly if encountered.
    if(reinterpret_cast<uintptr_t>(p)%alignof(T))tcnyc_guest_fault(addr,sizeof(T));
    return reinterpret_cast<T*>(p);
}
