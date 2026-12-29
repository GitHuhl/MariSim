#!/usr/bin/env python3
"""Checks the documentation: relative links and #anchors resolve, and the trackers use only the
statuses they define. Prints how many entries have each status; the trackers don't store those
numbers, because every change would then edit the same lines. Run from anywhere:
python3 -I tools/check_docs.py"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PAGES = [ROOT / "README.md", ROOT / "CLAUDE.md"] + [p for p in sorted(ROOT.glob("docs/**/*.md")) if "upstream" not in p.parts]
errors = []


def text_of(page):
    return re.sub(r"```.*?```", "", page.read_text(), flags=re.S)


def anchors(page):
    """GitHub's heading anchors."""
    out = set()
    for title in re.findall(r"^#+ +(.+?) *$", text_of(page), flags=re.M):
        title = re.sub(r"\[([^]]*)\]\([^)]*\)", r"\1", title).lower()
        slug = re.sub(r"[^\w\- ]", "", title).replace(" ", "-")
        n = 0
        while (slug if n == 0 else f"{slug}-{n}") in out:
            n += 1
        out.add(slug if n == 0 else f"{slug}-{n}")
    return out


def table_rows(section):
    rows = [[c.strip() for c in line.strip("|").split("|")] for line in section.splitlines() if line.startswith("|")]
    return rows[0], rows[2:]


def check_links():
    for page in PAGES:
        for target in re.findall(r"\]\(([^)\s]+)\)", text_of(page)):
            if re.match(r"[a-z]+:", target):
                continue
            path, _, anchor = target.partition("#")
            dest = (page.parent / path).resolve() if path else page
            where = f"{page.relative_to(ROOT)}: {target}"
            if not dest.exists():
                errors.append(f"{where}: no such file")
            elif anchor and dest.suffix == ".md" and anchor not in anchors(dest):
                errors.append(f"{where}: no such heading")


def count_statuses(name):
    """Counts the statuses in a tracker's tables, in the order its introduction defines them."""
    text = (ROOT / "docs/trackers" / name).read_text()
    counts = dict.fromkeys(re.findall(r"^- \*\*(.+?):\*\*", text, flags=re.M), 0)
    for title, section in re.findall(r"^## (.+?)\n(.*?)(?=^## |\Z)", text, flags=re.S | re.M):
        if not re.search(r"^\|", section, flags=re.M):
            continue
        header, rows = table_rows(section)
        if len(header) < 2 or header[1] != "Status":
            continue
        for row in rows:
            if row[1] in counts:
                counts[row[1]] += 1
            else:
                errors.append(f"{name}: {title}: {row[0]}: unknown status '{row[1]}'")
    return counts


def summary(noun, counts):
    return f"{sum(counts.values())} {noun}: " + ", ".join(f"{n} {status.lower()}" for status, n in counts.items())


check_links()
simulation = count_statuses("simulation.md")
features = count_statuses("features.md")
problems = len(re.findall(r"^### ", (ROOT / "docs/trackers/known-problems.md").read_text(), flags=re.M))

print(summary("simulated aspects", simulation))
print(summary("features", features))
print(f"{problems} known problems")
print("\n".join(errors) if errors else f"OK: {len(PAGES)} pages")
sys.exit(1 if errors else 0)
