// A stand-in launcher for an ordinary browser: made-up games, a pretend download. Never in a package.
if (!window.launcher) {
  const heard = {}, tell = (name, what) => (heard[name] || []).forEach(fn => fn(what));
  const game = (key, name, series, status, action, more) => ({
    key, name, series, status, description: `${name}, one sentence about it.`, system: "Windows", year: 1999, group: series,
    tags: [], featured: null, art: {cover: null, scene: null}, running: "", installed: null, newest: {version: "1.2.0"},
    update: null, next: {action, words: "", missing: [], input: {}}, can: {[action]: true}, files: [], problem: null,
    settings: [], links: [], unseen_notes: false, ...more});
  const state = {
    launcher: {name: "Example launcher", title: "EXAMPLE", version: "1.0.0", system: "windows", online: true, checking: false,
               update: null, data_folder: "", data_movable: false, front: true, quiet: false},
    input: {using: "keys", hints: {press: "Enter", back: "Esc", tab_left: "", tab_right: ""}},
    picking: false, asking: false, jobs: [], finder: null, controls: null, settings: [], banner: {hidden: false, items: []},
    messages: [], store: {},
    games: [
      game("one", "First Game", "SERIES A", "ready", "play", {featured: "new", installed: {version: "1.1.0"}, update: {version: "1.2.0", held: false}}),
      game("two", "Second Game", "SERIES A", "available", "install"),
      game("three", "Third Game", "SERIES B", "needs_files", "files_open",
           {installed: {version: "1.2.0"}, next: {action: "files_open", words: "It needs your own copy of the game.", missing: ["its game files"], input: {}}}),
      game("four", "Fourth Game", "SERIES B", "coming", "none", {can: {}})]};
  const say = (kind, words) => (state.messages = [...state.messages, {id: Date.now(), kind, words}].slice(-5));
  let jobs = 0;
  const work = (kind, g, title, done) => {
    const job = {id: `j${++jobs}`, kind, game: g.key, status: "working", title, words: "starting...", fraction: null, can_cancel: true};
    state.jobs = [...state.jobs, job];
    const timer = setInterval(() => {
      if (job.status === "canceled") say("info", `${title} was canceled. Nothing changed.`);
      else if ((job.fraction = (job.fraction || 0) + 0.02) < 1) job.words = `${Math.round(job.fraction * 60)} of 60 MB`;
      else job.status = "done", done(), say("good", `${g.name} is ready.`);
      if (job.status !== "working") clearInterval(timer);
      tell("change", ["jobs", "games", "messages"]);
    }, 100);
    return {ok: true, job: job.id};
  };
  const actions = {
    store_set: ({key, value}) => void (state.store = {...state.store, [key]: value}),
    play: ({game: g}) => { g.running = "running", say("info", `${g.name} is running.`);
      setTimeout(() => { g.running = "", say("good", `${g.name} closed.`), tell("change", ["games", "messages"]); }, 3000); },
    // The real question is drawn by the launcher over the page, which never sees it.
    install: ({game: g}) => confirm(`Download ${g.name}?`)
      ? work("install", g, `Installing ${g.name}`, () => { g.installed = g.newest, g.status = "ready", g.next.action = "play", g.can = {play: true}; })
      : {ok: false, error: {code: "declined", words: "", next: []}},
    update: ({game: g}) => work("update", g, `Updating ${g.name}`, () => { g.installed = g.newest, g.update = null; }),
    update_all: ({games}) => void games.forEach(key => actions.update({game: state.games.find(g => g.key === key)})),
    cancel: ({job}) => void (state.jobs.find(j => j.id === job).status = "canceled"),
    check_updates: () => void say("good", "Everything is up to date."),
  };
  window.launcher = {
    interface: 1, state,
    on: (name, fn) => void (heard[name] ||= []).push(fn),
    ask: async (name, input = {}) => {
      if (input.game) input = {...input, game: state.games.find(g => g.key === input.game)};
      const answer = (actions[name] || (() => void say("info", `Asked for ${name}.`)))(input) || {ok: true};
      tell("change", ["games", "jobs", "messages", "store"]);
      return answer;
    }};
  addEventListener("keydown", e => e.key === "Escape" && tell("back"));
}
