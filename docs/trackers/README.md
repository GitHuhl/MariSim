# Trackers

Where MariSim stands. Status is recorded here and nowhere else.

| Tracker | Question it answers | Now |
| --- | --- | --- |
| [Simulation completeness](simulation.md) | How fully is each part of the real world simulated? | 45 aspects: 5 solid, 10 partial, 15 basic, 15 missing |
| [Features](features.md) | What can the program do, and what is planned? | 44 features: 21 working, 7 partial, 3 in progress, 11 proposed, 1 planned, 1 idea |
| [Known problems](known-problems.md) | What is wrong, and what is known about it? | 16 open |

## What comes next

1. **Architecture review** (under way). Structural changes come before other polish.
2. **Ocean and ship in step.** The cause is known, and the fix waits for the review.
3. **User vessels and environments.** Proposed order: a game anyone can start with `nix run` (under
   way), a safe file format, a screen for managing vessels, then the editor.
4. **Filling the simulation's gaps**, in the order suggested in the
   [simulation tracker](simulation.md#what-to-fill-first).

The orders in points 3 and 4 are recommendations that haven't been approved.

## Keeping them up to date

- Change the row in the same commit as the code, including the counts at the top of the tracker and
  the table above.
- Say what was checked. "Solid" and "Working" need a test or a comparison, not a reading of the code.
- When a problem is fixed, delete its entry. Git keeps the history.
- `python3 -I tools/check_docs.py` checks the counts and every link between the pages.
