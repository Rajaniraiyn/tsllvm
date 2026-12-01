const absolute = `${__dirname}/peer.cjs`;
console.log(require.resolve(absolute) === absolute, require.resolve(__filename) === __filename);

const load = () => require(`${__dirname}/peer.cjs`);
const first = load();
const relative = require("./peer.cjs");
__dirname = ".";
console.log(first.value, first === relative, load() === first);
