const trace = [];
const value = name => ({ toString() { trace.push(name); return name; } });
const template = {
  get raw() {
    trace.push("raw");
    return {
      get length() { trace.push("length"); return 3.7; },
      get 0() { trace.push("get 0"); return value("literal0"); },
      get 1() { trace.push("get 1"); return value("literal1"); },
      get 2() { trace.push("get 2"); return value("literal2"); },
    };
  },
};
const raw = String.raw;
console.log(String.raw(template, value("sub0"), value("sub1"), value("ignored")));
console.log(trace.join(","));
console.log(raw({ raw: ["a", "b", "c"] }, 3));
console.log(raw({ raw: "abc" }, 1, 2), raw({ raw: [, "end"] }, undefined));
console.log(raw({ raw: { length: -1 } }, value("unused")).length, raw.length, raw.name);
try { raw({}); } catch (error) { console.log(error.name, error.message); }
try { raw({ raw: [Symbol(), "unread"] }, value("unread")); } catch (error) { console.log(error.name); }

String.raw = () => "wrapped";
console.log(String.raw(template), raw({ raw: ["saved"] }));
