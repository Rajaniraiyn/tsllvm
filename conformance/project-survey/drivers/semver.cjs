const semver = require("semver");
const versions = ["1.2.3", "1.10.0", "1.2.10-beta.1", "2.0.0-rc.1", "0.9.9", "1.2.10"];
console.log(semver.sort([...versions]).join(" "));
console.log(semver.maxSatisfying(versions, "^1.2.0"), semver.minSatisfying(versions, ">=1.0.0 <2"));
console.log(semver.satisfies("1.2.10-beta.1", "^1.2.0"), semver.satisfies("1.2.10-beta.1", "^1.2.0", { includePrerelease: true }));
console.log(semver.inc("1.2.3", "prerelease", "beta"), semver.diff("1.2.3", "1.3.0"), semver.coerce("v3.4 final").version);
console.log(new semver.Range("~1.2 || >=3.0.0 <3.5").toString(), semver.valid("a.b.c"), semver.compare("1.0.0", "1.0.0-alpha"));
