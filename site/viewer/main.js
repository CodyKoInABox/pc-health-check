// Report Viewer entry point: loading a file (picker, drag and drop or the demo), errors, theme, print.
// Everything happens in this browser tab; the only request this page ever makes is for the demo
// report, from this same site, and only when you click its button.

import { h, clear } from "./dom.js";
import { MAX_BYTES, ReportError, parseReport } from "./report.js";
import { renderDashboard } from "./render.js";

const $ = (sel) => document.querySelector(sel);
const loader = $("#loader");
const dashboard = $("#dashboard");
const toc = $("#toc");
const errorBox = $("#load-error");
const liveStatus = $("#live-status");
const fileInput = $("#file-input");
const toolbar = $("#report-toolbar");
const fileLabel = $("#file-name");

function showError(message) {
  clear(errorBox).append(h("strong", {}, "Couldn't open that file. "), message);
  errorBox.hidden = false;
  errorBox.focus();
}

function show(text, sourceName) {
  let report;
  try {
    report = parseReport(text);
  } catch (e) {
    if (e instanceof ReportError) return showError(e.message);
    throw e;
  }
  errorBox.hidden = true;
  const { fragment, summary } = renderDashboard(report);
  clear(dashboard).append(fragment);
  buildToc();
  fileLabel.textContent = sourceName;
  document.body.classList.remove("hide-pii");
  loader.hidden = true;
  toolbar.hidden = false;
  dashboard.hidden = false;
  toc.hidden = false;
  document.title = summary.verdict.word + " · Report Viewer · PC Health Check";
  liveStatus.textContent = "Report loaded. " + summary.sentence;
  window.scrollTo({ top: 0 });
  $("#verdict-word")?.setAttribute("tabindex", "-1");
  $("#verdict-word")?.focus({ preventScroll: true });
}

function buildToc() {
  const links = [...dashboard.querySelectorAll(":scope > section[id]")].map((s) => {
    const heading = s.querySelector("h2");
    const label = s.id === "summary" ? "Summary" : heading ? heading.textContent : s.id;
    return h("li", {}, h("a", { attrs: { href: "#" + s.id } }, label));
  });
  clear(toc).append(h("ul", {}, links));
}

function readFile(file) {
  if (!file) return;
  if (file.size > MAX_BYTES) return showError("It is " + Math.round(file.size / 1048576) + " MB, far bigger than any PC Health Check report.");
  const reader = new FileReader();
  reader.addEventListener("load", () => show(String(reader.result), file.name));
  reader.addEventListener("error", () => showError("The browser could not read it (" + (reader.error?.message ?? "unknown error") + ")."));
  reader.readAsText(file);
}

fileInput.addEventListener("change", () => {
  readFile(fileInput.files?.[0]);
  fileInput.value = "";
});

// Drag and drop anywhere on the page; stop the browser from opening the file instead.
let dragDepth = 0;
document.addEventListener("dragenter", (e) => {
  if (!e.dataTransfer?.types.includes("Files")) return;
  e.preventDefault();
  dragDepth++;
  document.body.classList.add("dragging");
});
document.addEventListener("dragleave", () => {
  dragDepth = Math.max(0, dragDepth - 1);
  if (dragDepth === 0) document.body.classList.remove("dragging");
});
document.addEventListener("dragover", (e) => {
  if (!e.dataTransfer?.types.includes("Files")) return;
  e.preventDefault();
  e.dataTransfer.dropEffect = "copy";
});
document.addEventListener("drop", (e) => {
  if (!e.dataTransfer?.files?.length) return;
  e.preventDefault();
  dragDepth = 0;
  document.body.classList.remove("dragging");
  if (e.dataTransfer.files.length > 1) return showError("Drop one report at a time.");
  readFile(e.dataTransfer.files[0]);
});
$("#choose-file").addEventListener("click", () => fileInput.click());

async function loadDemo() {
  try {
    const res = await fetch("demo-report.json", { cache: "no-cache" });
    if (!res.ok) throw new Error("HTTP " + res.status);
    show(await res.text(), "Demo report (made-up data)");
  } catch (e) {
    showError("The demo report could not be loaded (" + e.message + "). It needs this page to be opened from a web server.");
  }
}
for (const button of document.querySelectorAll("[data-load-demo]")) button.addEventListener("click", loadDemo);
// viewer.html#demo (linked from the home page) opens straight into the demo.
if (location.hash === "#demo") loadDemo();

$("#load-another").addEventListener("click", () => {
  dashboard.hidden = true;
  toc.hidden = true;
  toolbar.hidden = true;
  clear(dashboard);
  loader.hidden = false;
  document.title = "Report Viewer · PC Health Check";
  $("#choose-file").focus();
});

$("#print").addEventListener("click", () => window.print());

// Print with every section expanded, then put it back the way it was.
let closedForPrint = [];
window.addEventListener("beforeprint", () => {
  closedForPrint = [...dashboard.querySelectorAll("details:not([open])")].filter((d) => !d.closest(".values-group"));
  for (const d of closedForPrint) d.open = true;
});
window.addEventListener("afterprint", () => {
  for (const d of closedForPrint) d.open = false;
  closedForPrint = [];
});

// Theme: follows the system unless chosen here (the choice stays in this browser only).
const themeButton = $("#theme-toggle");
function currentTheme() {
  return document.documentElement.dataset.theme ?? (matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light");
}
function syncThemeButton() {
  const dark = currentTheme() === "dark";
  themeButton.setAttribute("aria-pressed", String(dark));
  themeButton.querySelector(".theme-label").textContent = dark ? "Dark" : "Light";
}
themeButton.addEventListener("click", () => {
  const next = currentTheme() === "dark" ? "light" : "dark";
  document.documentElement.dataset.theme = next;
  try { localStorage.setItem("pchc-viewer-theme", next); } catch { /* storage disabled */ }
  syncThemeButton();
});
matchMedia("(prefers-color-scheme: dark)").addEventListener("change", syncThemeButton);
syncThemeButton();
