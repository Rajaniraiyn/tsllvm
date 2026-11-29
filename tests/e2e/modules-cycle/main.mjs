import './peer.mjs';

export var lateVar = 8;
export let lateLet = 'initialized';
export function early() { return 'hoisted'; }

console.log('main', lateVar, lateLet);
