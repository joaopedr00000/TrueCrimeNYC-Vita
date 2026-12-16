# B13 — native filesystem checkpoint

User B12 R1 hardware log confirmed timers, virtual memory reservation and first commit; stopped at NtOpenFile (202).

B13 implementation (commits 4fe56010ee44a178c8c0ee55908fc5def51dbd17, 3efac0a0c456644335e0b43fb9ac8fa709c13174, 469c0e84e1949692666a1e1bba8d28e372fa29ba, d1c605500c63a79e996cbacc9eda1b1d5bd63434): bounded read-only file handles; Xbox disc and partition paths under the user-supplied game directory; case-insensitive component lookup; file and directory open, synchronous read, basic file info, close. Writes, asynchronous I/O, save handling and full file information are not yet supported. First build failed on the C++ trigraph warning; corrected and native/host bridge CI 49724771072 passed.

Local original game replay and ARM link succeeded. B13-internal.vpk SHA256 67765ffe7fb3fa315e97a0820429b5e19c55cc458bb1185679459417ded0f76b. ZIP verified. Installed under TCNYC0014; Vita3K 3923/OpenGL software executed B13.elf. With no partition directories, the original game attempted to open `\\Device\\Harddisk0\\partition1\\`, received STATUS_OBJECT_NAME_NOT_FOUND, and advanced to ordinal 165. After creating empty sandboxed partition directories E/C/X/Y/Z, the same native app returned STATUS_SUCCESS on opening E and stopped at 218 (NtQueryVolumeInformationFile). This is an actual open, not a fabricated success. Host replay matched. No original menu or game frame yet. No public VPK/release; no full game assets in lab beyond default.xbe.

B14 source changes add automatic partition directory creation, host-backed volume size query, guest contiguous memory backing and aliases. Separate validation is required; not claimed as functioning until tested.
