function key(label) {
  console.log(label);
  return label;
}

function input() {
  return {
    [Symbol.iterator]() {
      let index = 0;
      return {
        next() {
          const current = index++;
          console.log("next", current);
          return {
            done: current === 4,
            get value() {
              console.log("value", current);
              return current === 1 ? undefined : current;
            },
          };
        },
        return() {
          console.log("close");
          return {};
        },
      };
    },
  };
}

function arrayPatterns(target) {
  const [, bound] = input();
  console.log("bound", bound);
  [, target[key("array target")] = key("array default"), ...target[key("array rest")]] = input();
  console.log(target["array target"], target["array rest"]);
}

function objectPatterns(target) {
  const source = {
    get source() {
      console.log("get source");
      return undefined;
    },
    get other() {
      console.log("get other");
      return 7;
    },
  };
  const { [key("source")]: bound = key("binding default"), ...boundRest } = source;
  console.log(bound, boundRest.other);
  ({ [key("source")]: target[key("object target")] = key("object default"),
     ...target[key("object rest")] } = source);
  console.log(target["object target"], target["object rest"].other);
  let shorthand;
  ({ shorthand = key("shorthand default") } = source);
  console.log(shorthand);
}

arrayPatterns({});
objectPatterns({});
