// %o shows an arguments object's hidden length, callee and iterator, and
// any format string chosen at run time may ask for it.
function sloppy(a, b) { console.log('%o', arguments); }
sloppy(1, 'x');
function strict() { 'use strict'; console.log('%o', arguments); }
strict(1);
function plain() { console.log(arguments); console.log('%O', arguments); }
plain(true, [2]);
function dynamic(format) { console.log(format, arguments); }
dynamic('%o', 3);
dynamic('plain', 4);
const spread = (...rest) => console.log(...rest);
(function () { spread('%o', arguments); })(5);
