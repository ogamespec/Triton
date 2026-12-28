#!/usr/bin/env python3
"""Check TRITON's localization catalog against the Russian source strings.

Usage:  python tools/i18n_check.py [--write-keys build/ru_keys.json]

The UI, logs and data tables keep Russian source strings as translation keys.
This tool extracts every such literal that can reach the player and verifies
that assets/i18n/strings.tsv contains a complete, non-empty translation for
English, German, Kazakh and Simplified Chinese with matching printf
placeholders.
"""

from __future__ import annotations

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCE_FILES = [
    "app.cpp",
    "abyssal.cpp",
    "achievements.cpp",
    "artifacts.cpp",
    "data.cpp",
    "debug.cpp",
    "events.cpp",
    "events/abyssal.cpp",
    "events/transport.cpp",
    "game.cpp",
    "level.cpp",
    "save.cpp",
    "savedrun.cpp",
    "screens.cpp",
    "screens2.cpp",
    "story.cpp",
    "story_dive.cpp",
    "story_logic.cpp",
    "story_ui.cpp",
]
# Story Mode event definitions are separate modules, same as the timed
# transport/abyssal events. Pick up every src/events/story_*.cpp automatically
# so adding a new expedition never needs an edit here.
SOURCE_FILES += [
    f"events/{path.name}" for path in sorted((ROOT / "src" / "events").glob("story_*.cpp"))
]
CATALOG = ROOT / "assets" / "i18n" / "strings.tsv"
LANGS = ["en", "de", "kk", "zh"]
CYRILLIC = re.compile(r"[А-Яа-яЁё]")
PRINTF = re.compile(r"%(?:%|[-+#0]*\d*(?:\.\d+)?(?:hh|h|ll|l|L|z|j|t)?[diouxXfFeEgGaAcspn])")


def decode_cpp(raw: str) -> str:
    out: list[str] = []
    i = 0
    simple = {
        "n": "\n",
        "t": "\t",
        "r": "\r",
        "a": "\a",
        "b": "\b",
        "f": "\f",
        "v": "\v",
        "0": "\0",
        "\\": "\\",
        '"': '"',
        "'": "'",
        "?": "?",
    }
    while i < len(raw):
        c = raw[i]
        if c != "\\":
            out.append(c)
            i += 1
            continue
        i += 1
        if i >= len(raw):
            break
        e = raw[i]
        if e in simple:
            out.append(simple[e])
            i += 1
        elif e == "x":
            i += 1
            start = i
            while i < len(raw) and raw[i] in "0123456789abcdefABCDEF":
                i += 1
            out.append(chr(int(raw[start:i] or "0", 16)))
        elif e == "u" and i + 4 < len(raw):
            out.append(chr(int(raw[i + 1 : i + 5], 16)))
            i += 5
        elif e == "U" and i + 8 < len(raw):
            out.append(chr(int(raw[i + 1 : i + 9], 16)))
            i += 9
        else:
            out.append(e)
            i += 1
    return "".join(out)


def lex_literals(text: str) -> list[tuple[int, int, str]]:
    """Return (start, end, decoded value) for every string literal."""
    out: list[tuple[int, int, str]] = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == "/" and i + 1 < n and text[i + 1] == "/":
            j = text.find("\n", i)
            i = n if j < 0 else j
        elif c == "/" and i + 1 < n and text[i + 1] == "*":
            j = text.find("*/", i + 2)
            i = n if j < 0 else j + 2
        elif c == '"':
            j = i + 1
            while j < n:
                if text[j] == "\\":
                    j += 2
                    continue
                if text[j] == '"':
                    break
                j += 1
            out.append((i, j + 1, decode_cpp(text[i + 1 : j])))
            i = j + 1
        elif c == "'":
            j = i + 1
            while j < n:
                if text[j] == "\\":
                    j += 2
                    continue
                if text[j] == "'":
                    break
                j += 1
            i = j + 1
        else:
            i += 1
    return out


def merged_literals(text: str) -> list[tuple[int, int, str]]:
    literals = lex_literals(text)
    merged: list[tuple[int, int, str]] = []
    i = 0
    while i < len(literals):
        start, end, value = literals[i]
        parts = [value]
        while i + 1 < len(literals):
            next_start, next_end, next_value = literals[i + 1]
            if re.fullmatch(r"\s*", text[end:next_start]):
                parts.append(next_value)
                end = next_end
                i += 1
            else:
                break
        merged.append((start, end, "".join(parts)))
        i += 1
    return merged


def extract_source_keys() -> tuple[dict[str, list[str]], list[str]]:
    keys: dict[str, list[str]] = {}
    warnings: list[str] = []
    for name in SOURCE_FILES:
        path = ROOT / "src" / name
        text = path.read_text(encoding="utf-8")
        for start, _end, value in merged_literals(text):
            if not CYRILLIC.search(value):
                continue
            line = text.count("\n", 0, start) + 1
            keys.setdefault(value, []).append(f"{name}:{line}")
    return keys, warnings


def escape_field(s: str) -> str:
    return s.replace("\\", "\\\\").replace("\t", "\\t").replace("\n", "\\n").replace("\r", "\\r")


def unescape_field(s: str) -> str:
    out: list[str] = []
    i = 0
    while i < len(s):
        if s[i] == "\\" and i + 1 < len(s):
            c = s[i + 1]
            out.append({"n": "\n", "t": "\t", "r": "\r", "\\": "\\"}.get(c, "\\" + c))
            i += 2
        else:
            out.append(s[i])
            i += 1
    return "".join(out)


def printf_sig(s: str) -> list[str]:
    return [m.group(0)[-1] for m in PRINTF.finditer(s)]


def load_catalog() -> tuple[dict[str, list[str]], list[str]]:
    rows: dict[str, list[str]] = {}
    errors: list[str] = []
    for line_no, raw in enumerate(CATALOG.read_text(encoding="utf-8-sig").splitlines(), 1):
        if not raw or raw.startswith("#"):
            continue
        fields = raw.split("\t")
        if len(fields) != 5:
            errors.append(f"strings.tsv:{line_no}: expected 5 columns, got {len(fields)}")
            continue
        key = unescape_field(fields[0])
        if key in rows:
            errors.append(f"strings.tsv:{line_no}: duplicate key {key!r}")
        rows[key] = [unescape_field(f) for f in fields[1:]]
    return rows, errors


def main() -> int:
    source_keys, _ = extract_source_keys()
    if "--write-keys" in sys.argv:
        target = Path(sys.argv[sys.argv.index("--write-keys") + 1])
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(
            json.dumps(sorted(source_keys, key=lambda k: source_keys[k][0]), ensure_ascii=False, indent=1),
            encoding="utf-8",
        )

    catalog, errors = load_catalog()
    missing = sorted(set(source_keys) - set(catalog))
    extra = sorted(set(catalog) - set(source_keys))
    for key in missing:
        errors.append(f"missing translation for {source_keys[key][0]}: {key!r}")
    for key in extra:
        errors.append(f"catalog key is not used by the game: {key!r}")
    for key, values in catalog.items():
        sig = printf_sig(key)
        for lang, value in zip(LANGS, values):
            if not value.strip():
                errors.append(f"[{lang}] empty translation for {key!r}")
            if printf_sig(value) != sig:
                errors.append(f"[{lang}] placeholder mismatch for {key!r}: {printf_sig(value)} != {sig}")
            if lang != "kk" and CYRILLIC.search(value):
                errors.append(f"[{lang}] untranslated Cyrillic in {key!r}: {value!r}")

    print(f"source keys: {len(source_keys)}, catalog rows: {len(catalog)}")
    if errors:
        for err in errors[:120]:
            print("ERROR:", err)
        if len(errors) > 120:
            print(f"... and {len(errors) - 120} more")
        print(f"FAILED: {len(errors)} problem(s)")
        return 1
    print("OK: all player-facing strings are translated with matching placeholders")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
