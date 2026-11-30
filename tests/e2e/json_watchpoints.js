const json = JSON;
const stringify = JSON.stringify;

function replace() {
  json.stringify = function (value, replacer, space) {
    return (this === json ? "wrapped " : "detached ") +
      stringify(value, replacer, space);
  };
  return { first: true };
}

console.log(JSON.stringify(replace()));
console.log(JSON.stringify({ next: true }, ["next"]));
console.log(stringify({ saved: true }));
delete json.stringify;
console.log(typeof JSON.stringify);
try {
  JSON.stringify(null);
} catch (error) {
  console.log(error.name);
}
json.stringify = stringify;
console.log(JSON.stringify({ restored: true }));
