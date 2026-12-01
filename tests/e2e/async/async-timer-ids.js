const ids = [];
for (let i = 0; i < 96; ++i) {
  const timer = setTimeout(label => console.log("timeout", label), 5, i);
  ids.push(+timer);
  if (+timer !== ids[i]) console.log("unstable ID", i);
}

for (let i = 0; i < ids.length; ++i) {
  if (i % 24 === 0) {
    clearTimeout("0" + ids[i]);
  } else if (i % 2 === 0) {
    clearTimeout(ids[i]);
  } else {
    clearInterval("" + ids[i]);
  }
}

const interval = setInterval(() => console.log("unexpected interval"), 5);
clearTimeout(+interval);
clearTimeout(ids[1]);
