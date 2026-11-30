import { LinkedList } from "./src/vs/base/common/linkedList.ts";

interface Job {
  name: string;
  estimate: number;
  elapsed: number;
}

const jobs = new LinkedList<Job>();
jobs.push({ name: "compile", estimate: 24, elapsed: 18 });
const remove = jobs.push({ name: "lint", estimate: 5, elapsed: 2 });
jobs.push({ name: "test", estimate: 12, elapsed: 14 });
jobs.unshift({ name: "fetch", estimate: 4, elapsed: 1 });
remove();
remove();

let remaining: number = 0;
const order: string[] = [];
for (const job of jobs) {
  const estimate = job.estimate;
  const elapsed = job.elapsed;
  remaining += estimate - elapsed;
  order.push(job.name);
}
console.log(jobs.size, order.join(","), remaining);
console.log(jobs.shift()!.name, jobs.pop()!.name, jobs.size);
jobs.clear();
console.log(jobs.isEmpty());
