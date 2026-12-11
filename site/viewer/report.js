// Reading a PC Health Check JSON report (schema version 1, docs/REPORT-FORMAT.md).
// The reader is lenient: missing fields get safe defaults and unknown fields are ignored.

import guide from "./guide-data.js";

export const SUPPORTED_SCHEMA = 1;
export const MAX_BYTES = 64 * 1024 * 1024;

export class ReportError extends Error {}

export const STATUSES = ["confirmed", "possible", "unavailable", "ok", "info"];
export const STATUS_WORD = {
  confirmed: "Problem",
  possible: "Possible problem",
  unavailable: "Couldn't check",
  ok: "Good",
  info: "Note",
};
export const STATUS_MEANING = {
  confirmed: "The PC, Windows or the part itself reported it, or two separate sources agree. Worth fixing.",
  possible: "The evidence points that way but does not prove it. Worth a look.",
  unavailable: "The data could not be read (often it needs administrator rights). Nothing is claimed either way.",
  ok: "Checked, and the evidence says it is healthy right now.",
  info: "A plain fact with no verdict, such as the BIOS date.",
};

export const CATEGORIES = ["system", "processor", "memory", "storage", "graphics", "battery", "thermal", "stability",
  "os-integrity", "security", "configuration", "performance"];
export const CATEGORY_NAME = {
  system: "System", processor: "Processor", memory: "Memory", storage: "Storage", graphics: "Graphics",
  battery: "Battery", thermal: "Thermal", stability: "Stability", "os-integrity": "OS integrity",
  security: "Security", configuration: "Configuration", performance: "Performance",
};

export function categoryName(id) {
  return CATEGORY_NAME[id] ?? humanize(String(id || "other"));
}

const str = (v) => (typeof v === "string" ? v : v === null || v === undefined ? "" : String(v));
const arr = (v) => (Array.isArray(v) ? v : []);
const obj = (v) => (v && typeof v === "object" && !Array.isArray(v) ? v : {});

/** Parse text into a normalized report, or throw ReportError with a plain message. */
export function parseReport(text) {
  let raw;
  try {
    raw = JSON.parse(text);
  } catch (e) {
    throw new ReportError("This file is not valid JSON, so it cannot be a PC Health Check report. (" + e.message + ")");
  }
  return normalize(raw);
}

export function normalize(raw) {
  if (!raw || typeof raw !== "object" || Array.isArray(raw)) {
    throw new ReportError("This JSON file is not a PC Health Check report (it has no report object at the top).");
  }
  const looksLikeReport = raw.format === "pc-health-check-report" ||
    (raw.format === undefined && Array.isArray(raw.findings) && Array.isArray(raw.components));
  if (!looksLikeReport) {
    throw new ReportError("This JSON file is not a PC Health Check report. Save one from the app with File > Export > As JSON.");
  }
  const version = raw.schemaVersion;
  if (version === undefined || version === null) {
    if (raw.format === "pc-health-check-report") throw new ReportError("The report has no schemaVersion, so it may be damaged.");
  } else if (typeof version !== "number" || !Number.isInteger(version)) {
    throw new ReportError("The report's schemaVersion is not a whole number, so it may be damaged.");
  } else if (version > SUPPORTED_SCHEMA) {
    throw new ReportError("This report uses schema version " + version + ", which is newer than this viewer understands (version " +
      SUPPORTED_SCHEMA + "). Check for a newer version of this page.");
  } else if (version < 1) {
    throw new ReportError("Schema version " + version + " is not a known PC Health Check report version.");
  }

  const run = obj(raw.run);
  const report = {
    schemaVersion: version ?? SUPPORTED_SCHEMA,
    tool: { name: str(obj(raw.tool).name) || "PC Health Check", version: str(obj(raw.tool).version) },
    machineName: str(obj(raw.machine).name),
    run: {
      startedUtc: str(run.startedUtc),
      finishedUtc: str(run.finishedUtc),
      startedUnixMs: Number.isFinite(run.startedUnixMs) ? run.startedUnixMs : null,
      finishedUnixMs: Number.isFinite(run.finishedUnixMs) ? run.finishedUnixMs : null,
      elevated: run.elevated === true ? true : run.elevated === false ? false : null,
    },
    summary: normalizeSummary(raw.summary),
    components: arr(raw.components).filter((c) => c && typeof c === "object").map(normalizeComponent),
    findings: arr(raw.findings).filter((f) => f && typeof f === "object").map(normalizeFinding),
    collectors: arr(raw.collectors).filter((c) => c && typeof c === "object").map((c) => ({
      id: str(c.id), name: str(c.name) || str(c.id), outcome: str(c.outcome),
      durationMs: Number.isFinite(c.durationMs) ? c.durationMs : null, message: str(c.message),
    })),
  };
  report.byId = new Map(report.components.map((c) => [c.id, c]));
  return report;
}

function normalizeSummary(s) {
  const summary = obj(s);
  const totals = obj(summary.totals);
  return {
    totals: Object.fromEntries(["confirmed", "possible", "unavailable", "ok"].map((k) => [k, Number.isFinite(totals[k]) ? totals[k] : null])),
    categories: arr(summary.categories).filter((c) => c && typeof c === "object").map((c) => ({
      category: str(c.category), checked: c.checked === true, worst: STATUSES.includes(c.worst) ? c.worst : null,
    })),
  };
}

function normalizeComponent(c) {
  return {
    id: str(c.id),
    category: str(c.category),
    name: str(c.name) || str(c.id),
    activeTest: c.activeTest === true,
    properties: arr(c.properties).filter((p) => p && typeof p === "object").map((p) => ({
      key: str(p.key),
      type: str(p.type),
      value: p.value,
      special: str(p.special),
      reason: str(p.reason),
      unit: str(p.unit),
      source: str(p.source),
    })),
  };
}

function normalizeFinding(f) {
  return {
    ruleId: str(f.ruleId),
    category: str(f.category),
    status: STATUSES.includes(f.status) ? f.status : "info",
    unknownStatus: STATUSES.includes(f.status) ? "" : str(f.status),
    tags: arr(f.tags).map(str).filter(Boolean),
    subject: str(f.subject),
    title: str(f.title) || str(f.ruleId) || "Untitled finding",
    explanation: str(f.explanation),
    recommendation: str(f.recommendation),
    evidence: arr(f.evidence).filter((e) => e && typeof e === "object").map((e) => ({ source: str(e.source), detail: str(e.detail) })),
    activeTest: f.activeTest === true,
  };
}

// --- Component helpers --------------------------------------------------------------------

export function component(report, id) {
  return report.byId.get(id) ?? null;
}

export function componentsWithPrefix(report, prefix) {
  return report.components.filter((c) => c.id.startsWith(prefix));
}

export function prop(comp, key) {
  if (!comp) return null;
  return comp.properties.find((p) => p.key === key) ?? null;
}

/** First property with this key across several components. */
export function firstProp(comps, key) {
  for (const c of comps) {
    const p = prop(c, key);
    if (p) return p;
  }
  return null;
}

export function isUnavailable(p) {
  return !p || p.type === "unavailable";
}

export function numberOf(p) {
  if (!p || p.type === "unavailable") return null;
  return typeof p.value === "number" && Number.isFinite(p.value) ? p.value : null;
}

export function textOf(p) {
  if (!p || p.type === "unavailable") return null;
  if (p.value === null || p.value === undefined) return null;
  return String(p.value);
}

const NUMBER = new Intl.NumberFormat("en-US", { maximumFractionDigits: 2 });

export function formatNumber(n) {
  return NUMBER.format(n);
}

/** A property's value as shown text, with its unit. Unavailable properties return null. */
export function formatValue(p) {
  if (!p || p.type === "unavailable") return null;
  if (p.value === null && p.special) {
    return { nan: "not a number", inf: "infinite", "-inf": "minus infinite" }[p.special] ?? p.special;
  }
  let text;
  if (typeof p.value === "boolean") text = p.value ? "Yes" : "No";
  else if (typeof p.value === "number") text = NUMBER.format(p.value);
  else if (p.value === null || p.value === undefined) return "";
  else if (typeof p.value === "object") text = JSON.stringify(p.value);
  else text = String(p.value);
  if (!p.unit) return text;
  if (p.unit === "%" ) return text + " %";
  return text + " " + p.unit;
}

export function unavailableText(p, fallback = "Not reported") {
  if (!p) return fallback;
  if (p.type === "unavailable") return p.reason ? "Unavailable: " + p.reason : "Unavailable (no reason recorded)";
  return fallback;
}

export function labelFor(key) {
  return guide.labels[key] ?? humanize(key);
}

export function humanize(key) {
  const parts = String(key).split(".");
  const tail = parts.length > 1 ? parts.slice(1).join(" ") : parts[0];
  const words = tail.replace(/_/g, " ").replace(/\s+/g, " ").trim();
  return words ? words.charAt(0).toUpperCase() + words.slice(1) : String(key);
}

export function formatRunTime(ms, iso) {
  if (ms === null && !iso) return "";
  const date = ms !== null ? new Date(ms) : new Date(iso);
  if (Number.isNaN(date.getTime())) return iso;
  const utc = date.toISOString().replace("T", " ").replace(/\.\d+Z$/, " UTC");
  const local = date.toLocaleString(undefined, { dateStyle: "medium", timeStyle: "short" });
  return local + " (" + utc + ")";
}
