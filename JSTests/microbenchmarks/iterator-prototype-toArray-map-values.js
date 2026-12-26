function test(map) {
    return map.values().toArray();
}
noInline(test);

const map = new Map();
for (let i = 0; i < 16; ++i)
    map.set("key-" + i, { i });

let total = 0;
for (let i = 0; i < 2e5; ++i)
    total += test(map).length;
if (total !== 16 * 2e5)
    throw new Error("bad result: " + total);
