// Folding a read of a constant array literal makes optimized code watch the transition
// watchpoint set of the copy-on-write array structure. The first store to such an array
// invalidates the set, and every later first store fires the already invalidated set.

const constantArray = ["a", "b"];

function readConstant(count) {
    let sum = 0;
    for (let i = 0; i < count; ++i)
        sum += constantArray.length;
    return sum;
}
noInline(readConstant);

function store(array, value) {
    array[0] = value;
}
noInline(store);

for (let i = 0; i < 20; ++i)
    readConstant(1e5);

let array;
for (let i = 0; i < 1e6; ++i) {
    array = [""];
    store(array, "x");
}

if (array[0] !== "x")
    throw new Error("bad value: " + array[0]);
