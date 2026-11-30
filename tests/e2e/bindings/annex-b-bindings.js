function activation(flag) {
  console.log(typeof read);
  const prior = () => read;
  if (flag) {
    console.log(read(), typeof prior());
    function read() { return 1; }
    console.log(read === prior());
  }
  console.log(typeof read);
  if (flag) console.log(read());
}
activation(false);
activation(true);

function existing() {
  var f = 9;
  {
    console.log(f());
    function f() { return 10; }
  }
  console.log(f());
}
existing();

function parameter(f) {
  {
    console.log(f());
    function f() { return 11; }
  }
  console.log(f);
}
parameter(12);

{
  let blocked = 13;
  {
    function blocked() { return 14; }
    console.log(blocked());
  }
  console.log(blocked);
}
console.log(typeof blocked);

function fromSwitch(key) {
  switch (key) {
    case 0:
      console.log(local());
      break;
    case 1:
      function local() { return 15; }
  }
  console.log(typeof local);
}
fromSwitch(0);
fromSwitch(1);

function fromCatch() {
  try {
    throw 16;
  } catch (answer) {
    {
      function answer() { return 17; }
      console.log(answer());
    }
    console.log(answer);
  }
  console.log(answer());
}
fromCatch();

function shadowsArguments() {
  console.log(arguments.length);
  {
    function arguments() { return 18; }
    console.log(arguments());
  }
  console.log(arguments());
}
shadowsArguments(1, 2);
