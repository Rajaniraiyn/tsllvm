// Build and parse a length-prefixed message without copying the payload view.
const { Buffer } = require('node:buffer');

function makePacket(text) {
  const payload = Buffer.from(text, 'utf8');
  return Buffer.concat([Buffer.from([1, payload.length]), payload]);
}

function parsePacket(packet) {
  const version = packet[0];
  const payload = packet.slice(2, 2 + packet[1]);
  return { version, payload: payload.toString('utf8') };
}

const packet = makePacket('café 🌍');
console.log(packet.toString('base64url'));
console.log(JSON.stringify(parsePacket(packet)));
