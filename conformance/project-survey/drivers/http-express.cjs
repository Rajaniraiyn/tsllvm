const express = require("express");
const app = express();
app.use(express.json());
app.get("/", (_req, res) => res.type("text/plain").send("hello\n"));
app.get("/json", (req, res) => {
  const n = Number(req.query.n ?? 1);
  res.json({ items: Array.from({ length: n }, (_, i) => ({ i, square: i * i, label: `item-${i}` })) });
});
app.post("/echo", (req, res) => res.json({ got: req.body }));
app.get("/quit", (_req, res) => {
  res.on("finish", () => {
    console.log("stopped");
    process.exit(0);
  });
  res.send("bye");
});
app.listen(Number(process.env.PORT), "127.0.0.1", () => console.log("listening"));
