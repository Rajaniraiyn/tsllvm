function resource(label) {
    return {
        [Symbol.dispose]() {
            console.log(label);
        },
    };
}

async function run() {
    using held = resource('using');
    const stack = new DisposableStack();
    stack.use(resource('stack'));
    await new Promise((resolve) => setImmediate(resolve));
    console.log('resumed');
    stack.dispose();
}

run();
