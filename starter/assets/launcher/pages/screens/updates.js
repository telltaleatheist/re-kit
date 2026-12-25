// What is newer than what is here, and how each update goes. With updates by themselves on, most of this is only to look at.
const updatable = () => listed().filter(g => g.update);

addScreen("updates", {
  menu() {
    const n = updatable().length + (launcher.state.launcher.update ? 1 : 0);
    return n ? `UPDATES (${n})` : "UPDATES";
  },
  draw() {
    const {launcher: own, jobs} = launcher.state;
    const ready = updatable().filter(g => g.can.update === true).map(g => g.key), self = own.update?.status === "available";
    const rows = jobs.filter(j => ["update", "launcher_update"].includes(j.kind));
    return [
      h("h2", {textContent: "UPDATES"}),
      own.update && text(`${own.name}: ${own.version} here, ${own.update.version} is out${own.update.status === "restart" ? ". It comes with the next start" : ""}.`),
      ...updatable().map(g => text(`${g.name}: ${g.installed?.version || "?"} here, ${g.update.version} is out. ${typeof g.can.update === "string" ? g.can.update : ""}`)),
      !own.update && !updatable().length && text(own.checking ? "Asking for the newest versions..." : "Everything is up to date, as far as I know."),
      h("div", {key: "row", className: "row"},
        (ready.length > 0 || self) && button("UPDATE ALL", () => launcher.ask("update_all", {games: ready, launcher: self}), {className: "main start"}),
        button("CHECK AGAIN", () => launcher.ask("check_updates"), {on: !own.checking})),
      ...rows.map(j => h("div", {key: j.id, className: "work"},
        text(`${j.title || game(j.game)?.name || own.name}: ${j.error?.words || j.words || j.status}`, j.error ? "bad" : ""),
        j.status === "working" && bar(j.fraction),
        ["done", "failed", "skipped", "canceled"].includes(j.status) && button("OK", () => launcher.ask("job_close", {job: j.id}))))].filter(Boolean);
  },
});
