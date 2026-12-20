#!/usr/bin/env python3
"""Build data/char_readings_tw.tsv: the readings Taiwan gives a character, for the Windows engine's character table.

The table (data/char_to_keys.json) gives each character one reading.  The engine adds the character's other readings
under their own keys; on the Mac, librime does that from the dictionaries build_rime_dicts.py writes.  Terra Pinyin
reads as the Mainland does (期 qi1, 微 wei1), so for a character McBopomofo lists, its readings are the ones
build_rime_dicts.py chooses a character's own reading from: McBopomofo's, and the Ministry's in a syllable McBopomofo
does not have (the Ministry's other tones are often a second reading).  Where the Ministry does not have the character
and Terra Pinyin and pypinyin agree on a syllable McBopomofo does not give at all (唑: McBopomofo ㄕˋ, both of them
zuo4), McBopomofo is not taken: the character is left out, and the engine reads it from Terra Pinyin as before.

Each line: the character, a tab, its readings as the keys that type them on the standard layout (char_to_keys.json's
form: no key for the first tone), separated by spaces; McBopomofo's first, in its order, then the Ministry's.

Inputs, as used for the file in data/:
  McBopomofo     https://github.com/openvanilla/McBopomofo   f370963   Source/Data/BPMFBase.txt   (MIT)
  moedict-data   https://github.com/g0v/moedict-data         a6dc997   dict-revised.json.xz       (the Ministry of
                 Education's Revised Mandarin Chinese Dictionary, CC BY-ND 3.0 TW; format conversion allowed)
  Terra Pinyin   packaging/payload/rime/terra_pinyin.dict.yaml (its syllables, for the 唑 test)
  pypinyin 0.55.0

  python3 packaging/build_char_readings.py --bpmfbase BPMFBase.txt --moedict dict-revised.json.xz [--out data/char_readings_tw.tsv]
"""
from __future__ import annotations

import argparse
import json
import lzma
import re
from collections import defaultdict
from pathlib import Path

from pypinyin import Style, pinyin

ROOT = Path(__file__).resolve().parents[1]
SYMBOLS = dict(zip("ㄅㄆㄇㄈㄉㄊㄋㄌㄍㄎㄏㄐㄑㄒㄓㄔㄕㄖㄗㄘㄙㄧㄨㄩㄚㄛㄜㄝㄞㄟㄠㄡㄢㄣㄤㄥㄦ",
                   "1qaz2wsxedcrfv5tgbyhnujm8ik,9ol.0p;/-"))
TONES = {"ˉ": "", "ˊ": "6", "ˇ": "3", "ˋ": "4", "˙": "7"}


def keys_of(bopomofo: str) -> str | None:
    """One syllable of bopomofo (its tone mark before or after, none for the first tone) as keys: ㄓㄨㄤˋ -> 5j;4."""
    tone, out = "", ""
    for ch in bopomofo:
        if ch in TONES:
            tone = TONES[ch]
        elif ch in SYMBOLS:
            out += SYMBOLS[ch]
        else:
            return None
    return out + tone if out else None


def toneless(keys: str) -> str:
    return keys[:-1] if keys[-1:] in ("6", "3", "4", "7") else keys


def syllable(p: str) -> str:
    """As build_rime_dicts.py writes a pinyin syllable: v for ü, er for erhua's r, the tone always a digit."""
    p = p.strip().lower().replace("ü", "v").replace("u:", "v")
    if re.fullmatch(r"r[1-5]?", p):
        p = "er" + p[1:]
    if p in ("er", "er1"):
        return "er5"
    return p if p[-1:].isdigit() else p + "1"


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--bpmfbase", type=Path, required=True)
    ap.add_argument("--moedict", type=Path, required=True)
    ap.add_argument("--terra", type=Path, default=ROOT / "packaging/payload/rime/terra_pinyin.dict.yaml")
    ap.add_argument("--out", type=Path, default=ROOT / "data/char_readings_tw.tsv")
    a = ap.parse_args()

    # McBopomofo: "char bopomofo pinyin keys class"; erhua's ㄦ, written without a tone, is ㄦ˙ (build_rime_dicts.py)
    mcb_keys: dict[str, list[str]] = defaultdict(list)
    mcb_pinyin: dict[str, list[str]] = defaultdict(list)
    for line in a.bpmfbase.read_text(encoding="utf-8").splitlines():
        f = line.split()
        if len(f) < 3 or len(f[0]) != 1:
            continue
        p = syllable(f[2])
        k = "-7" if p == "er5" else keys_of(f[1])
        if k and k not in mcb_keys[f[0]]:
            mcb_keys[f[0]].append(k)
        if p not in mcb_pinyin[f[0]]:
            mcb_pinyin[f[0]].append(p)

    # the Ministry: a character's heteronyms, in its order (its notes in parentheses dropped, as build_rime_dicts.py does)
    raw = lzma.open(a.moedict).read() if a.moedict.suffix == ".xz" else a.moedict.read_bytes()
    moe_keys: dict[str, list[str]] = defaultdict(list)
    moe_has: set[str] = set()
    for e in json.loads(raw):
        t = e.get("title", "")
        if len(t) != 1 or "{" in t:
            continue
        for h in e.get("heteronyms", []):
            b = re.sub(r"（[^）]*）", "", h.get("bopomofo") or "").strip()
            if not b:
                continue
            moe_has.add(t)
            parts = [x for x in re.split("[\\s　]+", b) if x]
            k = keys_of(parts[0]) if len(parts) == 1 else None
            if k and k not in moe_keys[t]:
                moe_keys[t].append(k)

    terra: dict[str, set[str]] = defaultdict(set)
    body = False
    for line in a.terra.read_text(encoding="utf-8").splitlines():
        if not body:
            body = line.startswith("...")
            continue
        f = line.split("\t")
        if len(f) >= 2 and len(f[0]) == 1 and not line.startswith("#"):
            terra[f[0]].add(f[1])

    out, left_out = [], []
    for c in sorted(mcb_keys):
        first = syllable(pinyin(c, style=Style.TONE3, neutral_tone_with_five=True)[0][0])
        if c not in moe_has and any(first[:-1] == q[:-1] for q in terra[c]) \
                and not any(p[:-1] == q[:-1] for p in mcb_pinyin[c] for q in [first, *terra[c]]):
            left_out.append(c)
            continue
        readings = list(mcb_keys[c])
        readings += [k for k in moe_keys.get(c, ()) if all(toneless(k) != toneless(q) for q in mcb_keys[c])]
        out.append(f"{c}\t{' '.join(readings)}\n")

    a.out.write_text(
        "# The readings Taiwan gives a character (packaging/build_char_readings.py): McBopomofo's (MIT,\n"
        "# https://github.com/openvanilla/McBopomofo), and the Ministry of Education's Revised Mandarin Chinese\n"
        "# Dictionary's (CC BY-ND 3.0 TW, via https://github.com/g0v/moedict-data) in syllables McBopomofo does not have.\n"
        "# char<TAB>keys on the standard bopomofo layout, space-separated (no key for the first tone)\n"
        + "".join(out), encoding="utf-8", newline="\n")
    print(json.dumps({"characters": len(out), "readings": sum(len(l.split("\t")[1].split()) for l in out),
                      "left_out (McBopomofo not taken)": len(left_out)}, ensure_ascii=False))


if __name__ == "__main__":
    main()
