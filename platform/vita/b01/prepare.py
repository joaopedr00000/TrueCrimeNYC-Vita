#!/usr/bin/env python3
"""B02: local-only asset inventory and raw guest pointer audit. No game data is copied."""
import argparse
import hashlib
import json
import pathlib
import re
from collections import defaultdict

def inventory(root):
    groups = defaultdict(list)
    files = 0
    total = 0
    for path in sorted(root.rglob("*")):
        if path.is_symlink() or not path.is_file():
            continue
        digest = hashlib.sha256()
        size = 0
        with path.open("rb") as f:
            for block in iter(lambda: f.read(1 << 20), b""):
                digest.update(block)
                size += len(block)
        groups[(digest.hexdigest(), size)].append(path.relative_to(root).as_posix())
        files += 1
        total += size
    unique = sum(size for _, size in groups)
    return {"files": files, "bytes": total, "unique_bytes": unique,
            "potential_duplicate_bytes": total - unique,
            "objects": [{"sha256": h, "bytes": size, "paths": paths}
                        for (h, size), paths in sorted(groups.items())]}

RAW = re.compile(r"\b(?:g_base|base|mem::Base\(\))\s*\+")
ALLOC = re.compile(r"\b(?:VirtualAlloc|mmap|mprotect|MapViewOfFileEx)\s*\(")
def audit(root):
    hits = []
    for folder in ("sdk/runtime", "sdk/tools/recomp", "src", "generated"):
        for path in sorted((root / folder).rglob("*")):
            if path.suffix not in (".h", ".hpp", ".cpp", ".c"):
                continue
            with path.open(encoding="utf-8", errors="replace") as f:
                for line_no, line in enumerate(f, 1):
                    for kind, pattern in (("raw_guest_address_candidate", RAW), ("host_vm_api", ALLOC)):
                        if pattern.search(line):
                            hits.append({"path": path.relative_to(root).as_posix(),
                                         "line": line_no, "kind": kind, "excerpt": line.strip()[:240]})
    return {"warning": "Lexical candidates only, not an exhaustive pointer audit",
            "count": len(hits), "generated_present": (root / "generated").is_dir(), "hits": hits}

def main():
    p = argparse.ArgumentParser()
    p.add_argument("mode", choices=("assets", "audit"))
    p.add_argument("root", type=pathlib.Path)
    args = p.parse_args()
    if not args.root.is_dir():
        p.error("root must be an existing directory")
    print(json.dumps(inventory(args.root) if args.mode == "assets" else audit(args.root),
                     indent=2, ensure_ascii=False))
if __name__ == "__main__":
    main()
