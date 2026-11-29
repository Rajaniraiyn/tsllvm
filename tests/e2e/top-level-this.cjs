this.value = 12;
console.log(this === exports, exports.value, (() => () => this)()() === exports);
exports = { value: 13 };
console.log(this === exports, this.value, exports.value);
