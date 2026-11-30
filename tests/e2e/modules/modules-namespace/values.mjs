export let counter = 1;
export function receiver() { return this.counter; }
export function bump() { counter++; }
