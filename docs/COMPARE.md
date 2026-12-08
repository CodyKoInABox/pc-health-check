# Comparing reports

Save a report as JSON today (`File > Save Report`, or `Export > As JSON`), save another later,
then open both to see what changed. Nothing is read from or changed on the PC: the comparison
only reads the two files.

## Viewing one saved report

**File > View Saved Report... (Ctrl+Shift+O)**, or `pc-health-check.exe --open report.json`,
shows a saved report in the main window as if it were the last run: Overview first, every page,
and Save / Export (so a JSON report can be turned into HTML or text). The findings are shown
exactly as saved; today's rules are not re-applied. The title names the file, and the status
bar says whose PC it was, when it was taken, and the rights it was taken with. Nothing on this
PC is read until Start Diagnosis (F5), which replaces the saved report with live results.
Active tests started while a saved report is open start a report of their own for this PC.

## Opening

- **File > Open / Compare Reports... (Ctrl+O)**: the standard Open dialog twice, for the first
  and the second report. The order does not matter: the reports are put in time order by their
  start times, and the window says so.
- **File > Compare with Current Results...**: one saved report against the results of the run
  in the window (enabled once a run has finished).
- **Command line**:
  - `pc-health-check.exe --compare older.json newer.json` opens the Compare window directly.
  - `pc-health-check.exe --compare a.json b.json --out diff.html` writes the comparison and
    exits without a window. `--out` ends in `.html`, `.htm` or `.txt`; anything else is refused.
    Exit codes: `0` written, `1` bad command line, `2` a report could not be read, `3` the
    result could not be written. Messages go to the console that started the exe, or to a
    redirected stderr.

## What is accepted

The reader is strict about what the comparison depends on and tolerant of what the format
promises readers may ignore ([REPORT-FORMAT.md](REPORT-FORMAT.md)):

- the file must be valid JSON (RFC 8259, UTF-8, a BOM is tolerated, nesting limited to 64 levels
  and the file to 64 MB);
- `format` must be `pc-health-check-report` and `schemaVersion` must be exactly `1`. A newer
  version is refused with "update PC Health Check to open it", never read on a guess;
- every field the comparison reads must have the right type; the message names the path
  (`components[3].properties[1].type: ...`) or the line and column of a syntax error, and says when
  the file looks truncated;
- unknown fields and unknown tags are ignored.

## What is compared

| Part | Matching | Result |
|---|---|---|
| Findings | `ruleId` + subject (a renamed subject still pairs when the rule has one finding on each side) | new problem, worse, better, resolved; other changes (verified/unverified, OK findings) are listed but not highlighted |
| Hardware | disks, volumes and devices by their stable hashed component id; graphics adapters by name and memory modules by slot, because their ids are enumeration indexes | added, removed. A drive seen without its serial number in one report (no administrator rights) is paired by model and capacity |
| Values | the same component and key in both reports | old, new, change; numbers get a signed delta |

A finding that is gone is only called **resolved** when the newer report still checked that
category; otherwise it is listed as "not checked" and is not counted as a fix.

Values are grouped: wear and capacity, error counters and events, temperatures, free space,
versions/drivers/firmware, usage counters, settings, and live readings that differ on every
run (load, clocks, uptime, charge level; never highlighted). Which direction is worse is
defined per value in `src/core/compare/metric_policy.cpp`: more reallocated sectors, higher
wear, less free space and more events are worse. Small moves (for example a temperature
within 10 degrees) are shown in grey and not counted.

## Honesty rules

- **A fact missing from one report is never zero.** It shows as "not in older report" or "not
  in newer report", has no delta, and is not counted as better or worse. A value that is
  unreadable in one report and readable in the other ("needs administrator rights") is listed as
  an availability change.
- **Time.** The interval is the difference between the two start times. Rates appear only for
  values where they mean something: wear and capacity (per month, from 14 days apart), battery
  wear, and data written (per month, from 7 days apart). A shorter gap says so instead of
  extrapolating, and so does an unknown interval.
- **Lifetime projections** exist only for NVMe "percentage used" and SATA SSD "life remaining",
  need at least 30 days and a change of at least 2 points, and are labelled
  "Estimate, not a measurement" with the readings they are based on. Percentages are whole
  numbers and wear is not steady, which the note says.
- **Counters are checked for sense.** A counter that normally only grows (reallocated sectors,
  power-on hours, cycles) that went down is flagged as a different drive or a reset. More power-on
  hours than hours between the reports is flagged too. Event counts cover a sliding window: if
  the two windows differ the counts are marked not comparable, and a lower count is not claimed
  as a fix.
- **Warnings** appear above the table when the reports come from different computers, from
  different program versions, with and without administrator rights, in a different order than
  given, or when one report has no data for a whole category.

## Exports

`Export HTML` and `Export Text` in the window write the same content as the window:
the headline, the warnings, the two reports' details and every group with older, newer and
change. The HTML is a single self-contained file in the style of the report export (inline CSS,
no scripts, no external references, everything escaped). Worse and better are always written as
words (and a triangle in HTML); colour only backs them up. The text file starts with a
byte-order mark like the text report.

## Code

`src/core/compare/` is portable and unit tested on Linux (`json_value` parser, `report_reader`,
`metric_policy`, `diff`, `compare_export`, `cli_args`). The Windows pieces are
`src/ui/compare_window.*`, `src/ui/compare_files.*`, `src/platform/file_read.*` and the
command-line handling in `src/app/main.cpp`.

`tools/compare_demo.cpp` (built with `-DPCHC_BUILD_TOOLS=ON` as `pchc_compare_demo`) writes two
synthetic reports six months apart for trying the feature without two real runs.
