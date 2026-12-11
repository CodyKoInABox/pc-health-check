// Applied before the page paints so a saved dark theme does not flash light first.
try {
  const saved = localStorage.getItem("pchc-viewer-theme");
  if (saved === "dark" || saved === "light") document.documentElement.dataset.theme = saved;
} catch (e) {
  /* storage disabled: follow the system theme */
}
