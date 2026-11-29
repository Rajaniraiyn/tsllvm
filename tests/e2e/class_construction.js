class Base {
  constructor(value) {
    console.log('base', new.target.name, value);
  }
}

class Derived extends Base {
  value = 7;
  constructor() {
    const read = () => this.value;
    const initialize = () => super(3);
    try { read(); } catch (error) { console.log(error.name, error.message); }
    initialize();
    console.log(read());
    try { super(4); } catch (error) { console.log(error.name, error.message); }
  }
}

console.log(new Derived());
class Implicit extends Base {}
console.log(new Implicit('forwarded'));
class Null extends null {
  constructor() { return { __proto__: new.target.prototype, value: 1 }; }
}
console.log(new Null(), new Null() instanceof Null);
class NoBase extends null {}
try { new NoBase(); } catch (error) { console.log(error.name, error.message); }
try { Base(); } catch (error) { console.log(error.name, error.message); }

class Late extends Base {
  constructor() {
    try { return; } finally { super(8); }
  }
}
console.log(new Late());
class Bad extends Base {
  constructor() { return 42; }
}
try { new Bad(); } catch (error) { console.log(error.name, error.message); }
try { class TDZ extends TDZ {} } catch (error) { console.log(error.name, error.message); }
try { class Name { static { Name = null; } } } catch (error) { console.log(error.name, error.message); }

function ordinary() { return () => new.target; }
console.log(ordinary()(), new ordinary()() === ordinary);

class Strict {
  who() { return this; }
  cannotCreateGlobal() { unresolvedClassAssignment = 1; }
}
const who = Strict.prototype.who;
console.log(who() === undefined);
try { new Strict().cannotCreateGlobal(); } catch (error) { console.log(error.name, error.message); }
