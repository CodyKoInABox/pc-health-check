# Health summary page

The **Health summary** is the first page after a check-up and after opening a saved report.
It tells, in everyday words, how the PC is doing and where to look first. It is built by
`src/core/guide/` from the finished report only: it reads the findings the rules produced and
the Overview rows, so it probes nothing and adds no data. The detailed pages stay as they are;
every line here opens the page that holds its evidence (Enter or double-click).

## Verdict: words, not a score

There is **no number**. The verdict is one of five words, chosen from the findings in this
fixed order (`guide::verdictFor`, tested in `tests/guide_tests.cpp`):

| If the report has... | Verdict | Icon |
|---|---|---|
| at least one confirmed problem | **Needs attention** | red |
| otherwise at least one possible problem | **Worth a look** | yellow |
| otherwise at least one good result | **Looks healthy** | green |
| otherwise only checks that could not read their data | **Couldn't tell** | gray |
| no result at all | **Not checked yet** | gray |

Counts are over *issues*, not raw findings: findings of the same rule and status (for example
two unsigned drivers) are one issue that lists every part it is about. The sentence restates
the counts, e.g. "Needs attention: 1 problem and 8 things worth checking. 6 things couldn't be
checked." The header strip still counts every finding, so it can show a higher number.

## Sections

- **How this PC is doing**: the verdict and the run context: when the check ran (UTC), as
  administrator or as a standard user, and whether the screen shows live results or a saved
  report (file name).
- **Top issues**: confirmed problems first, then possible ones; within a status by category
  (storage, stability, memory, processor and heat, graphics, Windows integrity, security,
  performance, configuration, battery, system). Each line has a plain headline, the parts it
  is about and one sentence on why it matters (`guide/plain_text`, one entry per rule; a
  test fails when a rule has none). At most 10 lines, then "And N more" (opens All findings).
- **What's healthy**: the Overview rows whose status is **Good**: only parts that were
  actually checked and had nothing wrong. A part where some checks could not run says so
  ("· 1 not verified"), and those checks are listed under Couldn't check.
- **Couldn't check**: every check that could not read its data, with the reason and how to
  get it: run as administrator (Tools > Restart as Administrator) when the check needs it and
  the run was not elevated, a specific step for the CPU temperature, memory diagnostic,
  component store and failed collectors, and "Nothing to do" when the check does not apply
  (for example Secure Boot on a legacy BIOS PC). Administrator items come first.
- **What the status words mean**: the five words (Problem, Possible problem, Couldn't check,
  Good, Note) in one sentence each. The same text is under Help > What Do the Status Words
  Mean?

## Page names

The navigation groups are Results (Health summary, What you can do, Overview, By category, All
findings, Scan log), This computer and Health and security. What you can do is described in
`docs/RECOMMENDATIONS.md`. "By category" is the former Summary page, "All findings" the former
Findings page and "Scan log" the former Log page.
