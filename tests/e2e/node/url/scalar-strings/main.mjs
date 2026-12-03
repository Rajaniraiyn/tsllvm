import {URLSearchParams} from 'node:url';

const broken = '\ud800x\udc00😀\ud800\ud800';
const repaired = broken.toWellFormed();
console.log(broken.isWellFormed(), repaired.isWellFormed(), repaired);
console.log('😀'.toWellFormed() === '😀', ''.isWellFormed());

const sequence = new URLSearchParams([[broken, broken]]);
console.log(sequence.get(broken) === repaired, sequence.toString());
const text = new URLSearchParams('q=' + broken);
console.log(text.get('q') === repaired);

const key = {
  toString() {
    console.log('coerce key');
    return broken;
  },
};
text.append(key, '\udc00\ud800');
console.log(text.get(broken), text.get(broken).isWellFormed());
