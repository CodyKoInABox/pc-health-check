#!/usr/bin/env python3
"""Generate site/viewer/guide-data.js from the app's own text tables.

The online Report Viewer (site/viewer.html) rebuilds the Health summary and the
"What you can do" tips from a saved JSON report, like the app does. It needs the
same words the app uses, so this script copies them out of the C++ sources:

- src/core/guide/plain_text.cpp      plain-language headline and "why" per rule id
- src/core/guide/recommendations.cpp tip table (triggers, difficulty, steps, benefit)
- src/core/*/labels.cpp and src/core/compare/metric_policy.cpp  property labels

Usage:
  python3 tools/gen_site_guide.py          rewrite site/viewer/guide-data.js
  python3 tools/gen_site_guide.py --check  exit 1 if the file is out of date (CI)
"""
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "site" / "viewer" / "guide-data.js"

TOKEN = re.compile(
    r'''(?P<ws>\s+|//[^\n]*|/\*.*?\*/)
      |(?P<str>L?"(?:\\.|[^"\\])*")
      |(?P<punct>[{}(),;])
      |(?P<word>[A-Za-z_][A-Za-z0-9_:]*|\d+)
      |(?P<other>.)''', re.S | re.X)


def unescape(lit):
    body = lit[lit.index('"') + 1:-1]
    out, i = [], 0
    while i < len(body):
        c = body[i]
        if c != "\\":
            out.append(c)
            i += 1
            continue
        n = body[i + 1]
        if n in "uU":
            width = 4 if n == "u" else 8
            out.append(chr(int(body[i + 2:i + 2 + width], 16)))
            i += 2 + width
            continue
        out.append({"n": "\n", "r": "\r", "t": "\t"}.get(n, n))
        i += 2
    return "".join(out)


def tokens(text):
    """Tokens with adjacent string literals joined, as the compiler does."""
    result = []
    for m in TOKEN.finditer(text):
        kind = m.lastgroup
        if kind == "ws":
            continue
        value = m.group(kind)
        if kind == "str":
            s = unescape(value)
            if result and result[-1][0] == "str":
                result[-1] = ("str", result[-1][1] + s)
            else:
                result.append(("str", s))
        else:
            result.append((kind, value))
    return result


def parse_braced(toks, i):
    """Parse a {...} initializer starting at toks[i] == '{'. Returns (list, next index)."""
    assert toks[i] == ("punct", "{"), toks[i]
    i += 1
    items, current = [], []
    while True:
        kind, value = toks[i]
        if (kind, value) == ("punct", "{"):
            sub, i = parse_braced(toks, i)
            current.append(sub)
            continue
        if (kind, value) == ("punct", "}"):
            if current:
                items.append(current[0] if len(current) == 1 else current)
            return items, i + 1
        if (kind, value) == ("punct", ","):
            items.append(current[0] if len(current) == 1 else current)
            current = []
        else:
            current.append(value)
        i += 1


def read(rel):
    return (ROOT / rel).read_text(encoding="utf-8")


def plain_texts():
    text = read("src/core/guide/plain_text.cpp")
    start = text.index("kTexts[] =")
    toks = tokens(text[text.index("{", start):])
    table, _ = parse_braced(toks, 0)
    out = {}
    for rule_id, (headline, why) in table:
        out[rule_id] = {"headline": headline, "why": why}
    return out


MASKS = {"kOnInfo": ["info"], "kOnUnavailable": ["unavailable"], "kOnPossible": ["possible"],
         "kOnConfirmed": ["confirmed"], "kOnProblems": ["possible", "confirmed"]}
DIFFICULTY = {"D::Easy": "easy", "D::Moderate": "moderate", "D::Advanced": "advanced"}


def as_list(v):
    return v if isinstance(v, list) else [v]


def trigger(t):
    t = as_list(t)
    rule = t[0]
    if rule == "kNeedsAdminRule":
        rule = "*needs-administrator"
    statuses = ["possible", "confirmed"]
    if len(t) > 1:
        statuses = []
        for part in t[1:]:
            for name in as_list(part):
                if name != "|":
                    statuses += [s for s in MASKS[name] if s not in statuses]
    return {"ruleId": rule, "statuses": statuses}


def tips():
    text = read("src/core/guide/recommendations.cpp")
    body = text[text.index("std::vector<TipRule> buildTable()"):text.index("return t;")]
    out = []
    for m in re.finditer(r"t\.push_back\(", body):
        toks = tokens(body[m.end():])
        rule, _ = parse_braced(toks, 0)
        rid, trig, context, diff, title, lead, steps, benefit = rule
        out.append({
            "id": rid,
            "triggers": [trigger(t) for t in as_list(trig) if t != []],
            "context": [c for c in as_list(context) if c != []],
            "difficulty": DIFFICULTY[diff],
            "title": title,
            "lead": lead,
            "steps": as_list(steps),
            "benefit": benefit,
        })
    return out


LABEL = re.compile(r'\{\s*L"([a-z0-9_.]+)"\s*,\s*((?:L"(?:\\.|[^"\\])*"\s*)+)')


def labels():
    out = {}
    files = sorted((ROOT / "src/core").glob("*/labels.cpp")) + [ROOT / "src/core/compare/metric_policy.cpp"]
    for path in files:
        for key, lits in LABEL.findall(path.read_text(encoding="utf-8")):
            text = "".join(unescape(s) for s in re.findall(r'L"(?:\\.|[^"\\])*"', lits))
            if text and key not in out:
                out[key] = text
    return dict(sorted(out.items()))


def render():
    data = {"plainText": plain_texts(), "tips": tips(), "labels": labels()}
    body = json.dumps(data, ensure_ascii=False, indent=1, sort_keys=False)
    return ("// Generated by tools/gen_site_guide.py from the app's C++ text tables. Do not edit.\n"
            "// Regenerate with: python3 tools/gen_site_guide.py\n"
            "export default " + body + ";\n")


def main():
    text = render()
    if "--check" in sys.argv:
        if not OUT.exists() or OUT.read_text(encoding="utf-8") != text:
            print(f"{OUT.relative_to(ROOT)} is out of date; run python3 tools/gen_site_guide.py", file=sys.stderr)
            return 1
        return 0
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(text, encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
