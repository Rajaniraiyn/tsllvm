function factory(start) {
  return class Secret {
    #value = start;
    static #made = 0;
    first = this.#twice();
    #twice() { return this.#value * 2; }
    get #number() { return this.#value; }
    set #number(value) { this.#value = value; }
    constructor() { Secret.#made++; }
    static count() { return this.#made; }
    static check(value) { return #value in value; }
    checkMethod() { return #twice in this; }
    read() { return this.#number; }
    write(value) { this.#number = value; }
    proxy(value) { return value.#value; }
  };
}

const A = factory(6);
const B = factory(9);
class Child extends A {
  #value = 'child';
  readChild() { return this.#value; }
}
const a = new A();
const b = new B();
const c = new Child();
a.write(13);
console.log(a, b, c);
console.log(a.read(), b.read(), c.read(), c.readChild(), c.checkMethod());
console.log(A.check(a), A.check(b), A.check(c), A.check({}), A.count(), B.count());
try { a.proxy(b); } catch (error) { console.log(error.name, error.message); }
try { Child.count(); } catch (error) { console.log(error.name, error.message); }
try { A.check(1); } catch (error) { console.log(error.name, error.message); }

class Replace {
  constructor(object) { return object; }
}
class Stamp extends Replace {
  #stamp = 42;
  static #reveal(object) { return object.#stamp; }
  static reveal(object) { return this.#reveal(object); }
  static extract(object) { return object.#reveal; }
}
const replacement = {};
console.log(new Stamp(replacement) === replacement, Stamp.reveal(replacement));
try { new Stamp(replacement); } catch (error) { console.log(error.name, error.message); }
try { Stamp.extract(replacement); } catch (error) { console.log(error.name, error.message); }
