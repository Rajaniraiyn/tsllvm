const http = require("node:http");
const port = Number(process.env.PORT);
const server = http.createServer((req, res) => {
  const url = new URL(req.url, "http://localhost");
  if (url.pathname === "/") {
    res.setHeader("content-type", "text/plain");
    res.end("hello\n");
  } else if (url.pathname === "/json") {
    const n = Number(url.searchParams.get("n") ?? 1);
    res.setHeader("content-type", "application/json");
    res.end(JSON.stringify({ items: Array.from({ length: n }, (_, i) => ({ i, square: i * i, label: `item-${i}` })) }));
  } else if (url.pathname === "/echo" && req.method === "POST") {
    let body = "";
    req.setEncoding("utf8");
    req.on("data", (chunk) => (body += chunk));
    req.on("end", () => res.end(JSON.stringify({ got: JSON.parse(body) })));
  } else if (url.pathname === "/quit") {
    res.end("bye", () => {
      console.log("stopped");
      process.exit(0);
    });
  } else {
    res.statusCode = 404;
    res.end("not found");
  }
});
server.listen(port, "127.0.0.1", () => console.log("listening"));
