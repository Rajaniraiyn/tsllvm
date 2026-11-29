function leaf(value) {
  throw value;
}
function middle(value) {
  try {
    leaf(value);
    console.log("unreachable after throw");
  } finally {
    try {
      leaf("nested");
    } catch (inner) {
      console.log(inner);
    }
    console.log("middle finally");
  }
}
function around(value) {
  try {
    try {
      console.log("before");
      console.log(leaf(value), console.log("skipped argument"));
    } catch (caught) {
      console.log("first", typeof caught, caught);
      middle(caught);
    } finally {
      console.log("inner finally");
    }
  } catch (caught) {
    console.log("outer", typeof caught, caught);
  }
}
around(1);
around("hello");
around(null);
around(undefined);
around(false);
around(-0);
around(NaN);
try {
  throw "ignored";
} catch {
  console.log("no binding");
} finally {
  console.log("ignored finally");
}

var binding = "outer";
try {
  throw "inner";
} catch (binding) {
  console.log(binding);
  var binding = "new inner";
  console.log(binding);
}
console.log(binding);

const value = 42;
try {
  throw value;
} catch (value) {
  console.log(value);
}
try {
  throw "one" + "two";
} catch (value) {
  console.log(value);
}
try {
  throw 1 + 2;
} catch (value) {
  console.log(value);
}
