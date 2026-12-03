import events, {
  EventEmitter, errorMonitor, captureRejectionSymbol,
  getEventListeners, listenerCount,
} from 'node:events';
import bare from 'events';
import {syncBuiltinESMExports} from 'node:module';

console.log(events === bare, events === EventEmitter);
console.log(EventEmitter.prototype.on === EventEmitter.prototype.addListener);
console.log(EventEmitter.prototype.off === EventEmitter.prototype.removeListener);
const saved = EventEmitter;
events.EventEmitter = () => 1;
console.log(EventEmitter === saved);
syncBuiltinESMExports();
console.log(EventEmitter === events.EventEmitter);
events.EventEmitter = saved;
syncBuiltinESMExports();

class Derived extends EventEmitter {}
const emitter = new Derived();
console.log(emitter instanceof Derived, emitter instanceof EventEmitter);
const marker = Symbol('marker');
const log = [];
function tail(value) { log.push('tail:' + value); }
function once(value) { log.push('once:' + value); }
emitter.once('newListener', (name) => {
  if (name === marker) emitter.on(marker, function (value) {
    log.push('first:' + value + ':' + (this === emitter));
    this.off(marker, tail);
  });
});
emitter.once(marker, once);
emitter.on(marker, tail);
emitter.prependListener(marker, value => log.push('head:' + value));
const wrapped = emitter.rawListeners(marker)[2];
console.log(wrapped.listener === once, wrapped.name, emitter.eventNames()[0] === marker);
console.log(getEventListeners(emitter, marker)[2] === once, listenerCount(emitter, marker));
console.log(emitter.listenerCount(marker, once));
console.log(emitter.emit(marker, 'x'), emitter.emit(marker, 'y'), emitter.emit('missing'));
console.log(log.join(','));
console.log(emitter.listenerCount(marker));

emitter.on('removeListener', (event, listener) => console.log('removed', event === marker, typeof listener));
emitter.removeAllListeners(marker);
console.log(emitter.listenerCount(marker), emitter.getMaxListeners());
emitter.setMaxListeners(0);
console.log(emitter.getMaxListeners());
try { emitter.on('ignored', 5); } catch (error) { console.log(error.code, error.message); }

const monitor = new EventEmitter();
monitor.on(errorMonitor, reason => console.log('monitor', reason));
try { monitor.emit('error', 'oops'); }
catch (error) { console.log(error.code, error.message, error.context); }
monitor.on('error', reason => console.log('handled', reason));
console.log(monitor.emit('error', 'second'));

const capture = new EventEmitter({captureRejections: true});
capture[captureRejectionSymbol] = (reason, event, argument) => {
  console.log('captured', reason, event, argument);
};
capture.on('work', () => Promise.reject('rejected'));
capture.emit('work', 7);
console.log('synchronous');
