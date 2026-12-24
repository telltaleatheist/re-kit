// What every page has as `launcher` (docs/plan-launcher-pages.md, 2.1): served in front of the page's own scripts, called
// with the number and the text of the state as it was then (cef/pages.cc).
(at, text) => {
  "use strict";
  const query = window.launcherQuery, heard = new Map();
  let state = JSON.parse(text);

  const send = request => new Promise(done => query({
    request, onSuccess: answer => done(JSON.parse(answer)),
    onFailure: (code, words) => done({ok: false, error: {code: "failed", values: {}, words, next: []}}),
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

  let asking = false;
  const take = message => {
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
      const answer = await send(`action ${action} ${JSON.stringify(input)}`);
      if (!answer.ok && ["unknown_action", "bad_input"].includes(answer.error.code)) console.warn(`launcher.ask("${action}"): ${answer.error.words}`);
      return answer;
    },
  });
  query({request: `listen ${at}`, persistent: true, onSuccess: message => take(JSON.parse(message)), onFailure: () => {}});

  // Drawn: its fonts and pictures are in and two frames have gone by. The window shows itself then.
  addEventListener("load", async () => {
    await document.fonts.ready;
    await Promise.all([...document.images].map(i => i.decode().catch(() => {})));
    requestAnimationFrame(() => requestAnimationFrame(() => send("ready")));
  });
}
