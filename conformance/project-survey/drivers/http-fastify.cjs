const fastify = require("fastify")({ logger: false });
fastify.get("/", async (_req, reply) => reply.type("text/plain").send("hello\n"));
fastify.get("/json", async (req) => {
  const n = Number(req.query.n ?? 1);
  return { items: Array.from({ length: n }, (_, i) => ({ i, square: i * i, label: `item-${i}` })) };
});
fastify.post("/echo", async (req) => ({ got: req.body }));
fastify.get("/quit", (_req, reply) => {
  reply.raw.on("finish", () => {
    console.log("stopped");
    process.exit(0);
  });
  reply.send("bye");
});
fastify.listen({ port: Number(process.env.PORT), host: "127.0.0.1" }).then(() => console.log("listening"));
