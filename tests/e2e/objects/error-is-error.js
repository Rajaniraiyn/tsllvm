class SubError extends Error {}
const original = Error.isError;
const error = new SubError("test");
Object.setPrototypeOf(error, null);
const fake = Object.create(Error.prototype);
const { proxy, revoke } = Proxy.revocable(new Error("target"), {});
console.log(original.length, original.name, Error.isError(error), original(fake));
console.log(original(), original(null), original(1n), original(new SuppressedError(1, 2)));
console.log(original(proxy));
revoke();
console.log(original(proxy));
Error.isError = () => "replacement";
console.log(Error.isError(error), original(error));
