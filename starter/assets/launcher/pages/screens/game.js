// One game's own screen: everything that can be done with it, its files and what is new in it.
let notes = null;   // {key, notes, words}: what the launcher answered for the game that is up

addScreen("game", {
  async enter() {
    const key = at.game;
    notes = null;
    const answer = await launcher.ask("notes_get", {game: key});
    if (answer.ok && at.game === key) notes = answer, draw();
  },
  draw() {
    const g = game(at.game);
    if (!g) return [text("This game is no longer here."), button("BACK", () => go("library"))];
    const kinds = {heading: "h3", item: "li", text: "p"};
    return [
      h("h2", {textContent: g.name}),
      text(g.installed ? `Version ${g.installed.version}, in ${g.installed.folder}` : "Not installed."),
      text(g.problem?.words, "bad"),
      h("div", {key: "row", className: "row"},
        next(g),
        offer(g, "update", `UPDATE TO ${g.update?.version}`),
        has("files") && g.next.action !== "files_open" && offer(g, "files_open", "ITS FILES"),
        offer(g, "configure", "ITS SETTINGS"),
        offer(g, "open_folder", "OPEN ITS FOLDER"),
        offer(g, "install_file", "INSTALL FROM A FILE"),
        offer(g, "locate", "USE A COPY I HAVE"),
        offer(g, "unlink", "LET GO OF MY COPY"),
        offer(g, "uninstall", "UNINSTALL", {className: "danger"}),
        button("BACK", () => go("library"))),
      ...g.files.map(f => text(`${f.name}: ${f.words}`)),
      h("h3", {key: "new", textContent: "WHAT'S NEW"}),
      ...!notes ? [text("Looking...")] : !notes.notes.length ? [text(notes.words)] : notes.notes.map(v => h("article", {key: v.version},
        h("h3", {textContent: v.installed ? `${v.version} (this one)` : v.version}),
        v.lines.filter(l => kinds[l.kind]).map(l => h(kinds[l.kind], {textContent: l.text}))))];
  },
});
