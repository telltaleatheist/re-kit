// A stand-in launcher for an ordinary browser: made-up games, a pretend download, its questions. Never in a package.
if (!window.launcher) {
  const heard = {}, tell = (name, what) => (heard[name] || []).some(fn => fn(what) === true);
  const game = (key, name, series, status, action, more) => ({
    key, name, series, status, title: name.toUpperCase(), heading: name.toUpperCase(), listed: true, linked_too: false,
    description: `${name}, one sentence about it.`, system: {key: "windows", name: "Windows"},
    year: 1999, tags: [], featured: null, art: {cover: null, scene: null}, look: {}, running: "", installed: null,
    newest: {version: "1.2.0"}, update: null, last_played: null, next: {action, can: action !== "none", missing: [], input: {}},
    can: {[action]: true}, files: [], problem: null, settings: [], links: [], unseen_notes: false, ...more});
  const state = {
    launcher: {name: "Example launcher", title: "EXAMPLE", version: "1.0.0", system: "windows", online: true,
               checking: false, update: null, data_folders: [], front: true, full_screen: false,
               quiet: false},
    input: {using: "keys", hints: {press: "Enter", back: "Esc", more: "F1", extra: "F2", tab_left: "", tab_right: ""}},
    picking: false, asking: false, jobs: [], finder: null, controls: null, groups: [], settings: [], messages: [], store: {},
    banner: {hidden: false, items: []},
    games: [
      game("one", "First Game", "SERIES A", "ready", "play", {featured: "new", look: {color: "#4f8fc0"},
           installed: {version: "1.1.0"}, update: {version: "1.2.0", held: false}, last_played: "2026-12-20"}),
      game("two", "Second Game", "SERIES A", "available", "install"),
      game("three", "Third Game", "SERIES B", "needs_files", "files_open", {system: {key: "3ds", name: "Nintendo 3DS"},
           year: 2013, installed: {version: "1.2.0"},
           next: {action: "files_open", can: true, missing: ["its game files"], input: {}}}),
      game("four", "Fourth Game", "SERIES B", "coming", "none", {can: {}})]};
  const say = (kind, code, words, values = {}) =>
    (state.messages = [...state.messages, {id: Date.now(), kind, code, values, words}].slice(-5));

  // The base's question box: in a launcher a view of its own over the page, which only sees state.asking.
  document.head.insertAdjacentHTML("beforeend", `<style>@layer base {
    dialog { border: 0; padding: 0; background: none; } dialog::backdrop { background: #000a; }
    .ask { max-width: 32em; padding: 1.5em; font-family: var(--ask-font); color: var(--ask-text); background: var(--ask-back);
           border: var(--ask-border) solid var(--ask-accent); border-radius: var(--ask-corner); }
    .ask-title { margin: 0; font-size: 1.4em; } .ask-choices { display: flex; gap: .7em; }
    .ask-choice[data-danger] { background: var(--ask-danger); } }</style><link rel="stylesheet" href="questions.css">`);
  const question = q => new Promise(answer => {
    const box = document.createElement("dialog"), add = (to, tag, name, words) => {
      const e = to.appendChild(document.createElement(tag));
      e.className = name, e.textContent = words || "";
      return e;
    };
    const ask = add(box, "div", "ask"), end = choice => { box.close(), box.remove(), state.asking = false, tell("change", ["asking"]), answer(choice); };
    ask.dataset.question = q.id;
    add(ask, "h1", "ask-title", q.title);
    q.lines.forEach(line => add(ask, "p", "ask-line", line));
    const row = add(ask, "div", "ask-choices");
    for (const c of q.choices) {
      const b = add(row, "button", "ask-choice", c.words);
      b.dataset.choice = c.id, b.toggleAttribute("data-danger", Boolean(c.danger)), b.autofocus = c.id === q.start_on;
      b.onclick = () => end(c.id);
    }
    box.oncancel = e => { e.preventDefault(), end(q.back); };
    state.asking = true, tell("change", ["asking"]);
    document.body.append(box), box.showModal();
  });

  let jobs = 0;
  const working = () => state.jobs.find(j => j.status === "working");
  const work = (kind, g, title, done) => {
    const job = {id: `j${++jobs}`, kind, game: g.key, status: "working", title, words: "starting...", code: "starting",
                 values: {}, fraction: null, bytes_done: null, bytes_all: 60e6, bytes_a_second: null, seconds_left: null,
                 can_cancel: true, background: false, error: null};
    state.jobs = [...state.jobs, job];
    const timer = setInterval(() => {
      if (job.status === "canceled") say("info", "canceled", `${title} was canceled. Nothing changed.`);
      else if ((job.fraction = (job.fraction || 0) + 0.02) < 1) Object.assign(job, {code: "downloading", bytes_done: job.fraction * 60e6,
        bytes_a_second: 12e6, seconds_left: Math.ceil((1 - job.fraction) * 5), words: `${Math.round(job.fraction * 60)} of 60 MB`});
      else job.status = "done", done(), say("good", "game_ready", `${g.name} is ready.`, {name: g.name});
      if (job.status !== "working") clearInterval(timer);
      tell("change", ["jobs", "games", "messages"]);
    }, 100);
    return {ok: true, job: job.id};
  };
  const no = {ok: false, error: {code: "declined", values: {}, words: "", next: []}};
  const actions = {
    store_set: ({key, value}) => void (state.store = {...state.store, [key]: value}),
    play: ({game: g}) => { g.running = "running", say("info", "game_running", `${g.name} is running.`, {name: g.name});
      setTimeout(() => { g.running = "", say("good", "game_closed", `${g.name} closed.`, {name: g.name}), tell("change", ["games", "messages"]); }, 3000); },
    install: async ({game: g}) => await question({id: "where", title: `DOWNLOAD ${g.name.toUpperCase()}?`, start_on: "yes", back: "no",
        lines: ["Into C:/Games/Example."], choices: [{id: "yes", words: "DOWNLOAD"}, {id: "no", words: "BACK"}]}) === "yes"
      ? work("install", g, `Installing ${g.name}`, () => { g.installed = g.newest, g.status = "ready", g.next.action = "play", g.can = {play: true}; }) : no,
    update: ({game: g}) => work("update", g, `Updating ${g.name}`, () => { g.installed = g.newest, g.update = null; }),
    update_all: ({games}) => void games.forEach(key => actions.update({game: state.games.find(g => g.key === key)})),
    cancel: ({job}) => void (state.jobs.find(j => j.id === job).status = "canceled"),
    check_updates: () => void say("good", "up_to_date", "Everything is up to date."),
    quit: async () => {
      if (working() && await question({id: "quit", title: "QUIT NOW?", lines: [`${working().title} isn't finished. Quitting stops it and undoes it.`],
          start_on: "no", back: "no", choices: [{id: "no", words: "KEEP GOING"}, {id: "yes", words: "QUIT AND STOP", danger: true}]}) !== "yes") return no;
      state.jobs.forEach(j => { if (j.status === "working") j.status = "canceled"; });
      say("info", "quit", "Here the launcher would close.");
    }};
  window.launcher = {
    interface: 1, state,
    on: (name, fn) => void (heard[name] ||= []).push(fn),
    ask: async (name, input = {}) => {
      if (input.game) input = {...input, game: state.games.find(g => g.key === input.game)};
      const answer = await (actions[name] || (() => void say("info", "example", `Asked for ${name}.`)))(input) || {ok: true};
      tell("change", ["games", "jobs", "messages", "store"]);
      return answer;
    }};
  const KEYS = {Escape: "back", F1: "more", F2: "extra"};
  addEventListener("keydown", e => { if (KEYS[e.key] && !state.asking) e.preventDefault(), tell(KEYS[e.key]); });
}
