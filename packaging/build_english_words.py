#!/usr/bin/env python3
"""Build data/english_words.txt: the common words 英文補完 offers in the Windows version, the most used first.

SCOWL says which words are words and how they are written (Taiwan, iPhone); the counts of Google Books say how much each
is used.  Google's own 1-gram files for English are 13.4 GB, so two lists other people made from them are read instead:
the 10,000 most used words of the books of 2010-2019, whose order is taken where a word is in it, and the counts over
1880-2020 for the rest.  Both are compared as occurrences per million words.

A third of SCOWL's words are in neither.  Most are ordinary inflected forms (passwords, servers, websites), which the
second list's makers left out, so that says little about how much they are used.  Such a word's use is estimated from its
base word's, by the share its kind of form usually has (FORM_SHARE, the medians where both counts are known, rounded
down).  Not being in the first list says more: the word is used less than the 10,000th.  An estimate above that is wrong,
and the more it is above, the less common the form must be for its base word (haves, wills, whats): it is put as far below
that limit as it came out above.  Forms in -er and -est are used so little (1 or 2 % of the base word) and so unevenly
(biggest, but justest and lefter) that an estimated one comes after every other word: it is offered when nothing else
fits.  A word whose base word has no count either goes by its SCOWL size.

Left out:
  - SCOWL above size 60 (its spell checker size).  The UK Advanced Cryptics Dictionary's words are all in size 85, and
    Australian spellings and words are skipped, so neither of those notices applies (SCOWL's Copyright file says when).
  - words too short to be offered: the engine offers a word after three letters and only if it saves two, or saves one
    and puts the capitals right (windows/docs/punctuation-composition-spec.md, 9.1)
  - all but the MAX_WORDS most used
  - packaging/english_words_blocked.txt: slurs, profanity and the like, which must never be suggested
Added: packaging/english_words_names.txt, a hand-made list of modern names with their own capitals.

Inputs, as used for the file in data/ (kept outside the repo; their SHA-256 is checked, --any-version skips that):
  SCOWL (ESDB)       https://github.com/en-wl/wordlist  92f7c7b   data/scowl-pre.txt, data/extra, data/hacker
                     (MIT-like; its Copyright file is reproduced in windows/install/legal/THIRD-PARTY-LICENSES.txt)
  gwordlist          https://github.com/hackerb9/gwordlist  5e99024   frequency-alpha-alldicts.txt   (CC BY 3.0)
  google-books-ngram-frequency   https://github.com/orgtre/google-books-ngram-frequency  e20471c
                     ngrams/1grams_english.csv   (CC BY 3.0)
  both made from the Google Books Ngram corpus, version 20200217, CC BY 3.0
  (https://storage.googleapis.com/books/ngrams/books/datasetsv3.html)

  python -I packaging/build_english_words.py --sources ../english-words-src [--out data/english_words.txt]

--sources: a folder with scowl/, gwordlist/ and google-books-top/, each holding the files named above.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import re
import unicodedata
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FILES = {
    "scowl/scowl-pre.txt": "a5fe3f11682a6ab9d31f2ea2a185833b1a01be7af83409c671bd0756a870f6c7",
    "scowl/extra": "9bdc3f148247cc4b570af3a0e0fefb7e9bf18e695ec3ea740601294ac645518b",
    "scowl/hacker": "31431b5f5d485b1e58d12651fcc0ba4e92cce8cc7aacce14fc24f5f3a2b165fa",
    "gwordlist/frequency-alpha-alldicts.txt": "4ba1c1e1fe8eb29eed128bb906bb6ee11ed40c19233321b6ad75cbd7139702d6",
    "google-books-top/1grams_english.csv": "f7f63aa08f0bb2f7f654cddff3a7ced4968b27887b2c0e7cd4b4d108221e197d",
}
MAX_SIZE = 60
MAX_WORDS = 40000
SIZE_PER_MILLION = {35: 0.5, 40: 0.3, 50: 0.1, 60: 0.02}     # for a word no count is known for
FORM_SHARE = {"est": 0.01, "er": 0.015, "ing": 0.15, "ed": 0.25, "s": 0.3, "": 0.25}   # ... or this part of its base word's
NAME_PER_MILLION = 20.0                                       # the hand-made names: about the 4,000th word
NOT_WORDS = {"pre", "suf", "we", "wp", "x"}                   # prefixes, endings, parts of phrases, Roman numerals

WORD = re.compile(r"[A-Za-z][A-Za-z'-]*[A-Za-z]")


def plain(word: str) -> str:
    """Without accents: café -> cafe (what the keyboard types)."""
    return "".join(c for c in unicodedata.normalize("NFD", word) if not unicodedata.combining(c))


def spelling_kept(info: str) -> bool:
    """The variant part of a line ("A Z", "Bv", "_V"): kept when it is the usual spelling somewhere but Australia."""
    codes = info.split()
    return any(re.fullmatch(r"[ABZ_][.=?]?", c) for c in codes)


def scowl_words(path: Path, sizes: dict[str, int], base: dict[str, str]) -> None:
    group = ""                                                # the lemma of the group; "-" on its later lines
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.split(" #", 1)[0].strip()
        if not line or line.startswith("#") or ": " not in line:
            continue
        head, rest = line.split(": ", 1)
        m = re.match(r"(\d+)\b", head)
        if not m:
            continue
        size = int(m.group(1))
        fields, kept = rest.split(": "), True
        if re.fullmatch(r"[ABZCD_][^ ]?( [ABZCD_][^ ]?)*( \{\d+\})?", fields[0]) and len(fields) > 1:
            kept = spelling_kept(fields[0])
            fields = fields[1:]
        lemma = re.split(r" [<{(]", fields[0], maxsplit=1)[0]
        if lemma.strip() != "-":
            group = lemma
        if not kept or size > MAX_SIZE or re.search(r"\bAU\b", head):
            continue
        pos = re.search(r"<([^>/]*)", fields[0])
        if pos and pos.group(1).strip("→") in NOT_WORDS:
            continue
        entries = [lemma]
        for entry in re.split(r"[,|]", ": ".join(fields[1:]).replace("(", " ").replace(")", " ")):
            entry = entry.strip()
            if ": " in entry:                                 # a variant of a derived form ("V: Ashkenazis")
                info, entry = entry.split(": ", 1)
                if not spelling_kept(info):
                    continue
            entries.append(entry)
        for entry in entries:
            word = plain(entry.strip().strip("-!@~*†?"))
            if not WORD.fullmatch(word) or word.endswith(("'s", "s'")):
                continue
            sizes[word] = min(size, sizes.get(word, 99))
            base.setdefault(word.lower(), plain(group.strip("-!@~*†?")).lower())


def form(word: str, base: str) -> str:
    return next((e for e in FORM_SHARE if e and word.endswith(e) and not base.endswith(e)), "")


def first_guess(typed: str, words: list[str]) -> str:
    """What the engine offers for `typed`, small letters, with nothing learned (windows/engine/english.cpp, find)."""
    n = len(typed)
    return next((w for w in words if w.lower().startswith(typed) and (len(w) >= n + 2 or (len(w) == n + 1 and w[:n] != typed))), "")


# What the list must get right, checked before it is written: beginnings whose first guess was once a form nobody uses
# (haves, justest, lefter), and new words in books' blind spot that must still be there.
FIRST_GUESSES = {"hav": "having", "jus": "justice", "lef": "leftist", "las": "laser", "mus": "music", "wil": "William",
                 "ove": "overall", "wha": "whatever", "yes": "yesterday", "bad": "badly", "websit": "websites"}
MUST_HAVE = ("websites", "passwords", "servers", "downloads", "smartphones", "screenshots")
MEASURED_FIRST = 5000                                         # the first this many all have a count of their own


def check(words: list[str], estimated: set[str]) -> None:
    wrong = [f"{w} is number {i + 1} by an estimate" for i, w in enumerate(words[:MEASURED_FIRST]) if w in estimated]
    for typed, want in FIRST_GUESSES.items():
        got = first_guess(typed, words)
        if got != want:
            wrong.append(f"{typed} gives {got or 'nothing'}, not {want}")
    wrong += [f"{w} is missing" for w in MUST_HAVE if w not in words]
    if wrong:
        raise SystemExit("the list is not written:\n  " + "\n  ".join(wrong))


def read_blocked(path: Path) -> tuple[set[str], tuple[str, ...]]:
    exact, stems = set(), []
    for line in path.read_text(encoding="utf-8").splitlines():
        word = line.split("#", 1)[0].strip().lower()
        if word.endswith("*"):
            stems.append(word[:-1])
        elif word:
            exact.add(word)
    return exact, tuple(stems)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--sources", type=Path, required=True)
    ap.add_argument("--out", type=Path, default=ROOT / "data/english_words.txt")
    ap.add_argument("--any-version", action="store_true", help="do not check that the inputs are the files named above")
    a = ap.parse_args()
    for name, want in FILES.items():
        got = hashlib.sha256((a.sources / name).read_bytes()).hexdigest()
        if got != want and not a.any_version:
            raise SystemExit(f"{name} is not the file this list is made from (SHA-256 {got}); --any-version to go on")

    sizes: dict[str, int] = {}
    base: dict[str, str] = {}
    for name in ("scowl-pre.txt", "extra", "hacker"):
        scowl_words(a.sources / "scowl" / name, sizes, base)

    # occurrences per million, by the word in small letters; and the capitals Google Books has most often
    usual: dict[str, str] = {}
    counts: dict[str, int] = {}
    for line in (a.sources / "gwordlist/frequency-alpha-alldicts.txt").read_text(encoding="utf-8").splitlines():
        f = line.split()
        if len(f) < 3 or not f[0].isdigit():
            continue
        counts[f[1].lower()] = int(f[2].replace(",", ""))
        usual[f[1].lower()] = f[1]
    total = sum(counts.values())
    per_million = {w: n * 1e6 / total for w, n in counts.items()}
    with open(a.sources / "google-books-top/1grams_english.csv", encoding="utf-8", newline="") as f:
        rows = list(csv.DictReader(f))
    recent_total = int(rows[-1]["freq"]) and sum(int(r["freq"]) for r in rows) / float(rows[-1]["cumshare"])
    for r in rows:
        per_million[r["ngram"].lower()] = int(r["freq"]) * 1e6 / recent_total

    forms: dict[str, list[str]] = defaultdict(list)
    for word in sizes:
        forms[word.lower()].append(word)
    exact, stems = read_blocked(ROOT / "packaging/english_words_blocked.txt")
    names = [w for w in (line.split("#", 1)[0].strip() for line in
                         (ROOT / "packaging/english_words_names.txt").read_text(encoding="utf-8").splitlines()) if w]

    score: dict[str, float] = {}
    left_out = {"blocked": 0, "short": 0, "less used": 0}
    limit = int(rows[-1]["freq"]) * 1e6 / recent_total         # the 10,000th word's; a word not in that list is used less

    def used(low: str, size: int) -> float:
        if low in per_million:
            return per_million[low]
        if base.get(low, low) in per_million:
            value = per_million[base[low]] * FORM_SHARE[form(low, base[low])]
            return value if value < limit else limit * limit / value
        return SIZE_PER_MILLION[min(s for s in SIZE_PER_MILLION if s >= size)]
    for low, written in forms.items():
        # one way to write each word: the usual one in books when SCOWL has it too (China, not china), else small letters
        word = usual.get(low) if usual.get(low) in written else low if low in written else sorted(written)[0]
        value = used(low, min(sizes[w] for w in written))
        if low in exact or low.startswith(stems):
            left_out["blocked"] += 1
        elif len(word) < (4 if word != low else 5):
            left_out["short"] += 1
        else:
            score[word] = value
    by_low = {w.lower(): w for w in score}
    for i, name in enumerate(names):                          # among themselves in the file's order (Taiwan before Taichung)
        old = by_low.get(name.lower())
        value = max(NAME_PER_MILLION * (1 - i / 1e5), score.pop(old, 0.0) if old else 0.0)
        score[name] = value
        by_low[name.lower()] = name

    words = sorted(score, key=lambda w: (-score[w], w.lower(), w))
    left_out["less used"] = max(0, len(words) - MAX_WORDS)
    del words[MAX_WORDS:]
    estimated = {w for w in words if w.lower() not in per_million} - set(names)
    words.sort(key=lambda w: w in estimated and form(w.lower(), base.get(w.lower(), w.lower())) in ("er", "est"))   # (stable)
    head = ("# The common words 英文補完 offers, the most used first.  Made by packaging/build_english_words.py from SCOWL\n"
            "# (https://github.com/en-wl/wordlist, Copyright 2000-2026 by Kevin Atkinson), in the order of the Google Books\n"
            "# Ngram counts (CC BY 3.0; through gwordlist and google-books-ngram-frequency, CC BY 3.0), with modern names added\n"
            "# by hand.  Licences: windows/install/legal/NOTICE.txt.\n")
    check(words, estimated)
    a.out.write_text(head + "\n".join(words) + "\n", encoding="utf-8", newline="\n")
    print(f"{a.out}: {len(words)} words, {a.out.stat().st_size / 1024:.0f} KB "
          f"(SCOWL <= {MAX_SIZE}: {len(forms)}; {len(names)} names by hand; left out {left_out})")


if __name__ == "__main__":
    main()
