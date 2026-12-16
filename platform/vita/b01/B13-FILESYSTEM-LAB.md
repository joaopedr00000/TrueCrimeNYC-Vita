# B13 — native filesystem checkpoint

User B12 R1 hardware log confirmed timers, virtual memory reservation and first commit; stopped at NtOpenFile (202).

B13 implementation (commits 4fe56010ee44a178c8c0ee55908fc5def51dbd17, 3efac0a0c456644335e0b43fb9ac8fa709c13174, 469c0e84e1949692666a1e1bba8d28e372fa29ba, d1c605500c63a79e996cbacc9eda1b1d5bd63434): bounded read-only file handles; Xbox disc and partition paths under the user-supplied game directory; case-insensitive component lookup; file and directory open, synchronous read, basic file info, close. Writes, asynchronous I/O, save handling and full file information are not yet supported. First build failed on the C++ trigraph warning; corrected and native/host bridge CI 49724771072 passed.

Local original game replay and ARM link succeeded. B13-internal.vpk SHA256 67765ffe7fb3fa315e97a0820429b5e19c55cc458bb1185679459417ded0f76b. ZIP verified. Installed under TCNYC0014; Vita3K 3923/OpenGL software executed B13.elf. With no partition directories, the original game attempted to open `\\Device\\Harddisk0\\partition1\\`, received STATUS_OBJECT_NAME_NOT_FOUND, and advanced to ordinal 165. After creating empty sandboxed partition directories E/C/X/Y/Z, the same native app returned STATUS_SUCCESS on opening E and stopped at 218 (NtQueryVolumeInformationFile). This is an actual open, not a fabricated success. Host replay matched. No original menu or game frame yet. No public VPK/release; no full game assets in lab beyond default.xbe.

B14 source changes add automatic partition directory creation, host-backed volume size query, guest contiguous memory backing and aliases. Separate validation is required; not claimed as functioning until tested.

## B14 validation

Native and host bridge CI 49725202818 passed. Local link, SELF and private VPK packaging succeeded; ZIP verified, SHA256 b138dc0b9318e71097f32af955aac43a47c7a23bbafed5adf1bb2d063b3d32e2. Title TCNYC0015, version 00.14. Host replay and installed Vita3K execution agreed:
```
[bound=unknown] file_open ordinal=202 path=\Device\Harddisk0\partition1\ ... status=00000000
[bound=unknown] volume_query class=3 bytes=24 status=00000000
[bound=unknown] cause=kernel_export_unimplemented guest=002652f1 detail=67
```
Ordinal 67 = IoCreateSymbolicLink. Host volume information is sourced from statvfs on desktop and sceAppMgrGetDevInfo on Vita. Guest FATX geometry is virtual. Contiguous allocation implementation compiles but was not reached in the successful partition path; backing is guest-contiguous CPU memory, not GXM DMA memory. Read-only bridge and serialized workers remain limited; no gameplay or actual rendering validation. No VPK delivery or public release.
