// Also materialize lazily created prototypes whose builtins are registered at that point.
function test() {
    let count = 0;
    for (let i = 0; i < 1000; ++i) {
        let global = createGlobalObject();
        count += global.ArrayBuffer.prototype.slice.length;
        count += global.SharedArrayBuffer.prototype.grow.length;
        count += global.DisposableStack.prototype.dispose.length;
        count += global.AsyncDisposableStack.prototype.disposeAsync.length;
        count += global.Map.prototype.set.length;
        count += global.Set.prototype.add.length;
    }
    return count;
}

const result = test();
if (result !== 1000 * 6)
    throw new Error("Bad result: " + result);
