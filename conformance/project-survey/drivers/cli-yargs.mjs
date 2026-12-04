import yargs from "yargs";
import { hideBin } from "yargs/helpers";

const cli = () => yargs()
  .scriptName("srv")
  .command("serve", "start the server", (y) => y.option("port", { type: "number", default: 3000 }).option("name", { type: "string" }))
  .option("verbose", { type: "boolean", alias: "v", describe: "log more" })
  .strict()
  .wrap(80)
  .version(false);
async function main() {
  const argv = await cli().parse(hideBin(process.argv));
  console.log(JSON.stringify({ cmd: argv._, port: argv.port, name: argv.name, verbose: argv.verbose }));
  console.log(await cli().getHelp());
  await cli().fail((msg) => console.log("fail:", msg)).parse(["serve", "--nope"]);
}
main();
