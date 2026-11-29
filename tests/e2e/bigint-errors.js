function check(f) {
  try { f(); }
  catch (e) { console.log(e.name, e.message); }
}
check(() => 1n + 1);
check(() => 1 - 1n);
check(() => 1n * true);
check(() => 1n / 0n);
check(() => 1n % 0n);
check(() => 1n ** -1n);
check(() => 2n ** 0x100000000n);
check(() => 1n << 0x100000000n);
check(() => 1n >>> 0n);
check(() => +1n);
check(() => +({ valueOf() { return 1n; } }));
check(() => BigInt());
check(() => BigInt(Symbol('value')));
check(() => BigInt.asIntN(Symbol('bits'), 1n));
check(() => 1n + Symbol());
check(() => BigInt(' −1\uD800'));
check(() => BigInt(1.25));
check(() => BigInt(Infinity));
check(() => new BigInt(1));
check(() => BigInt.asIntN(-1, 0n));
check(() => BigInt.asIntN(0, 1));
check(() => BigInt.asUintN(1n, 1n));
check(() => BigInt.asUintN(9007199254740991, -1n));
check(() => (1n).toString(NaN));
check(() => (1n).toString(1n));
check(() => BigInt.prototype.toString());
check(() => JSON.stringify(1n));
check(() => JSON.stringify({ x: [{ y: 42n }] }));
check(() => console.log('%j', 1n));
