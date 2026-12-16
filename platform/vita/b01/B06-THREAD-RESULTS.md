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
