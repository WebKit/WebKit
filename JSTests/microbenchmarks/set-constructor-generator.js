function* generator() {
    for (let i = 0; i < 50; ++i)
        yield i;
}

function test() {
    return new Set(generator());
}
noInline(test);

for (let i = 0; i < 1e4; ++i) {
    const result = test();
    if (result.size !== 50)
        throw new Error(`bad size: ${result.size}`);
}
