import { produce, enablePatches, produceWithPatches, freeze } from "immer";
enablePatches();
const base = { todos: [{ id: 1, done: false, title: "a" }, { id: 2, done: true, title: "b" }], meta: { count: 2 } };
const next = produce(base, (draft) => { draft.todos[0].done = true; draft.todos.push({ id: 3, done: false, title: "c" }); draft.meta.count++; });
console.log(JSON.stringify(next), next.todos[1] === base.todos[1], Object.isFrozen(next));
const [, patches, inverse] = produceWithPatches(base, (d) => { d.meta.count = 10; delete d.todos[1]; });
console.log(JSON.stringify(patches), JSON.stringify(inverse));
const m = produce(new Map([["a", 1]]), (d) => { d.set("b", 2); });
console.log([...m], Object.isFrozen(freeze({ x: 1 })));
