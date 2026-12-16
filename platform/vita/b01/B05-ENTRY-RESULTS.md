# B04/B05 — generated game code, segmented ABI and original-entry checkpoint

## Verified results (local, no proprietary uploads)
- Input remains the matching NTSC XBE, SHA-1 0ca011f37a49a6f372012c4a5103951ff955af66.
- All 64 generated guest C++ partitions adapted successfully; explicit XMM copies check 16-byte spans, x87 80-bit accesses check 10 bytes, memset checks 16 bytes; remaining reviewed X86_PTR sites are atomic accesses.
- Local Clang 17 targeting armv7a-none-eabi, Cortex-A9, NEON, softfp, C++17, O0: **65/65 translation units compiled**, including the function mapping. Local lld -r successfully combined them into one ARM EABI5 ELF relocatable object (69,489,168 bytes). 42 unresolved symbols remain (kernel bridge, C++/math/compiler runtime). This is not a Vita executable; not a VitaSDK final link, not a performance build. Separately the original entry partition compiled at O1.
- The same adapted 65 units also compiled locally for x86-64; linking them with boot_guest.cpp succeeded. Execution with the actual XBE produced:
```
[bound=unknown] phase=original_entry title=41560045 entry=00263bc5 preloads=15 imports=115
[bound=unknown] cause=kernel_export_unimplemented guest=00263f7f detail=255
```
Exit code 2 is intentional fail-fast, not a boot success. The original entry ran until the first unsupported kernel import: ordinal 255, PsCreateSystemThreadEx (10 arguments, see sdk/runtime/kernel/xboxkrnl.cpp). No original menu or gameplay.
- GitHub Actions run 49701363175: all four jobs succeeded (host tests, Vita diagnostic, VitaSDK compile of guest ABI/boot bridge source, host recompiler). The 20 memory ABI tests and 5 Python tests passed. CI does not have the XBE or generated source.
- GitHub Actions run 49701385212 also succeeded after the isolated adapter bundle path fix.

## Architecture and remaining blockers
- TCNYC_VITA_SEGMENTED is opt-in in sdk/runtime/cpu/x86_ops.h. The original desktop ABI is untouched when disabled. The generated base pointer is now an opaque PageTable pointer; it MUST NOT be passed to existing desktop runtime functions that expect base+VA.
- PageTable supports checked mapped spans and aliases; on ARM the page pointer table costs 4 MiB. Caller owns all backing allocations and must quiesce users before map/unmap. It rejects spans crossing noncontiguous pages; full dynamic allocation/commit, mapping ownership, alias lifetime and guest atomic semantics need further work. The prototype must not be treated as a replacement for the original kernel memory.cpp.
- The checkpoint maps the original XBE headers, preload sections, zeroed image space and a startup stack only. Full TLS/KPCR/ETHREAD, kernel data imports, thunk resolution, thread handles, wait/signal and FS services are not yet ported. The first observed blocker is PsCreateSystemThreadEx, not a GPU or performance bottleneck.
- Next implementation must migrate the actual upstream CreateThread/StartThread and SetupGuestBlocks/InitContext path in kernel/threads.cpp, along with allocator/handle lifetimes and thread synchronization, rather than fake a success return.
- The native GXM diagnostic still does not render the game's scene. 96-slot/36 MiB residency policy is not wired into the loader. No game VPK or release. Need the remaining owned game assets for eventual menu/gameplay; no need to resend the XBE.
- The 30 FPS, 381 MiB MAIN, 112 MiB CDRAM and audio targets remain unmeasured. No active Vita hardware bridge. User configures 500/222 MHz overclock, with heat/lifetime risks.

## Reproduction
Generate original C++ offline using B03-INPUT.md, then adapt locally with adapt_guest.py.
Use game/CMakeLists.txt and TCNYC_GENERATED_DIR pointing to the adapted local files. TCNYC_HOST_ENTRY=ON builds the host checkpoint. The Vita branch of this CMake target is intended for a local VitaSDK build; final game linking and SELF conversion remain unverified. No proprietary input or generated output is checked in.
