// A stand-in launcher for an ordinary browser: it answers what the page asks for, with a pretend download and the
// questions. In a launcher `launcher` is there already, and this does nothing.
if (!window.launcher) {
  const state = madeUp, heard = {};
  const tell = (event, what) => (heard[event] || []).map(fn => fn(what)).includes(true);
  const changed = () => tell("change", Object.keys(state));
  const fail = (code, words = "") => ({ok: false, error: {code, values: {}, words, next: []}});
  let number = 0;
  const say = (kind, code, words) => { state.messages = [...state.messages, {id: ++number, kind, code, words}].slice(-5); };

  for (const file of ["made-up/questions.css", "questions.css"])
    document.head.append(Object.assign(document.createElement("link"), {rel: "stylesheet", href: file}));
  const question = ({id, title, lines, choices, start_on, back}) => new Promise(answer => {
    const box = document.createElement("dialog"), add = (to, tag, className, textContent = "") => {
      const e = Object.assign(document.createElement(tag), {className, textContent});
      return to.append(e), e;
    };
    box.className = "made-up";
    const ask = add(box, "div", "ask"), end = choice => { box.remove(), state.asking = false, changed(), answer(choice); };
    ask.dataset.question = id;
    add(ask, "h1", "ask-title", title);
    for (const line of lines) add(ask, "p", "ask-line", line);
    const row = add(ask, "div", "ask-choices");
    for (const c of choices) {
      const b = add(row, "button", "ask-choice", c.words);
      b.dataset.choice = c.id, b.toggleAttribute("data-danger", Boolean(c.danger)), b.autofocus = c.id === start_on;
      b.onclick = () => end(c.id);
    }
    box.oncancel = e => { e.preventDefault(), end(back); };
    state.asking = true, changed();
    document.body.append(box), box.showModal();
  });
  const sure = (id, title, line, yes, danger = false) => question({id, title, lines: [line], start_on: danger ? "no" : "yes", back: "no",
    choices: [{id: "yes", words: yes, danger}, {id: "no", words: "BACK"}]}).then(choice => choice === "yes");

  // One press of the player's: its job, its line and its bar, two seconds long.
  const press = (kind, games, title, done) => {
    const id = `g${++number}`, group = {id, words: `${title}: starting...`, part: "", fraction: null, bytes_done: null, bytes_all: 60e6, bytes_a_second: null, seconds_left: null, can_cancel: true};
    const jobs = games.map(g => ({id: `j${++number}`, kind, game: g.key, group: id, status: "working", title: `${title} ${g.name}`, from: g.installed?.version || null, to: g.newest?.version || null,
                                  words: "", part: "", fraction: null, code: "", background: false, can_cancel: true, error: null}));
    state.groups = [...state.groups, group], state.jobs = [...state.jobs, ...jobs];
    const timer = setInterval(() => {
      const stopped = jobs.some(j => j.status === "canceled"), at = Math.min(1, (group.fraction || 0) + .05);
      group.fraction = at, group.bytes_done = 60e6 * at, group.bytes_a_second = 30e6, group.seconds_left = Math.round(2 - 2 * at);
      group.words = `${title}: ${Math.round(60 * at)} of 60 MB`;
      for (const j of jobs) j.fraction = at, j.words = `${Math.round(60 * at)} of 60 MB`;
      if (stopped || at === 1) {
        clearInterval(timer);
        state.groups = state.groups.filter(g => g !== group), state.jobs = state.jobs.filter(j => !jobs.includes(j));
        if (stopped) say("good", "canceled", "Canceled. Nothing was changed.");
        else games.forEach(done), say("good", "", `${games.map(g => g.name).join(" and ")}: done.`);
      }
      changed();
    }, 100);
    return {ok: true, job: jobs[0].id};
  };
  const ready = g => { g.status = "ready", g.next = {action: "play", input: {}, can: true, missing: []},
    g.can = {...g.can, install: false, update: false, play: true, uninstall: true, open_folder: true}; };
  const installed = g => { g.installed = {version: g.newest.version, from: "launcher", folder: `C:/Games/Example Games/${g.name}`}, g.update = null, ready(g); };
  const close = () => { state.finder = null; };

  const actions = {
    play: ({game: g}) => {
      g.running = "running", say("info", "", `${g.name} is running.`);
      setTimeout(() => { g.running = "", say("good", "", `${g.name} closed.`), changed(); }, 3000);
    },
    install: async ({game: g}) => await sure("where", `INSTALL ${g.title}?`, "It goes into C:/Games/Example Games.", "INSTALL") ? press("install", [g], "Installing", installed) : fail("declined"),
    update: ({game: g}) => press("update", [g], "Updating", installed),
    update_all: ({games}) => games.length ? press("update", games.map(key => state.games.find(g => g.key === key)), "Updating", installed) : undefined,
    uninstall: async ({game: g}) => {
      if (!await sure("uninstall", `UNINSTALL ${g.title}?`, `Removes ${g.installed.folder}. Your saves stay.`, "UNINSTALL", true)) return fail("declined");
      g.installed = g.update = null, g.status = "available", g.next = {action: "install", input: {}, can: true, missing: []};
      g.can = {...g.can, install: true, play: false, update: false, uninstall: false, open_folder: false, files_open: false}, say("good", "", `${g.name} is uninstalled.`);
    },
    cancel: ({job, group}) => { for (const j of state.jobs) if (j.id === job || j.group === group) j.status = "canceled"; },
    job_close: ({job}) => { state.jobs = state.jobs.filter(j => j.id !== job); },
    files_open: ({game: g}) => {
      state.finder = {game: g.key, words: `${g.name} needs your own copy of the game. Show us your disc, or a folder where it's installed.`, pick_words: "a disc image, or a .zip",
        copies_words: "", file_words: "", folder_words: "", in_use: null, keeps_data: false, searching: false, searched: false, found: [], refused: null, can_add: [],
        can_download: false, takes_folder: true, can_search: true};
    },
    files_close: close,
    files_search: () => { state.finder.searched = true, state.finder.refused = {code: "", values: {}, words: "Not found on this computer. Pick it.", next: []}; },
    files_pick: async () => {
      const g = state.games.find(g => g.key === state.finder.game);
      if (!await sure("use_files", "USE THESE GAME FILES?", "They are copied into the game's own folder.", "USE THEM")) return fail("declined");
      close();
      return press("files_install", [g], "Copying", g => { ready(g), Object.assign(g.files[0] || {}, {status: "linked", words: "Here."}); });
    },
    notes_get: ({game: g}) => ({ok: true, credit: "", words: "", notes: [{version: g.newest?.version || "0.1", installed: !g.update && Boolean(g.installed),
      lines: [{kind: "heading", text: "What is new"}, {kind: "item", text: "The hills are higher."}, {kind: "text", text: "Thanks to all who wrote."}]}]}),
    setting_set: ({key, value}) => { state.settings.find(s => s.key === key).value = value; },
    banner_hide: ({item, hidden}) => { for (const i of state.banner.items) if (i.id === item) i.hidden = hidden; },
    message_close: ({id}) => { state.messages = state.messages.filter(m => m.id !== id); },
    store_set: ({key, value}) => { state.store = {...state.store, [key]: value}; },
    check_updates: () => say("good", "", "Everything was asked for."),
    quit: async () => {
      if (state.jobs.length && !await sure("quit", "QUIT NOW?", "What is under way stops, and nothing of it stays.", "QUIT AND STOP", true)) return fail("declined");
      say("info", "", "Here the launcher would close.");
    }};
  window.launcher = {
    interface: 1, state,
    on: (event, fn) => { (heard[event] ||= []).push(fn); },
    ask: async (name, input = {}) => {
      const g = state.games.find(g => g.key === input.game);
      const answer = await (actions[name] || (() => say("info", "", `The page asked for ${name}.`)))(g ? {...input, game: g} : input) || {ok: true};
      changed();
      return answer;
    }};
  const KEYS = {Escape: ["back"], F1: ["more"], F2: ["extra"], PageUp: ["tab", -1], PageDown: ["tab", 1]};
  addEventListener("keydown", e => {
    const [event, what] = KEYS[e.key] || [];
    if (!event || state.asking || (event === "tab" && !e.ctrlKey)) return;
    e.preventDefault(), tell(event, what);
  });
}
