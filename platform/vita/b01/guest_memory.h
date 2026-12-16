// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace tcnyc::vita {
// Experimental span translator. Caller owns backing storage and synchronizes
// access; mappings must remain stable while translated pointers are in use.
// This is not yet wired into generated x86 code or the Xbox kernel.
class GuestMemory {
    struct Region {
        uint32_t guest = 0;
        uint8_t* host = nullptr;
        size_t size = 0;
    };
    std::array<Region, 32> regions_{};
    size_t count_ = 0;
    static constexpr uint64_t limit = uint64_t{1} << 32;
public:
    bool map(uint32_t guest, uint8_t* host, size_t size) noexcept {
        if (!host || !size || count_ == regions_.size() ||
            uint64_t(size) > limit - guest) return false;
        const uint64_t end = uint64_t(guest) + size;
        for (size_t i = 0; i < count_; ++i) {
            const auto& r = regions_[i];
            if (uint64_t(guest) < uint64_t(r.guest) + r.size &&
                uint64_t(r.guest) < end) return false;
        }
        regions_[count_++] = {guest, host, size};
        return true;
    }
    uint8_t* translate(uint32_t guest, size_t bytes) const noexcept {
        if (!bytes || uint64_t(bytes) > limit - guest) return nullptr;
        for (size_t i = 0; i < count_; ++i) {
            const auto& r = regions_[i];
            if (guest < r.guest) continue;
            const uint64_t offset = uint64_t(guest) - r.guest;
            if (offset < r.size && uint64_t(bytes) <= uint64_t(r.size) - offset)
                return r.host + static_cast<size_t>(offset);
        }
        return nullptr;
    }
};
} // namespace tcnyc::vita
