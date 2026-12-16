# B11/B12 — private virtual lab validation

- B11 commit eeb67506876824d91efbcfedcbd1d3487d4b9abd adds relative kernel timers, cancellation and cooperative DPC delivery at serialized kernel safe points. Host replay arms the real six-hour timer and stops at NtAllocateVirtualMemory (184). Actual six-hour expiry and general asynchronous dispatcher behavior are not verified.
- B12 commit da5188587b0a310b8aedeb17a9a8994860729785 adds bounded virtual reservations, commit/decommit/release, and mapped-address validity. Reserve-only allocates metadata; first commit allocates contiguous backing for the whole reservation, limited to 96 MiB. This is provisional, not DMR integration. Read-only protection metadata is not enforced by guest scalar stores.
- VitaSDK bridge Actions 49721742525 succeeded. Linked both private ARMv7 VPKs locally with all 65 existing game units. VPK ZIP integrity checked. B11 SHA256 e5068ad76f632eba4b2d69544586dd9f3482956f17ff7e2bd0014049e22ed0f6; B12 SHA256 f91ed4b282c5929b2e1874383084066408057812f22cbc4b87a953ea2bf154c1.
- Official Vita3K continuous Linux build could not start due missing GLIBC 2.43 and Qt6. Archived build 3923-3b42fa35 acquired from official Vita3K-builds (Actions 49721653969). Extracted AppImage, staged bundled shaders/static assets, used non-root isolated XDG directories and Xvfb with software OpenGL llvmpipe. No firmware installed; fallback emulator font used. Booted B12 as installed title TCNYC0012 (version 0.12); emulator loaded and linked B12.elf from app0:eboot.bin. XBE supplied locally, no upload.
- Guest log matched desktop replay byte-for-byte. Current native executable still prints the old B10 build stamp and uses boot-b10.log; emulator title/version and loaded B12.elf confirm the actual package. Correct the stamp in subsequent builds.
```
[bound=unknown] timer_armed addr=004e7b80 delay_us=21600000000 period_ms=0 dpc=004e7b60
[bound=unknown] virtual_memory ordinal=184 va=00510000 bytes=1048576 flags=2000 status=00000000 backing=0
[bound=unknown] virtual_memory ordinal=184 va=00510000 bytes=4096 flags=1000 status=00000000 backing=1048576
[bound=unknown] cause=kernel_export_unimplemented guest=00264d2d detail=202
[bound=unknown] phase=bootstrap_end gameplay=not_validated status=2
```
- Next real blocker is NtOpenFile (ordinal 202), native file-system bridge. Only original default.xbe is present in the lab; complete legal game assets are still needed to render original menu/gameplay. Original Direct3D-to-sceGxm rendering is not yet integrated. No menu or frame validated; no public or user-facing VPK delivery. No performance conclusions from software-rendered emulation.
