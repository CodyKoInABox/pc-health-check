// Builds the dashboard from a normalized report. All report text goes in through h() as text.

import { h, icon, uid } from "./dom.js";
import {
  CATEGORIES, STATUS_MEANING, STATUS_WORD, categoryName, component, componentsWithPrefix, formatNumber, formatRunTime,
  formatValue, isUnavailable, labelFor, numberOf, prop, textOf,
} from "./report.js";
import { DIFFICULTY_WORD, MAX_TIP_EVIDENCE, healthSummary, recommendations } from "./guide.js";

// --- Small building blocks ------------------------------------------------------------------

export function chip(status, word = STATUS_WORD[status] ?? status) {
  return h("span", { class: ["chip", "chip-" + status], attrs: { title: STATUS_MEANING[status] } }, icon(status, "chip-icon"), word);
}

function section(id, title, iconName, intro, ...body) {
  const headingId = uid("h");
  return h("section", { class: "panel", id, attrs: { "aria-labelledby": headingId } },
    h("div", { class: "panel-head" },
      h("h2", { id: headingId }, icon(iconName, "panel-icon"), title),
      intro ? h("p", { class: "panel-intro" }, intro) : null),
    body);
}

/** One label/value row. Unavailable values show the reason the report gives. */
function fact(label, p, opts = {}) {
  if (!p) return null;
  const value = formatValue(p);
  const dd = isUnavailable(p)
    ? h("dd", { class: "unavailable" }, h("span", { class: "muted" }, "Unavailable"),
      p.reason ? h("span", { class: "reason" }, p.reason) : null)
    : h("dd", { class: opts.pii ? "pii" : null }, opts.prefix ? opts.prefix + " " : "", value, opts.suffix ? " " + opts.suffix : "");
  return h("div", { class: "fact" }, h("dt", {}, label ?? labelFor(p.key)), dd);
}

function facts(comp, keys) {
  const rows = [];
  for (const entry of keys) {
    const [key, label, opts] = Array.isArray(entry) ? entry : [entry];
    const p = prop(comp, key);
    if (p) rows.push(fact(label ?? labelFor(key), p, opts));
  }
  return rows.length ? h("dl", { class: "facts" }, rows) : null;
}

function bar(percent, label, tone) {
  const clamped = Math.max(0, Math.min(100, percent));
  const fill = h("span", { class: ["bar-fill", tone ? "tone-" + tone : null] });
  fill.style.setProperty("width", clamped + "%");
  return h("span", { class: "bar", attrs: { role: "img", "aria-label": label } }, fill);
}

function emptyNote(text) {
  return h("p", { class: "empty" }, text);
}

/** Worst status among findings, the way the app's Overview words it. */
function health(findings) {
  const has = (s) => findings.some((f) => f.status === s);
  const unverified = findings.filter((f) => f.status === "unavailable").length;
  if (has("confirmed")) return chip("confirmed");
  if (has("possible")) return chip("possible");
  if (has("ok")) return chip("ok", unverified ? "Good (" + unverified + " not verified)" : "Good");
  if (unverified) return chip("unavailable", "Not verified");
  return h("span", { class: "chip chip-none" }, "No verdict");
}

function details(summaryChildren, bodyChildren, opts = {}) {
  return h("details", { class: ["disclosure", opts.class], attrs: { open: opts.open === true } },
    h("summary", {}, summaryChildren), h("div", { class: "disclosure-body" }, bodyChildren));
}

function evidenceList(f) {
  if (!f.evidence.length) return null;
  return h("ul", { class: "evidence" }, f.evidence.map((e) =>
    h("li", {}, e.source ? h("span", { class: "evidence-source" }, e.source) : null, h("span", {}, e.detail))));
}

function findingBody(f) {
  return [
    f.explanation ? h("p", {}, f.explanation) : null,
    f.recommendation ? h("p", { class: "recommendation" }, h("strong", {}, "What you can do: "), f.recommendation) : null,
    evidenceList(f),
    h("p", { class: "meta" }, "Rule ", h("code", {}, f.ruleId || "(none)"), " · ", categoryName(f.category),
      f.tags.length ? " · tags: " + f.tags.join(", ") : "", f.activeTest ? " · from an optional active test" : "",
      f.unknownStatus ? " · status " + f.unknownStatus + " (unknown to this viewer)" : ""),
  ];
}

// --- Sections -----------------------------------------------------------------------------

function heroSection(report, hs) {
  const v = hs.verdict;
  const r = report.run;
  const when = formatRunTime(r.startedUnixMs, r.startedUtc);
  const context = (when ? "Checked " + when : "Checked") +
    (r.elevated === true ? " as administrator" : r.elevated === false ? " as a standard user (some checks need administrator)" : "") +
    (report.tool.version ? " · PC Health Check " + report.tool.version : "");
  const stat = (n, label, status, hint) => h("li", { class: ["stat", "stat-" + status] },
    h("span", { class: "stat-n" }, String(n)), h("span", { class: "stat-label" }, label), h("span", { class: "stat-hint" }, hint));
  const totals = report.summary.totals;
  const rawTotals = totals.confirmed === null ? null :
    "Individual findings in the report: " + [
      totals.confirmed + " confirmed", totals.possible + " possible", totals.unavailable + " unavailable", totals.ok + " ok",
    ].join(", ") + ".";
  return h("section", { class: ["verdict-card", "verdict-" + v.status], id: "summary", attrs: { "aria-labelledby": "verdict-word" } },
    h("div", { class: "verdict-main" },
      h("div", { class: "verdict-badge" }, icon(v.status, "verdict-icon")),
      h("div", {},
        h("p", { class: "kicker" }, "Health summary"),
        h("h2", { id: "verdict-word", class: "verdict-title" }, v.word),
        h("p", { class: "sentence" }, hs.sentence.startsWith(v.word + ": ") ? hs.sentence.slice(v.word.length + 2) : hs.sentence),
        h("p", { class: "context" }, context))),
    h("ul", { class: "stats" },
      stat(hs.counts.problems, hs.counts.problems === 1 ? "Problem" : "Problems", "confirmed", "Confirmed issues"),
      stat(hs.counts.worthChecking, "Worth checking", "possible", "Possible issues"),
      stat(hs.counts.couldntCheck, "Couldn't check", "unavailable", "Data not available"),
      stat(hs.counts.good, "Good", "ok", "Checks that passed")),
    rawTotals ? h("p", { class: "verdict-foot" }, rawTotals, " Issues group findings of the same kind, like the app does.") : null);
}

function issuesSection(report, hs) {
  const card = (is) => {
    const fs = is.findings.map((i) => report.findings[i]);
    return h("li", { class: ["issue", "issue-" + is.status] },
      h("div", { class: "issue-head" }, chip(is.status), h("h3", {}, is.headline)),
      h("p", { class: "issue-why" }, is.why),
      is.subjects.length ? h("p", { class: "issue-subjects" }, h("span", { class: "muted" }, "Affects: "), is.subjects.join(" · ")) : null,
      details([h("span", {}, "Evidence"), h("span", { class: "count" }, String(fs.length))],
        fs.map((f) => h("div", { class: "issue-finding" }, h("h4", {}, f.subject ? f.subject + ": " + f.title : f.title), findingBody(f)))));
  };
  const body = hs.issues.length === 0
    ? emptyNote(report.findings.length ? "No problems or possible problems in this report." : "This report has no findings.")
    : [
      h("ol", { class: "issues" }, hs.topIssues.map(card)),
      hs.moreIssues ? details("And " + hs.moreIssues + " more", h("ol", { class: "issues" }, hs.issues.slice(hs.topIssues.length).map(card)), { class: "more" }) : null,
    ];
  return section("issues", "Top issues", "possible",
    "Most important first: problems, then things worth checking. Data and stability risks come before performance and settings.", body);
}

function tipsSection(report) {
  const tips = recommendations(report);
  const card = (tip) => {
    const shown = tip.evidence.slice(0, MAX_TIP_EVIDENCE);
    const more = tip.evidence.length - shown.length;
    return h("li", { class: ["tip", "tip-" + tip.worst] },
      h("div", { class: "tip-head" },
        h("h3", {}, tip.title),
        h("span", { class: ["difficulty", "difficulty-" + tip.difficulty], attrs: { title: "Difficulty and risk" } }, DIFFICULTY_WORD[tip.difficulty] ?? tip.difficulty)),
      h("p", {}, tip.lead),
      h("p", { class: "tip-label" }, "Why this is suggested"),
      h("ul", { class: "tip-evidence" }, shown.map((e) => h("li", {}, e)), more > 0 ? h("li", { class: "muted" }, "and " + more + " more") : null),
      details("How to do it yourself", [
        h("ol", { class: "tip-steps" }, tip.steps.map((s) => h("li", {}, s))),
        h("p", {}, h("strong", {}, "What you gain: "), tip.benefit),
      ]));
  };
  return section("tips", "What you can do", "tool",
    "Suggestions only. Each tip is shown because a finding points to it; neither this page nor the app ever changes anything on your PC.",
    tips.length ? h("ul", { class: "tips" }, tips.map(card)) :
      emptyNote(report.findings.length ? "Nothing to suggest: no finding in this check-up calls for a tip." : "This report has no findings."));
}

function uncheckedSection(hs) {
  if (!hs.unchecked.length) return null;
  return section("unchecked", "Couldn't check", "unavailable",
    "These are not problems: the data was not available, so nothing is claimed either way.",
    h("ul", { class: "unchecked" }, hs.unchecked.map((u) => h("li", {},
      h("div", { class: "unchecked-what" }, u.what, u.needsAdmin ? h("span", { class: "tag" }, "Needs administrator") : null),
      u.reason ? h("p", { class: "reason" }, u.reason) : null,
      h("p", { class: "how" }, u.how)))));
}

const findingsIn = (report, pred) => report.findings.filter(pred);
const byCategory = (...cats) => (f) => cats.includes(f.category);

function overviewCard(title, iconName, healthChip, ...content) {
  return h("article", { class: "vcard" },
    h("header", { class: "card-head" }, h("h3", {}, icon(iconName, "card-icon"), title), healthChip),
    content);
}

function overviewSection(report) {
  const cards = [];
  const sysCpu = component(report, "system/cpu");
  const proc = component(report, "cpu/processor");
  if (sysCpu || proc) {
    const name = textOf(prop(proc, "cpu.name")) ?? textOf(prop(sysCpu, "cpu.name"));
    const cores = numberOf(prop(proc, "cpu.cores")) ?? numberOf(prop(sysCpu, "cpu.cores"));
    const threads = numberOf(prop(proc, "cpu.threads")) ?? numberOf(prop(sysCpu, "cpu.threads"));
    cards.push(overviewCard("Processor", "cpu", health(findingsIn(report, byCategory("processor", "thermal"))),
      name ? h("p", { class: "card-title" }, name) : null,
      cores !== null ? h("p", { class: "card-sub" }, formatNumber(cores) + " cores" + (threads !== null ? " · " + formatNumber(threads) + " threads" : "")) : null,
      facts(proc ?? sysCpu, [["cpu.base_mhz", "Base clock"], ["cpu.max_boost_mhz", "Max boost"], ["cpu.effective_mhz", "Clock now"],
        ["cpu.utilization_pct", "Load now"], ["cpu.temperature_c", "Temperature"]]) ??
        facts(sysCpu, [["cpu.nominal_mhz", "Clock"]])));
  }
  for (const gpu of componentsWithPrefix(report, "gpu/")) {
    const name = textOf(prop(gpu, "gpu.name")) ?? gpu.name;
    const driver = prop(gpu, "gpu.nvidia_driver_version") ?? prop(gpu, "gpu.driver_version");
    cards.push(overviewCard("Graphics", "gpu", health(findingsIn(report, (f) => f.category === "graphics" && (!f.subject || f.subject.includes(name) || f.subject === gpu.name))),
      h("p", { class: "card-title" }, name),
      h("dl", { class: "facts" },
        fact("Video memory", prop(gpu, "gpu.dedicated_memory_mb")),
        driver ? fact("Driver", driver) : null,
        fact("Driver date", prop(gpu, "gpu.driver_date")),
        fact("Temperature", prop(gpu, "gpu.temperature_c")),
        fact("PCIe link width", prop(gpu, "gpu.pcie_link_width")))));
  }
  const mem = component(report, "system/memory");
  if (mem) {
    const gib = numberOf(prop(mem, "memory.installed_gib"));
    const type = textOf(prop(mem, "memory.type"));
    const load = numberOf(prop(mem, "memory.load_pct"));
    cards.push(overviewCard("Memory", "memory", health(findingsIn(report, byCategory("memory"))),
      gib !== null ? h("p", { class: "card-title" }, formatNumber(gib) + " GiB" + (type ? " " + type : "")) : null,
      load !== null ? h("div", { class: "meter" }, h("span", {}, "In use now: " + formatNumber(load) + " %"), bar(load, formatNumber(load) + " percent in use", load >= 90 ? "warn" : null)) : null,
      facts(mem, [["memory.configured_mhz", "Running at"], ["memory.rated_mhz", "Rated for"], ["memory.slots_populated", "Slots used"],
        ["memory.slots_total", "Slots total"]])));
  }
  const computer = component(report, "system/computer");
  const fw = component(report, "system/firmware");
  if (computer || fw) {
    const maker = textOf(prop(computer, "board.manufacturer")) ?? textOf(prop(computer, "computer.manufacturer"));
    const model = textOf(prop(computer, "board.model")) ?? textOf(prop(computer, "computer.model"));
    cards.push(overviewCard("Board and BIOS", "board", health(findingsIn(report, (f) => f.ruleId.startsWith("config.bios") || f.ruleId.startsWith("system.firmware"))),
      model ? h("p", { class: "card-title" }, [maker, model].filter(Boolean).join(" ")) : null,
      h("dl", { class: "facts" },
        fact("PC model", prop(computer, "computer.model")),
        fact("BIOS version", prop(fw, "bios.version")),
        fact("BIOS date", prop(fw, "bios.date")),
        fact("BIOS age", prop(fw, "bios.age_years")),
        fact("Firmware mode", prop(fw, "firmware.mode")))));
  }
  const os = component(report, "system/os");
  if (os) {
    cards.push(overviewCard("Windows", "windows", health(findingsIn(report, byCategory("os-integrity", "security"))),
      h("p", { class: "card-title" }, textOf(prop(os, "os.name")) ?? "Windows"),
      facts(os, [["os.version", "Version"], ["os.build", "Build"], ["os.install_date", "Installed"], ["os.last_boot", "Last start"],
        ["os.uptime", "Up for"]])));
  }
  return section("overview", "System overview", "board", "The main parts of this PC, with the worst finding about each.",
    cards.length ? h("div", { class: "card-grid" }, cards) : emptyNote("The report has no system information."));
}

function subjectMatches(subject, names) {
  return names.some((n) => n && (subject === n || subject.startsWith(n + ":") || subject.startsWith(n + " ")));
}

function storageSection(report) {
  const disks = report.components.filter((c) => c.id.startsWith("storage/disk"));
  const volumes = report.components.filter((c) => c.id.startsWith("storage/volume"));
  const diskCards = disks.map((d) => {
    const number = numberOf(prop(d, "disk.number"));
    const names = [d.name, number !== null ? "Disk " + number : null];
    const fs = report.findings.filter((f) => f.category === "storage" && subjectMatches(f.subject, names));
    const wear = prop(d, "nvme.percentage_used");
    const life = prop(d, "ata.ssd_life_remaining_pct");
    const meters = [];
    if (wear && !isUnavailable(wear) && numberOf(wear) !== null) {
      const v = numberOf(wear);
      meters.push(h("div", { class: "meter" }, h("span", {}, "Wear: " + formatNumber(v) + " % of rated life used"),
        bar(v, formatNumber(v) + " percent of rated life used", v >= 90 ? "bad" : v >= 70 ? "warn" : null)));
    } else if (life && numberOf(life) !== null) {
      const v = numberOf(life);
      meters.push(h("div", { class: "meter" }, h("span", {}, "Life remaining: " + formatNumber(v) + " %"),
        bar(v, formatNumber(v) + " percent life remaining", v <= 10 ? "bad" : v <= 30 ? "warn" : "good")));
    }
    const sub = [textOf(prop(d, "disk.bus_type")), textOf(prop(d, "disk.media_type")), formatValue(prop(d, "disk.capacity_gb"))].filter(Boolean).join(" · ");
    return overviewCard(number !== null ? "Disk " + number : "Disk", "disk", health(fs),
      h("p", { class: "card-title" }, textOf(prop(d, "disk.model")) ?? d.name),
      sub ? h("p", { class: "card-sub" }, sub) : null,
      meters,
      h("dl", { class: "facts" },
        fact("Health data", prop(d, "disk.health_data")),
        fact("Temperature", prop(d, "disk.temperature_c")),
        fact("Powered on", prop(d, "nvme.power_on_hours") ?? prop(d, "ata.power_on_hours")),
        fact("Power cycles", prop(d, "nvme.power_cycles") ?? prop(d, "ata.power_cycles")),
        fact("Unsafe shutdowns", prop(d, "nvme.unsafe_shutdowns")),
        fact("Data written", prop(d, "nvme.data_written_gb") ?? prop(d, "ata.host_written_gb")),
        fact("Spare capacity left", prop(d, "nvme.available_spare_pct")),
        fact("Media errors", prop(d, "nvme.media_errors")),
        fact("Reallocated sectors", prop(d, "ata.reallocated_sectors")),
        fact("Pending sectors", prop(d, "ata.pending_sectors")),
        fact("Cable (CRC) errors", prop(d, "ata.crc_errors"))),
      fs.length ? details("Findings about this disk", h("ul", { class: "mini-findings" }, fs.map((f) => h("li", {}, chip(f.status), " ", f.title)))) : null);
  });
  const volumeRows = volumes.map((v) => {
    const free = numberOf(prop(v, "volume.free_pct"));
    const letter = /^storage\/volume\/([A-Za-z]:)/.exec(v.id)?.[1];
    const fs = report.findings.filter((f) => f.category === "storage" &&
      (subjectMatches(f.subject, [v.name]) || (letter && subjectMatches(f.subject, ["Volume " + letter]))));
    const freeGb = formatValue(prop(v, "volume.free_gb"));
    const cap = formatValue(prop(v, "volume.capacity_gb"));
    return h("li", { class: "volume" },
      h("div", { class: "volume-head" }, h("strong", {}, v.name), health(fs)),
      free !== null
        ? [bar(100 - free, formatNumber(free) + " percent free", free < 10 ? "bad" : free < 20 ? "warn" : "good"),
          h("p", { class: "volume-text" }, formatNumber(free) + " % free" + (freeGb ? " · " + freeGb + " free" : "") + (cap ? " of " + cap : ""))]
        : h("p", { class: "volume-text muted" }, isUnavailable(prop(v, "volume.free_pct")) && prop(v, "volume.free_pct") ? "Free space unavailable: " + prop(v, "volume.free_pct").reason : "Free space not reported"));
  });
  if (!diskCards.length && !volumeRows.length) return section("storage", "Storage", "disk", null, emptyNote("The report has no drives."));
  return section("storage", "Storage", "disk", "Drive health from the drives' own counters, and free space on each volume.",
    diskCards.length ? h("div", { class: "card-grid" }, diskCards) : null,
    volumeRows.length ? [h("h3", { class: "sub-heading" }, "Free space"), h("ul", { class: "volumes" }, volumeRows)] : null);
}

const LIMIT_KEY = /(warning|critical|slowdown|shutdown|max_operating|limit)/;
const LIMIT_LABEL = {
  "nvme.warning_temp_c": "Warning at", "nvme.critical_temp_c": "Critical at", "gpu.temperature_slowdown_c": "Slows down at",
  "gpu.temperature_shutdown_c": "Shuts down at", "gpu.temperature_max_operating_c": "Max operating",
};

function temperaturesSection(report) {
  const tiles = [];
  for (const c of report.components) {
    const limits = c.properties.filter((p) => /temp\w*_c$/.test(p.key) && LIMIT_KEY.test(p.key) && !isUnavailable(p));
    for (const p of c.properties) {
      if (!/temperature_c$/.test(p.key) || LIMIT_KEY.test(p.key)) continue;
      const v = formatValue(p);
      tiles.push(h("li", { class: ["temp", isUnavailable(p) ? "temp-na" : null] },
        h("span", { class: "temp-name" }, c.name),
        h("span", { class: "temp-label" }, labelFor(p.key)),
        isUnavailable(p) ? h("span", { class: "temp-value muted" }, "Unavailable") : h("span", { class: "temp-value" }, v),
        isUnavailable(p) && p.reason ? h("span", { class: "reason" }, p.reason) : null,
        limits.map((l) => h("span", { class: "temp-limit" }, (LIMIT_LABEL[l.key] ?? labelFor(l.key)) + ": " + formatValue(l)))));
    }
  }
  return section("temperatures", "Temperatures", "thermo",
    "Readings at the moment of the check-up, as each sensor reported them. Limits come from the part itself when it reports them.",
    tiles.length ? h("ul", { class: "temps" }, tiles) : emptyNote("The report has no temperature readings."));
}

function kindBadge(text) {
  return h("span", { class: "kind" }, text);
}

function lifetimeSection(report) {
  const blocks = [];
  const up = component(report, "lifetime/uptime");
  if (up) blocks.push(overviewCard("Since the last start", "clock", kindBadge("Counter"),
    facts(up, [["lifetime.uptime_h", "Windows up for"], ["lifetime.awake_since_start_h", "Awake since start"],
      ["lifetime.kernel_started", "Started"], ["lifetime.fast_startup", "Fast startup"], ["lifetime.last_power_on", "Last power on"],
      ["lifetime.last_power_on_kind", "Kind of start"], ["lifetime.awake_since_power_on_h", "Awake since power on"]])));
  const hist = component(report, "lifetime/history");
  if (hist) blocks.push(overviewCard("Power-on history", "clock", kindBadge("Event log, a minimum"),
    h("p", { class: "card-note" }, "Counted from the Windows event log, so every number is \"at least\": older history may have been cleared."),
    facts(hist, [["lifetime.awake_h", "Awake", { prefix: "at least" }], ["lifetime.log_since", "Since"], ["lifetime.log_days", "Days of history"],
      ["lifetime.awake_per_day_h", "Awake per day"], ["lifetime.boots", "Starts", { prefix: "at least" }], ["lifetime.cold_boots", "Cold starts"],
      ["lifetime.fast_boots", "Fast starts"], ["lifetime.resumes", "Resumes from sleep", { prefix: "at least" }],
      ["lifetime.unexpected_shutdowns", "Unexpected shutdowns"], ["lifetime.unknown_end_sessions", "Sessions with unknown end"]])));
  for (const g of componentsWithPrefix(report, "lifetime/gpu/")) {
    const note = textOf(prop(g, "lifetime.estimate_note"));
    blocks.push(overviewCard(g.name, "gpu", kindBadge("Estimate"),
      facts(g, [["lifetime.gpu_on_hours_estimate", "On for (estimate)", { prefix: "at least" }], ["lifetime.estimate_from", "Estimated from"],
        ["lifetime.device_first_installed", "First installed"], ["lifetime.device_last_connected", "Last connected"]]),
      note ? h("p", { class: "card-note" }, note) : null));
  }
  for (const m of componentsWithPrefix(report, "lifetime/monitor/")) {
    blocks.push(overviewCard(m.name, "run", kindBadge("Recorded date"),
      facts(m, [["lifetime.monitor_maker", "Maker"], ["lifetime.monitor_model", "Model"], ["lifetime.monitor_made", "Made"],
        ["lifetime.device_first_installed", "First connected"]])));
  }
  for (const d of report.components.filter((c) => c.id.startsWith("storage/disk"))) {
    const poh = prop(d, "nvme.power_on_hours") ?? prop(d, "ata.power_on_hours");
    if (!poh) continue;
    blocks.push(overviewCard(textOf(prop(d, "disk.model")) ?? d.name, "disk", kindBadge("Drive counter"),
      h("dl", { class: "facts" }, fact("Powered on", poh), fact("Power cycles", prop(d, "nvme.power_cycles") ?? prop(d, "ata.power_cycles")),
        fact("Unsafe shutdowns", prop(d, "nvme.unsafe_shutdowns")), fact("Data written", prop(d, "nvme.data_written_gb") ?? prop(d, "ata.host_written_gb")))));
  }
  return section("lifetime", "Lifetime and uptime", "clock",
    "How long this PC and its parts have been on. Each card says where the number comes from: a counter, the event log (a minimum) or an estimate.",
    blocks.length ? h("div", { class: "card-grid" }, blocks) : emptyNote("The report has no lifetime information."));
}

const EVENT_KINDS = [
  ["whea_hardware_errors", "Hardware errors (WHEA)"], ["whea_corrected_errors", "Corrected hardware errors"], ["bugchecks", "Blue screens"],
  ["unexpected_shutdowns", "Unexpected shutdowns"], ["disk_errors", "Disk errors"], ["filesystem_corruption", "File system corruption"],
  ["gpu_driver_resets", "Graphics driver resets"], ["app_crashes", "App crashes"], ["app_hangs", "App hangs"],
];

function stabilitySection(report) {
  const ev = component(report, "events");
  const parts = [];
  if (ev) {
    const days = numberOf(prop(ev, "events.window_days"));
    const tiles = EVENT_KINDS.map(([kind, name]) => {
      const p = prop(ev, "events." + kind);
      if (!p) return null;
      const n = numberOf(p);
      const d90 = numberOf(prop(ev, "events." + kind + ".count_90d"));
      const last = textOf(prop(ev, "events." + kind + ".last_seen"));
      const tone = isUnavailable(p) ? "na" : n > 0 ? (/app_|corrected/.test(kind) ? "note" : "warn") : "zero";
      return h("li", { class: ["event-tile", "event-" + tone] },
        h("span", { class: "event-n" }, isUnavailable(p) ? "–" : formatNumber(n ?? 0)),
        h("span", { class: "event-name" }, name),
        isUnavailable(p) ? h("span", { class: "reason" }, p.reason || "Unavailable") : null,
        d90 !== null ? h("span", { class: "event-extra" }, formatNumber(d90) + " in 90 days") : null,
        last ? h("span", { class: "event-extra" }, "Last: " + last) : null);
    }).filter(Boolean);
    parts.push(h("p", { class: "panel-intro" }, days !== null ? "Counts from the Windows event logs over the last " + formatNumber(days) + " days." : "Counts from the Windows event logs."));
    parts.push(h("ul", { class: "event-tiles" }, tiles));
    const extra = facts(ev, [["events.bugchecks.stop_codes", "Blue-screen stop codes"], ["events.reliability_index", "Windows reliability index (Windows' own 1–10 score)"]]);
    if (extra) parts.push(extra);
    const recent = ev.properties.filter((p) => /\.recent\.\d+$/.test(p.key) && !isUnavailable(p));
    if (recent.length) {
      parts.push(details(["Recent events", h("span", { class: "count" }, String(recent.length))],
        h("ul", { class: "timeline" }, recent.map((p) => h("li", {}, h("span", { class: "muted" }, labelFor(p.key.replace(/\.recent\.\d+$/, "")) + ": "), formatValue(p))))));
    }
  }
  const incidents = componentsWithPrefix(report, "events/incident/");
  if (incidents.length) {
    parts.push(h("h3", { class: "sub-heading" }, "Incidents"));
    parts.push(h("ol", { class: "incidents" }, incidents.map((c) => {
      const message = textOf(prop(c, "message"));
      return h("li", {},
        h("div", { class: "incident-head" }, h("time", {}, textOf(prop(c, "time")) ?? ""), h("strong", {}, textOf(prop(c, "summary")) ?? c.name)),
        h("p", { class: "muted" }, [textOf(prop(c, "provider")), textOf(prop(c, "event_id")) ? "event " + textOf(prop(c, "event_id")) : null].filter(Boolean).join(" · ")),
        textOf(prop(c, "detail")) ? h("p", {}, textOf(prop(c, "detail"))) : null,
        message ? details("Full event message", h("pre", { class: "message" }, message)) : null);
    })));
  }
  const dumps = component(report, "dumps");
  const files = componentsWithPrefix(report, "dumps/file/");
  if (dumps || files.length) {
    parts.push(h("h3", { class: "sub-heading" }, "Crash dumps"));
    if (dumps) parts.push(facts(dumps, dumps.properties.map((p) => p.key)));
    if (files.length) parts.push(h("ul", { class: "plain-list" }, files.map((f) => h("li", {}, f.name, " ",
      h("span", { class: "muted" }, f.properties.filter((p) => !isUnavailable(p)).map((p) => labelFor(p.key) + ": " + formatValue(p)).join(" · "))))));
  }
  const sf = report.findings.filter((f) => f.category === "stability" && f.status !== "ok");
  if (sf.length) parts.push(details("Stability findings", h("ul", { class: "mini-findings" }, sf.map((f) => h("li", {}, chip(f.status), " ", f.title)))));
  return section("stability", "Stability and error history", "pulse", null,
    parts.length ? parts : emptyNote("The report has no event-log information."));
}

function findingsSection(report) {
  const statuses = ["confirmed", "possible", "unavailable", "ok", "info"];
  const active = new Set(statuses);
  const search = h("input", { class: "search", attrs: { type: "search", placeholder: "Search findings, e.g. disk, driver, temperature", "aria-label": "Search findings" } });
  const status = h("p", { class: "filter-status", attrs: { "aria-live": "polite" } });
  const toggles = statuses.map((s) => {
    const n = report.findings.filter((f) => f.status === s).length;
    const box = h("input", { attrs: { type: "checkbox", checked: true }, on: { change: () => { box.checked ? active.add(s) : active.delete(s); apply(); } } });
    return h("label", { class: ["filter", "chip-" + s] }, box, STATUS_WORD[s] + " (" + n + ")");
  });
  const cats = [...CATEGORIES, ...new Set(report.findings.map((f) => f.category).filter((c) => !CATEGORIES.includes(c)))];
  const rows = [];
  const groups = cats.map((cat) => {
    const fs = report.findings.filter((f) => f.category === cat);
    if (!fs.length) return null;
    const items = fs.map((f) => {
      const text = [f.title, f.subject, f.explanation, f.recommendation, f.ruleId, ...f.tags, ...f.evidence.map((e) => e.source + " " + e.detail)].join(" ").toLowerCase();
      const el = h("li", { class: "finding" }, details([chip(f.status), h("span", { class: "finding-title" }, f.title),
        f.subject ? h("span", { class: "finding-subject" }, f.subject) : null], findingBody(f)));
      rows.push({ f, text, el });
      return el;
    });
    const count = h("span", { class: "count" });
    const group = h("details", { class: "group", attrs: { open: true } },
      h("summary", {}, h("h3", {}, categoryName(cat)), count, health(fs)), h("ul", { class: "findings" }, items));
    return { group, count, items };
  }).filter(Boolean);
  function apply() {
    const q = search.value.trim().toLowerCase();
    let shown = 0;
    for (const r of rows) {
      const visible = active.has(r.f.status) && (!q || r.text.includes(q));
      r.el.hidden = !visible;
      if (visible) shown++;
    }
    for (const g of groups) {
      const n = g.items.filter((el) => !el.hidden).length;
      g.count.textContent = n + " of " + g.items.length;
      g.group.hidden = n === 0;
    }
    status.textContent = shown === rows.length ? "Showing all " + rows.length + " findings." :
      shown === 0 ? "No findings match." : "Showing " + shown + " of " + rows.length + " findings.";
  }
  search.addEventListener("input", apply);
  apply();
  return section("findings", "All findings", "list", "Everything the check-up concluded, grouped by area. Open a finding to see its evidence.",
    h("div", { class: "filters" }, search, h("div", { class: "filter-chips", attrs: { role: "group", "aria-label": "Show statuses" } }, toggles)),
    status,
    report.findings.length ? groups.map((g) => g.group) : emptyNote("This report has no findings."));
}

function valuesSection(report) {
  const groups = new Map();
  for (const c of report.components) {
    const cat = c.category || "other";
    if (!groups.has(cat)) groups.set(cat, []);
    groups.get(cat).push(c);
  }
  const order = [...CATEGORIES, ...[...groups.keys()].filter((c) => !CATEGORIES.includes(c))];
  const table = (c) => h("table", { class: "values" },
    h("thead", {}, h("tr", {}, h("th", { attrs: { scope: "col" } }, "Value"), h("th", { attrs: { scope: "col" } }, "Reading"), h("th", { attrs: { scope: "col" } }, "Source"))),
    h("tbody", {}, c.properties.map((p) => h("tr", {},
      h("th", { attrs: { scope: "row", title: p.key } }, labelFor(p.key)),
      isUnavailable(p) ? h("td", { class: "unavailable" }, h("span", { class: "muted" }, "Unavailable"), p.reason ? h("span", { class: "reason" }, p.reason) : null)
        : h("td", { class: p.key === "computer.name" ? "pii" : null }, formatValue(p)),
      h("td", { class: "source" }, p.source)))));
  const blocks = order.filter((cat) => groups.has(cat)).map((cat) => {
    const comps = groups.get(cat);
    return details([h("span", {}, categoryName(cat)), h("span", { class: "count" }, comps.length + (comps.length === 1 ? " item" : " items"))],
      h("ul", { class: "components" }, comps.map((c) => {
        const d = details([h("span", {}, c.name), c.activeTest ? h("span", { class: "tag" }, "Active test") : null,
          h("span", { class: "count" }, String(c.properties.length))], []);
        // Rendered on first open: big reports have thousands of values.
        d.addEventListener("toggle", () => {
          const body = d.querySelector(".disclosure-body");
          if (d.open && !body.firstChild) body.append(c.properties.length ? table(c) : emptyNote("No values."));
        });
        return h("li", {}, d);
      })), { class: "values-group" });
  });
  return section("values", "Every measured value", "list", "All the raw readings in the report, grouped by area. Unavailable readings show the reason.",
    blocks.length ? blocks : emptyNote("The report has no components."));
}

function runSection(report) {
  const r = report.run;
  const name = h("span", { class: "pii" }, report.machineName || "(not in the report)");
  const hide = h("button", { class: "btn btn-small", attrs: { type: "button", "aria-pressed": "false" } }, "Hide");
  hide.addEventListener("click", () => {
    const hidden = document.body.classList.toggle("hide-pii");
    hide.setAttribute("aria-pressed", String(hidden));
    hide.textContent = hidden ? "Show" : "Hide";
  });
  const row = (label, ...value) => h("div", { class: "fact" }, h("dt", {}, label), h("dd", {}, value));
  const duration = r.startedUnixMs !== null && r.finishedUnixMs !== null ? formatNumber((r.finishedUnixMs - r.startedUnixMs) / 1000) + " s" : null;
  return section("run", "About this check-up", "run", null,
    h("dl", { class: "facts facts-wide" },
      row("Computer name", name, " ", hide, h("span", { class: "muted small" }, " Only shown here on your screen.")),
      row("Started", formatRunTime(r.startedUnixMs, r.startedUtc) || "Not in the report"),
      row("Finished", formatRunTime(r.finishedUnixMs, r.finishedUtc) || "Not in the report"),
      duration ? row("Took", duration) : null,
      row("App version", report.tool.version ? report.tool.name + " " + report.tool.version : "Not in the report"),
      row("Ran as administrator", r.elevated === true ? "Yes" : r.elevated === false ? "No (some checks need administrator)" : "Not in the report"),
      row("Report format", "Schema version " + report.schemaVersion)),
    report.collectors.length ? details(["Scan log", h("span", { class: "count" }, String(report.collectors.length))],
      h("table", { class: "values" },
        h("thead", {}, h("tr", {}, h("th", { attrs: { scope: "col" } }, "Collector"), h("th", { attrs: { scope: "col" } }, "Outcome"),
          h("th", { attrs: { scope: "col" } }, "Time"), h("th", { attrs: { scope: "col" } }, "Message"))),
        h("tbody", {}, report.collectors.map((c) => h("tr", {},
          h("th", { attrs: { scope: "row" } }, c.name),
          h("td", {}, h("span", { class: ["outcome", "outcome-" + c.outcome] }, c.outcome || "unknown")),
          h("td", {}, c.durationMs !== null ? formatNumber(c.durationMs) + " ms" : ""),
          h("td", {}, c.message)))))) : null);
}

export const SECTIONS = [
  ["summary", "Summary"], ["issues", "Issues"], ["tips", "What you can do"], ["overview", "System"], ["storage", "Storage"],
  ["temperatures", "Temperatures"], ["lifetime", "Lifetime"], ["stability", "Stability"], ["findings", "All findings"],
  ["values", "All values"], ["run", "Run info"],
];

/** The whole dashboard as a DocumentFragment. */
export function renderDashboard(report) {
  const hs = healthSummary(report);
  const frag = document.createDocumentFragment();
  frag.append(
    heroSection(report, hs),
    issuesSection(report, hs),
    tipsSection(report),
    ...[uncheckedSection(hs)].filter(Boolean),
    overviewSection(report),
    storageSection(report),
    temperaturesSection(report),
    lifetimeSection(report),
    stabilitySection(report),
    findingsSection(report),
    valuesSection(report),
    runSection(report),
  );
  return { fragment: frag, summary: hs };
}
