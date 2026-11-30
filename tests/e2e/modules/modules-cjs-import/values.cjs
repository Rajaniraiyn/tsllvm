exports.read = function () {
  return exports.value;
};
exports.value = 1;
exports.bump = function () {
  exports.value++;
};
exports.detach = function () {
  exports = { value: 4 };
};
module.exports.same = this === exports;
