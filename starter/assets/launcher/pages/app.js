// What every screen uses, and what is around them: the menu on top, the work and the messages below.
// The page draws launcher.state, again each time it changes, and asks for things by name with launcher.ask().

// ---- drawing ----

// A thing on the page as plain data. `set` is what its element gets by name (textContent, className, onclick, ...);
// `key` keeps it the same element from one drawing to the next, so the focus stays where it is.
const h = (tag, set = {}, ...inside) => ({tag, set, inside: inside.flat().filter(Boolean)});

// Makes the page show `things` inside `into`. Words go in as text, never as HTML: they come from outside.
function show(into, things) {
  const had = new Map([...into.children].map(e => [e.dataset.is, e]));
  things.forEach(({tag, set: {key, ...set}, inside}, i) => {
    const is = `${tag} ${key ?? i}`, e = had.get(is) || document.createElement(tag);
    had.delete(is);
    e.dataset.is = is;
    for (const [name, value] of Object.entries(set)) if (!e.was || e.was[name] !== value) e[name] = value;   // only what is new: a picture isn't loaded twice
    e.was = set;
    if (!("textContent" in set)) show(e, inside);
    if (into.children[i] !== e) into.insertBefore(e, into.children[i] || null);
  });
  had.forEach(e => e.remove());
}

const text = (words, className = "") => words ? h("p", {textContent: words, className}) : null;
const button = (words, press, {key = words, on = true, why = "", className = "", chosen = null} = {}) =>
  h("button", {key, className, disabled: !on, ariaPressed: chosen === null ? null : String(chosen), onclick: press},
    h("span", {textContent: words}), why && h("small", {textContent: why}));
const bar = fraction => fraction === null ? h("progress", {key: "unknown"}) : h("progress", {key: "known", max: 1, value: fraction});

// ---- games ----

const game = key => launcher.state.games.find(g => g.key === key);
const listed = () => launcher.state.games.filter(g => g.listed);   // the others are there only because one of these needs them
const picked = () => listed().find(g => g.key === launcher.state.store.picked) || listed().find(g => g.featured) || listed()[0];

// A button for one of a game's actions. `can` says yes, no (it doesn't apply: no button) or, in words, why not now.
function offer(g, action, words, set) {
  const can = g.can[action];
  return can ? button(words, () => launcher.ask(action, {game: g.key}), {key: action, on: can === true, why: can === true ? "" : can, ...set}) : null;
}

// The one thing to do next with a game, which the launcher works out.
const NEXT = {play: "PLAY", install: "INSTALL", files_open: "FIND ITS FILES", files_download: "DOWNLOAD ITS FILES", cancel: "CANCEL"};
function next(g) {
  const {action, input, can, missing} = g.next;
  if (g.running) return button(g.running === "starting" ? "STARTING..." : "RUNNING", null, {key: "next", on: false, className: "main"});
  if (!NEXT[action] || (action === "files_open" && !has("files"))) return button(g.status === "coming" ? "COMING LATER" : "NOT AVAILABLE NOW", null, {key: "next", on: false, className: "main"});
  return button(NEXT[action], () => launcher.ask(action, action === "cancel" ? input : {game: g.key, ...input}),
                {key: "next", on: can === true, why: can === true ? missing.length ? `Missing: ${missing.join(", ")}` : "" : can || "", className: "main start"});
}

// ---- screens ----

// Each file in screens/ adds one: addScreen("name", {draw, ...}).
//   draw()   what is on it: a list of h(...)
//   menu()   its word in the menu on top; left out: it isn't in the menu
//   over()   true: it is up whatever was picked, because the launcher waits for the player there
//   enter()  it comes up; leave() the player goes elsewhere
//   back()   Escape or B; left out: to the first screen
//   more()   F1 or X
const screens = [];
const addScreen = (name, does) => void screens.push({name, ...does});
const has = name => screens.some(s => s.name === name);
const at = {screen: "", game: ""};
const up = () => screens.find(s => s.over?.()) || screens.find(s => s.name === at.screen) || screens[0];

function go(name, key = "") {
  const from = up();
  if (from.name !== name) from.leave?.();
  at.screen = name, at.game = key;
  screens.find(s => s.name === name)?.enter?.();
  draw();
}

let shown = "";
function draw() {
  const s = launcher.state, now = up(), {hints} = s.input;
  show(document.getElementById("top"), [
    h("h1", {textContent: s.launcher.title}),
    ...screens.filter(x => x.menu).map(x => button(x.menu(), () => go(x.name), {key: x.name, chosen: x === now})),
    button("QUIT", () => launcher.ask("quit"))]);
  show(document.getElementById("screen"), [h("section", {key: now.name, className: now.name}, now.draw())]);

  // What the player started: one line and one bar for each press. The background's own work is on the updates screen.
  const alone = s.jobs.filter(j => j.status === "working" && !j.background && !j.group);
  const message = s.messages.at(-1);
  show(document.getElementById("bottom"), [
    ...[...s.groups, ...alone].map(w => h("div", {key: w.id, className: "work"}, text(w.title ? `${w.title}: ${w.words}` : w.words), bar(w.fraction),
      button("CANCEL", () => launcher.ask("cancel", w.title ? {job: w.id} : {group: w.id}), {on: w.can_cancel}))),
    message && h("div", {key: "message", className: `message ${message.kind}`}, text(message.words), button("OK", () => launcher.ask("message_close", {id: message.id}))),
    s.input.using !== "mouse" && h("p", {key: "hints", className: "hints", textContent: `${hints.press} choose   ${hints.back} back   ${hints.more} more`})].filter(Boolean));

  // Another screen, or the button that had the focus is gone: the focus goes to the first thing worth pressing.
  const here = document.activeElement, main = document.getElementById("screen");
  if (shown !== now.name || !here || here === document.body || here.disabled) (main.querySelector(".start:enabled") || main.querySelector("button:enabled") || document.querySelector("button:enabled"))?.focus();
  shown = now.name;
}

addEventListener("DOMContentLoaded", () => {
  at.screen = screens[0].name;
  launcher.on("change", draw);
  launcher.on("back", () => up().back ? up().back() : up() === screens[0] ? launcher.ask("quit") : go(screens[0].name));
  launcher.on("more", () => up().more?.());
  launcher.on("tab", by => {
    const all = screens.filter(s => s.menu), i = all.indexOf(up());
    go(all[(i + by + all.length) % all.length].name);
  });
  draw();
});
