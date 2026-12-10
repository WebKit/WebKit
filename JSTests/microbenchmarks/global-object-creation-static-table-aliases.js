// Touch the builtins whose prototypes install the same function under a public name and a private name, or under two
// public names, so creating the global object has to share them.
function test() {
    let count = 0;
    for (let i = 0; i < 1000; ++i) {
        let global = createGlobalObject();
        count += global.Map.prototype.get.length;
        count += global.Set.prototype.has.length;
        count += global.Array.prototype.indexOf.length;
        count += global.String.prototype.trimStart.length;
        count += global.Date.prototype.toUTCString.length;
        count += global.Function.prototype.call.length;
    }
    return count;
}

const result = test();
if (result !== 1000 * 4)
    throw new Error("Bad result: " + result);
