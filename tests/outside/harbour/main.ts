// The app test_outside.cpp runs.
import { app, poster, Say } from "reely";
const card = poster({ id: "a", title: "A", art: "https://archive.org/a.png" });
console.log("hello from the app");
app({
  home: async () => [{ title: "New", items: [card] }],
  search: (t) => { if (t === "say") throw new Say("Not today."); if (t === "oops") throw new Error("inside"); return [card]; },
  open: (id) => id === "stuck" ? new Promise(() => {}) : id === "spin" ? (() => { for (;;); })() : { title: "A " + id, facts: ["1926", "1h"], text: "Story", rows: [{ title: "More", items: [card] }] },
  play: (id) => ({ url: id === "home" ? "http://10.0.0.7/x" : "https://archive.org/a.mp4" }),
});
