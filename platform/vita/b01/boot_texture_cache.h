// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace tcnyc::vita {
struct TextureCachePolicy {
    static constexpr unsigned entries=4096,ways=8,sets=entries/ways;
    static unsigned set(uint32_t key){
        key^=key>>16;key*=0x7feb352du;key^=key>>15;
        return (key&(sets-1))*ways;
    }
};
}
