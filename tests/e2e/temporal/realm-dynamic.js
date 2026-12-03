function realmReceiver() {
  return this;
}

const realm = realmReceiver();
const key = ["Tem", "poral"].join("");
console.log(typeof realm[key]);
