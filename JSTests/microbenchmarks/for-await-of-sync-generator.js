function* generator() {
    for (let i = 0; i < 50; ++i)
        yield i;
}

let sum = 0;

async function test() {
    for (let i = 0; i < 1e4; ++i) {
        for await (const value of generator())
            sum += value;
    }
}

test();
drainMicrotasks();

if (sum !== 1225 * 1e4)
    throw new Error(`bad sum: ${sum}`);
