function sum(object) {
    let result = 0;
    for (let key in object)
        result += object[key];
    return result;
}
noInline(sum);

const arrays = [];
for (let i = 0; i < 4; ++i) {
    let array = [i, 2, 3, 4, 5, 6];
    Object.defineProperty(array, "__id", { value: i });
    arrays.push(array);
}

for (let i = 0; i < 5e5; ++i) {
    if (sum(arrays[i & 3]) !== (i & 3) + 20)
        throw new Error("bad sum");
}
