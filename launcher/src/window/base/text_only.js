// Words from the launcher's state can't become markup: every way of making elements from a text is taken out of every
// frame before its scripts run, by what the ways are called, so one a later Chromium adds goes too. What can't be taken
// out (innerHTML and the like) is refused by the rules each page is sent (cef/pages.cc, trusted types).
(() => {
  const others = ["write", "writeln", "parseFromString", "createContextualFragment", "execCommand"];
  for (const name of Object.getOwnPropertyNames(globalThis)) {
    const c = /^[A-Z]/.test(name) && globalThis[name];
    if (typeof c !== "function") continue;
    for (const o of [c, c.prototype]) {
      for (const key of o ? Object.getOwnPropertyNames(o) : []) {
        if ((/html/i.test(key) || others.includes(key)) && typeof Object.getOwnPropertyDescriptor(o, key).value === "function") delete o[key];
      }
    }
  }
  delete globalThis.XSLTProcessor;
  delete globalThis.RTCPeerConnection, delete globalThis.webkitRTCPeerConnection;  // it sends without asking any rule
})();
