exports.times = function times(count, make) {
  const out = [];
  for (let index = 0; index < count; index++) out.push(make(index));
  return out;
};

exports.groupBy = function groupBy(list, key) {
  const groups = {};
  for (const item of list) (groups[item[key]] ??= []).push(item);
  return groups;
};
