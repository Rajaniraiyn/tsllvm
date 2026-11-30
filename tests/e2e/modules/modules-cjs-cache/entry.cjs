console.log("evaluate", require.cache[__filename] === module, module.loaded);
module.exports = { cache: require.cache, main: require.main };
