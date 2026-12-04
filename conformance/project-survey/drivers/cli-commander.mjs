import { Command } from "commander";
const program = new Command();
program.name("todo").description("A small todo CLI").version("1.0.0").exitOverride();
program
  .command("add")
  .description("add a todo")
  .argument("<title...>", "title words")
  .option("-p, --priority <n>", "priority", (v) => Number.parseInt(v, 10), 1)
  .option("-t, --tag <tag>", "tag (repeatable)", (v, prev) => prev.concat([v]), [])
  .option("--due <date>", "due date")
  .action((title, opts) => console.log(JSON.stringify({ title: title.join(" "), ...opts })));
program.command("list").option("-a, --all", "show done items").action((opts) => console.log("list", opts.all === true));
program.parse(process.argv);
console.log(program.commands.map((c) => c.name()).join(","));
console.log(program.commands[0].helpInformation());
try {
  program.parse(["node", "todo", "add"], { from: "node" });
} catch (e) {
  console.log("error", e.code);
}
