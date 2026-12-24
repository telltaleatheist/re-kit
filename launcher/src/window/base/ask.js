// The base's own box over the page: a question, or the place to let a dragged file go. Served with the question and the
// launcher's stylesheet ("" for none) by cef/pages.cc; the words and the buttons are put in here, whatever the style.
(q, style) => {
  "use strict";
  const send = request => window.launcherQuery({request, onSuccess() {}, onFailure() {}});
  const put = (into, tag, name, words) => {
    const e = into.appendChild(document.createElement(tag));
    e.className = name;
    if (words !== undefined) put(e, "span", "ask-words").textContent = words;
    return e;
  };

  const ask = put(document.body, "div", "ask");
  ask.dataset.question = q.id, ask.setAttribute("role", "dialog"), ask.setAttribute("aria-modal", "true"), ask.setAttribute("aria-label", q.title);
  put(ask, "h1", "ask-title", q.title);
  const text = put(ask, "div", "ask-text");
  for (const line of q.lines || []) put(text, "p", "ask-line", line);
  const button = (into, name, c) => {
    const b = put(into, "button", name, c.words);
    b.type = "button", b.dataset.choice = c.id;
    if (c.danger) b.dataset.danger = "";
    if (c.more) put(b, "span", "ask-more", c.more);
    return b;
  };
  const buttons = [];
  if (q.folder) buttons.push(button(put(ask, "p", "ask-folder", q.folder), "ask-change", {id: "change_folder", words: "CHANGE FOLDER"}));
  if (!text.children.length) text.remove();
  const row = put(ask, "div", "ask-choices");
  buttons.push(...(q.choices || []).map(c => button(row, "ask-choice", c)));
  if (!row.children.length) row.remove();

  // Something to lose: the safe answer is the one picked first, whatever the question says.
  const danger = id => (q.choices || []).some(c => c.id === id && c.danger);
  const first = buttons.find(b => b.dataset.choice === (danger(q.start_on) ? q.back : q.start_on)) || buttons.find(b => b.dataset.choice === q.back);

  // A press that was meant for the page doesn't count: one held since before, or the second of a double click.
  let shown = 0, answered = false;
  const early = () => !shown || performance.now() - shown < 400;
  const answer = id => answered || early() || (answered = true, send(`answer ${id}`));
  for (const b of buttons) b.addEventListener("click", () => answer(b.dataset.choice));
  const move = by => (buttons[Math.min(Math.max(buttons.indexOf(document.activeElement) + by, 0), buttons.length - 1)] || first)?.focus();
  const page = by => text.scrollHeight > text.clientHeight + 1 && (text.scrollBy({top: by * text.clientHeight * .8}), true);  // false: nothing to scroll
  addEventListener("keydown", e => {
    const does = {ArrowLeft: () => move(-1), ArrowRight: () => move(1), ArrowUp: () => page(-.3) || move(-1), ArrowDown: () => page(.3) || move(1),
                  PageUp: () => page(-1), PageDown: () => page(1), Escape: () => q.drop ? send("answer leave") : e.repeat || answer(q.back)}[e.key];
    if (does) does();
    if (does || (e.repeat && ["Enter", " "].includes(e.key))) e.preventDefault();
  });
  const pad = name => ({left: () => move(-1), right: () => move(1), up: () => page(-.3) || move(-1), down: () => page(.3) || move(1), press: () => document.activeElement.click?.(),
                        back: () => q.drop ? send("answer leave") : answer(q.back), scroll_up: () => page(-.2), scroll_down: () => page(.2)}[name] || (() => {}))();
  window.launcherQuery({request: "listen", persistent: true, onSuccess: pad, onFailure() {}});
  if (q.drop) {
    ask.dataset.drop = "";
    // A drag can be over before the box is there to hear of it: none in two seconds, or a mouse that moves by itself.
    let over = false, from = null;
    setTimeout(() => over || send("answer leave"), 2000);
    addEventListener("mousemove", e => from && (from.x !== e.x || from.y !== e.y) ? send("answer leave") : from = e);
    addEventListener("dragover", e => (over = true, e.preventDefault(), e.dataTransfer.dropEffect = "copy"));
    addEventListener("drop", e => (e.preventDefault(), send("answer drop")));
    addEventListener("dragleave", e => e.relatedTarget === null && send("answer leave"));
  }

  // "" when every word and button can be seen, else what is wrong. What is drawn over a word is found by asking what is
  // at its place; a box's own background or border isn't over it.
  const wrong = () => {
    const window_ = {left: 0, top: 0, right: innerWidth, bottom: innerHeight}, box = ask.getBoundingClientRect();
    const inside = (r, o) => r.left >= o.left - 1 && r.top >= o.top - 1 && r.right <= o.right + 1 && r.bottom <= o.bottom + 1;
    const alpha = color => { const m = /[,/]\s*([\d.]+)(%?)\)$/.exec(color); return /^rgba|\//.test(color) && m ? m[1] / (m[2] ? 100 : 1) : 1; };
    if (!inside(box, window_)) return "the box isn't all in the window";
    for (const a of document.getAnimations()) if (a.effect.getComputedTiming().endTime !== Infinity && a.effect.getComputedTiming().endTime > 1000) return "it takes too long to open";
    for (const e of [document.documentElement, document.body, ask, ...ask.querySelectorAll("*")]) {
      for (const pseudo of ["::before", "::after"])
        if (/"[^"]*[^"\s][^"]*"|counter|quote/.test(getComputedStyle(e, pseudo).content.replace(/url\("[^"]*"\)/g, ""))) return "it adds words of its own";
    }
    for (const s of ask.querySelectorAll(".ask-words")) {
      if (!s.textContent.trim()) continue;
      const name = `"${s.textContent.slice(0, 40)}"`, button = s.closest("button"), rects = [...s.getClientRects()];
      let seen = Math.min(alpha(getComputedStyle(s).color), alpha(getComputedStyle(s).webkitTextFillColor));
      for (let e = s; e; e = e.parentElement) if (e !== document.documentElement) seen *= getComputedStyle(e).opacity;
      if (seen < .4) return `${name} can't be seen`;
      if (!rects.length || rects.some(r => r.height < 6) || (button && button.getBoundingClientRect().height < 12)) return `${name} is too small`;
      const field = text.contains(s) && text.getBoundingClientRect(), holder = field || (button ? button.getBoundingClientRect() : box);
      if (!inside(holder, box)) return `${name} isn't all in the box`;
      for (const r of rects) {
        if (field) {  // a long text scrolls
          const top = r.top - field.top + text.scrollTop;
          if (r.left < field.left - 1 || r.right > field.right + 1 || top < -1 || top + r.height > text.scrollHeight + 1) return `${name} isn't all in the box`;
          if (r.top < field.top || r.bottom > field.bottom) continue;
        } else if (!inside(r, holder)) return `${name} isn't all in the box`;
        for (let i = 0; i < 5; ++i) {
          if (document.elementFromPoint(Math.min(Math.max(r.left + r.width * (i + .5) / 5, 0), innerWidth - 1), r.top + r.height / 2) !== s) return `something covers ${name}`;
        }
      }
    }
    return "";
  };
  // As it is once it has opened.
  const opening = () => document.getAnimations().filter(a => a.playState !== "finished" && a.effect.getComputedTiming().endTime <= 1000);
  const settled = () => (opening().forEach(a => a.finish()), wrong());

  let link = null;
  const plain = why => (link && (link.remove(), link = null, send(`style ${why}`)), wrong());  // the default style from here on
  const show = () => {
    if (shown) return;
    document.documentElement.className = "shown";
    for (const a of document.getAnimations()) a.currentTime = 0, a.play();
    first?.focus();
    shown = performance.now();
    requestAnimationFrame(() => requestAnimationFrame(() => send("drawn")));
    const again = () => { if (opening().length) return; const why = wrong(); if (why && link) plain(why); };
    addEventListener("resize", again), setInterval(again, 1000);  // a style that changes by itself later
  };
  const start = () => {
    const why = settled();
    if (!why) return show();
    if (link && performance.now() < 1000) return setTimeout(start, 50);  // its fonts may still come
    const still = link ? (plain(why), settled()) : why;
    still ? send(`cannot ${still}`) : show();
  };
  if (!style) return start();
  link = document.createElement("link");
  link.rel = "stylesheet", link.href = `/launcher/${style}`;
  let began = false;
  const begin = why => began || (began = true, why && plain(why), start());
  link.onload = () => begin(""), link.onerror = () => begin("it can't be loaded");
  setTimeout(() => begin("it took over a second"), 1000);
  document.head.append(link);
}
