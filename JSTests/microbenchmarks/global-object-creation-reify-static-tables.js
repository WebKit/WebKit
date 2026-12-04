// Read every property of objects whose builtins come from static hash tables, so they are reified in each new global object.
function reify(object) {
    let count = 0;
    for (let name of Object.getOwnPropertyNames(object)) {
        let descriptor = Object.getOwnPropertyDescriptor(object, name);
        if (typeof descriptor.value === "function")
            ++count;
    }
    return count;
}

function test() {
    let count = 0;
    for (let i = 0; i < 500; ++i) {
        let global = createGlobalObject();
        count += reify(global.Date.prototype);
        count += reify(global.DataView.prototype);
        count += reify(global.Object);
        count += reify(global.String.prototype);
        count += reify(global.Reflect);
        count += reify(global.Promise);
        count += reify(global.Number.prototype);
        count += reify(global.Intl.Locale.prototype);
        count += reify(global);
    }
    return count;
}

const result = test();
if (!(result > 500 * 100))
    throw new Error("Bad result: " + result);
