function test(array) {
    return array.values().toArray();
}
noInline(test);

const array = [];
for (let i = 0; i < 16; ++i)
    array.push("value-" + i);

let total = 0;
for (let i = 0; i < 2e5; ++i)
    total += test(array).length;
if (total !== 16 * 2e5)
    throw new Error("bad result: " + total);
