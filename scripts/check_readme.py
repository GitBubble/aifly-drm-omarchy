#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Enforceable open-source README gate based on 5Mcv4He/github-readme-skill.

Validates that a README.md satisfies the high-star landing-page contract before
any open-source release / git push. Exits 0 on PASS, 1 on FAIL.
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

DECORATIVE_EMOJIS = (
    "✨", "🚀", "💪", "🔥", "⭐", "🎉", "💎", "🌟", "🏆", "💯", "🎯", "👏", "🙌", "🥳", "⚡", "💥", "❤️", "💖",
)

FORBIDDEN_CHECKMARKS = (
    "✓", "✗", "✅", "❌", "✔", "✘", "☑", "☒",
)

WHY_HEADING_RE = re.compile(r"^#{2,3}\s+(?:为什么|why\b)", re.I)
RELEASE_NOTES_HEADING_RE = re.compile(r"^##\s+.*(release\s*notes|更新日志|版本记录|changelog)", re.I)

BANNED_FLUFF = (
    "欢迎贡献",
    "如有问题请提 issue",
    "如有问题请提issue",
    "欢迎提 pr",
    "欢迎提pr",
    "built with love",
    "a powerful web framework",
    "another tool for developers",
    "一个强大的框架",
)

INSTALL_HEADING_RE = re.compile(
    r"^##\s+.*(快速开始|快速上手|安装|快速安装|quick\s*start|install|getting\s*started)",
    re.I,
)
BARE_URL_RE = re.compile(r"(?<![(\"'`=])https?://[^\s<>)\"']+")
TABLE_SEP_RE = re.compile(r"^\s*\|?(?:\s*:?-{3,}:?\s*\|)+\s*:?-{3,}:?\s*\|?\s*$")


def check_readme_text(text: str, max_lines: int = 200, forbid_zero_atc: bool = False) -> list[str]:
    errors: list[str] = []
    lines = text.splitlines()
    n_lines = len(lines)

    # 1. Landing-page line limit
    if n_lines >= max_lines:
        errors.append(f"[LINE_LIMIT] README has {n_lines} lines (must be < {max_lines}; move deep docs to docs/).")
    if n_lines < 25:
        errors.append(f"[TOO_SHORT] README has only {n_lines} lines (missing required sections).")

    # 2. Centered hero structure
    if '<p align="center">' not in text and "<p align='center'>" not in text:
        errors.append('[CENTER_HERO] Missing centered `<p align="center">` header/value-prop block.')

    # 3. shields.io flat-square badges (>= 2)
    shields = re.findall(r"https://img\.shields\.io/[^\s)\"']+", text)
    if len(shields) < 2:
        errors.append(f"[BADGES] Found {len(shields)} shields.io badges (need >= 2 incl. project data badges).")
    elif not any("style=flat-square" in s for s in shields):
        errors.append("[BADGE_STYLE] shields.io badges must use `style=flat-square`.")

    # Parse fenced code blocks & heading positions
    in_code = False
    install_line = None
    first_hero_line = None
    has_install_code = False
    in_install_section = False
    in_release_notes = False
    has_release_notes = False
    why_heading_lines: list[tuple[int, str]] = []
    checkmark_lines: list[tuple[int, str]] = []
    verbose_rn_lines: list[tuple[int, int]] = []
    prose_streak = 0
    max_prose_streak = 0
    bare_url_lines: list[tuple[int, str]] = []
    has_table = False

    for i, raw in enumerate(lines, 1):
        stripped = raw.strip()
        if stripped.startswith("```"):
            in_code = not in_code
            if in_code:
                if first_hero_line is None and i > 5:
                    first_hero_line = i
                if in_install_section:
                    has_install_code = True
            prose_streak = 0
            continue

        if in_code:
            prose_streak = 0
            continue

        # Check checkmarks outside code blocks
        found_cm = [c for c in FORBIDDEN_CHECKMARKS if c in raw]
        if found_cm:
            checkmark_lines.append((i, "".join(found_cm)))

        # Check heading
        if stripped.startswith("## ") or stripped.startswith("### "):
            if WHY_HEADING_RE.match(stripped):
                why_heading_lines.append((i, stripped))
            if stripped.startswith("## "):
                if INSTALL_HEADING_RE.match(stripped):
                    if install_line is None:
                        install_line = i
                    in_install_section = True
                    in_release_notes = False
                elif RELEASE_NOTES_HEADING_RE.match(stripped):
                    has_release_notes = True
                    in_release_notes = True
                    in_install_section = False
                else:
                    in_install_section = False
                    in_release_notes = False
            prose_streak = 0
            continue

        # Enforce concise Release Notes bullets (strip markdown link URLs before measuring)
        if in_release_notes and re.match(r"^[-*]\s+", stripped):
            visible = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", stripped)
            visible = re.sub(r"`([^`]+)`", r"\1", visible)
            if len(visible) > 130:
                verbose_rn_lines.append((i, len(visible)))

        # Check image / <samp> hero demo before install
        if first_hero_line is None and i > 3:
            if (
                re.search(r"!\[[^\]]*\]\((?!https://img\.shields\.io)", stripped)
                or (re.search(r"<img\s+", stripped, re.I) and "shields.io" not in stripped)
                or "<samp>" in stripped
            ):
                first_hero_line = i

        # Check markdown table
        if TABLE_SEP_RE.match(raw):
            has_table = True

        # Check bare URLs outside fenced code, markdown links, HTML attributes
        cleaned = re.sub(r"\[[^\]]*\]\([^)]*\)", "", raw)
        cleaned = re.sub(r"<[^>]+>", "", cleaned)
        cleaned = re.sub(r"`[^`]*`", "", cleaned)
        for m in BARE_URL_RE.finditer(cleaned):
            bare_url_lines.append((i, m.group(0)))

        # Check prose wall (> 6 consecutive plain non-list, non-table, non-HTML lines)
        is_plain_prose = (
            bool(stripped)
            and not stripped.startswith(("#", "-", "*", ">", "|", "<", "---"))
            and not re.match(r"^\d+\.\s", stripped)
        )
        if is_plain_prose:
            prose_streak += 1
            max_prose_streak = max(max_prose_streak, prose_streak)
        else:
            prose_streak = 0

    # 4. Hero demo before install
    if install_line is None:
        errors.append("[QUICK_START] Missing Quick Start / Install section (`## 快速开始` / `## Quick Start`).")
    else:
        if first_hero_line is None or first_hero_line > install_line:
            errors.append(
                f"[HERO_DEMO] Missing Hero Demo (terminal output / screenshot / `<samp>`) before install heading (line {install_line})."
            )
        if not has_install_code:
            errors.append("[INSTALL_CMD] Quick Start / Install section must contain a copy-paste runnable fenced code block.")

    # 5. Quantitative benchmark / comparison table
    if not has_table:
        errors.append("[BENCHMARK_TABLE] Missing quantitative comparison / benchmark Markdown table.")

    # 6. No decorative emojis & no checkmarks/crosses
    found_emojis = [e for e in DECORATIVE_EMOJIS if e in text]
    if found_emojis:
        errors.append(f"[EMOJI_DISCIPLINE] Decorative emojis forbidden: {' '.join(found_emojis)}.")
    if checkmark_lines:
        sample = ", ".join(f"L{ln}:{cm}" for ln, cm in checkmark_lines[:5])
        errors.append(f"[NO_CHECKMARKS] Checkmarks/crosses (✓ ✗ ✅ ❌) forbidden ({len(checkmark_lines)} line(s): {sample}).")

    # 6b. No "为什么 / Why" preachy headings; require concise Release Notes
    if why_heading_lines:
        sample = ", ".join(f"L{ln}:{hd[:32]}" for ln, hd in why_heading_lines[:3])
        errors.append(f"[NO_WHY_HEADING] Avoid '为什么/Why' headings ({sample}); use direct `## Release Notes`.")
    if not has_release_notes:
        errors.append("[RELEASE_NOTES] Missing concise `## Release Notes` section.")
    if verbose_rn_lines:
        sample = ", ".join(f"L{ln}({sz}c)" for ln, sz in verbose_rn_lines[:4])
        errors.append(f"[CONCISE_BULLETS] Release Notes bullet too verbose (>130 chars): {sample}.")

    # 7. No bare URLs
    if bare_url_lines:
        sample = ", ".join(f"L{ln}:{u[:42]}" for ln, u in bare_url_lines[:3])
        errors.append(f"[BARE_URL] Found {len(bare_url_lines)} bare URL(s) outside code blocks ({sample}); wrap in `[text](url)`.")

    # 8. No banned fluff phrases
    low = text.lower()
    found_fluff = [p for p in BANNED_FLUFF if p in low]
    if found_fluff:
        errors.append(f"[NO_FLUFF] Remove boilerplate fluff: {', '.join(found_fluff)}.")

    # 9. No prose wall
    if max_prose_streak > 6:
        errors.append(f"[PROSE_WALL] Found {max_prose_streak}-line uninterrupted prose paragraph (max 6; break up with bullets/tables/code).")

    # 10. Centered <sub> license footer near bottom
    tail = "\n".join(lines[-20:])
    if "<sub>" not in tail or not re.search(r"license|mit|apache|gpl|协议|许可", tail, re.I):
        errors.append("[FOOTER_LICENSE] Bottom 20 lines must end with centered `<sub>` License footer.")

    if forbid_zero_atc and re.search(r"zero[\s\-]*atc|零[\s\-]*atc", text, re.I):
        errors.append("[FORBIDDEN_TERM] Found disallowed `Zero-ATC` / `零ATC` wording.")

    return errors


def self_test() -> int:
    bad = """# My Tool 🚀
A powerful web framework. Built with love.
Visit https://example.com directly.
欢迎贡献，如有问题请提 issue。
## 为什么不用手工测试
- ✓ 这是一个带勾叉的条目
"""
    bad_errs = check_readme_text(bad)
    assert any("[NO_WHY_HEADING]" in e for e in bad_errs), bad_errs
    assert any("[NO_CHECKMARKS]" in e for e in bad_errs), bad_errs
    assert any("[RELEASE_NOTES]" in e for e in bad_errs), bad_errs
    assert len(bad_errs) >= 9, f"Expected bad README to trigger >=9 errors, got {bad_errs}"

    good = """<p align="center">
  <samp>tool-demo --bench  ->  63.53 FPS | 0 KB leak</samp>
</p>

<h1 align="center">DemoTool</h1>

<p align="center">
  <b>面向嵌入式 NPU 的自动化压测工具，一条命令跑完 48 模型并发验证。</b>
  <br>
  零黑屏 · 零泄漏 · 逐字节对齐
</p>

<p align="center">
  <img src="https://img.shields.io/badge/models-48%2F48_PASS-brightgreen?style=flat-square" alt="models">
  <img src="https://img.shields.io/badge/license-MIT-blue?style=flat-square" alt="license">
</p>

<br>

---

```text
$ demo-tool run --all
[48/48] PASS | YOLOv8s 63.53 FPS | MMZ delta: +0.0 MiB
```

<br>

---

## Release Notes

### v1.0.0
- 自动化拉取、编译并并发压测 48 个模型，退出后 MMZ 零泄漏。
- 拆通道校验 Box / Cls 精度，拦截全张量 Cosine 假阳性。

## 实测对比

| 方案 | 耗时 | 桌面共存 | MMZ 泄漏 |
| --- | --- | --- | --- |
| 传统脚本 | 45 min | 需关桌面 | 未检查 |
| **DemoTool** | **3 min** | **1080p 在线** | **0 KB** |

## 快速开始

```bash
git clone https://gitcode.com/ArthurBetter/demo-tool.git && cd demo-tool && ./run.sh
```

<br>

---

<p align="center">
  <a href="docs/guide.md">完整文档</a>
</p>

<p align="center">
  <sub>MIT License</sub>
</p>
"""
    good_errs = check_readme_text(good)
    assert not good_errs, f"Expected compliant README to pass, got {good_errs}"
    print(f"[SELF-TEST PASS] Bad README rejected ({len(bad_errs)} violations); compliant README passed (0 violations).")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Enforce github-readme-skill standards on one or more README.md files.")
    ap.add_argument("files", nargs="*", type=Path, help="Path(s) to README.md")
    ap.add_argument("--max-lines", type=int, default=200)
    ap.add_argument("--forbid-zero-atc", action="store_true")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()

    if args.self_test:
        return self_test()
    if not args.files:
        ap.error("Provide README path(s) or --self-test")

    failed = 0
    for fp in args.files:
        if not fp.is_file():
            print(f"[FAIL] {fp}: file not found", file=sys.stderr)
            failed += 1
            continue
        text = fp.read_text(encoding="utf-8")
        errs = check_readme_text(text, max_lines=args.max_lines, forbid_zero_atc=args.forbid_zero_atc)
        n_lines = len(text.splitlines())
        if errs:
            print(f"[FAIL] {fp} ({n_lines} lines) — {len(errs)} violation(s):")
            for e in errs:
                print(f"  - {e}")
            failed += 1
        else:
            print(f"[PASS] {fp} ({n_lines} lines) — 0 violations")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
