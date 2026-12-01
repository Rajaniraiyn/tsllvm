import { URLSearchParams } from "node:url";

const filters = new URLSearchParams("team=infra&label=build&label=runtime&page=2");
filters.set("page", Number(filters.get("page")) + 1);
filters.append("search", "status:open 🟢");
filters.sort();
for (const [key, value] of filters) console.log(key, value);
console.log(String(filters));
