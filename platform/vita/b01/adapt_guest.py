#!/usr/bin/env python3
"""Adapt known bulk-pointer expressions in locally generated NTSC C++.
Reject unknown pointer forms; never publish generated output.
"""
import argparse
import pathlib
import re

PTR = re.compile(r"X86_PTR\(([^,]+),\s*([^()]+)\)")
STORE = re.compile(r"\*X86_PTR\(X86Xmm,\s*([^()]+)\)\s*=\s*(ctx\.xmm\[\d+\]);")
LOAD = re.compile(r"\*X86_PTR\(X86Xmm,\s*([^()]+)\)")
X87 = re.compile(r"(x87_(?:load|store)80\()(X86_PTR\(uint8_t,\s*([^()]+)\))")
MEMSET = re.compile(r"std::memset\(X86_PTR\(uint8_t,\s*([^()]+)\),\s*0,\s*16\)")
def adapt(text):
    text = STORE.sub(r"x86_guest_store_xmm(base,\1,\2);", text)
    text = LOAD.sub(r"x86_guest_load_xmm(base,\1)", text)
    text = X87.sub(r"\1x86_guest_span(base,\3,10)", text)
    text = MEMSET.sub(r"std::memset(x86_guest_span(base,\1,16),0,16)", text)
    for line in text.splitlines():
        if "X86_PTR(" not in line:
            continue
        matches = list(PTR.finditer(line))
        if (not matches or len(matches) != line.count("X86_PTR(")
                or "__atomic_" not in line
                or any(m.group(1) not in ("uint8_t", "uint32_t") for m in matches)):
            raise ValueError("Unreviewed bulk pointer expression: " + line[:200])
    return text
FUNCTION = re.compile(r"(?m)^(\s*X86_FUNC\(__imp__sub_([0-9A-Fa-f]{8})\)\s*\{)")
def instrument(text):
    text, count = FUNCTION.subn(lambda m: m.group(1) + "\n    tcnyc::profile::Scope tcnyc_profile_scope(0x" + m.group(2) + "u);", text)
    if not count:
        raise ValueError("No generated function definitions found in partition")
    return '#include "cpu/vita_profile.h"\n' + text, count
def main():
    p = argparse.ArgumentParser()
    p.add_argument("source", type=pathlib.Path)
    p.add_argument("output", type=pathlib.Path)
    p.add_argument("--profile", action="store_true", help="instrument direct and indirect guest functions for a private diagnostic build")
    args = p.parse_args()
    source, output = args.source.resolve(), args.output.resolve()
    repo = next((p for p in pathlib.Path(__file__).resolve().parents
                 if (p / "sdk/runtime").is_dir() and (p / "config/game.toml").is_file()), None)
    if output == source or source in output.parents or (repo is not None and (output == repo or repo in output.parents)):
        p.error("output must be a separate new directory outside the repository")
    partitions = [source / f"x86_recomp.{i}.cpp" for i in range(64)]
    files = partitions + [source / n for n in ("x86_func_mapping.cpp", "x86_recomp_shared.h", "image_symbols.h", "hook_exports.h")]
    if not all(f.is_file() for f in files):
        p.error("missing generated partition/header")
    output.mkdir(parents=True, exist_ok=False)
    total = 0
    for f in files:
        text = f.read_text()
        if f in partitions:
            text = adapt(text)
            if args.profile:
                text, count = instrument(text)
                total += count
        (output / f.name).write_text(text)
    if args.profile:
        (output / "guest_profile.enabled").write_text(str(total) + "\n")
        print(f"Profile scopes inserted: {total}")
    print("64 partitions adapted to the opt-in segmented ABI; no game link or runtime validation yet.")
if __name__ == "__main__":
    main()
