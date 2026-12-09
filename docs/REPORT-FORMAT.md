# Report formats

`File > Save Report` writes one of three formats; `File > Export` picks one directly and
`File > Copy Report as Text` puts the text format on the clipboard. Files are written only to
the path the user chooses (to a temporary file next to it first, then renamed, so a failed
save never destroys an existing file). Nothing is sent anywhere.

Default file name: `PC-Health-Check_<computer>_<yyyymmdd-hhmmss>.<ext>` (local time).

All formats are UTF-8 with `\n` line endings. The text format starts with a byte-order mark
so that old Notepad versions detect the encoding; HTML and JSON have none.

All three keep the same three result classes apart, and none adds information the report
does not contain:

| Class | Status id | Meaning |
|---|---|---|
| Confirmed problem | `confirmed` | Evidence directly shows a problem |
| Possible problem | `possible` | Evidence suggests one, not conclusive |
| Not verified | `unavailable` | Could not be checked; the reason is given and it is never counted as healthy |
| OK / informational | `ok`, `info` | Checked, nothing wrong / neutral fact |

A category nothing was checked in is reported as "not checked" (`"worst": null` in JSON),
never as OK. The headline answers only from the findings and the checks that ran
("No problems were detected, but nothing could be verified." when that is the truth).

## HTML

One self-contained file: inline CSS, no scripts, no images, no external references, and a
`Content-Security-Policy` that blocks any network access. All strings are escaped; control
characters HTML cannot represent become U+FFFD. Sections: header and run details, headline,
"Health summary" (the verdict in words, top issues, what's healthy and what couldn't be checked;
see `docs/HEALTH.md`), "What you can do" (the manual tips with why, steps, gain and difficulty;
see `docs/RECOMMENDATIONS.md`; both omitted when the report has no findings),
"At a glance" (the Overview page: specs with a status per part, uptime and lifetime figures with
their kind; see `docs/OVERVIEW.md`; omitted when the report has no components), overview by category, confirmed / possible / not verified / OK findings (with explanation,
suggestion, evidence and tags), component details (one table per component, with the source
of every value), and the list of checks that ran. It prints cleanly.

## Text

Same sections as HTML in a fixed plain layout meant for forum posts and bug reports.

The JSON format is unchanged: the Health summary and the tips are derived from the findings, so a
reader rebuilds them from a saved report (the app does when it opens one).

## JSON (schema version 1)

The archive and comparison format. Pretty-printed, deterministic (same report, same bytes),
order follows the report. Stability rules:

- Existing fields are never renamed, retyped or reinterpreted within a schema version.
- New optional fields may be added; readers must ignore fields they do not know.
- A breaking change bumps `schemaVersion`.
- Enumerations use the stable lower-case ids below, never the display names.

```jsonc
{
  "schemaVersion": 1,
  "format": "pc-health-check-report",
  "tool":    { "name": "PC Health Check", "version": "0.1.0" },
  "machine": { "name": "DESKTOP-ABC123" },
  "run": {
    "startedUtc": "2026-12-08T14:39:05.123Z", "finishedUtc": "2026-12-08T14:39:41.500Z",
    "startedUnixMs": 1796740745123, "finishedUnixMs": 1796740781500,
    "elevated": false
  },
  "summary": {
    "totals": { "confirmed": 0, "possible": 1, "unavailable": 2, "ok": 14 },
    "categories": [   // always all 12, in this order
      { "category": "storage", "checked": true, "worst": "possible",
        "confirmed": 0, "possible": 1, "unavailable": 0, "ok": 3 },
      { "category": "battery", "checked": false, "worst": null,
        "confirmed": 0, "possible": 0, "unavailable": 0, "ok": 0 }
    ]
  },
  "components": [
    { "id": "storage/disk0", "category": "storage", "name": "Samsung SSD 980 1TB",
      "properties": [
        { "key": "Power-on hours", "type": "int",   "value": 12345, "unit": "h", "source": "NVMe SMART/Health log (LID 02h)" },
        { "key": "Temperature",    "type": "float", "value": 36.5,  "unit": "°C", "source": "..." },
        { "key": "Removable",      "type": "bool",  "value": false, "unit": "", "source": "..." },
        { "key": "Firmware",       "type": "string", "value": "3B4QFXO7", "unit": "", "source": "..." },
        { "key": "Wear level",     "type": "unavailable", "reason": "Needs administrator rights.", "unit": "%", "source": "..." }
      ] }
  ],
  "findings": [
    { "ruleId": "storage.smart.reallocated-sectors", "category": "storage", "status": "confirmed",
      "tags": ["wear", "maintenance"], "subject": "...", "title": "...",
      "explanation": "...", "recommendation": "...",
      "evidence": [ { "source": "SMART attribute 5", "detail": "Reallocated_Sector_Ct raw=24" } ] }
  ],
  "collectors": [
    { "id": "storage.smart", "name": "...", "outcome": "completed", "durationMs": 120, "message": "" }
  ]
}
```

Notes for readers and for the report comparison:

- `type` says how to read `value`. An unavailable property has no `value`, only `reason`
  (which may be empty if the collector recorded none).
- `float` values that are not finite (NaN, infinity) are written as `"value": null` plus
  `"special": "nan" | "inf" | "-inf"`, because JSON cannot represent them.
- `int` is a signed 64-bit integer. Values beyond 2^53 lose precision in JavaScript readers.
- `unit` and `source` are always present (possibly empty).
- Component `id`s are stable within a machine and are the join key for comparison.

### Active test results (optional fields)

Results of the opt-in active tests (Tools > Active Tests, see `docs/ACTIVE-TESTS.md`) are
ordinary components, findings and collector runs with an extra optional field:

- `"activeTest": true` on components with an `id` under `active/`, on findings with a
  `ruleId` under `active.`, and on collector runs with an `id` under `active.`.
- The field is absent everywhere else, so reports without active tests are byte-for-byte the
  same as before. Component names also start with "Active test:", so the HTML and text
  formats show the label without any new field.

This is an additive change under the rules above, so `schemaVersion` stays 1. Readers that
compare reports should treat `active/` components as present only in the reports where the
user ran the test.

Ids: categories `system processor memory storage graphics battery thermal stability
os-integrity security configuration performance`; statuses `ok info unavailable possible
confirmed`; outcomes `completed partial skipped failed cancelled`; tags `wear maintenance
bottleneck misconfiguration security`.

`File > Open / Compare Reports` reads this format back. It accepts exactly `schemaVersion` 1 with
`"format": "pc-health-check-report"`, ignores unknown fields, and refuses newer or damaged files
with a message; see [COMPARE.md](COMPARE.md).
