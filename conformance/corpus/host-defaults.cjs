// Choose defaults from the host, as a CLI uses to format environment reports.
const {availableParallelism, EOL, platform, tmpdir} = require('node:os');

const report = [
  platform(),
  availableParallelism() > 0 ? 'workers available' : 'no workers available',
  tmpdir(),
].join(EOL);
console.log(report);
