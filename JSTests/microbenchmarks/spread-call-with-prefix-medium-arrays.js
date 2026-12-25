function count() {
    return arguments.length;
}
noInline(count);

function test(array) {
    return count(0, ...array);
}
noInline(test);

const arrays = [9, 16, 24, 32].map(length => Array.from({ length }, (_, i) => i));

let result = 0;
for (let i = 0; i < 1e6; ++i)
    result += test(arrays[i & 3]);
if (result !== 21250000)
    throw new Error("bad result: " + result);
