// The app test_outside.cpp runs.
import { app, article, poster, Say } from "reely";
const card = poster({ id: "a", title: "A", art: "https://archive.org/a.png" });
console.log("hello from the app");
// A page to read, with things reely leaves out.
const reading = () => ({ title: "Night train", read: [
  { heading: "Where" }, { text: "From   Amsterdam\n\n\n\nto Vienna." }, { text: "x".repeat(6000) },
  { picture: "https://archive.org/1.jpg", caption: "Snow" }, { picture: "http://archive.org/2.jpg" }, { picture: "https://elsewhere.org/3.jpg" },
  { quote: "Sleep well.", by: "The guard" }, { list: ["Beds", "", "Seats"] }, { link: "Day train", id: "day" }, { link: "No id" }, { poem: "?" },
], rows: [{ title: "Read more", items: [article({ id: "day", title: "Day train" })] }] });
app({
  home: async () => [{ title: "New", items: [card] }],
  search: (t) => { if (t === "say") throw new Say("Not today."); if (t === "oops") throw new Error("inside"); return [card]; },
  open: (id) => id === "read" ? reading() : id === "stuck" ? new Promise(() => {}) : id === "spin" ? (() => { for (;;); })() : { title: "A " + id, facts: ["1926", "1h"], text: "Story", rows: [{ title: "More", items: [card] }] },
  play: (id) => ({ url: id === "home" ? "http://10.0.0.7/x" : "https://archive.org/a.mp4" }),
});
