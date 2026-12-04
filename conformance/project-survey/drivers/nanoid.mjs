import { nanoid, customAlphabet } from "nanoid";
const id = nanoid();
console.log(id.length, /^[A-Za-z0-9_-]+$/.test(id), nanoid(10).length);
const hex = customAlphabet("0123456789abcdef", 16);
const h = hex();
console.log(h.length, /^[0-9a-f]+$/.test(h), new Set(Array.from({ length: 100 }, () => nanoid())).size);
