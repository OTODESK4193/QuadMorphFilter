#!/usr/bin/env python3
"""Static checks modeled after MITOSIS build-gate rules."""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / "Source"

PAT_FMT_S = re.compile(r"String::formatted[^\n]*%s")
PAT_STR = re.compile(r'"((?:\\.|[^"\\])*)"')

def strip_comments(line: str) -> str:
    # Simple single-line // comment stripper (string-aware).
    in_str = False
    esc = False
    i = 0
    while i < len(line):
        ch = line[i]
        if in_str:
            if esc:
                esc = False
            elif ch == "\\":
                esc = True
            elif ch == '"':
                in_str = False
        else:
            if ch == '"':
                in_str = True
            elif ch == "/" and i + 1 < len(line) and line[i + 1] == "/":
                return line[:i]
        i += 1
    return line

def main() -> int:
    fmt_hits = []
    non_ascii_hits = []

    for p in sorted(SRC.rglob("*")):
        if p.suffix not in (".cpp", ".h"):
            continue
        text = p.read_text(encoding="utf-8", errors="replace")
        is_ui = ("UI" in p.parts) or (p.name in ("PluginEditor.cpp", "PluginEditor.h"))
        for ln, line in enumerate(text.splitlines(), 1):
            if PAT_FMT_S.search(line):
                fmt_hits.append(f"{p.relative_to(ROOT)}:{ln}: {line.strip()}")
            if is_ui:
                code = strip_comments(line)
                for m in PAT_STR.finditer(code):
                    s = m.group(1)
                    if any(ord(c) > 127 for c in s):
                        non_ascii_hits.append(f"{p.relative_to(ROOT)}:{ln}: {s}")

    print(f"String::formatted.*%s : {len(fmt_hits)}")
    for h in fmt_hits:
        print(f"  {h}")
    print(f"UI non-ASCII literals : {len(non_ascii_hits)}")
    for h in non_ascii_hits:
        print(f"  {h}")

    return 1 if (fmt_hits or non_ascii_hits) else 0

if __name__ == "__main__":
    sys.exit(main())
