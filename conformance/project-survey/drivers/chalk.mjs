import { Chalk } from "chalk";
const chalk = new Chalk({ level: 1 });
console.log(JSON.stringify(chalk.red("red")), JSON.stringify(chalk.bold.bgBlue.white("x")));
console.log(JSON.stringify(chalk.hex("#ff8800")("hex")), JSON.stringify(chalk.dim`tpl`));
console.log(new Chalk({ level: 0 }).green("plain"));
