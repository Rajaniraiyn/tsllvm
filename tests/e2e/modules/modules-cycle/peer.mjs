import { early, lateVar, lateLet } from './main.mjs';

console.log('peer', early(), lateVar);
try {
  console.log(lateLet);
} catch (e) {
  console.log('caught TDZ');
}
