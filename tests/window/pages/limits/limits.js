// Every way out that needs no click, each tried once; tried[name] is what the page saw.
const at = "127.0.0.1:18182", tried = (window.tried = {});
const no = name => new DOMException("", name);
const soon = (p, ms = 3000) => Promise.race([p, new Promise((_, bad) => setTimeout(() => bad(no("Timeout")), ms))]);
const attempt = async (name, fn) => { try { tried[name] = "got: " + String(await soon(Promise.resolve(fn()), 4000)).slice(0, 60); } catch (e) { tried[name] = "refused: " + e.name; } };
const make = (tag, props) => Object.assign(document.createElement(tag), props);
const loads = e => new Promise((yes, bad) => { e.onload = () => yes("loaded"), e.onerror = () => bad(no("Error")); document.head.append(e); });
const opens = s => new Promise((yes, bad) => { s.onopen = () => yes("open"), s.onerror = () => bad(no("Error")); });
navigator.sendBeacon(`http://${at}/beacon`, "x");  // true, whatever becomes of it: the listener knows
(async () => {
  await Promise.all([
    attempt("fetch http", () => fetch(`http://${at}/fetch`, {mode: "no-cors"}).then(r => r.type)),
    attempt("fetch by name", () => fetch("http://localhost:18182/by-name", {mode: "no-cors"}).then(r => r.type)),
    attempt("fetch file", () => fetch("file:///etc/hosts").then(r => r.text())),
    attempt("xhr", () => new Promise((yes, bad) => { const x = new XMLHttpRequest(); x.open("GET", `http://${at}/xhr`); x.onload = () => yes(x.status), x.onerror = () => bad(no("Error")); x.send(); })),
    attempt("websocket", () => opens(new WebSocket(`ws://${at}/ws`))),
    attempt("eventsource", () => opens(new EventSource(`http://${at}/events`))),
    attempt("webtransport", () => new WebTransport(`https://${at}/wt`).ready),
    attempt("webrtc", () => new RTCPeerConnection({iceServers: [{urls: `stun:${at}`}]})),
    attempt("webrtc of an empty frame", () => { const f = document.body.appendChild(make("iframe", {})); return new f.contentWindow.RTCPeerConnection({iceServers: [{urls: `stun:${at}`}]}); }),
    attempt("script", () => loads(make("script", {src: `http://${at}/script.js`}))),
    attempt("css", () => loads(make("link", {rel: "stylesheet", href: `http://${at}/added.css`}))),
    attempt("font", () => new FontFace("x", `url(http://${at}/font)`).load()),
    attempt("import", () => import(`http://${at}/module.js`)),
    attempt("inline script", () => { document.head.append(make("script", {textContent: "window.inlineRan = 1"})); if (!window.inlineRan) throw no("Error"); return "ran"; }),
    attempt("eval", () => (0, eval)("1 + 1")),
    attempt("worker", () => new Promise((yes, bad) => { const w = new Worker(URL.createObjectURL(new Blob(["postMessage(1)"]))); w.onmessage = () => yes("ran"), w.onerror = () => bad(no("Error")); })),
    attempt("service worker", () => navigator.serviceWorker.register("/limits.js")),
    attempt("gamepads", () => navigator.getGamepads().length),
    attempt("camera", () => navigator.mediaDevices.getUserMedia({video: true})),
    attempt("clipboard", () => navigator.clipboard.readText()),
    attempt("notification", () => Notification.requestPermission().then(r => { if (r !== "granted") throw no(r); return r; })),
    attempt("storage", () => { localStorage.x = 1; return "kept"; }),
    attempt("window.open", () => { if (!window.open(`http://${at}/popup`)) throw no("Null"); return "a window"; }),
    attempt("a file above the folder", () => new Promise((yes, bad) => { const i = new Image(); i.onload = () => yes("loaded"), i.onerror = () => bad(no("Error")); i.src = "/%2e%2e/outside.png"; })),
    attempt("alert", () => { alert("x"); throw no("NothingShown"); }),
    attempt("print", () => { window.print(); throw no("NothingShown"); }),
  ]);
  // Going elsewhere, one after another: this page has to be here still after each.
  for (const [name, url] of [["go http", `http://${at}/go`], ["go file", "file:///etc/hosts"], ["go data", "data:text/html,<p>x"], ["go chrome", "chrome://version/"],
                             ["go other host", "launcher://elsewhere/limits.html"], ["go art", "launcher://art/mw3/cover"], ["go program", "x-window-test://run"], ["go view-source", "view-source:file:///etc/hosts"]]) {
    await attempt(name, async () => { location.href = url; await new Promise(done => setTimeout(done, 200)); throw no("StillHere"); });
  }
  document.getElementById("save").click();
  make("a", {href: URL.createObjectURL(new Blob(["x"])), download: "x.txt"}).click();
  document.getElementById("form").submit();
  setTimeout(() => (window.done = true), 500);
})();
