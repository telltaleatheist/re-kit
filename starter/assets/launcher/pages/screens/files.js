// Where the player shows a game their own copy of it. The launcher opens it (files_open) and looks at what is picked;
// leave this screen out when no game of yours needs the player's files.
addScreen("files", {
  over: () => Boolean(launcher.state.finder),
  leave: () => launcher.ask("files_close", {game: launcher.state.finder.game}),
  back: () => launcher.ask("files_close", {game: launcher.state.finder.game}),
  draw() {
    const f = launcher.state.finder, copies = f.found.filter(c => c.folder);
    return [
      h("h2", {textContent: game(f.game)?.heading || ""}),
      text(f.words),
      text(f.in_use),
      text(f.refused?.words, "bad"),
      f.searching && text("Looking on this computer..."),
      ...copies.map(c => button(c.folder, () => launcher.ask("files_use", {found: c.id}),
        {key: c.id, on: !c.in_use, why: [c.in_use && "In use", c.words, c.lacks.length && `without ${c.lacks.join(", ")}`].filter(Boolean).join(" · ")})),
      h("div", {key: "row", className: "row"},
        button("FIND IT FOR ME", () => launcher.ask("files_search"), {on: f.can_search, className: "main start"}),
        button("PICK A FILE", () => launcher.ask("files_pick", {kind: "file"}), {why: f.pick_words}),
        f.takes_folder && button("PICK A FOLDER", () => launcher.ask("files_pick", {kind: "folder"})),
        f.can_download && button("DOWNLOAD THEM", () => launcher.ask("files_download", {game: f.game})),
        f.can_add.length > 0 && button(`ADD THE ${f.can_add.join(" AND ").toUpperCase()}`, () => launcher.ask("files_add", {kind: "file"})),
        button("BACK", () => launcher.ask("files_close", {game: f.game})))].filter(Boolean);
  },
});
