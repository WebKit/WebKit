function test(set) {
    return set.values().toArray();
}
noInline(test);

const set = new Set();
for (let i = 0; i < 16; ++i)
    set.add("key-" + i);

let total = 0;
for (let i = 0; i < 2e5; ++i)
    total += test(set).length;
if (total !== 16 * 2e5)
    throw new Error("bad result: " + total);
