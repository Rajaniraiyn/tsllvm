import tty, { isatty } from "node:tty";
import { syncBuiltinESMExports } from "node:module";
import required from "./require.cjs";

console.log(tty === required, isatty === tty.isatty, isatty.name, isatty.length);
console.log(isatty(1) === (process.stdout.isTTY ?? false));
console.log(isatty(2) === (process.stderr.isTTY ?? false));
console.log(new isatty(-1) instanceof isatty);
console.log(isatty(), isatty(null), isatty("1"), isatty(1n), isatty(Symbol()));
console.log(isatty(-1), isatty(1.5), isatty(Infinity), isatty(NaN), isatty(2147483648));
console.log(isatty({ valueOf() { throw "unexpected coercion"; } }));

const original = isatty;
tty.isatty = () => "patched";
console.log(isatty === original, required.isatty(1));
syncBuiltinESMExports();
console.log(isatty === tty.isatty, isatty(1));
tty.isatty = original;
syncBuiltinESMExports();
