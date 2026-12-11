// The plain-language layer: verdict, top issues, "couldn't check" list and tips. This is a direct
// port of src/core/guide/health_summary.cpp and recommendations.cpp; the wording comes from the
// app's own tables through guide-data.js, so nothing here judges a value on its own.

import guide from "./guide-data.js";

export const MAX_TOP_ISSUES = 10;
export const MAX_TIP_EVIDENCE = 5;

export const VERDICT = {
  NeedsAttention: { word: "Needs attention", status: "confirmed" },
  WorthALook: { word: "Worth a look", status: "possible" },
  LooksHealthy: { word: "Looks healthy", status: "ok" },
  CouldNotTell: { word: "Couldn't tell", status: "unavailable" },
  NotChecked: { word: "Not checked yet", status: "unavailable" },
};

export const DIFFICULTY_WORD = { easy: "Easy", moderate: "Moderate", advanced: "Advanced (some risk)" };

const CATEGORY_ORDER = {
  storage: 0, stability: 1, memory: 2, processor: 3, thermal: 3, graphics: 4, "os-integrity": 5,
  security: 6, performance: 7, configuration: 8, battery: 9, system: 10,
};
const SEVERITY = { confirmed: 4, possible: 3, unavailable: 2, info: 1, ok: 0 };
const TIP_RANK = { confirmed: 4, possible: 3, unavailable: 2, info: 1, ok: 0 };

const counted = (n, one, many) => n + " " + (n === 1 ? one : many);

export function verdictFor(c) {
  if (c.problems > 0) return VERDICT.NeedsAttention;
  if (c.worthChecking > 0) return VERDICT.WorthALook;
  if (c.good > 0) return VERDICT.LooksHealthy;
  if (c.couldntCheck > 0) return VERDICT.CouldNotTell;
  return VERDICT.NotChecked;
}

export function verdictSentence(v, c) {
  let s = v.word + ": ";
  if (v === VERDICT.NotChecked) return s + "the report has no findings, so the check-up did not run or did not finish.";
  if (v === VERDICT.NeedsAttention) {
    s += counted(c.problems, "problem", "problems");
    if (c.worthChecking > 0) s += " and " + counted(c.worthChecking, "thing", "things") + " worth checking";
    s += ".";
  } else if (v === VERDICT.WorthALook) {
    s += "no problems found, but " + counted(c.worthChecking, "thing is", "things are") + " worth checking.";
  } else if (v === VERDICT.LooksHealthy) {
    s += "no problems found.";
  } else {
    s += "nothing came back good or bad.";
  }
  if (c.couldntCheck > 0) s += " " + counted(c.couldntCheck, "thing", "things") + " couldn't be checked.";
  return s;
}

export function needsAdministrator(f) {
  return f.status === "unavailable" && /administrator/i.test(f.explanation);
}

function reasonOf(f) {
  const at = f.explanation.indexOf("Reason: ");
  return at < 0 ? f.explanation : f.explanation.slice(at + "Reason: ".length);
}

function howToCheck(f, reason, needsAdmin, elevated) {
  if (needsAdmin) {
    return elevated ? "Even with administrator rights Windows did not provide it on this PC."
      : "Run as administrator: Tools > Restart as Administrator, then Start Diagnosis again.";
  }
  if (reason.startsWith("Not applicable: ")) return "Nothing to do: " + reason.slice("Not applicable: ".length);
  switch (f.ruleId) {
    case "cpu.temperature":
      return "Reading it needs a kernel driver, which this program never installs. The motherboard maker's monitoring tool can show it.";
    case "memory.diagnostic-errors":
      return "Run Windows Memory Diagnostic (Start menu > Windows Memory Diagnostic) if you suspect the memory; the next check reads its result.";
    case "os.component-store":
      return "Optional: in an administrator Command Prompt run DISM /Online /Cleanup-Image /ScanHealth; the next check reads its result.";
    case "coverage.collector":
      return "Part of this check had no data on this PC; the Scan log page says which.";
    default:
      return "Windows did not provide this on this PC, so nothing is claimed either way.";
  }
}

export function evidenceLine(f) {
  if (!f.subject || f.title.includes(f.subject)) return f.title;
  return f.subject + ": " + f.title;
}

export function plainTextFor(ruleId) {
  return guide.plainText[ruleId] ?? null;
}

/** The Health summary: counts, verdict, top issues and the "couldn't check" list. */
export function healthSummary(report) {
  const findings = report.findings;
  const all = [];
  findings.forEach((f, i) => {
    if (f.status !== "confirmed" && f.status !== "possible") return;
    let issue = all.find((is) => is.ruleId === f.ruleId && is.status === f.status);
    if (!issue) {
      const plain = plainTextFor(f.ruleId);
      issue = {
        status: f.status,
        ruleId: f.ruleId,
        headline: plain ? plain.headline : f.title,
        why: plain ? plain.why : f.explanation,
        findings: [],
        subjects: [],
      };
      all.push(issue);
    }
    issue.findings.push(i);
    if (f.subject && !issue.subjects.includes(f.subject)) issue.subjects.push(f.subject);
  });
  const order = (c) => CATEGORY_ORDER[c] ?? 11;
  // Array.prototype.sort is stable, like std::stable_sort.
  all.sort((a, b) => {
    if (SEVERITY[a.status] !== SEVERITY[b.status]) return SEVERITY[b.status] - SEVERITY[a.status];
    return order(findings[a.findings[0]].category) - order(findings[b.findings[0]].category);
  });

  const counts = { problems: 0, worthChecking: 0, couldntCheck: 0, good: 0 };
  for (const is of all) is.status === "confirmed" ? counts.problems++ : counts.worthChecking++;

  const unchecked = [];
  findings.forEach((f, i) => {
    if (f.status === "ok") counts.good++;
    if (f.status !== "unavailable") return;
    const reason = reasonOf(f);
    const needsAdmin = needsAdministrator(f);
    unchecked.push({
      what: f.subject && !f.title.includes(f.subject) ? f.subject + ": " + f.title : f.title,
      reason,
      needsAdmin,
      how: howToCheck(f, reason, needsAdmin, report.run.elevated === true),
      finding: i,
    });
  });
  unchecked.sort((a, b) => Number(b.needsAdmin) - Number(a.needsAdmin));
  counts.couldntCheck = unchecked.length;

  const verdict = verdictFor(counts);
  return {
    counts,
    verdict,
    sentence: verdictSentence(verdict, counts),
    issues: all,
    topIssues: all.slice(0, MAX_TOP_ISSUES),
    moreIssues: Math.max(0, all.length - MAX_TOP_ISSUES),
    unchecked,
  };
}

function triggers(t, f, elevated) {
  if (!t.statuses.includes(f.status)) return false;
  if (t.ruleId === "*needs-administrator") return !elevated && needsAdministrator(f);
  return f.ruleId === t.ruleId;
}

/** The tips that apply to this report, most important first (recommendations.cpp). */
export function recommendations(report) {
  const elevated = report.run.elevated === true;
  const found = [];
  for (const rule of guide.tips) {
    const tip = { ...rule, findings: [], evidence: [], worst: null };
    report.findings.forEach((f, i) => {
      if (!rule.triggers.some((t) => triggers(t, f, elevated))) return;
      tip.findings.push(i);
      tip.evidence.push(evidenceLine(f));
      if (tip.findings.length === 1 || TIP_RANK[f.status] > TIP_RANK[tip.worst]) tip.worst = f.status;
    });
    if (tip.findings.length === 0) continue;
    for (const id of rule.context) {
      for (const f of report.findings) if (f.ruleId === id) tip.evidence.push(evidenceLine(f));
    }
    found.push(tip);
  }
  found.sort((a, b) => TIP_RANK[b.worst] - TIP_RANK[a.worst]);
  return found;
}
