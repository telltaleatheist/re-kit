// What every page has as `launcher` (docs/plan-launcher-pages.md, 2.1): served in front of the page's own scripts, called
// with the number and the text of the state as it was then (cef/pages.cc).
(at, text) => {
  "use strict";
  const query = window.launcherQuery, heard = new Map();
  let state = JSON.parse(text);

  const failed = words => ({ok: false, error: {code: "failed", values: {}, words, next: []}});
  const send = request => new Promise(done => query({
    request, onFailure: (code, words) => done(failed(words)),
    onSuccess: answer => { try { done(JSON.parse(answer)); } catch { done(failed("The launcher's answer can't be read.")); } },
  }));
  // True when one of the page's own has done it.
  const tell = (event, ...what) => {
    let taken = false;
    for (const fn of heard.get(event) || []) {
      try { taken = fn(...what) === true || taken; } catch (e) { reportError(e); }  // one that fails keeps nothing from the rest
    }
    return taken;
  };
  const put = parts => (state = {...state, ...parts}, tell("change", Object.keys(parts)));

  // The keyboard is being set up: every key is the launcher's, and nobody else on the page hears of it (window.h, keys()).
  let keys = false;
  const down = new Set();
  const letGo = code => down.delete(code) && send(`key ${code} up`);
  const mac = /^Mac/.test(navigator.platform);
  const hit = code => (down.add(code), send(`key ${code} down`));
  for (const type of ["keydown", "keyup", "keypress"]) addEventListener(type, e => {
    if (!keys || !e.isTrusted) return;
    const cmd = e.code.startsWith("Meta");
    if (type === "keydown" && ((e.altKey && e.code === "F4") || (mac && e.metaKey && !cmd))) return;
    e.preventDefault(), e.stopImmediatePropagation();
    // Windows gives Print Screen's up alone; the Mac's Caps Lock is down while it is on. Any other up without its down is
    // of a key pressed before this began.
    const once = (mac && e.code === "CapsLock") || e.code === "PrintScreen";
    if (type === "keyup") once && !down.has(e.code) && hit(e.code), letGo(e.code);
    else if (type === "keydown" && !e.repeat && !down.has(e.code)) hit(e.code), once && mac && letGo(e.code);
    if (type === "keyup" && mac && cmd) [...down].forEach(letGo);  // the Mac says no up of a key let go while Cmd is down
  }, true);
  addEventListener("blur", e => { if (e.target === window) [...down].forEach(letGo); }, true);

  // A link opens in the player's browser only by a press: each trusted click, key or button of the controller is good for
  // one, for a while (the page may ask something else first).
  let pressed = -Infinity;
  const press_seen = () => pressed = performance.now();
  for (const type of ["click", "keydown"]) addEventListener(type, e => e.isTrusted && press_seen(), true);
  const by_a_press = () => performance.now() - pressed < 5000 && (pressed = -Infinity, true);

  // Keys, mouse and controller (docs/plan-launcher-pages.md, 2.7). The page hears of a move or a press first, and has done
  // it itself when it returns true; else the focus goes to the nearest thing that way, by the rule the launcher always had.
  const kThings = "button, a[href], input, select, textarea, [tabindex]";
  // A modal dialog makes all outside it inert, with no attribute to see: focus() there does nothing. Of several the last
  // opened is on top, wherever it is in the document.
  let opened = [];
  addEventListener("beforetoggle", e => {
    if (e.target instanceof HTMLDialogElement && e.newState === "open") opened = [...opened.filter(d => d !== e.target && d.isConnected), e.target];
  }, true);
  const usable = () => [...(opened.findLast(d => d.matches(":modal")) || document).querySelectorAll(kThings)].filter(e => !e.disabled && !e.closest("[inert]") && e.checkVisibility({visibilityProperty: true}));
  const things = () => usable().filter(e => e.tabIndex >= 0);  // tabindex="-1": only a page's own script puts the focus there
  const step = by => {
    const all = things(), at = all.indexOf(document.activeElement);
    if (all.length) all[at < 0 ? (by > 0 ? 0 : all.length - 1) : (at + by + all.length) % all.length].focus();
  };
  const move = (way, again) => {
    if (tell("move", way)) return;
    const all = things(), from = document.activeElement, back = way === "up" || way === "left", across = way === "up" || way === "down";
    if (!usable().includes(from)) return step(back ? -1 : 1);
    const middle = e => { const r = e.getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; };
    const [x, y] = middle(from);
    let best = null, least = Infinity;
    for (const e of all) {
      if (e === from) continue;
      const [ex, ey] = middle(e), along = (across ? ey - y : ex - x) * (back ? -1 : 1), aside = Math.abs(across ? ex - x : ey - y);
      if (along < 1 || aside > along) continue;  // within 45 degrees of the way pressed
      if (along + 2 * aside < least) least = along + 2 * aside, best = e;
    }
    if (best) best.focus();
    else if (!again) step(back ? -1 : 1);  // held: it stops at the last one
  };
  const press = () => { if (!tell("press") && usable().includes(document.activeElement)) document.activeElement.click(); };
  const scroll = by => {
    let e = document.activeElement;
    while (e && !(e.scrollHeight > e.clientHeight + 1 && /auto|scroll/.test(getComputedStyle(e).overflowY))) e = e.parentElement;
    (e || document.scrollingElement).scrollBy({top: by});
  };
  let using = "";
  const touched = what => { if (using !== what) using = what, send(`using ${what}`); };
  const pad = (name, again) => {
    using = "controller";  // the launcher knows: it read it
    press_seen();
    const does = {press, back: () => tell("back"), tab_left: () => tell("tab", -1), tab_right: () => tell("tab", 1), more: () => tell("more"), extra: () => tell("extra"),
                  scroll_up: () => scroll(-60), scroll_down: () => scroll(60)}[name];
    does ? does() : move(name, again);
  };
  addEventListener("mousemove", e => (e.movementX || e.movementY) && touched("mouse"), true);
  addEventListener("mousedown", () => touched("mouse"), true);
  addEventListener("keydown", e => {
    touched("keys");
    if (e.defaultPrevented) return;
    const at = document.activeElement, field = at.isContentEditable || at.matches("textarea, select, input:not([type=button], [type=checkbox], [type=radio], [type=submit])");
    if (field && e.key !== "Escape") return;  // a field's keys are its own
    const way = {ArrowUp: "up", ArrowDown: "down", ArrowLeft: "left", ArrowRight: "right"}[e.key];
    const does = way ? () => move(way, e.repeat) : e.ctrlKey ? {PageUp: () => tell("tab", -1), PageDown: () => tell("tab", 1)}[e.key]
      : {Escape: () => e.repeat || tell("back"), F1: () => e.repeat || tell("more"), F2: () => e.repeat || tell("extra")}[e.key];
    if (does) return does(), e.preventDefault();
    if ((e.key === "Enter" || e.key === " ") && (e.repeat || tell("press"))) e.preventDefault();  // else the button's own click
  });

  let asking = false;
  const take = message => {
    if (message.input) return pad(message.input, message.again);
    if ("keys" in message) return void ((keys = message.keys) || down.clear());
    if (message.event) return tell(message.event, message.data);
    if (message.all) return at = message.n, put(message.all);
    if (message.n === at + 1) return at = message.n, put(message.parts);
    if (message.n <= at || asking) return;
    asking = true;  // one is missing: everything again
    send("all").then(all => (asking = false, all.all && take(all)));
  };

  window.launcher = Object.freeze({
    interface: 1,
    get state() { return state; },
    on(event, fn) { heard.set(event, [...heard.get(event) || [], fn]); },
    async ask(action, input = {}) {
      if (action === "open_link" && !by_a_press()) return console.warn("launcher.ask(\"open_link\"): no press of the player's"), {ok: false, error: {code: "no_press", values: {}, words: "", next: []}};
      let answer = await send(`action ${action} ${JSON.stringify(input)}`);
      if (typeof answer?.ok !== "boolean" || !(answer.ok || answer.error?.code)) answer = failed("The launcher's answer can't be read.");
      if (!answer.ok && ["unknown_action", "bad_input"].includes(answer.error.code)) console.warn(`launcher.ask("${action}"): ${answer.error.words}`);
      return answer;
    },
  });
  // What went wrong while it opened: a script of its own that ended in an error, one that isn't there, or a stylesheet.
  let up = false;
  const file = url => (url || "").replace(/^launcher:\/\/ui\//, "");
  const bad = (code, words) => up || send(`bad ${code} ${words}`);
  addEventListener("error", e => {
    if (e.target instanceof HTMLScriptElement || (e.target instanceof HTMLLinkElement && e.target.relList.contains("stylesheet"))) bad("missing", `a file is missing: ${file(e.target.src || e.target.href)}`);
    else if (e instanceof ErrorEvent) bad("error", `a script's error at ${file(e.filename)}:${e.lineno}: ${e.message}`);
  }, true);
  addEventListener("unhandledrejection", e => {  // where: the first line of its own scripts in the error's stack
    const at = [...String(e.reason?.stack ?? "").matchAll(/launcher:\/\/ui\/([^\s)]+:\d+):\d+/g)].map(m => m[1]).find(s => !s.startsWith(".launcher/"));
    bad("error", `a script's error${at ? ` at ${at}` : ""}: ${e.reason?.message ?? e.reason}`);
  });
  addEventListener("securitypolicyviolation", e => e.blockedURI === "inline" && /^script-src/.test(e.effectiveDirective) && bad("error", `a script is written in the page itself, not in a file, at ${file(location.href)}:${e.lineNumber}`));
  // Whether there is something to press, on the screen and with nothing over it.
  const pressable = () => things().some(e => {
    const r = e.getBoundingClientRect(), x = r.x + r.width / 2, y = r.y + r.height / 2;
    if (r.width < 4 || r.height < 4 || x < 0 || y < 0 || x >= innerWidth || y >= innerHeight || !e.checkVisibility({opacityProperty: true, visibilityProperty: true})) return false;
    const on = document.elementFromPoint(x, y);
    return on && (e.contains(on) || on.contains(e));
  });

  query({request: `listen ${at}`, persistent: true, onSuccess: message => take(JSON.parse(message)), onFailure: () => {}});

  // Drawn: its fonts and pictures are in and two frames have gone by. The window shows itself then.
  addEventListener("load", async () => {
    await document.fonts.ready;
    await Promise.all([...document.images].map(i => i.decode().catch(() => {})));
    requestAnimationFrame(() => requestAnimationFrame(() => {
      send("ready");
      const look = () => pressable() ? (up = true, send("up")) : setTimeout(look, 100);
      look();
    }));
  });
}
