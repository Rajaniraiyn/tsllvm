const value = 12;
function effect(label) { console.log(label); }

(value)(effect('argument 1'), effect('argument 2'));
