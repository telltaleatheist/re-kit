// The launcher's own settings, and where it keeps its data.
addScreen("settings", {
  menu: () => "SETTINGS",
  draw() {
    const {settings, launcher: own} = launcher.state;
    return [
      h("h2", {textContent: "SETTINGS"}),
      ...settings.filter(s => s.kind === "switch").map(s => h("div", {key: s.key, className: "setting"},   // other kinds may come
        h("div", {}, h("h3", {textContent: s.name}), text(s.words)),
        button(s.value ? "ON" : "OFF", () => launcher.ask("setting_set", {key: s.key, value: !s.value}), {key: "switch", chosen: s.value}))),
      ...own.data_folders.map(d => {
        const of = d.game ? {game: d.game} : {};
        return h("div", {key: `data ${d.game}`, className: "setting"},
          h("div", {}, h("h3", {textContent: d.game ? `${game(d.game)?.name || d.game}: data folder` : "Data folder"}), text(d.folder)),
          !d.game && button("OPEN", () => launcher.ask("open_folder", {game: "data"})),
          d.movable && button("MOVE IT", () => launcher.ask("data_move", {to: "pick", ...of})),
          d.movable && d.elsewhere && button("TO ITS USUAL PLACE", () => launcher.ask("data_move", {to: "usual", ...of})));
      }),
      text(`${own.name} ${own.version}`, "series")];
  },
});
