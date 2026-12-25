// The base's own box over the page: a question, or the place to let a dragged file go. Served with the question and the
// launcher's stylesheet ("" for none) by cef/pages.cc; the words and the buttons are put in here, whatever the style.
// `check`: it is being tried before the pages are published (window/check.h).
(q, style, check) => {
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

  // The page behind it, where it can't show through (cef/over.cc); "" for none.
  const behind = document.createElement("img");
  behind.className = "ask-behind", behind.alt = "";
  const pictured = new Promise(done => window.launcherQuery({request: "behind", persistent: true, onFailure: done, onSuccess: async data => {
    if (data) behind.src = data, await behind.decode().then(() => document.documentElement.append(behind), () => {});
    done();
  }}));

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

  // A color as [red, green, blue, alpha], whatever way it is written. Painted over another.
  const paint = document.createElement("canvas").getContext("2d", {willReadFrequently: true}), known = new Map();
  const rgba = color => {
    if (!known.has(color)) paint.clearRect(0, 0, 1, 1), paint.fillStyle = color, paint.fillRect(0, 0, 1, 1), known.set(color, [...paint.getImageData(0, 0, 1, 1).data].map((v, i) => i === 3 ? v / 255 : v));
    return known.get(color);
  };
  const over = (top, under, a = top[3]) => [0, 1, 2].map(i => top[i] * a + under[i] * (1 - a));
  const light = c => c.slice(0, 3).map(v => (v /= 255) <= .04045 ? v / 12.92 : ((v + .055) / 1.055) ** 2.4).reduce((sum, v, i) => sum + v * [.2126, .7152, .0722][i], 0);
  const contrast = (a, b) => { const [x, y] = [light(a), light(b)].sort((p, q) => q - p); return (x + .05) / (y + .05); };
  // A word's contrast against what is behind it, at its worst: the page under the box may be black or white. Of a gradient's
  // colors the best one counts. A picture behind it can't be judged here (--check-pages does).
  const stands_out = (s, seen) => {
    const chain = [];
    for (let e = s; e; e = e.parentElement) chain.unshift(getComputedStyle(e));
    return Math.min(...[[0, 0, 0], [255, 255, 255]].map(page => {
      let behind = [page];
      for (const c of chain) {
        const color = rgba(c.backgroundColor), image = c.backgroundImage;
        behind = color[3] >= .99 ? [color] : behind && behind.map(b => over(color, b));
        if (image.includes("url(")) behind = null;
        else if (image !== "none" && behind) {
          const under = behind.slice(0, 4), all = /^auto(, auto)*$/.test(c.backgroundSize) && /^repeat(, repeat)*$/.test(c.backgroundRepeat);
          const colors = (image.match(/(?:rgba?|color|oklch|oklab|lab|lch|hsla?|hwb)\([^()]*\)/g) || []).slice(0, 12).flatMap(g => under.map(b => over(rgba(g), b)));
          behind = all && colors.length ? colors : colors.concat(under);  // one that isn't everywhere leaves what is under it
        }
      }
      return behind ? Math.max(...behind.map(b => contrast(over(rgba(chain.at(-1).webkitTextFillColor), b, seen), b))) : 21;
    }));
  };
  // Whether a word stands as it is written: not turned, mirrored or leaning over.
  const upright = s => {
    let m = new DOMMatrix();
    for (let e = s; e; e = e.parentElement) {
      const c = getComputedStyle(e), of = v => v === "none" ? "" : v;
      const turn = of(c.rotate) && (/^-?[\d.]+deg$/.test(c.rotate) ? `rotate(${c.rotate})` : "rotateX(90deg)");  // round another axis: never
      m = new DOMMatrix(`${turn} ${of(c.scale) && `scale(${c.scale.split(" ").slice(0, 2).join(",")})`} ${of(c.transform)}`.trim()).multiply(m);
    }
    return m.is2D && m.a > .1 && m.d > .1 && Math.abs(m.b) < .2 * m.a && Math.abs(m.c) < .4 * m.d;
  };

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
      if (stands_out(s, seen) < 3) return `${name} has the color of what is behind it`;
      if (!upright(s)) return `${name} is turned`;
      const c = getComputedStyle(s), em = parseFloat(c.fontSize);
      if (parseFloat(c.letterSpacing) < -.15 * em || parseFloat(c.wordSpacing) < -.3 * em || parseFloat(c.webkitTextStrokeWidth) > .1 * em) return `${name} can't be read: its letters run together`;
      if (rects.some((r, i) => i && r.top > rects[i - 1].top + 1 && r.top - rects[i - 1].top < .6 * r.height)) return `${name} can't be read: its lines run together`;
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
  // Its words, a line each, drawn and then left out: where the two pictures are the same, a word can't be seen. A long text
  // is gone through. The launcher compares them (cef/over.cc), more slowly when some seem to be missing.
  const prove = async () => {
    const asks = request => new Promise((done, fail) => window.launcherQuery({request, onSuccess: done, onFailure: fail}));
    const frames = () => new Promise(done => requestAnimationFrame(() => requestAnimationFrame(done)));
    await document.fonts.ready;
    opening().forEach(a => a.finish()), document.getAnimations().forEach(a => a.pause());
    const rects = s => { const r = document.createRange(); r.selectNodeContents(s); return r.getClientRects(); };  // the letters', not their box
    const words = [...ask.querySelectorAll(".ask-words")].filter(s => s.textContent.trim());
    for (let last = -1; text.scrollTop > last;) {
      last = text.scrollTop;
      const field = text.getBoundingClientRect();
      const lines = words.flatMap(s => [...rects(s)].filter(r => !text.contains(s) || (r.top >= field.top - 1 && r.bottom <= field.bottom + 1)).map(r => ({s, r})));
      let left = lines;
      for (const ms of [60, 250, 600]) {
        await frames(), await asks(`words ${ms}`);
        document.documentElement.classList.add("wordless");
        await frames();
        const same = JSON.parse(await asks(`wordless ${ms} ${JSON.stringify(left.map(l => [l.r.left, l.r.top, l.r.right, l.r.bottom].map(v => Math.round(v * devicePixelRatio))))}`));
        document.documentElement.classList.remove("wordless");
        left = same.map(i => left[i]);
        if (!left.length) break;
      }
      if (left.length) return `"${left[0].s.textContent.slice(0, 40)}" can't be seen in what is drawn`;
      text.scrollBy({top: field.height * .7, behavior: "instant"});
    }
    return "";
  };
  const show = () => {
    if (shown) return;
    document.documentElement.className = "shown";
    for (const a of document.getAnimations()) a.currentTime = 0, a.play();
    first?.focus();
    shown = performance.now();
    requestAnimationFrame(() => requestAnimationFrame(() => (send("drawn"), check && prove().then(why => send(`proved ${why}`), e => send(`proved ${e}`)))));
    const again = () => { if (opening().length || document.documentElement.classList.contains("wordless")) return; const why = wrong(); if (why && link) plain(why); };
    addEventListener("resize", again), setInterval(again, 1000);  // a style that changes by itself later
  };
  const start = async () => {
    for (await pictured; innerHeight < 50;) await new Promise(done => setTimeout(done, 10));  // it has the window's size once the picture is there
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
