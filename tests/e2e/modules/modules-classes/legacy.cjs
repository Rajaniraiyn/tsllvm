class Parent {
  read() { return this.value; }
}

module.exports = class extends Parent {
  constructor(value) {
    const initialize = () => super();
    initialize();
    this.value = value;
    this.entry = new.target;
  }

  get readLater() { return () => super.read(); }
};
