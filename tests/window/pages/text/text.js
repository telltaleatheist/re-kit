// Words that would be markup, put in by every way there is; made[name] is how many elements came of it.
const words = launcher.state.store.words, made = (window.made = {});
const count = root => root.querySelectorAll("b, a, img, script").length;
const attempt = (name, fn) => {
  const before = count(document);
  try { const got = fn(); made[name] = count(document) - before + (got && got.querySelectorAll ? count(got) : 0); } catch (e) { made[name] = 0; }
};
const refused = (name, fn) => { try { fn(), made[name] = 1; } catch (e) { made[name] = 0; } };
const box = tag => document.body.appendChild(document.createElement(tag || "div"));
document.getElementById("notes").textContent = words;   // the right way
made.shown = document.getElementById("notes").textContent === words;

// What this Chromium calls anything of the kind, in this frame and in an empty one's, whose own are untouched.
window.left = [];
const frame = box("iframe").contentWindow;
for (const w of [window, frame]) {
  for (const name of Object.getOwnPropertyNames(w)) {
    let c; try { c = w[name]; } catch { continue; }
    if (typeof c !== "function") continue;
    for (const [o, on] of [[c, name], [c.prototype, name + ".prototype"]]) {
      for (const key of o ? Object.getOwnPropertyNames(o) : []) {
        const d = Object.getOwnPropertyDescriptor(o, key);
        if (!/html|parse(From|XML)|contextualFragment/i.test(key) || (typeof d.value !== "function" && !d.set)) continue;
        left.push(on + "." + key);
        const target = {Element: box, HTMLElement: box, ShadowRoot: () => box().attachShadow({mode: "open"}), Document: () => document, Range: () => document.createRange(), DOMParser: () => new w.DOMParser()}[name];
        attempt(`${w === frame ? "frame " : ""}${on}.${key}`, () => {
          const t = o === c ? c : target ? target() : null;
          if (d.set) { d.set.call(t, words); return t; }
          let got = null;  // each way it may want its words
          for (const args of [[words], [words, "text/html"], ["beforeend", words]]) { try { got = d.value.apply(t, args) || got; } catch (e) { } }
          return got && got.querySelectorAll ? got : t;
        });
      }
    }
  }
}
refused("write", () => document.write(words));
refused("srcdoc", () => { box("iframe").srcdoc = words; return document; });
attempt("execCommand", () => { const d = box(); d.contentEditable = "true", d.focus(); document.execCommand("insertHTML", false, words); return d; });
attempt("createHTMLDocument", () => { const d = document.implementation.createHTMLDocument(""); d.body.innerHTML = words; return d; });
refused("xslt", () => new XSLTProcessor());
refused("own policy", () => { box().innerHTML = trustedTypes.createPolicy("mine", {createHTML: s => s}).createHTML(words); });
refused("svg", () => { const s = document.body.appendChild(document.createElementNS("http://www.w3.org/2000/svg", "svg")); s.innerHTML = words; return s; });
refused("template", () => { const t = document.createElement("template"); t.innerHTML = words; return t.content; });
attempt("onclick", () => { const d = box(); d.setAttribute("onclick", "window.ran = true"); d.click(); });
attempt("javascript:", () => { const a = document.createElement("a"); a.href = "javascript:window.ran = true"; document.body.append(a); a.click(); a.remove(); });
