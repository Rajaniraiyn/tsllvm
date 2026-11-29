console.log(this === undefined, (() => () => this)()() === undefined);
