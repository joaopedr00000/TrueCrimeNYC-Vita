# B06 — actual startup thread reached

Implemented native bootstrap worker creation (sceKernelCreateThread/StartThread/WaitThreadEnd/DeleteThread on Vita, std::thread on desktop), guest KPCR/ETHREAD, bounded guest stack and TLS, thread handles, resume/termination, uncontended and recursive critical-section operations, selected guest kernel metadata and aliases, indirect function imports.

Local desktop run using actual NTSC generated game code:
```
[bound=unknown] phase=original_entry title=41560045 entry=00263bc5 preloads=15 imports=115
[bound=unknown] native_thread_created ordinal=255 id=14 stack=131072 tls=148 suspended=0
[bound=unknown] thread_start id=14 system=00263ea8 start=00263b51 context=00000000
[bound=unknown] cause=kernel_export_unimplemented guest=00265272 detail=47
[bound=unknown] phase=bootstrap_end gameplay=not_validated status=2
```
Earlier checkpoints at 255, 277 and unmapped guest data were advanced. Ordinal 47 is HalRegisterShutdownNotification. No success is simulated for this unsupported operation.

Actions run 49703016724: all four jobs succeeded, including compilation of native Vita worker/bridge source with VitaSDK. This is not yet a final game link or Vita execution. See separate local-link-kit workflow; it exports public SDK tools and bridge object only. Original XBE and generated code stay local.

Bootstrap uses eight fixed thread slots (one reserved for the original entry), 2 MiB guest stack arena per slot and 512 KiB native worker stack; these are provisional, not measured gameplay budgets. Guest execution remains serialized until the wait dispatcher, atomic mappings and ownership semantics are integrated. Contended critical sections fail explicitly. Unported data exports, including keys, remain unbound. No real hardware benchmark, renderer integration, gameplay or four-core workload claim. No official release. The complete assets from the user's original copy are required before validating Manhattan.

## Final native link and private test package (subsequent validation)
- SDK link kit Actions run 49703131967 succeeded. SDK tools and bridge object only were downloaded. No proprietary game code was uploaded.
- First native link correctly rejected the earlier soft-float objects against GCC 15.2 hard-float SDK and exposed ARM branch relocation overflow. Recompiled all 65 objects with Clang targeting ARMv7-A/Cortex-A9, Thumb-2, NEON, hard-float, short enums and function/data sections. Four guest partitions and the mapping use O1, the other partitions O0 for this compatibility build. No performance claim.
- Final local VitaSDK link with -Wl,-q succeeded; ELF32 ARM ET_EXEC, EABI5 hard-float. Standard vita-elf-create -s and vita-make-fself -s -c succeeded. Vita package generated with title ID TCNYC0001, APP_VER 00.06. ZIP integrity passed. Size approximately 19.1 MiB; SHA-256 15361af3764526189df54909d084ca3c630c15b28ff3e71965e67262f519cf88.
- Private boot test only: the VPK contains eboot.bin and param.sfo, not original XBE/assets. User supplies matching XBE at ux0:data/TrueCrimeNYC/default.xbe. Log at ux0:data/TrueCrimeNYC/boot.log. No native runtime execution verified, no Vita3K installed or paired physical console. Expected to stop on an unported service, not display the original menus or gameplay. No public package/release.
