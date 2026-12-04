// Link builtins that refer to link time constants, which are made the first time a builtin that uses them is linked
// in each new global object.
function test() {
    let count = 0;
    for (let i = 0; i < 500; ++i) {
        let global = createGlobalObject();
        count += global.eval(`
            let total = 0;
            total += Array.from([1, 2, 3]).length;
            total += [1, [2, [3]]].flat(Infinity).length;
            total += Object.groupBy([1, 2, 3], (x) => x % 2).size === undefined ? 1 : 0;
            total += Reflect.ownKeys(Object.fromEntries([["a", 1]])).length;
            total += [3, 1, 2].toSorted().length;
            total += Iterator.from([1, 2]).map((x) => x * 2).toArray().length;
            total;
        `);
    }
    return count;
}

const result = test();
if (result !== 500 * 13)
    throw new Error("Bad result: " + result);
