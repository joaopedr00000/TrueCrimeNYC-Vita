# B03 — NTSC input and offline generation

The supplied XBE was inspected locally (not uploaded). SHA-1 matches the public upstream NTSC identifier in sdk/runtime/app/game_source.h, title ID and decoded retail entry match config/game.toml. Image contains 18 sections and occupies approximately 5 MiB of guest virtual address space; the 192 MiB runtime physical pool is a separate budget. The match is a compatibility check, not proof of ownership.

## Offline generation
The host_codegen directory builds the existing MIT-licensed recompiler and grid patch separately from SDL3, Vulkan, D3D12 and the desktop import-library step. No game code is generated in public CI.

On Linux, from the repository root:
```sh
cmake -S platform/vita/b01/host_codegen -B build/host-codegen -DCMAKE_BUILD_TYPE=Release
cmake --build build/host-codegen --parallel 2
python3 platform/vita/b01/host_codegen/generate.py /path/to/default.xbe --check-only
python3 platform/vita/b01/host_codegen/generate.py /path/to/default.xbe --recompiler build/host-codegen/xbe_recomp --grid-patch build/host-codegen/grid_patch --output /path/outside/repo/nyc-guest
```
On Windows use the built executables (including .exe suffix and generator-specific Release directory).
Do not upload the XBE, generated code or game assets. Output directory must be new and outside the repo. This does not produce an ARMv7 game executable: all direct guest pointer accesses and platform interfaces must still be migrated.

## Texture policy
96 resident entries; provisional 36 MiB allocation budget (32 MiB ideal mixed-format payload including mips + 4 MiB alignment/metadata margin). The cache accounts actual bytes and rejects excess, with fence-aware eviction. Does not imply that the game's resource loader is already connected. 76 MiB of the planned 112 MiB VMEM remains outside this provisional pool.

## Remaining gates
Actual guest generation and audit, ARMv7 memory runtime, GXM context and drawing, asset loader and services, original menus and gameplay, hardware profiling. No official release.

## Verified local code generation
- Host tool build succeeded in Actions run 49699550516; diagnostic ARM and host regressions also passed.
- The compiled host tools were brought into the isolated local environment via Actions artifact 16953098967 (tools and public config only).
- The provided matching XBE was processed locally with xbe_recomp; grid_patch completed (64 files, 20 sites).
- Recompiler reported 12,638 functions, 801,256 analyzed instructions, 677 jump tables, 3 callback entries; 11/18 sections selected as code. These are static-analysis results, not execution coverage.
- All 64 generated C++ partitions exist (115,020,310 bytes, 1,927,332 lines). Lexical count: 282,171 X86_MEM* calls, 40,902 X86_PTR calls, 1,221 x86_trap calls. No literal base+offset candidates in these 64 generated partitions, but runtime and emitter still require separate audit.
- Some instructions are reported unimplemented; overlapping/gap-fill decodes can include noncode, so do not infer actual runtime failures from the static count. Instrument reached traps and stop on unexpected operations.
- X86_PTR is used for bulk access; do not replace it with a sizeof(T)-only span check. Audit lengths and page boundaries for bulk operations and preserve alias semantics. No generated source or executable uploaded.
- Game ARMv7 compilation/link/runtime, graphics and gameplay are still unverified.
