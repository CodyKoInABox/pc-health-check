// Tiny DOM builder. Report data is untrusted, so text only ever goes in through text nodes and
// attributes through setAttribute; nothing here parses HTML.

/**
 * h("div", { class: "card", attrs: { "aria-label": "x" }, on: { click: fn } }, "text", child, [more])
 * Children: strings and numbers become text nodes; null, undefined and false are skipped; arrays are flattened.
 */
export function h(tag, props = {}, ...children) {
  const el = document.createElement(tag);
  const { class: cls, id, attrs, on, text } = props ?? {};
  if (cls) el.className = Array.isArray(cls) ? cls.filter(Boolean).join(" ") : cls;
  if (id) el.id = id;
  if (attrs) {
    for (const [name, value] of Object.entries(attrs)) {
      if (value === false || value === null || value === undefined) continue;
      el.setAttribute(name, value === true ? "" : String(value));
    }
  }
  if (on) for (const [type, fn] of Object.entries(on)) el.addEventListener(type, fn);
  if (text !== undefined) el.textContent = String(text);
  append(el, children);
  return el;
}

export function append(parent, children) {
  for (const child of children.flat(Infinity)) {
    if (child === null || child === undefined || child === false) continue;
    parent.append(child instanceof Node ? child : document.createTextNode(String(child)));
  }
  return parent;
}

export function clear(el) {
  el.replaceChildren();
  return el;
}

let idCounter = 0;
export function uid(prefix = "id") {
  idCounter += 1;
  return prefix + "-" + idCounter;
}

/** A small inline SVG icon from a fixed set (no data goes in). */
const ICONS = {
  confirmed: "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18zm-3.5 5.5 7 7m0-7-7 7",
  possible: "M12 3 2.5 20h19zM12 10v4m0 3v.01",
  unavailable: "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18zM8 12h.01M12 12h.01M16 12h.01",
  ok: "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18zm-4 9 3 3 5-6",
  info: "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18zm0 8v5m0-8v.01",
  cpu: "M7 7h10v10H7zM10 10h4v4h-4zM9 3v4m3-4v4m3-4v4M9 17v4m3-4v4m3-4v4M3 9h4m-4 3h4m-4 3h4m10-6h4m-4 3h4m-4 3h4",
  gpu: "M3 7h18v10H3zM7 17v3m4-3v3M15 12a2 2 0 1 0 0-.01M6 10h4",
  memory: "M3 8h18v8H3zM6 16v3m4-3v3m4-3v3m4-3v3M7 11h2v2H7zm4 0h2v2h-2zm4 0h2v2h-2z",
  board: "M4 4h16v16H4zM8 8h4v4H8zm7 0h1m-1 3h1M8 15h8",
  windows: "M3 5.5 10.5 4.5v7H3zm9-1.2L21 3v8.5h-9zM3 12.5h7.5v7L3 18.5zm9 0h9V21l-9-1.3z",
  disk: "M12 3c4.4 0 8 1.3 8 3v12c0 1.7-3.6 3-8 3s-8-1.3-8-3V6c0-1.7 3.6-3 8-3zm-8 3c0 1.7 3.6 3 8 3s8-1.3 8-3M4 12c0 1.7 3.6 3 8 3s8-1.3 8-3",
  thermo: "M10 4a2 2 0 1 1 4 0v10a4 4 0 1 1-4 0zm2 8v5",
  clock: "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18zm0 4v5l3 2",
  pulse: "M3 12h4l2-6 4 12 2-6h6",
  list: "M8 6h13M8 12h13M8 18h13M3 6h.01M3 12h.01M3 18h.01",
  tool: "M14.7 6.3a4 4 0 0 0-5.4 5.2L3 17.8V21h3.2l6.3-6.3a4 4 0 0 0 5.2-5.4l-2.5 2.5-2.4-.6-.6-2.4z",
  run: "M4 5h16v14H4zM4 9h16M8 13h4",
  shield: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6zm-3 9 2 2 4-4",
};

export function icon(name, cls = "icon") {
  const NS = "http://www.w3.org/2000/svg";
  const svg = document.createElementNS(NS, "svg");
  svg.setAttribute("viewBox", "0 0 24 24");
  svg.setAttribute("class", cls);
  svg.setAttribute("aria-hidden", "true");
  svg.setAttribute("focusable", "false");
  const path = document.createElementNS(NS, "path");
  path.setAttribute("d", ICONS[name] ?? ICONS.info);
  svg.append(path);
  return svg;
}
