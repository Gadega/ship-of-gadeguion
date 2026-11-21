#!/usr/bin/env python3
"""Stub inventory: what the PS3 port puts in place of SoH's own code.

For every symbol the decompiled game C needs from outside itself
(core-c-check/undefined.txt) this finds the object that provides it in the
final link (linker map), the PS3 source body and how it behaves (EMPTY,
CONST, SHORT, REAL), and where SoH implements the same function (size in
lines). It also lists every `#ifdef __PS3__` / `#if defined(__PS3__)` block
in upstream files that contains an early `return` (skipped SoH code).

Usage: scripts/stub_inventory.py [out.txt]   (default stub-inventory/report.txt)
"""
import os
import re
import sys
from collections import defaultdict

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MAP = os.path.join(ROOT, "native-link-check/oot-native.map")
UNDEF = os.path.join(ROOT, "core-c-check/undefined.txt")
UP = os.path.join(ROOT, "upstream/shipwright")
SOH_DIRS = [os.path.join(UP, "soh/soh"), os.path.join(UP, "libultraship/src")]
PS3_DIRS = [os.path.join(ROOT, "ps3_platform/source"), os.path.join(ROOT, "native-link-check/objects")]
SRC_EXT = (".c", ".cpp", ".inc", ".h")


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


def kept_sections():
    """symbol -> object path, for .text.<sym> sections that were kept (have an address)."""
    out = {}
    text = read(MAP)
    # Skip the "Discarded input sections" part.
    start = text.find("Linker script and memory map")
    lines = text[start:].splitlines()
    i = 0
    while i < len(lines):
        m = re.match(r"^ \.text\.(\S+)\s*(.*)$", lines[i])
        if m:
            name, rest = m.group(1), m.group(2)
            if not rest.strip() and i + 1 < len(lines):
                rest = lines[i + 1]
                i += 1
            mm = re.match(r"\s*0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S+)", rest)
            if mm and int(mm.group(1), 16) != 0:
                out.setdefault(name, (mm.group(3), int(mm.group(2), 16)))
        i += 1
    return out


def source_files(dirs):
    for d in dirs:
        for base, _, files in os.walk(d):
            for f in files:
                if f.endswith(SRC_EXT) and ".bak" not in f:
                    yield os.path.join(base, f)


def strip_comments(s):
    s = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), s, flags=re.S)
    s = re.sub(r"//[^\n]*", "", s)
    return s


def find_definitions(name, files_text):
    """Yield (path, line, body) for function definitions of `name`."""
    pat = re.compile(r"(?<![\w.>])" + re.escape(name) + r"\s*\(")
    for path, text in files_text:
        if name not in text:
            continue
        for m in pat.finditer(text):
            # Find the matching ')' then require '{' (definition) not ';'.
            depth, j = 0, m.end() - 1
            while j < len(text):
                if text[j] == "(":
                    depth += 1
                elif text[j] == ")":
                    depth -= 1
                    if depth == 0:
                        break
                j += 1
            k = j + 1
            while k < len(text) and text[k] in " \t\r\n":
                k += 1
            # allow 'const', 'noexcept', 'override' etc.
            mm = re.match(r"(?:const|noexcept|override|final|\s)*", text[k:])
            k += mm.end()
            if k >= len(text) or text[k] != "{":
                continue
            # Line must look like a definition start (not a call inside an expression).
            line_start = text.rfind("\n", 0, m.start()) + 1
            prefix = text[line_start:m.start()]
            if re.search(r"(=|return|\(|,|\bif\b|\bwhile\b)\s*$", prefix):
                continue
            depth, e = 0, k
            while e < len(text):
                if text[e] == "{":
                    depth += 1
                elif text[e] == "}":
                    depth -= 1
                    if depth == 0:
                        break
                e += 1
            body = text[k + 1:e]
            yield path, text.count("\n", 0, m.start()) + 1, body


def classify(body):
    b = strip_comments(body)
    b = re.sub(r"\(void\)\s*\w+\s*;", "", b)  # (void)param;
    stmts = [s.strip() for s in re.split(r";", b) if s.strip()]
    if not stmts:
        return "EMPTY"
    if len(stmts) == 1 and re.fullmatch(
            r"return\s*(\(?[\w:<>]*\)?\s*)?(-?\d+[uUlLfF]*|0x[0-9a-fA-F]+|true|false|nullptr|NULL|\{\s*\}|[\w:]+\{\s*\}|\"[^\"]*\"|\w+)?",
            stmts[0]):
        return "CONST"
    if len(stmts) <= 3:
        return "SHORT"
    return "REAL"


def short(body, n=110):
    s = re.sub(r"\s+", " ", strip_comments(body)).strip()
    return s if len(s) <= n else s[: n - 3] + "..."


def rel(p):
    return os.path.relpath(p, ROOT)


def main():
    out_path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "stub-inventory/report.txt")
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    kept = kept_sections()
    undef = [l.strip() for l in read(UNDEF).splitlines() if l.strip()]
    ps3_files = [(p, read(p)) for p in source_files(PS3_DIRS)]
    soh_files = [(p, read(p)) for p in source_files(SOH_DIRS)]

    rows = []
    for sym in undef:
        obj = kept.get(sym)
        ps3 = list(find_definitions(sym, ps3_files))
        soh = list(find_definitions(sym, soh_files))
        if ps3:
            path, line, body = ps3[0]
            kind = classify(body)
            where = f"{rel(path)}:{line}"
            desc = short(body)
        else:
            kind, where, desc = ("LIBRARY" if obj else "NOT-LINKED"), (rel(obj[0]) if obj else "-"), ""
        soh_where = ", ".join(f"{rel(p)}:{l} ({b.count(chr(10)) + 1} lines)" for p, l, b in soh[:2]) or "-"
        rows.append((kind, sym, where, desc, soh_where, obj))

    order = {"EMPTY": 0, "CONST": 1, "SHORT": 2, "REAL": 3, "LIBRARY": 4, "NOT-LINKED": 5}
    rows.sort(key=lambda r: (order[r[0]], r[1]))
    counts = defaultdict(int)
    for r in rows:
        counts[r[0]] += 1

    # Skipped upstream code: PS3 blocks that return early.
    skips = []
    pat_if = re.compile(r"^\s*#\s*(if|ifdef|ifndef|elif)\b.*__PS3__")
    for path in source_files([os.path.join(UP, "soh/src"), os.path.join(UP, "soh/soh"), os.path.join(UP, "libultraship/src"), os.path.join(UP, "soh/include")]):
        lines = read(path).splitlines()
        i = 0
        while i < len(lines):
            if pat_if.match(lines[i]) and "ifndef" not in lines[i] and "!defined" not in lines[i]:
                depth, j, block = 1, i + 1, []
                while j < len(lines) and depth:
                    t = lines[j].strip()
                    if re.match(r"#\s*if", t):
                        depth += 1
                    elif re.match(r"#\s*endif", t):
                        depth -= 1
                    elif depth == 1 and re.match(r"#\s*(else|elif)", t):
                        break
                    if depth:
                        block.append(lines[j])
                    j += 1
                code = strip_comments("\n".join(block))
                if re.search(r"\breturn\b[^;]*;", code) and len(code.strip().splitlines()) <= 12:
                    first = next((l.strip() for l in code.splitlines() if l.strip()), "")
                    skips.append((rel(path), i + 1, re.sub(r"\s+", " ", code.strip())[:140]))
                i = j
            else:
                i += 1

    with open(out_path, "w") as f:
        f.write("Stub inventory (scripts/stub_inventory.py)\n")
        f.write("Symbols the game C needs from outside: %d\n" % len(rows))
        for k in order:
            f.write("  %-10s %d\n" % (k, counts[k]))
        f.write("\nEMPTY = PS3 body does nothing; CONST = returns a fixed value; SHORT = <=3 statements;\n"
                "REAL = PS3 has real code; LIBRARY = provided by a linked object without PS3 source match.\n")
        cur = None
        for kind, sym, where, desc, soh_where, obj in rows:
            if kind != cur:
                cur = kind
                f.write("\n===== %s =====\n" % kind)
            f.write("%s\n    ps3: %s%s\n    soh: %s\n" % (sym, where, ("  { " + desc + " }") if desc and kind != "REAL" else "", soh_where))
        f.write("\n===== PS3 early returns in upstream code (%d) =====\n" % len(skips))
        for p, l, c in skips:
            f.write("%s:%d  %s\n" % (p, l, c))
    print("wrote", rel(out_path))
    for k in order:
        print("  %-10s %d" % (k, counts[k]))
    print("  early-return PS3 blocks", len(skips))


if __name__ == "__main__":
    main()
