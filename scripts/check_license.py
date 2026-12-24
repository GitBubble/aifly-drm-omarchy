#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Enforceable GPL-2.0-only / MIT dual-license & source-only compliance gate.

Verifies:
  1. Verbatim GPL-2.0-only text exists at LICENSE and LICENSES/GPL-2.0-only.txt,
     verbatim MIT text exists at LICENSES/MIT.txt, and LICENSE-NOTICE.md exists.
  2. All kernel/ source files and Kbuild declare SPDX-License-Identifier: GPL-2.0-only
     (not deprecated GPL-2.0), use MODULE_LICENSE("GPL v2") (not "GPL"), have no
     AI MODULE_AUTHOR tag, and include zero HiSilicon proprietary vendor headers.
  3. Explicit GPL-2.0 Section 2(a) patch exists for drm_trace.h.
  4. All tools/, scripts/ (incl. chroot-bin/), and Makefile declare SPDX-License-Identifier: MIT.
  5. Source-only distribution invariant: no tracked *.ko files and no prebuilt .ko
     tarball packaging target in Makefile.
"""
from __future__ import annotations

import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def check_repo(root: Path) -> list[str]:
    errors: list[str] = []

    # 1. Full license texts (GPL-2.0 Section 1)
    root_lic = root / "LICENSE"
    gpl_lic = root / "LICENSES" / "GPL-2.0-only.txt"
    mit_lic = root / "LICENSES" / "MIT.txt"
    notice = root / "LICENSE-NOTICE.md"

    for p in (root_lic, gpl_lic):
        if not p.is_file():
            errors.append(f"[MISSING_GPL] Missing {p.relative_to(root)}")
        else:
            txt = p.read_text(encoding="utf-8")
            if "GNU GENERAL PUBLIC LICENSE" not in txt or "Version 2, June 1991" not in txt or len(txt) < 17000:
                errors.append(f"[TRUNCATED_GPL] {p.relative_to(root)} must contain full verbatim GPL-2.0 text")

    if not mit_lic.is_file():
        errors.append("[MISSING_MIT] Missing LICENSES/MIT.txt")
    else:
        txt = mit_lic.read_text(encoding="utf-8")
        if "MIT License" not in txt or "Permission is hereby granted, free of charge" not in txt:
            errors.append("[TRUNCATED_MIT] LICENSES/MIT.txt must contain full verbatim MIT text")

    if not notice.is_file():
        errors.append("[MISSING_NOTICE] Missing LICENSE-NOTICE.md")

    # 2. Kernel sources & Kbuild
    kernel_files = sorted((root / "kernel").glob("*.[ch]")) + [root / "Kbuild"]
    vendor_inc_re = re.compile(r'^\s*#\s*include\s+[<"](?:ot_|hi_mpi|hi_common|gfbg|svp_)', re.M)
    for p in kernel_files:
        rel = p.relative_to(root)
        txt = p.read_text(encoding="utf-8")
        first_lines = "\n".join(txt.splitlines()[:3])
        if "SPDX-License-Identifier: GPL-2.0-only" not in first_lines:
            errors.append(f"[KERNEL_SPDX] {rel} must declare 'SPDX-License-Identifier: GPL-2.0-only' in header")
        if vendor_inc_re.search(txt):
            errors.append(f"[VENDOR_HEADER] {rel} includes proprietary vendor header")
        if "MODULE_LICENSE(" in txt:
            if 'MODULE_LICENSE("GPL v2")' not in txt:
                errors.append(f'[MODULE_LICENSE] {rel} must use MODULE_LICENSE("GPL v2") for GPL-2.0-only')
        if 'MODULE_AUTHOR("Antigravity")' in txt:
            errors.append(f'[MODULE_AUTHOR] {rel} contains AI MODULE_AUTHOR("Antigravity")')

    # 3. GPL-2.0 Section 2(a) patch
    patch_file = root / "kernel" / "patches" / "0001-drm-trace-out-of-tree-include-path.patch"
    if not patch_file.is_file():
        errors.append("[MISSING_PATCH] Missing kernel/patches/0001-drm-trace-out-of-tree-include-path.patch")
    else:
        ptxt = patch_file.read_text(encoding="utf-8")
        if "GPL-2.0-only" not in ptxt or "TRACE_INCLUDE_PATH" not in ptxt:
            errors.append("[PATCH_HEADER] drm_trace.h patch missing SPDX or TRACE_INCLUDE_PATH hunk")

    # 4. Userspace tools/, scripts/, Makefile -> MIT SPDX
    mit_files: list[Path] = [root / "Makefile"]
    mit_files.extend(sorted((root / "tools").glob("*.c")))
    for p in sorted((root / "scripts").rglob("*")):
        if p.is_file() and p.name != "__pycache__" and p.suffix != ".pyc":
            mit_files.append(p)

    for p in mit_files:
        rel = p.relative_to(root)
        first_lines = "\n".join(p.read_text(encoding="utf-8").splitlines()[:3])
        if "SPDX-License-Identifier: MIT" not in first_lines:
            errors.append(f"[MIT_SPDX] {rel} missing 'SPDX-License-Identifier: MIT' in header")

    # 5. Source-only distribution invariants
    mk_txt = (root / "Makefile").read_text(encoding="utf-8")
    if "prebuilt.tar.gz" in mk_txt:
        errors.append("[PREBUILT_TARGET] Makefile must not define prebuilt .ko tarball target (source-only repo)")

    try:
        tracked = subprocess.check_output(
            ["git", "-C", str(root), "ls-files"], text=True
        ).splitlines()
        ko_tracked = [f for f in tracked if f.endswith(".ko")]
        if ko_tracked:
            errors.append(f"[TRACKED_KO] Compiled kernel modules must not be tracked: {ko_tracked}")
    except Exception as exc:
        errors.append(f"[GIT_CHECK_ERR] Failed to inspect git tracked files: {exc}")

    return errors


def main() -> int:
    errs = check_repo(ROOT)
    if errs:
        print(f"[FAIL] License compliance gate failed ({len(errs)} violation(s)):", file=sys.stderr)
        for e in errs:
            print(f"  - {e}", file=sys.stderr)
        return 1
    print("[PASS] License compliance gate passed (GPL-2.0-only kernel / MIT userspace / source-only)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
