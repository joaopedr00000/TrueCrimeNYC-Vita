[Roadmap, histórico e instruções para retomar o port](../../../ROADMAP-VITA.md)

See [B33 native GXM and character rendering](B33.md) for the current build.

See [B32 CPU improvements and frame timing](B32.md) for the timing fields.

See [B30 build, test results and remaining limitations](B30.md) for the current Vita port. The following notes describe the original probe.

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

## B01 implementation increment
- core.h adds a 256-entry high-address index with a collision fallback, checked spans, budget bookkeeping (381/112 MiB policies only), a drift-free 30 Hz deadline generator and GPU-only adaptive resolution policy.
- workload.h adds a batch-only atomic work allocator, a scalar saturating PCM mixer and a BC1/BC3 mip-chain size estimator. Four host threads passed a 4096-job exactly-once test; this is not CapUnlocker validation.
- vita_probe.cpp and CMakeLists.txt are a separate VitaSDK diagnostic executable; they query memory, initialize/terminate GXM, check controller and NEON and record timer lateness. No drawing, game code, audio hardware or asset conversion is integrated yet.
- .github/workflows/vita-b01.yml runs host regressions and cross-compiles/links the diagnostic SELF using the official VitaSDK image. No release, game VPK, copyrighted assets or generated XBE code is uploaded.
- Local Clang ASan/UBSan: core_test.cpp returned 29 checks passed; workload_test.cpp returned success (4096 jobs, PCM saturation and texture sizes). These are desktop correctness checks, not hardware performance.
- Real integration still requires a legally owned matching default.xbe, an ARMv7 build, auditing raw guest pointers and dynamic memory commitment, GPU context/surfaces and shaders, DMR/CapUnlocker capability checks, audio/video and original game state/timing validation. The region mapper does not yet replace memory.cpp.
- No claim of 30 FPS, <1 ms audio, shader throughput, or RAM peak is made until measured on hardware. Overclocking must be configured by the console owner and increases heat/power and may shorten lifespan.

## B36 experimental optimization pass

See the root README for status and [B30](B30.md) for private build instructions. B36 targets lower RAM use during missions, fewer texture reuploads and reduced redundant vertex skinning. The guest optimization level defaults to `-O2` with `-O1` fallback. No hardware benchmark or gameplay validation yet.
