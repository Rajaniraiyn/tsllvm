const _ = require("./lodash.js");
const orders = [
  { id: 1, customer: "Ada", paid: true, total: 24 },
  { id: 2, customer: "Grace", paid: false, total: 12 },
  { id: 3, customer: "Ada", paid: true, total: 9 },
  { id: 4, customer: "Grace", paid: true, total: 14 },
];
const paid = _.filter(orders, { paid: true });
const byCustomer = _.groupBy(paid, "customer");
const totals = _.mapValues(byCustomer, orders => _.sumBy(orders, "total"));
console.log(JSON.stringify(totals));
console.log(_.map(_.orderBy(paid, ["total", "id"], ["desc", "asc"]), "id").join(","));
