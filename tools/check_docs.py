#!/usr/bin/env python3
"""Checks the documentation: relative links and #anchors resolve, and the trackers' counts match
their tables. Run from anywhere: python3 -I tools/check_docs.py"""
import re
import sys
from collections import Counter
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


def check_tracker(name):
    """Returns the total per status after checking the 'At a glance' table."""
    sections = dict(re.findall(r"^## (.+?)\n(.*?)(?=^## |\Z)", (ROOT / "docs/trackers" / name).read_text(), flags=re.S | re.M))
    header, rows = table_rows(sections["At a glance"])
    totals = Counter()
    for row in rows:
        counted = Counter(r[1] for r in table_rows(sections[row[0]])[1])
        for status, given in zip(header[1:], row[1:]):
            if given.isdigit() and int(given) != counted[status]:
                errors.append(f"{name}: {row[0]}: {status} says {given}, the table has {counted[status]}")
        unknown = set(counted) - set(header)
        if unknown:
            errors.append(f"{name}: {row[0]}: unknown status {', '.join(sorted(unknown))}")
        totals += counted
    return totals


def check_summary(page, total, statuses, totals, noun):
    want = f"{total} {noun}"
    text = (ROOT / page).read_text()
    for part in [want] + [f"{totals[s]} {s.lower()}" for s in statuses]:
        if part not in text:
            errors.append(f"{page}: should say '{part}'")


check_links()
sim = check_tracker("simulation.md")
SIM = ["Solid", "Partial", "Basic", "Missing"]
check_summary("docs/trackers/README.md", sum(sim.values()), SIM, sim, "aspects")
check_summary("docs/trackers/simulation.md", sum(sim.values()), SIM, sim, "aspects")
feat = check_tracker("features.md")
check_summary("docs/trackers/README.md", sum(feat.values()), ["Working", "Partial", "In progress", "Proposed", "Planned", "Idea"], feat, "features")
problems = len(re.findall(r"^### ", (ROOT / "docs/trackers/known-problems.md").read_text(), flags=re.M))
for page in ("docs/trackers/README.md", "docs/trackers/known-problems.md"):
    if f"{problems} open" not in (ROOT / page).read_text():
        errors.append(f"{page}: should say '{problems} open'")

print("\n".join(errors) if errors else f"OK: {len(PAGES)} pages, {sum(sim.values())} aspects, {sum(feat.values())} features, {problems} problems")
sys.exit(1 if errors else 0)
