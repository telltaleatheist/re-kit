// The whole page: draw what launcher.state says, and ask for things by name. Words from the state go in as text.
const $ = id => document.getElementById(id);
const LABEL = {play: "PLAY", install: "DOWNLOAD", files_open: "SET UP", files_download: "SET UP", cancel: "CANCEL"};

const picked = () => {
  const {games, store} = launcher.state;
  const listed = games.filter(g => g.listed);   // the others are only there because one of these needs them
  return listed.find(g => g.key === store.picked) || listed.find(g => g.featured) || listed[0];
};
const working = game => launcher.state.jobs.find(j => j.game === game.key && ["waiting", "working"].includes(j.status));

function draw() {
  const s = launcher.state, game = picked(), job = game && working(game), last = s.messages.at(-1);
  $("title").textContent = s.launcher.title;
  $("message").textContent = last ? last.words : "";
  $("message").className = last ? last.kind : "";
  const waiting = s.games.filter(g => g.update).length + (s.launcher.update ? 1 : 0);
  $("updates").textContent = s.launcher.checking ? "CHECKING..." : waiting ? `UPDATE ALL (${waiting})` : "CHECK FOR UPDATES";
  $("updates").disabled = s.launcher.checking;
  const {press, back, more} = s.input.hints;   // the names printed on what the player holds
  $("hints").textContent = s.input.using === "mouse" ? "" : `${press} choose   ${back} back   ${more} next game`;

  const news = s.banner.hidden ? [] : s.banner.items.filter(i => !i.hidden);
  $("news").hidden = !news.length;
  if ($("news").dataset.shows !== JSON.stringify(news)) $("news").replaceChildren(...news.map(i => {
    const b = document.createElement("button");
    b.textContent = [i.title, i.words].filter(Boolean).join(" ");
    b.disabled = !i.link;
    b.onclick = () => launcher.ask("open_link", {item: i.id, link: i.link});   // only ever by the player's own press
    return b;
  }));
  $("news").dataset.shows = JSON.stringify(news);   // not made again while they stay, so the focus stays too

  $("banner").hidden = !game;
  if (game) {
    const made = [game.system && game.system.name, game.year].filter(Boolean).join(", ");   // both may be null
    $("series").textContent = [game.series, made].filter(Boolean).join(" · ");
    $("banner").style.borderColor = CSS.supports("color", game.look.color) ? game.look.color : "";   // the catalog's, only as a color
    $("name").textContent = game.name;
    $("description").textContent = game.problem ? game.problem.words : game.description;
    $("work").hidden = !job;
    if (job) {
      $("words").textContent = `${job.title}: ${job.words}`;
      if (job.fraction === null) $("bar").removeAttribute("value"); else $("bar").value = job.fraction;
    }
    const why = game.next.can;   // true, false or the reason it can't be pressed
    $("next").textContent = job ? "CANCEL" : game.running ? "RUNNING" : LABEL[game.next.action] || "COMING LATER";
    $("next").disabled = job ? !job.can_cancel : Boolean(game.running) || why !== true;
    $("next").title = typeof why === "string" ? why : game.next.missing.join(", ");
    $("update").hidden = !game.update || Boolean(job);
    $("update").textContent = game.update ? `UPDATE TO ${game.update.version}` : "";
  }
  covers(s.games.filter(g => g.listed), game);
}

// The covers are kept, not made again, so the focus stays where it is.
function covers(games, game) {
  const old = new Map([...$("covers").children].map(b => [b.dataset.key, b]));
  games.forEach((g, i) => {
    const b = old.get(g.key) || document.createElement("button");
    old.delete(g.key);
    b.dataset.key = g.key;
    b.textContent = g.name;
    b.style.backgroundImage = g.art.cover ? `url("${g.art.cover}")` : "";
    b.setAttribute("aria-pressed", g === game);
    b.onclick = () => launcher.ask("store_set", {key: "picked", value: g.key});
    if ($("covers").children[i] !== b) $("covers").insertBefore(b, $("covers").children[i] || null);
  });
  old.forEach(b => b.remove());
}

$("next").onclick = () => {
  const game = picked(), job = working(game);
  if (job) launcher.ask("cancel", {job: job.id});
  else launcher.ask(game.next.action, {game: game.key, ...game.next.input});   // a "no" or an error comes back as a message
};
$("update").onclick = () => launcher.ask("update", {game: picked().key});
$("updates").onclick = () => {
  const s = launcher.state, games = s.games.filter(g => g.update).map(g => g.key);
  if (games.length || s.launcher.update) launcher.ask("update_all", {games, launcher: Boolean(s.launcher.update)});
  else launcher.ask("check_updates");
};
$("quit").onclick = () => launcher.ask("quit");
launcher.on("back", () => launcher.ask("quit"));   // nothing is open on this screen to close first
launcher.on("more", () => {
  const games = launcher.state.games.filter(g => g.listed), at = games.indexOf(picked());
  launcher.ask("store_set", {key: "picked", value: games[(at + 1) % games.length].key});
});
launcher.on("change", draw);
draw();
$("next").focus();
