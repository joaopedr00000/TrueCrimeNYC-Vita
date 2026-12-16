#!/usr/bin/env python3
"""Generate NYC guest C++ locally, without a desktop renderer or Windows import library."""
import argparse
import hashlib
import pathlib
import subprocess
import sys

EXPECTED = "0ca011f37a49a6f372012c4a5103951ff955af66"
REPO = pathlib.Path(__file__).resolve().parents[4]

def validate(path):
    with path.open("rb") as f:
        if f.read(4) != b"XBEH":
            raise ValueError("Not an Xbox XBE image")
        f.seek(0)
        digest = hashlib.sha1()
        for block in iter(lambda: f.read(1 << 20), b""):
            digest.update(block)
    if digest.hexdigest() != EXPECTED:
        raise ValueError("This B03 supports only the exact upstream NTSC SHA-1")
    return digest.hexdigest()

def main():
    p = argparse.ArgumentParser()
    p.add_argument("xbe", type=pathlib.Path)
    p.add_argument("--recompiler", type=pathlib.Path)
    p.add_argument("--grid-patch", type=pathlib.Path)
    p.add_argument("--output", type=pathlib.Path)
    p.add_argument("--check-only", action="store_true")
    args = p.parse_args()
    try:
        print("Verified NTSC SHA-1:", validate(args.xbe), flush=True)
        if args.check_only:
            return
        if not all((args.recompiler, args.grid_patch, args.output)):
            p.error("generation requires --recompiler, --grid-patch and --output")
        out = args.output.resolve()
        if out == REPO or REPO in out.parents:
            raise ValueError("Use a new output directory outside the repository")
        out.mkdir(parents=True, exist_ok=False)
        subprocess.run([str(args.recompiler.resolve()), str(REPO / "config/game.toml"),
                        str(args.xbe.resolve()), str(out), "--xdk", str(REPO / "sdk/xdk")],
                       cwd=REPO, check=True)
        subprocess.run([str(args.grid_patch.resolve()), str(out), "64"], cwd=REPO, check=True)
        names = ["x86_func_mapping.cpp", "x86_recomp_shared.h", "image_symbols.h", "hook_exports.h"]
        names.extend(f"x86_recomp.{i}.cpp" for i in range(64))
        missing = [n for n in names if not (out / n).is_file()]
        if missing:
            raise ValueError("Incomplete generation: " + ", ".join(missing))
        print("Generated 64 guest partitions locally; ARMv7 integration is still required.")
    except (ValueError, OSError, subprocess.CalledProcessError) as e:
        print(f"Generation failed: {e}", file=sys.stderr)
        raise SystemExit(1)
if __name__ == "__main__":
    main()
