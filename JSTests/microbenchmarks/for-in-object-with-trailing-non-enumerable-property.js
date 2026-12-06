function sum(object) {
    let result = 0;
    for (let key in object)
        result += object[key];
    return result;
}
noInline(sum);

const objects = [];
for (let i = 0; i < 4; ++i) {
    let object = { a: i, b: 2, c: 3, d: 4, e: 5, f: 6 };
    Object.defineProperty(object, "__id", { value: i });
    objects.push(object);
}

for (let i = 0; i < 1e6; ++i) {
    if (sum(objects[i & 3]) !== (i & 3) + 20)
        throw new Error("bad sum");
}
