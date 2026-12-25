// Made-up games for an ordinary browser, as launcher.state has them (docs/plan-launcher-pages.md, 2.2). Change them to
// see your screens with a long name, no picture, no connection... Never read in a launcher.
const madeUp = (() => {
  const game = (key, name, more) => ({
    key, name, title: name.toUpperCase(), heading: name.toUpperCase(), description: `${name}, one sentence about it.`, series: "EXAMPLE GAMES",
    system: {key: "windows", name: "Windows"}, year: 1999, listed: true, featured: null, look: {},
    art: {cover: `../cover_${key}.png`, scene: `../scene_${key}.png`},   // in a launcher: launcher://art/<key>/cover
    status: "available", running: "", installed: null, delisted: false, linked_too: false,
    newest: {version: "1.2.0", download_bytes: 60000000}, update: null, last_played: null,
    next: {action: "install", input: {}, can: true, missing: []},
    can: {play: false, install: true, update: false, uninstall: false, unlink: false, locate: true, install_file: true, files_open: false,
          files_download: false, configure: false, controls_open: false, open_folder: false, notes_get: true},
    files: [], problem: null, unseen_notes: false, ...more});
  const here = (key, version) => ({version, from: "launcher", folder: `C:/Games/Example Games/${key}`});
  const does = more => ({...game("", "").can, install: false, play: true, uninstall: true, open_folder: true, ...more});
  return {
    launcher: {name: "Example Launcher", title: "EXAMPLE GAMES", version: "0.1.0", platform: "windows", online: true, checking: false,
               update: null, pages: null, data_folders: [{game: null, folder: "C:/Users/Player/AppData/Roaming/Example Games", movable: true, elsewhere: false}],
               front: true, quiet: false},
    input: {using: "keys", hints: {press: "Enter", back: "Esc", more: "F1", extra: "F2", tab_left: "Ctrl+PgUp", tab_right: "Ctrl+PgDn"}},
    picking: false, picking_what: null, asking: false,
    games: [
      game("kite", "Kite", {status: "ready", installed: here("Kite", "1.1.0"), update: {version: "1.2.0", held: false, alone: false, download_bytes: 9000000},
           last_played: "2026-12-20", look: {color: "#4f8fc0"}, next: {action: "play", input: {}, can: true, missing: []}, can: does({update: true})}),
      game("harbor", "Harbor", {status: "needs_files", installed: here("Harbor", "1.2.0"), can: does({play: "Harbor needs its original game files first.", files_open: true}),
           next: {action: "files_open", input: {}, can: true, missing: ["its game files"]},
           files: [{game: "harbor", name: "HARBOR", own: true, status: "missing", words: "Missing. Locate your own copy.", folder: null, from: null, version: null, lacks: [], download: null}]}),
      game("windmill", "Windmill", {art: {cover: null, scene: null}, system: null, year: null}),
      game("lantern", "Lantern", {status: "coming", newest: null, next: {action: "none", input: {}, can: false, missing: []},
           can: {...game("", "").can, install: false, locate: false, install_file: false}})],
    jobs: [], groups: [], finder: null, controls: null,
    settings: [
      {key: "update_games", name: "Update games automatically", words: "Downloaded in the background and put in when the game is closed.", brief: "In the background", kind: "switch", value: false, default: true},
      {key: "update_launcher", name: "Update the launcher automatically", words: "The new version is there the next time it starts.", brief: "From the next start", kind: "switch", value: true, default: true}],
    banner: {hidden: false, items: [{id: "hello", title: "Welcome", words: "A line of news from the games list.", art: {}, link: "web", hidden: false}]},
    messages: [], store: {}};
})();
