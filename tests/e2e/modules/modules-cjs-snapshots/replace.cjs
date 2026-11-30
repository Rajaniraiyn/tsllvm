exports.value = "original";
exports.replace = function () {
  module.exports = { value: "replacement" };
};
