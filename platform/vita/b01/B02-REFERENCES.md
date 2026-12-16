# B02 — reuse plan and provenance

The B01 ARMv7 diagnostic and host regressions passed in Actions run 49693883664. This branch remains a platform lab, not a playable game. No imported third-party source or game data.

| Reference | Observed technique | NYC implementation / gate |
|---|---|---|
| [Galaxy Vita](https://github.com/CBOC-Vita-Lab/galaxy-vita) | FP16 variants, prewarmed shader cache, route-based PGO, batching, safe mode | plan GXP variants and per-material validation; profile representative Manhattan routes before PGO |
| [MH3](https://github.com/IagoNicolas/mh3-wii-android) | native GXM, converted asset cache, ThinLTO + PGO | optional checked GCC LTO in probe; no claim of ThinLTO; profile only after working game |
| [THUG2](https://github.com/iwannagooutside/thug2-vita) | per-level shader cache and 30/60 cap | fixed 30 Hz policy; prewarm on loading; no source copied (no general license) |
| [GTA SA Vita](https://github.com/TheOfficialFloW/gtasa_vita) | ARMv7 Android loader, shader cache, thread scheduling, PS2-style rendering | reuse design principles only; cannot reuse Android binary loader for x86 game |
| [Skate 3](https://github.com/irolup/skate-3-vita) | local offline asset preparation, reduced textures, baked lighting | prepare.py inventories and identifies duplicates; actual game texture conversion requires format audit |
| [Xita](https://github.com/Xita-Project/xita) | x86 static translation, native visibility, reduced vertex copying | lexical audit of direct guest address uses; preserve aliases; no imported GPL code |
| [MKW Vita](https://github.com/boomannotjeff/mkwiita) | MKW-3DS recreation port, deduplicated asset packs | SHA-256 inventory and potential deduplication size; no pack generation yet |
| [vitaGL](https://github.com/Rinnegatamante/vitaGL) | shader caching, shared targets, reduced driver work | GXM CDRAM map/unmap probe; bounded fence-aware residency index for eventual resource reuse |

## Commands
From repository root:
- python3 platform/vita/b01/prepare.py audit . > /tmp/nyc-audit.json
- python3 platform/vita/b01/prepare.py assets /path/to/owned/extracted/game > /tmp/nyc-assets.json

Keep both reports local if they contain game-specific data. Audit is lexical and cannot prove all pointer accesses safe. Inventory hashes files without changing them. No proprietary files are distributed.

## Validation gates
- Host correctness: bounds, fence-aware LRU selection (caller provides completed fence), resource peak, error classification, duplicate detection.
- ARM diagnostic: GXM init + CDRAM map/unmap, NEON, memory/clock query, normal/LTO compile. No runtime validation without console.
- First real game build: own matching default.xbe, full generated-code audit, segment/page commit semantics and all kernel/XDK access changes, native GXM backend, audio and gameplay.
- Hardware: 381/112 MiB caps, 500/222 MHz set by user (overclock increases heat and can reduce life), CapUnlocker verified, actual frame/audio timing. No PGO profile from unrelated games.
- Preserve 30 FPS locked goal; no dropping simulation ticks or changing mission logic to hide stalls.

GPL and unlicensed project code is not copied. Native backend remains sceGxm; vkvita is an evaluation reference, not a linked dependency. Sony shader compiler/firmware files must come from legitimately accessible user sources. No release.
