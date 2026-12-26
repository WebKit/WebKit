const set = new Set();
for (let i = 0; i < 60; ++i)
    set.add(i);

const map = new Map();
for (let i = 0; i < 50; ++i)
    map.set(i * 2, i);

function test(set, map) {
    return set.symmetricDifference(map);
}
noInline(test);

for (let i = 0; i < 1e4; ++i) {
    const result = test(set, map);
    if (result.size !== 50)
        throw new Error(`bad size: ${result.size}`);
}
