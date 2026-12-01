// Each block has its own scope. Statements list the declarations they need
// so reduction can remove a declaration and its users together.
interface Statement {
  source: string;
  needs: readonly Statement[];
}

type Block = readonly Statement[];
export type Program = readonly Block[];

function stmt(source: string, ...needs: Statement[]): Statement {
  return { source, needs };
}

export const fuzzTimezone = "America/Los_Angeles";

// Keep the first differing console record stable while unrelated statements
// are removed. Compare bytes so invalid UTF-8 cannot hide a different failure.
export function stdoutWitness(want: Buffer, got: Buffer): string {
  let offset = 0;
  while (offset < want.length || offset < got.length) {
    const record = (output: Buffer) => {
      const newline = output.indexOf(10, offset);
      return output.subarray(offset, newline === -1 ? output.length : newline + 1);
    };
    const expected = record(want);
    const actual = record(got);
    if (!expected.equals(actual)) return `${expected.toString("hex")}:${actual.toString("hex")}`;
    offset += expected.length;
  }
  return "";
}

export function render(program: Program): string {
  return `// difftest: tz ${fuzzTimezone}\n` + program.filter((block) => block.length).map((block) =>
    "{\n" + block.flatMap((statement) => statement.source.split("\n"))
      .map((line) => "  " + line).join("\n") + "\n}\n"
  ).join("\n");
}

export function generate(seed: number): Program {
  let state = seed;
  const index = (bound: number): number => {
    state ^= state << 13;
    state ^= state >>> 17;
    state ^= state << 5;
    return (state >>> 0) % bound;
  };

  const pick = <T>(items: readonly T[]): T => items[index(items.length)]!;
  const numbers = ["-0", "NaN", "2147483647", "-2147483648", "4294967295", "Infinity", "-3.5", "0", "1"];
  const strings = [String.raw`"\ud800"`, String.raw`"\udc00"`, String.raw`"\ud83d\ude00"`,
    String.raw`"\0é"`, String.raw`"e\u0301"`, String.raw`"a\u2028b"`, '""'];
  const small = [1, 2, 3, 4, 5];
  const edge = pick(numbers);
  const offset = pick(small);
  const x = stmt(`const x = ${edge};`);
  const operate = stmt(`const operate = (a, b) => a ${pick(["+", "-", "*", "/", "%", "|", ">>>"])} b;`);
  const result = stmt(`const answer = operate(x, ${offset});`, x, operate);
  const s = stmt(`const s = ${pick(strings)} + ${pick(strings)};`);
  const unit = pick([0, 1, 2]);
  const start = pick(small);
  const closure = stmt(`const capture = start => {
  let chain = () => start;
  for (let i = 0; i < ${pick(small)}; i++) {
    const prior = chain;
    if (i === ${pick([0, 1, 2])}) continue;
    chain = () => prior() + i;
  }
  return chain;
};`);
  const object = stmt(`const object = { x: ${start}, y: ${pick(small)} };`);
  const read = stmt("const read = target => target.x;");
  const descriptor = stmt(`Object.defineProperty(object, "x", { get() { return this.y + ${offset}; } });`, object);
  const frozen = stmt("Object.freeze(object);", object);
  const base = stmt(`class Base { constructor(x) { this.x = x; } read() { return this.x; } }`);
  const derived = stmt(`class Derived extends Base { y = ${offset}; read() { return super.read() + this.y; } }`, base);
  const generator = stmt(`const values = function*(x) {
  try { yield x; yield x + ${offset}; }
  finally { console.log("generator cleanup", x); }
};`);
  const iterator = stmt(`const iterator = values(${start});`, generator);
  const advance = stmt('console.log("yield", iterator.next().value);', iterator);
  const route = stmt(`const route = x => {
  try { if (x) throw x; return 0; }
  catch (error) { return error + ${offset}; }
  finally { console.log("finally", x); ${pick(["", "if (x) return -1;"])} }
};`);
  const asyncCall = stmt(`async function work(x) {
  try { return (await ${pick(["x", "Promise.resolve(x)", "Promise.reject(x)"])}) + ${offset}; }
  catch (error) { return -error; }
  finally { await 0; console.log("async cleanup", x); }
}`);
  const timestamp = pick(["2024-03-10T09:30:00.000Z", "2024-11-03T08:30:00.000Z", "2024-07-01T00:00:00.000Z"]);
  const date = stmt(`const date = new Date(${JSON.stringify(timestamp)});`);
  const json = stmt(`const data = { z: ${pick(strings)}, "2": ${edge}, "1": [undefined, ${start}] };`);
  const encoded = stmt("const encoded = JSON.stringify(data);", json);
  const map = stmt(`const map = new Map([[NaN, ${start}], [-0, ${offset}]]);`);
  const set = stmt(`const set = new Set([NaN, -0, NaN, 0, ${start}]);`);
  const view = stmt(`const view = new ${pick(["Int32Array", "Uint8ClampedArray", "Float32Array"])}([-${start}, ${edge}, 1.5]);`);
  const regex = stmt(`const re = ${pick([String.raw`/./gu`, String.raw`/./g`, "/a*/g", "/[a-z]+/iy"])};`);
  const input = stmt(`const input = ${pick(['"Aab"', '"baab"', ...strings])};`);
  const blocks: Statement[][] = [
    [x, operate, result, stmt('console.log("number", answer, Object.is(answer, -0), Number.isNaN(answer));', result)],
    [s, stmt(`console.log("string", s.length, s.charCodeAt(${unit}), s.slice(${unit}), s < "a");`, s)],
    [closure, stmt(`console.log("closure", capture(${start})());`, closure)],
    [object, read, stmt('console.log("shape", read(object));', object, read), descriptor,
      frozen, stmt('console.log("descriptor", read(object), Object.isFrozen(object));', object, read, descriptor, frozen)],
    [base, derived, stmt(`console.log("class", new Derived(${start}).read());`, derived)],
    [generator, iterator, advance, stmt(`console.log("generator return", iterator.return(${offset}).value);`, iterator, advance)],
    [route, stmt(`console.log("completion", route(0), route(${start}));`, route)],
    [asyncCall, stmt(`work(${start}).then(value => console.log("async result", value));`, asyncCall),
      stmt('Promise.resolve(0).then(() => console.log("promise peer"));'),
      stmt('queueMicrotask(() => console.log("microtask peer"));')],
    [date, stmt(`date.setMinutes(date.getMinutes() + ${offset * 15});`, date),
      stmt('console.log("date", date.toISOString(), date.getHours(), date.getTimezoneOffset());', date)],
    [json, encoded, stmt('console.log("json", encoded, JSON.parse(encoded)[1][1]);', encoded)],
    [stmt(`console.log("math", Math.${pick(["round", "trunc", "fround"])}(${edge}), Math.imul(2147483647, ${offset}));`)],
    [map, stmt(`map.set(0, ${start});`, map), stmt('console.log("map", map.size, map.get(NaN), map.get(-0));', map),
      set, stmt('console.log("set", set.size, set.has(NaN), set.has(0));', set)],
    [view, stmt(`view[1] += ${offset};`, view), stmt('console.log("view", view.join(), Object.is(view[1], -0));', view)],
    [regex, input, stmt(`re.lastIndex = ${unit};`, regex),
      stmt('console.log("regex", re.test(input), re.lastIndex, re.test(input), re.lastIndex);', regex, input)],
  ];
  for (let i = blocks.length - 1; i > 0; i--) {
    const j = index(i + 1);
    [blocks[i], blocks[j]] = [blocks[j]!, blocks[i]!];
  }
  return blocks;
}

export function generateNegative(seed: number): Program {
  const errors = ["TypeError", "RangeError", "ReferenceError", "SyntaxError"];
  return [[stmt(`try { throw new ${errors[seed % errors.length]}("fuzz"); }
finally { console.log("before uncaught", ${seed}); }`)]];
}

function valid(statements: Block): Block {
  const available = new Set<Statement>();
  return statements.filter((statement) => {
    if (statement.needs.some((need) => !available.has(need))) return false;
    available.add(statement);
    return true;
  });
}

async function minimize<T>(
  list: readonly T[],
  fails: (candidate: readonly T[]) => Promise<boolean>,
  canProbe: () => boolean,
): Promise<readonly T[]> {
  let granularity = 2;
  while (list.length && canProbe()) {
    const size = Math.ceil(list.length / granularity);
    let reduced = false;
    for (let start = 0; start < list.length && canProbe(); start += size) {
      const candidate = [...list.slice(0, start), ...list.slice(start + size)];
      if (!await fails(candidate)) continue;
      list = candidate;
      granularity = Math.max(2, granularity - 1);
      reduced = true;
      break;
    }
    if (reduced) continue;
    if (size === 1) break;
    granularity *= 2;
  }
  return list;
}

export async function reduce(
  initial: Program,
  fails: (candidate: Program) => Promise<boolean>,
  canProbe: () => boolean,
): Promise<Program> {
  let program = initial;
  const seen = new Set([render(initial)]);
  const probe = async (candidate: Program) => {
    const source = render(candidate);
    if (!canProbe() || seen.has(source)) return false;
    seen.add(source);
    return fails(candidate);
  };
  let before: string;
  do {
    before = render(program);
    program = await minimize(program, probe, canProbe);
    for (let i = 0; i < program.length && canProbe(); i++) {
      const replace = (block: Block) => [...program.slice(0, i), valid(block), ...program.slice(i + 1)];
      const block = await minimize(program[i]!, (candidate) => probe(replace(candidate)), canProbe);
      program = replace(block);
    }
  } while (render(program) !== before && canProbe());
  return program.filter((block) => block.length);
}
