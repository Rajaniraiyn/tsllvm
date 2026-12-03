const pieces = Array(500_000).fill("é");
const narrow = pieces.join("");
pieces[pieces.length - 1] = "\ud800";
const mixed = pieces.join("");
console.log(narrow.length, narrow.charCodeAt(0),
            mixed.length, mixed.charCodeAt(0), mixed.charCodeAt(mixed.length - 1));
