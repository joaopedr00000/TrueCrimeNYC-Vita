# True Crime NYC — Vita B01 (experimental)
 
Target: native ARMv7, 30 FPS with occasional 25 FPS tolerated, full original campaign and map as long-term goals. No release or game assets in this branch.

## Confirmed upstream blockers
- sdk/runtime/kernel/memory.cpp reserves 4 GiB + kPhysicalSize; this cannot fit in a 32-bit address space.
- memory.h declares 192 MiB physical backing and aliases at 0x80000000 and 0xF0000000; both must refer to the same underlying storage.
- x86_ops.h uses base + guest address directly. Kernel, XDK and generated code must be audited together; changing the macros alone is insufficient.
- platform/linux/CMakeLists.txt depends on Vulkan, shaderc, SDL3 and x86-64 tuning.
- Generation requires the matching user's Xbox default.xbe (NTSC initially, 64 partitions from config/game.toml). Keep assets and generated game data out of public commits.

## This branch
guest_memory.h is a bounded region mapper prototype, not a complete allocator. It has no ownership, dynamic page commitment, cross-region copying or synchronization. It must not be integrated into game code without auditing all raw guest pointer accesses. No changes to existing desktop runtime.

Host check:
```sh
cd platform/vita/b01
clang++ -std=c++17 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined guest_memory_test.cpp -o probe
./probe
```
Local host result: 21/21 checks passed, including alias identity, overflow, invalid spans, unaligned access and mapping capacity. No ARMv7 execution or performance benchmark yet.

## Next gates (before game packaging)
1. Generate guest C++ offline on a desktop with the user's own matching XBE. Audit every base+address and pointer cast; preserve physical aliases and fault semantics.
2. Validate guest memory layout and an efficient fast path on VitaSDK using synthetic data, with measured budgets. Prototype currently uses linear lookup, not suitable for the hot path without profiling.
3. Port file, thread, timer, input, and audio services. Add structured logs with error codes, guest address and caller; fail explicitly for unsupported operations.
4. Implement a minimal sceGxm backend and shader conversion; start with a scene, not a mock menu.
5. Test Manhattan streaming, collision, pedestrians, missions and save/load on real hardware. Measure frame times, allocation peaks, GPU submissions and I/O stalls.

References: https://docs.vitasdk.org/group__SceSysmemUser.html ; https://docs.vitasdk.org/group__SceGxmUser.html ; https://github.com/Rinnegatamante/vitaGL ; https://github.com/TGP482/XboxXBE-Recomp .
