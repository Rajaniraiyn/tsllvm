import { readCyclic } from './cycle-reader.mjs';

export class Base {
  value = 5;
  read() { return this.value; }
}

export default class Named extends Base {
  static preservesName() { return Named; }
  read() { return (() => super.read())(); }
}

export class Cyclic {
  static {
    try { readCyclic(); } catch (error) { console.log(error.name, error.message); }
  }
}
