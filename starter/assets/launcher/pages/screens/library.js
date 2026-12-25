// The first screen: the games, and the picked one with the one thing to do next.
addScreen("library", {
  menu: () => "GAMES",
  more: () => {
    const all = listed();
    if (all.length) launcher.ask("store_set", {key: "picked", value: all[(all.indexOf(picked()) + 1) % all.length].key});
  },
  draw() {
    const g = picked(), {banner} = launcher.state;
    if (!g) return [text("There are no games in the list.")];
    const made = [g.system?.name, g.year].filter(Boolean).join(", ");   // both may be null
    return [
      ...banner.hidden ? [] : banner.items.filter(i => !i.hidden).map(i => h("div", {key: `news ${i.id}`, className: "news"},
        text([i.title, i.words].filter(Boolean).join(": ")),
        i.link && button("READ MORE", () => launcher.ask("open_link", {item: i.id, link: i.link})),
        button("HIDE", () => launcher.ask("banner_hide", {item: i.id, hidden: true})))),
      h("div", {key: "picked", className: "picked"},
        g.art.scene && h("img", {key: "scene", src: g.art.scene, alt: ""}),
        h("div", {className: "words"},
          text([g.series, made].filter(Boolean).join(" · "), "series"),
          h("h2", {textContent: g.name}),
          text(g.description),
          text(g.problem?.words, "bad"),
          h("div", {key: "row", className: "row"}, next(g), offer(g, "update", `UPDATE TO ${g.update?.version}`), has("game") && button("MORE", () => go("game", g.key))))),
      h("div", {key: "games", className: "games"}, listed().map(one => h("button", {key: one.key, ariaPressed: String(one === g),
          onclick: () => launcher.ask("store_set", {key: "picked", value: one.key})},
        one.art.cover && h("img", {key: "cover", src: one.art.cover, alt: ""}), h("span", {textContent: one.name}))))];
  },
});
