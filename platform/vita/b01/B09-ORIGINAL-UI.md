# B09 — original game UI, no replacement menu

Hardware B08 log verified ordinal 107 DPC initialization, ordinal 113 timer initialization, and settings query 0x11. Execution stopped at ordinal 301 RtlNtStatusToDosError.

B09 implements the original runtime's NTSTATUS to Win32 error conversion in the bootstrap bridge. The native bridge and host bridge built successfully (Actions 49719574318). Local replay with the actual NTSC XBE and all 65 adapted game units reached:
```
[bound=unknown] ntstatus=00000000 dos_error=0
[bound=unknown] cause=kernel_export_unimplemented guest=00265a99 detail=149
```
Ordinal 149 is KeSetTimer; game initializes a relative six-hour timer at this stage. This still precedes Direct3D device initialization. Do not return fake success without scheduling/cancellation semantics.

The user's requirement is the original game UI only, not a host launcher or substitute UI. The original Direct3D create-device, clear, draw, texture/shader and swap paths are not yet integrated with sceGxm. No screenshot or claim of the original menu until those paths execute with the original game assets. The private B09 VPK was linked locally from the 65 previously built hard-float ARM objects and the updated bridge, converted using VitaSDK, ZIP integrity verified. No original XBE or assets included in the package; no public release. Hardware execution of B09 has not yet been verified.
