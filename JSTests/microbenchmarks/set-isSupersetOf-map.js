const set = new Set();
for (let i = 0; i < 60; ++i)
    set.add(i);

const map = new Map();
for (let i = 0; i < 50; ++i)
    map.set(i, i);

function test(set, map) {
    return set.isSupersetOf(map);
}
noInline(test);

for (let i = 0; i < 1e4; ++i) {
    const result = test(set, map);
    if (result !== true)
        throw new Error(`bad result: ${result}`);
}
