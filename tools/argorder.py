#!/usr/bin/env python3
"""Finds calls whose result depends on the order of their arguments, which C
leaves open and compilers for x86 and ARM settle differently: an argument
that fills a variable (&size) beside one that reads it, and two arguments
that draw random numbers or read on in a stream."""
import glob
import re
import sys

STEP = re.compile(r"\b(msvc_rand|random_cycles|get8|get14|get32|getf|take)\s*\(")
KEYWORDS = {"if", "while", "for", "switch", "return", "sizeof"}


def clean(text):
    """Comments and strings blanked, the lines kept."""
    def blank(m):
        return re.sub(r"[^\n]", " ", m.group(0))
    return re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', blank, text, flags=re.S)


def arguments(text, at):
    depth, start, out = 0, at + 1, []
    for i in range(at, len(text)):
        c = text[i]
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
            if depth == 0:
                return out + [text[start:i]]
        elif c == "," and depth == 1:
            out.append(text[start:i])
            start = i + 1
    return []


found = 0
for path in sorted(glob.glob("src/**/*.[ch]", recursive=True) + glob.glob("src/**/*.m", recursive=True)
                   + glob.glob("tests/*.c")):
    text = clean(open(path, encoding="utf-8").read())
    for m in re.finditer(r"\b([A-Za-z_]\w*)\s*\(", text):
        if m.group(1) in KEYWORDS:
            continue
        args = arguments(text, m.end() - 1)
        bad = sum(1 for a in args if STEP.search(a)) > 1
        for i, a in enumerate(args):
            for name in re.findall(r"\(.*?&\s*([A-Za-z_]\w*)\b(?!\s*(?:\[|\.|->))", a, flags=re.S):
                bad |= any(re.search(r"(?<![&\w.>])%s\b" % name, b) for j, b in enumerate(args) if j != i)
        if bad:
            line = text.count("\n", 0, m.start()) + 1
            print("%s:%d: %s(%s)" % (path, line, m.group(1), " ".join(",".join(args).split())[:110]))
            found += 1
sys.exit(found > 0)
